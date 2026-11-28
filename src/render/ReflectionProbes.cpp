#include "render/ReflectionProbes.hpp"
#include "render/Renderer.hpp"
#include "render/FrameData.hpp"
#include <iostream>

namespace {
	const VkFormat FORMAT = VK_FORMAT_R16G16B16A16_SFLOAT;

	glm::vec3 vec3Of(const nlohmann::json &j) { return glm::vec3(j[0].get<float>(), j[1].get<float>(), j[2].get<float>()); }

	void imageBarrier(VkCommandBuffer cb, VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst,
					  VkPipelineStageFlags fromStage, VkPipelineStageFlags toStage, uint32_t baseLayer, uint32_t layers, uint32_t levels) {
		VkImageMemoryBarrier b{
			.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
			.srcAccessMask       = src,
			.dstAccessMask       = dst,
			.oldLayout           = from,
			.newLayout           = to,
			.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.image               = image,
			.subresourceRange    = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, baseLayer, layers}
		};
		vkCmdPipelineBarrier(cb, fromStage, toStage, 0, 0, nullptr, 0, nullptr, 1, &b);
	}
}

bool ReflectionProbes::load(const nlohmann::json &list) {
	probes.clear();
	if(list.is_null()) return true;
	if(!list.is_array() || (int)list.size() > MAX) {
		std::cout << "probes: a list of at most " << MAX << " probes\n";
		return false;
	}
	for(const auto &j : list) {
		Probe p;
		p.name = j.value("name", "probe " + std::to_string(probes.size()));
		for(auto it = j.begin(); it != j.end(); ++it) {
			const std::string &k = it.key();
			if(k != "name" && k != "position" && k != "box" && k != "influence" && k != "fade" && k != "exclude") {
				std::cout << "probe " << p.name << ": unknown key '" << k << "'\n";
				return false;
			}
		}
		if(!j.contains("position") || !j.contains("box")) {
			std::cout << "probe " << p.name << ": \"position\" and \"box\" are required\n";
			return false;
		}
		p.position = vec3Of(j["position"]);
		p.boxMin = vec3Of(j["box"][0]);
		p.boxMax = vec3Of(j["box"][1]);
		// The influence: [min, max] (axis-aligned), or {"center", "size", "rotation"}: an oriented box, its rotation in
		// degrees with the entities' convention (eulerAngles: Y, then X, then Z)
		const nlohmann::json &inf = j.contains("influence") ? j["influence"] : j["box"];
		if(inf.is_object()) {
			p.influenceCenter = vec3Of(inf["center"]);
			p.influenceHalf = 0.5f * vec3Of(inf["size"]);
			if(inf.contains("rotation")) {
				const glm::vec3 E = vec3Of(inf["rotation"]);
				p.influenceAxes = glm::mat3(glm::rotate(glm::mat4(1.0f), glm::radians(E.y), glm::vec3(0, 1, 0)) *
											glm::rotate(glm::mat4(1.0f), glm::radians(E.x), glm::vec3(1, 0, 0)) *
											glm::rotate(glm::mat4(1.0f), glm::radians(E.z), glm::vec3(0, 0, 1)));
			}
		} else {
			const glm::vec3 lo = vec3Of(inf[0]), hi = vec3Of(inf[1]);
			p.influenceCenter = 0.5f * (lo + hi);
			p.influenceHalf = 0.5f * (hi - lo);
		}
		p.fade = j.value("fade", 1.0f);
		if(j.contains("exclude")) p.exclude = j["exclude"].get<std::vector<std::string>>();
		auto inside = [](const glm::vec3 &x, const glm::vec3 &lo, const glm::vec3 &hi) {	// (1 mm of rounding)
			return glm::all(glm::greaterThanEqual(x, lo - 1e-3f)) && glm::all(glm::lessThanEqual(x, hi + 1e-3f));
		};
		bool cornersInside = true;
		for(int c = 0; c < 8; c++) {
			const glm::vec3 s((c & 1) ? 1.0f : -1.0f, (c & 2) ? 1.0f : -1.0f, (c & 4) ? 1.0f : -1.0f);
			cornersInside = cornersInside && inside(p.influenceCenter + p.influenceAxes * (s * p.influenceHalf), p.boxMin, p.boxMax);
		}
		if(!inside(p.position, p.boxMin, p.boxMax) || !cornersInside || p.fade <= 0.0f) {
			std::cout << "probe " << p.name << ": the position and the influence box must be inside the box, fade > 0\n";
			return false;
		}
		probes.push_back(p);
	}
	return true;
}

void ReflectionProbes::init(BaseProject *bp, SkyIBL *skyIBL, int environments) {
	BP = bp;
	ibl = skyIBL;
	exposures.assign(Environment::MAX, 1.0f);
	// The render pass: HDR color (copied into the cube after the pass) and depth, one sample, SIZE^2
	props = {
		{
			.type        = COLOR_AT,
			.format      = FORMAT,
			.usage       = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
			.aspect      = VK_IMAGE_ASPECT_COLOR_BIT,
			.clearValue  = {.color = {.float32 = {0.0f, 0.0f, 0.0f, 1.0f}}},
			.loadOp      = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp     = VK_ATTACHMENT_STORE_OP_STORE,
			.refLayout   = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
		},
		{
			.type        = DEPTH_AT,
			.format      = bp->findDepthFormat(),
			.usage       = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
			.aspect      = VK_IMAGE_ASPECT_DEPTH_BIT,
			.clearValue  = {.depthStencil = {.depth = 1.0f, .stencil = 0}},
			.loadOp      = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp     = VK_ATTACHMENT_STORE_OP_DONT_CARE,
			.refLayout   = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
			.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
		}
	};
	deps = {
		{	// the previous face's copy has read the color attachment
			.srcSubpass    = VK_SUBPASS_EXTERNAL,
			.dstSubpass    = 0,
			.srcStageMask  = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			.dstStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
			.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT
		},
		{	// the copy into the cube reads it
			.srcSubpass    = 0,
			.dstSubpass    = VK_SUBPASS_EXTERNAL,
			.srcStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			.dstStageMask  = VK_PIPELINE_STAGE_TRANSFER_BIT,
			.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
			.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT
		}
	};
	RP.init(bp, SIZE, SIZE, 1, &props, &deps, false);

	// One prefiltered cube per environment and probe, black until captured (the descriptor sets are written before)
	cubes.clear();
	if(probes.empty()) {
		cubes.push_back(ibl->createCube(4, SkyIBL::LEVELS > 3 ? 3 : SkyIBL::LEVELS, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, false));
	} else {
		for(int e = 0; e < environments; e++) {
			for(int p = 0; p < count(); p++) {
				cubes.push_back(ibl->createCube(SIZE, SkyIBL::LEVELS, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
																	  VK_IMAGE_USAGE_TRANSFER_DST_BIT, true));
			}
		}
	}
	VkCommandBuffer cb = BP->beginSingleTimeCommands();
	for(auto &c : cubes) {
		imageBarrier(cb, c.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
					 VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 6, VK_REMAINING_MIP_LEVELS);
		VkClearColorValue black{.float32 = {0.0f, 0.0f, 0.0f, 1.0f}};
		VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 6};
		vkCmdClearColorImage(cb, c.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &all);
		imageBarrier(cb, c.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
					 VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
					 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 6, VK_REMAINING_MIP_LEVELS);
	}
	BP->endSingleTimeCommands(cb);
	std::cout << "Reflection probes: " << count() << " (" << SIZE << "^2), " << cubes.size() << " cube maps\n";
}

void ReflectionProbes::destroy() {
	for(auto &c : cubes) ibl->destroyImage(c);
	cubes.clear();
	ibl->destroyImage(source);
	RP.destroy();
}

std::vector<VkDescriptorImageInfo> ReflectionProbes::maps() const {
	std::vector<VkDescriptorImageInfo> m;
	for(int i = 0; i < MAPS; i++) {
		const SkyIBL::Image &c = cubes[i < (int)cubes.size() ? i : 0];
		m.push_back({.sampler = ibl->sampler(), .imageView = c.view, .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
	}
	return m;
}

glm::mat4 ReflectionProbes::faceViewProj(const glm::vec3 &p, int face) {
	// The axes of each face (cubeFaceDirection in shaders/lib/math.glsl): the texel (s, t) holds the direction
	// F + u R + v D, u = 2s - 1 right, v = 2t - 1 down. The camera renders it with R mirrored: then R' x D = F as for
	// the main camera (x right, y down, looking forward), so the front faces stay counter-clockwise on screen
	static const glm::vec3 F[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
	static const glm::vec3 R[6] = {{0, 0, -1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {1, 0, 0}, {-1, 0, 0}};
	static const glm::vec3 D[6] = {{0, -1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, -1, 0}};
	const glm::vec3 r = -R[face], d = D[face], f = F[face];
	// clip = (w.r, w.d, A w.f + B, w.f), w = x - p: a 90-degree frustum, depth 0 at NEAR and 1 at FAR (Vulkan)
	const float A = FAR / (FAR - NEAR), B = -FAR * NEAR / (FAR - NEAR);
	glm::mat4 M(0.0f);		// M[column][row]
	for(int c = 0; c < 3; c++) {
		M[c][0] = r[c];
		M[c][1] = d[c];
		M[c][2] = A * f[c];
		M[c][3] = f[c];
	}
	M[3][0] = -glm::dot(r, p);
	M[3][1] = -glm::dot(d, p);
	M[3][2] = -A * glm::dot(f, p) + B;
	M[3][3] = -glm::dot(f, p);
	return M;
}

void ReflectionProbes::beginCapture() {
	ibl->destroyImage(source);
	const int levels = (int)std::floor(std::log2((double)SIZE)) + 1;
	source = ibl->createCube(SIZE, levels, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, false);
	VkCommandBuffer cb = BP->beginSingleTimeCommands();
	imageBarrier(cb, source.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
				 VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 6, 1);
	BP->endSingleTimeCommands(cb);
}

void ReflectionProbes::recordFace(VkCommandBuffer cb, Renderer &renderer, int face) {
	RP.begin(cb, 0);
	renderer.recordPass(cb, PASS_PROBE, 0);
	RP.end(cb);
	// The face, mirrored back in x (faceViewProj), into the source cube's layer
	VkImageBlit blit{
		.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
		.srcOffsets     = {{0, 0, 0}, {SIZE, SIZE, 1}},
		.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, (uint32_t)face, 1},
		.dstOffsets     = {{SIZE, 0, 0}, {0, SIZE, 1}}
	};
	vkCmdBlitImage(cb, RP.attachments[0].image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, source.image,
				   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
	VkMemoryBarrier mb{.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
					   .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT};
	vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
}

void ReflectionProbes::recordFinish(VkCommandBuffer cb, int environment, int probe) {
	ibl->recordPrefilter(cb, source, cubes[environment * count() + probe], SIZE);
}

void ReflectionProbes::endCapture() {
	ibl->destroyImage(source);
	ibl->resetPool();
}

void ReflectionProbes::fill(FrameUBO &u, int environment, bool on, int debugProbe) const {
	u.probeCount = count();
	u.probeBase = environment * count();
	u.probesOn = on && count() > 0 ? 1 : 0;
	u.probeExposure = exposures[environment];
	u.probeDebug = debugProbe;
	for(int i = 0; i < count(); i++) {
		const Probe &p = probes[i];
		u.probePosition[i] = glm::vec4(p.position, p.fade);
		u.probeBoxMin[i] = glm::vec4(p.boxMin, 0.0f);
		u.probeBoxMax[i] = glm::vec4(p.boxMax, 0.0f);
		u.probeInfluenceCenter[i] = glm::vec4(p.influenceCenter, 0.0f);
		u.probeInfluenceHalf[i] = glm::vec4(p.influenceHalf, 0.0f);
		for(int a = 0; a < 3; a++) u.probeInfluenceAxes[3 * i + a] = glm::vec4(p.influenceAxes[a], 0.0f);
	}
}
