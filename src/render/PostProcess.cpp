#include "render/PostProcess.hpp"
#include <algorithm>
#include <cmath>

namespace {
	// Fragment stages that touch color and depth attachments
	constexpr VkPipelineStageFlags ATTACHMENT_STAGES = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
		VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	constexpr VkAccessFlags ATTACHMENT_WRITES = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	constexpr VkAccessFlags ATTACHMENT_ACCESS = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
		VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

	/* Dependencies of a pass whose attachments are read by the next passes (and written again by the next frame):
	 *  - before: the previous frame's reads of the images (by the shaders, compute included, or the depth test of the
	 *    next pass) and its writes must be complete before this pass writes them again;
	 *  - after: the writes must be complete before the next passes sample them (fragment or compute shaders: the
	 *    luminance histogram, the bloom) or test against them. */
	std::vector<VkSubpassDependency> producerDependencies() {
		return {
			{
				.srcSubpass      = VK_SUBPASS_EXTERNAL,
				.dstSubpass      = 0,
				.srcStageMask    = ATTACHMENT_STAGES | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
				.dstStageMask    = ATTACHMENT_STAGES,
				.srcAccessMask   = ATTACHMENT_WRITES,
				.dstAccessMask   = ATTACHMENT_ACCESS,
				.dependencyFlags = 0
			},
			{
				.srcSubpass      = 0,
				.dstSubpass      = VK_SUBPASS_EXTERNAL,
				.srcStageMask    = ATTACHMENT_STAGES,
				.dstStageMask    = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
								   VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
				.srcAccessMask   = ATTACHMENT_WRITES,
				.dstAccessMask   = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT,
				.dependencyFlags = 0
			}
		};
	}

	/* For an attachment read with a sampler that does not filter (texelFetch on a combined image sampler) */
	void nearestSampler(FrameBufferAttachment &a) {
		a.createTextureSampler(VK_FILTER_NEAREST, VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
							   VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_FALSE, 1.0f, 0.0f);
		a.freeSampler = true;
	}
}

void PostProcess::init(BaseProject *bp) {
	BP = bp;
	const VkFormat depthFormat = bp->findDepthFormat();

	// ----- SCENE PASS: HDR color + depth with MSAA, both stored and read by the resolve pass -----
	// (Read as SAMPLED_IMAGE descriptors with texelFetch: multisampled images cannot be filtered, so they have
	// no sampler)
	std::vector<AttachmentProperties> sceneProps = {
		{
			.type        = COLOR_AT,
			.format      = HDR_FORMAT,
			.usage       = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
			.aspect      = VK_IMAGE_ASPECT_COLOR_BIT,
			.clearValue  = {.color = {.float32 = {0.5f, 0.5f, 0.5f, 1.0f}}},	// grey, as before (behind the sky)
			.samples     = bp->msaaSamples,
			.loadOp      = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp     = VK_ATTACHMENT_STORE_OP_STORE,
			.refLayout   = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
		},
		{
			.type        = DEPTH_AT,
			.format      = depthFormat,
			.usage       = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
			.aspect      = VK_IMAGE_ASPECT_DEPTH_BIT,
			.clearValue  = {.depthStencil = {.depth = 1.0f, .stencil = 0}},
			.samples     = bp->msaaSamples,
			.loadOp      = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp     = VK_ATTACHMENT_STORE_OP_STORE,
			.refLayout   = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
			.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
		}
	};
	std::vector<VkSubpassDependency> deps = producerDependencies();
	RPscene.init(bp, -1, -1, -1, &sceneProps, &deps, false);

	// ----- RESOLVE PASS: single-sample color (sampled by the final pass) and depth (tested by its overlays) -----
	// The fullscreen triangle writes every pixel: nothing is loaded
	std::vector<AttachmentProperties> resolveProps = {
		{
			.type        = COLOR_AT,
			.format      = HDR_FORMAT,
			.usage       = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
			.aspect      = VK_IMAGE_ASPECT_COLOR_BIT,
			.clearValue  = {.color = {.float32 = {0.0f, 0.0f, 0.0f, 1.0f}}},
			.loadOp      = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
			.storeOp     = VK_ATTACHMENT_STORE_OP_STORE,
			.refLayout   = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
		},
		{
			.type        = DEPTH_AT,
			.format      = depthFormat,
			.usage       = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
			.aspect      = VK_IMAGE_ASPECT_DEPTH_BIT,
			.clearValue  = {.depthStencil = {.depth = 1.0f, .stencil = 0}},
			.loadOp      = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
			.storeOp     = VK_ATTACHMENT_STORE_OP_STORE,
			.refLayout   = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
			.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
		}
	};
	RPresolve.init(bp, -1, -1, -1, &resolveProps, &deps, false);
	// The resolved color keeps a combined image sampler: the next post-processing passes (bloom) will filter it
	nearestSampler(RPresolve.attachments[RESOLVED_COLOR]);

	// ----- FINAL PASS: the swap chain + the resolved depth, read-only -----
	std::vector<AttachmentProperties> finalProps = {
		{
			.type        = COLOR_AT,
			.format      = bp->swapChainImageFormat,
			.swapChain   = true,
			.clearValue  = {.color = {.float32 = {0.0f, 0.0f, 0.0f, 1.0f}}},
			.loadOp      = VK_ATTACHMENT_LOAD_OP_DONT_CARE,		// the fullscreen triangle writes every pixel
			.storeOp     = VK_ATTACHMENT_STORE_OP_STORE,
			.refLayout   = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
		},
		{
			// The image of the resolve pass: loaded, tested against, never written (STORE keeps it as it is)
			.type          = DEPTH_AT,
			.format        = depthFormat,
			.clearValue    = {.depthStencil = {.depth = 1.0f, .stencil = 0}},
			.loadOp        = VK_ATTACHMENT_LOAD_OP_LOAD,
			.storeOp       = VK_ATTACHMENT_STORE_OP_STORE,
			.initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
			.refLayout     = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
			.finalLayout   = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
			.shared        = &RPresolve.attachments[RESOLVED_DEPTH]
		}
	};
	// The swap-chain image is written after the acquire semaphore (waited at the color output stage); the
	// inputs from the resolve pass are ordered by its own dependencies
	std::vector<VkSubpassDependency> finalDeps = {
		{
			.srcSubpass      = VK_SUBPASS_EXTERNAL,
			.dstSubpass      = 0,
			.srcStageMask    = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			.dstStageMask    = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			.srcAccessMask   = 0,
			.dstAccessMask   = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
			.dependencyFlags = 0
		}
	};
	RPfinal.init(bp, -1, -1, -1, &finalProps, &finalDeps, false);

	// ----- PIPELINES: fullscreen triangles -----
	VDnone.init(bp, {}, {});
	DSLresolve.init(bp, {
		{0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_FRAGMENT_BIT, 1},	// MSAA color (texture2DMS)
		{1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_FRAGMENT_BIT, 1}		// MSAA depth (texture2DMS)
	});
	DSLfinal.init(bp, {
		{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT, 1}		// resolved color
	});
	Presolve.init(bp, &VDnone, "shaders/post/fullscreen.vert.spv", "shaders/post/resolve.frag.spv", {&DSLresolve},
				  {{.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT, .offset = 0, .size = sizeof(ResolvePushConstants)}});
	Pfinal.init(bp, &VDnone, "shaders/post/fullscreen.vert.spv", "shaders/post/final.frag.spv", {&DSLfinal},
				{{.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT, .offset = 0, .size = sizeof(FinalPushConstants)}});
	for(Pipeline *P : {&Presolve, &Pfinal}) {
		P->setCullMode(VK_CULL_MODE_NONE);
		P->setCompareOp(VK_COMPARE_OP_ALWAYS);
	}
	Presolve.setDepthWrite(true);		// writes gl_FragDepth
	Pfinal.setDepthWrite(false);		// the depth is read-only in the final pass

	BP->DPSZs.setsInPool += 2;
	BP->DPSZs.sampledImagesInPool += 2;		// resolve: MSAA color and depth
	BP->DPSZs.texturesInPool += 1;			// final: resolved color

	// ----- LUMINANCE HISTOGRAM (compute): the resolved color -> one buffer of bins per frame in flight -----
	DSLhistogram.init(bp, {
		{0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT, 1},		// resolved color
		{1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT, 1}		// the bins
	});
	Phistogram.init(bp->device, "shaders/post/histogram.comp.spv", DSLhistogram.descriptorSetLayout, sizeof(HistogramPushConstants));
	for(int f = 0; f < MAX_FRAMES_IN_FLIGHT; f++) {
		// Host-visible: the CPU reads the bins once the frame's fence is signaled (AutoExposure), without a copy
		histogramBuffers[f] = bp->createHostBuffer(sizeof(uint32_t) * HISTOGRAM_BINS,
												   VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);
		memset(histogramBuffers[f].mapped, 0, sizeof(uint32_t) * HISTOGRAM_BINS);
	}
	BP->DPSZs.setsInPool += MAX_FRAMES_IN_FLIGHT;
	BP->DPSZs.sampledImagesInPool += MAX_FRAMES_IN_FLIGHT;
	BP->DPSZs.storageBlocksInPool += MAX_FRAMES_IN_FLIGHT;
}

void PostProcess::create() {
	RPscene.create();
	RPresolve.create();
	RPfinal.create();		// after the resolve pass: it uses its depth image
	Presolve.create(&RPresolve);
	Pfinal.create(&RPfinal);
	DSresolve = BP->allocateDescriptorSet(&DSLresolve, {
		RPscene.attachments[SCENE_COLOR].getSampledView(),
		RPscene.attachments[SCENE_DEPTH].getSampledView()
	});
	DSfinal = BP->allocateDescriptorSet(&DSLfinal, {RPresolve.attachments[RESOLVED_COLOR].getViewAndSampler()});
	for(int f = 0; f < MAX_FRAMES_IN_FLIGHT; f++) {
		DShistogram[f] = BP->allocateDescriptorSet(&DSLhistogram, {RPresolve.attachments[RESOLVED_COLOR].getSampledView()},
												   {{.buffer = histogramBuffers[f].buffer, .offset = 0, .range = VK_WHOLE_SIZE}});
	}
}

void PostProcess::cleanup() {
	Presolve.cleanup();
	Pfinal.cleanup();
	RPfinal.cleanup();
	RPresolve.cleanup();
	RPscene.cleanup();
	DSresolve = DSfinal = VK_NULL_HANDLE;		// (returned to the pool when it is reset)
	for(auto &ds : DShistogram) ds = VK_NULL_HANDLE;
}

void PostProcess::destroy() {
	Presolve.destroy();
	Pfinal.destroy();
	DSLresolve.cleanup();
	DSLfinal.cleanup();
	Phistogram.destroy(BP->device);
	DSLhistogram.cleanup();
	for(auto &b : histogramBuffers) BP->destroyHostBuffer(b);
	VDnone.cleanup();
	RPscene.destroy();
	RPresolve.destroy();
	RPfinal.destroy();
}

void PostProcess::resize(int w, int h) {
	for(RenderPass *RP : {&RPscene, &RPresolve, &RPfinal}) {
		RP->width = w;
		RP->height = h;
	}
}

void PostProcess::drawFullscreen(VkCommandBuffer cb, Pipeline &P, VkDescriptorSet ds) {
	P.bind(cb);
	vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, P.pipelineLayout, 0, 1, &ds, 0, nullptr);
	vkCmdDraw(cb, 3, 1, 0, 0);
}

void PostProcess::resolve(VkCommandBuffer cb, uint32_t currentImage) {
	RPresolve.begin(cb, currentImage);
	ResolvePushConstants pc{.karis = karisResolve ? 1 : 0};
	vkCmdPushConstants(cb, Presolve.pipelineLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
	drawFullscreen(cb, Presolve, DSresolve);
	RPresolve.end(cb);
}

void PostProcess::measureLuminance(VkCommandBuffer cb, int frameIndex, float exposure) {
	const HostBuffer &buffer = histogramBuffers[frameIndex];
	// The bins start from zero (the previous use of this buffer is complete: its frame's fence was waited)
	vkCmdFillBuffer(cb, buffer.buffer, 0, VK_WHOLE_SIZE, 0);
	VkMemoryBarrier cleared{.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
							.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
	vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &cleared, 0, nullptr, 0, nullptr);

	const int width = RPresolve.width, height = RPresolve.height;
	HistogramPushConstants pc{
		.exposure = exposure,
		.log2Min  = HISTOGRAM_LOG2_MIN,
		.log2Max  = HISTOGRAM_LOG2_MAX,
		.width    = width,
		.height   = height
	};
	Phistogram.bind(cb);
	Phistogram.bindSet(cb, DShistogram[frameIndex]);
	Phistogram.push(cb, pc);
	ComputePipeline::dispatch(cb, (width + 1) / 2, (height + 1) / 2, 16);		// one pixel of each 2x2 block

	// The bins are read by the CPU after the frame's fence
	VkMemoryBarrier done{.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
						 .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
	vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &done, 0, nullptr, 0, nullptr);
}

void PostProcess::beginFinal(VkCommandBuffer cb, uint32_t currentImage) {
	RPfinal.begin(cb, currentImage);
	const ToneMapping &t = toneMapping;
	FinalPushConstants pc{
		.view       = (int)view,
		.op         = (int)t.op,
		.mode       = (int)t.mode,
		.maxRgbNorm = t.maxRgbNorm ? 1 : 0,
		.mixFactor  = t.mixFactor,
		.whitePoint = std::max(t.whitePoint, 1e-3f),
		.agxPunchy  = t.agxPunchy ? 1 : 0,
		.dither     = dither ? 1 : 0,
		.frame      = frameIndex
	};
	vkCmdPushConstants(cb, Pfinal.pipelineLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
	drawFullscreen(cb, Pfinal, DSfinal);
}

const char *PostProcess::toneMapperName(ToneMapper op) {
	switch(op) {
		case ToneMapper::Clamp:            return "Clamp";
		case ToneMapper::Reinhard:         return "Reinhard";
		case ToneMapper::ReinhardExtended: return "Reinhard extended";
		case ToneMapper::Hable:            return "Hable (Uncharted 2)";
		case ToneMapper::AcesNarkowicz:    return "ACES (Narkowicz)";
		case ToneMapper::AcesHill:         return "ACES (Hill)";
		case ToneMapper::AgX:              return "AgX";
		case ToneMapper::PbrNeutral:       return "Khronos PBR Neutral";
		default:                           return "?";
	}
}
