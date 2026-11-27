#include "render/SkyIBL.hpp"
#include <chrono>
#include <cmath>
#include <iostream>

namespace {
	const VkFormat FORMAT = VK_FORMAT_R16G16B16A16_SFLOAT;		// storage-capable on every Vulkan device

	VkImageMemoryBarrier imageBarrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst,
									  uint32_t baseLevel, uint32_t levels, uint32_t layers) {
		return VkImageMemoryBarrier{
			.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
			.srcAccessMask       = src,
			.dstAccessMask       = dst,
			.oldLayout           = from,
			.newLayout           = to,
			.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.image               = image,
			.subresourceRange    = {VK_IMAGE_ASPECT_COLOR_BIT, baseLevel, levels, 0, layers}
		};
	}
	void barrier(VkCommandBuffer cb, VkPipelineStageFlags from, VkPipelineStageFlags to, const VkImageMemoryBarrier &b) {
		vkCmdPipelineBarrier(cb, from, to, 0, 0, nullptr, 0, nullptr, 1, &b);
	}

	/* The CPU reference of dfgLut.comp, for the check at load: the same samples, in double precision */
	glm::dvec2 dfgReference(double NdotV, double r, int samples) {
		const double PI = 3.14159265358979323846;
		r = std::max(r, 0.045);
		const double alpha = r * r, a2 = alpha * alpha;
		const glm::dvec3 V(std::sqrt(1.0 - NdotV * NdotV), 0.0, NdotV);
		double A = 0.0, B = 0.0;
		for(int i = 0; i < samples; i++) {
			uint32_t bits = (uint32_t)i;
			bits = (bits << 16u) | (bits >> 16u);
			bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
			bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
			bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
			bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
			const double x1 = (double)i / samples, x2 = bits * 2.3283064365386963e-10;
			const double phi = 2.0 * PI * x1;
			const double cosT = std::sqrt((1.0 - x2) / (1.0 + (a2 - 1.0) * x2)), sinT = std::sqrt(std::max(0.0, 1.0 - cosT * cosT));
			// (the GPU's tangent frame for N = +z: T = (0, -1, 0), B = (1, 0, 0), as importanceSampleGGX builds it)
			const glm::dvec3 H(sinT * std::sin(phi), -sinT * std::cos(phi), cosT);
			const double VdotH = glm::dot(V, H);
			const glm::dvec3 L = 2.0 * VdotH * H - V;
			if(L.z <= 0.0 || VdotH <= 0.0) continue;
			const double NdotL = L.z, NdotH = std::max(H.z, 1e-6);
			const double lV = NdotL * std::sqrt(NdotV * NdotV * (1.0 - a2) + a2), lL = NdotV * std::sqrt(NdotL * NdotL * (1.0 - a2) + a2);
			const double Vis = 0.5 / (lV + lL);
			const double Gv = 4.0 * Vis * NdotL * VdotH / NdotH, Fc = std::pow(1.0 - VdotH, 5.0);
			A += (1.0 - Fc) * Gv;
			B += Fc * Gv;
		}
		return glm::dvec2(A, B) / (double)samples;
	}
}

SkyIBL::Image SkyIBL::createCube(int size, int levels, VkImageUsageFlags usage, bool withLevelViews) {
	Image img;
	BP->createImage(size, size, levels, 6, VK_SAMPLE_COUNT_1_BIT, FORMAT, VK_IMAGE_TILING_OPTIMAL, usage,
					VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, img.image, img.memory);
	img.view = BP->createImageView(img.image, FORMAT, VK_IMAGE_ASPECT_COLOR_BIT, levels, VK_IMAGE_VIEW_TYPE_CUBE, 6);
	for(int m = 0; withLevelViews && m < levels; m++) {
		VkImageViewCreateInfo info{
			.sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
			.image            = img.image,
			.viewType         = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
			.format           = FORMAT,
			.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)m, 1, 0, 6}
		};
		VkImageView v;
		VK_CHECK(vkCreateImageView(BP->device, &info, nullptr, &v), "failed to create an IBL level view!");
		img.levelViews.push_back(v);
	}
	return img;
}

void SkyIBL::destroyImage(Image &img) {
	for(VkImageView v : img.levelViews) vkDestroyImageView(BP->device, v, nullptr);
	img.levelViews.clear();
	if(img.view) vkDestroyImageView(BP->device, img.view, nullptr);
	if(img.image) vkDestroyImage(BP->device, img.image, nullptr);
	if(img.memory) vkFreeMemory(BP->device, img.memory, nullptr);
	img = Image{};
}

VkDescriptorSet SkyIBL::allocateSet(DescriptorSetLayout &DSL, const std::vector<VkDescriptorImageInfo> &images) {
	VkDescriptorSetAllocateInfo allocInfo{
		.sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool     = pool,
		.descriptorSetCount = 1,
		.pSetLayouts        = &DSL.descriptorSetLayout
	};
	VkDescriptorSet set;
	VK_CHECK(vkAllocateDescriptorSets(BP->device, &allocInfo, &set), "failed to allocate an IBL descriptor set!");
	std::vector<VkWriteDescriptorSet> writes;
	for(size_t b = 0; b < DSL.Bindings.size(); b++) {
		writes.push_back(VkWriteDescriptorSet{
			.sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet          = set,
			.dstBinding      = DSL.Bindings[b].binding,
			.descriptorCount = 1,
			.descriptorType  = DSL.Bindings[b].type,
			.pImageInfo      = &images[b]
		});
	}
	vkUpdateDescriptorSets(BP->device, (uint32_t)writes.size(), writes.data(), 0, nullptr);
	return set;
}

void SkyIBL::init(BaseProject *bp, const Environment &env, bool syntheticGround) {
	BP = bp;
	const VkShaderStageFlags CS = VK_SHADER_STAGE_COMPUTE_BIT;
	DSLcube.init(bp, {{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, CS, 1}, {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, CS, 1}});
	DSLprefilter.init(bp, {{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, CS, 1}, {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, CS, 1}});
	DSLlut.init(bp, {{0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, CS, 1}});
	Pcube.init(bp->device, "shaders/ibl/equirectToCube.comp.spv", DSLcube.descriptorSetLayout, sizeof(CubePushConstants));
	Pprefilter.init(bp->device, "shaders/ibl/prefilter.comp.spv", DSLprefilter.descriptorSetLayout, sizeof(PrefilterPushConstants));
	Plut.init(bp->device, "shaders/ibl/dfgLut.comp.spv", DSLlut.descriptorSetLayout, sizeof(LutPushConstants));

	// The bakes' own descriptor sets: one equirect -> cube set and LEVELS prefilter sets per environment, the LUT's
	const uint32_t sets = (uint32_t)(Environment::MAX * (1 + LEVELS) + 1);
	VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sets}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sets}};
	VkDescriptorPoolCreateInfo poolInfo{
		.sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
		.maxSets       = sets,
		.poolSizeCount = 2,
		.pPoolSizes    = sizes
	};
	VK_CHECK(vkCreateDescriptorPool(bp->device, &poolInfo, nullptr, &pool), "failed to create the IBL descriptor pool!");

	// Trilinear, clamped (the cube's faces are filtered across their edges: seamless cube maps are always on in Vulkan)
	VkSamplerCreateInfo samplerInfo{
		.sType        = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
		.magFilter    = VK_FILTER_LINEAR,
		.minFilter    = VK_FILTER_LINEAR,
		.mipmapMode   = VK_SAMPLER_MIPMAP_MODE_LINEAR,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.minLod       = 0.0f,
		.maxLod       = VK_LOD_CLAMP_NONE
	};
	VK_CHECK(vkCreateSampler(bp->device, &samplerInfo, nullptr, &cubeSampler), "failed to create the IBL cube sampler!");
	VK_CHECK(vkCreateSampler(bp->device, &samplerInfo, nullptr, &lutSampler), "failed to create the DFG LUT sampler!");

	for(int i = 0; i < env.count(); i++) {
		prefiltered.push_back(createCube(CUBE_SIZE, LEVELS, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, true));
	}
	BP->createImage(LUT_SIZE, LUT_SIZE, 1, 1, VK_SAMPLE_COUNT_1_BIT, FORMAT, VK_IMAGE_TILING_OPTIMAL,
					VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 0,
					VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, lut.image, lut.memory);
	lut.view = BP->createImageView(lut.image, FORMAT, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_VIEW_TYPE_2D, 1);

	HostBuffer readback = BP->createHostBuffer((VkDeviceSize)LUT_SIZE * LUT_SIZE * 8, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
	std::vector<Image> sources;
	const auto t0 = std::chrono::steady_clock::now();
	VkCommandBuffer cb = BP->beginSingleTimeCommands();
	bakeLut(cb, readback);
	bakeCubes(cb, env, syntheticGround, sources);
	BP->endSingleTimeCommands(cb);		// (submits and waits)
	const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
	for(Image &s : sources) destroyImage(s);
	vkResetDescriptorPool(BP->device, pool, 0);
	std::cout << "Sky IBL: " << env.count() << " prefiltered cube maps (" << CUBE_SIZE << "^2, " << LEVELS << " levels, "
			  << PREFILTER_SAMPLES << " samples) and the DFG LUT (" << LUT_SIZE << "^2, " << LUT_SAMPLES << " samples) in "
			  << ms << " ms (GPU, recorded and waited at load); "
			  << (env.count() * CUBE_SIZE * CUBE_SIZE * 6 * 8 * 4 / 3 + LUT_SIZE * LUT_SIZE * 8) / (1024 * 1024) << " MB\n";
	checkLut(readback);
	BP->destroyHostBuffer(readback);
}

void SkyIBL::rebake(const Environment &env, bool syntheticGround) {
	vkDeviceWaitIdle(BP->device);
	std::vector<Image> sources;
	const auto t0 = std::chrono::steady_clock::now();
	VkCommandBuffer cb = BP->beginSingleTimeCommands();
	bakeCubes(cb, env, syntheticGround, sources);
	BP->endSingleTimeCommands(cb);
	for(Image &s : sources) destroyImage(s);
	vkResetDescriptorPool(BP->device, pool, 0);
	std::cout << "Sky IBL: cube maps baked again (" << (syntheticGround ? "synthetic" : "the map's") << " ground) in "
			  << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() << " ms\n";
}

void SkyIBL::bakeCubes(VkCommandBuffer cb, const Environment &env, bool syntheticGround, std::vector<Image> &sources) {
	bakedSyntheticGround = syntheticGround;
	const int srcLevels = (int)std::floor(std::log2((double)CUBE_SIZE)) + 1;
	const uint32_t groups = (CUBE_SIZE + 7) / 8;
	for(int i = 0; i < env.count(); i++) {
		const Environment::IBLSource src = env.iblSource(i);
		Image source = createCube(CUBE_SIZE, srcLevels, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
										   VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, true);
		const Image &dst = prefiltered[i];

		// 1. The sky -> the source's mip 0
		barrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
				imageBarrier(source.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_SHADER_WRITE_BIT, 0, 1, 6));
		CubePushConstants pc{
			.disc   = glm::vec4(src.discDirection, src.maskDisc ? src.cosDiscRadius : 2.0f),
			.ring   = glm::vec4(src.ringRadiance, src.discThreshold),
			.ground = glm::vec4(src.groundRadiance, syntheticGround ? 1.0f : 0.0f),
			.yaw    = src.yawRad,
			.size   = CUBE_SIZE
		};
		VkDescriptorImageInfo skyInfo = src.sky->getViewAndSampler();
		VkDescriptorImageInfo mip0{.imageView = source.levelViews[0], .imageLayout = VK_IMAGE_LAYOUT_GENERAL};
		Pcube.bind(cb);
		Pcube.bindSet(cb, allocateSet(DSLcube, {skyInfo, mip0}));
		Pcube.push(cb, pc);
		vkCmdDispatch(cb, groups, groups, 6);

		// 2-3. Its mip chain and the prefiltered levels
		barrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
				imageBarrier(source.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
							 VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, 0, 1, 6));
		recordPrefilter(cb, source, dst, CUBE_SIZE);
		sources.push_back(std::move(source));
	}
}

void SkyIBL::recordPrefilter(VkCommandBuffer cb, const Image &source, const Image &dst, int size) {
	const int srcLevels = (int)std::floor(std::log2((double)size)) + 1;
	// The source's mip chain (blits): every level in TRANSFER_DST, then recordGenerateMipmaps leaves them all
	// SHADER_READ_ONLY
	barrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
			imageBarrier(source.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
						 0, VK_ACCESS_TRANSFER_WRITE_BIT, 1, srcLevels - 1, 6));
	BP->recordGenerateMipmaps(cb, source.image, FORMAT, size, size, srcLevels, 6);
	// (its barriers end at the fragment stage: chain them to the compute shader that reads the chain)
	VkMemoryBarrier mb{.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
					   .dstAccessMask = VK_ACCESS_SHADER_READ_BIT};
	vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
						 VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);

	// The prefiltered levels
	barrier(cb, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
			imageBarrier(dst.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_SHADER_WRITE_BIT, 0, LEVELS, 6));
	Pprefilter.bind(cb);
	VkDescriptorImageInfo srcInfo{.sampler = cubeSampler, .imageView = source.view, .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
	for(int m = 0; m < LEVELS; m++) {
		const int levelSize = std::max(1, size >> m);
		VkDescriptorImageInfo level{.imageView = dst.levelViews[m], .imageLayout = VK_IMAGE_LAYOUT_GENERAL};
		Pprefilter.bindSet(cb, allocateSet(DSLprefilter, {srcInfo, level}));
		Pprefilter.push(cb, PrefilterPushConstants{
			.roughness = (float)m / (float)(LEVELS - 1), .size = levelSize, .srcSize = size,
			.samples = PREFILTER_SAMPLES, .srcMaxLod = (float)(srcLevels - 1)});
		vkCmdDispatch(cb, (levelSize + 7) / 8, (levelSize + 7) / 8, 6);
	}
	barrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			imageBarrier(dst.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
						 VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, 0, LEVELS, 6));
}

void SkyIBL::resetPool() {
	vkResetDescriptorPool(BP->device, pool, 0);
}

void SkyIBL::bakeLut(VkCommandBuffer cb, HostBuffer &readback) {
	barrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
			imageBarrier(lut.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_SHADER_WRITE_BIT, 0, 1, 1));
	Plut.bind(cb);
	Plut.bindSet(cb, allocateSet(DSLlut, {VkDescriptorImageInfo{.imageView = lut.view, .imageLayout = VK_IMAGE_LAYOUT_GENERAL}}));
	Plut.push(cb, LutPushConstants{.size = LUT_SIZE, .samples = LUT_SAMPLES});
	ComputePipeline::dispatch(cb, LUT_SIZE, LUT_SIZE, 8);
	// Copied to the host for the check, then read by the scene's fragment shaders
	barrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
			imageBarrier(lut.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
						 VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0, 1, 1));
	VkBufferImageCopy region{
		.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
		.imageExtent      = {(uint32_t)LUT_SIZE, (uint32_t)LUT_SIZE, 1}
	};
	vkCmdCopyImageToBuffer(cb, lut.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buffer, 1, &region);
	barrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			imageBarrier(lut.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
						 VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT, 0, 1, 1));
	VkMemoryBarrier host{.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
						 .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
	vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0, nullptr);
}

/* The GPU table against the CPU's integral at a few texels: they must agree to half-float precision (~1e-3) */
void SkyIBL::checkLut(const HostBuffer &readback) const {
	const uint16_t *texels = (const uint16_t *)readback.mapped;
	double maxError = 0.0;
	std::cout << "DFG LUT (A + B = the white lobe's albedo, N.V, r):";
	for(int y : {0, 32, 64, 96, 127}) {
		for(int x : {0, 2, 8, 64, 127}) {
			const double NdotV = (x + 0.5) / LUT_SIZE, r = (y + 0.5) / LUT_SIZE;
			const glm::dvec2 ref = dfgReference(NdotV, r, LUT_SAMPLES);
			const uint16_t *t = texels + 4 * ((size_t)y * LUT_SIZE + x);
			const glm::dvec2 gpu(glm::unpackHalf1x16(t[0]), glm::unpackHalf1x16(t[1]));
			maxError = std::max(maxError, std::max(std::abs(gpu.x - ref.x), std::abs(gpu.y - ref.y)));
			if(getenv("CG_LUTDEBUG")) {
				const glm::dvec2 conv = dfgReference(NdotV, r, 1 << 16);
				std::cout << "\n  NdotV " << NdotV << " r " << r << " gpu " << gpu.x << "," << gpu.y << " cpu " << ref.x << "," << ref.y
						  << " converged " << conv.x << "," << conv.y;
			}
			if(x == 127) std::cout << " r " << r << ": " << gpu.x + gpu.y;
		}
	}
	std::cout << "; largest difference from the CPU's integral " << maxError << (maxError < 4e-3 ? " (ok)" : " (MISMATCH)") << "\n";
}

std::vector<VkDescriptorImageInfo> SkyIBL::prefilteredMaps() const {
	std::vector<VkDescriptorImageInfo> maps;
	for(int i = 0; i < Environment::MAX; i++) {
		const Image &img = prefiltered[i < (int)prefiltered.size() ? i : 0];
		maps.push_back({.sampler = cubeSampler, .imageView = img.view, .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
	}
	return maps;
}

VkDescriptorImageInfo SkyIBL::dfgLut() const {
	return {.sampler = lutSampler, .imageView = lut.view, .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
}

void SkyIBL::destroy() {
	for(Image &img : prefiltered) destroyImage(img);
	prefiltered.clear();
	destroyImage(lut);
	if(cubeSampler) vkDestroySampler(BP->device, cubeSampler, nullptr);
	if(lutSampler) vkDestroySampler(BP->device, lutSampler, nullptr);
	if(pool) vkDestroyDescriptorPool(BP->device, pool, nullptr);
	Pcube.destroy(BP->device);
	Pprefilter.destroy(BP->device);
	Plut.destroy(BP->device);
	DSLcube.cleanup();
	DSLprefilter.cleanup();
	DSLlut.cleanup();
}
