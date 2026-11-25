#include "render/PostProcess.hpp"

void PostProcess::init(BaseProject *bp) {
	BP = bp;

	// ----- SCENE PASS: HDR color with MSAA + depth, resolved by the hardware into a single-sample HDR image -----
	// The multisampled images are only needed during the pass (transient, not stored); the resolved image is
	// stored and sampled by the final pass.
	std::vector<AttachmentProperties> sceneProps = {
		{
			.type        = COLOR_AT,
			.format      = HDR_FORMAT,
			.usage       = VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
			.aspect      = VK_IMAGE_ASPECT_COLOR_BIT,
			.clearValue  = {.color = {.float32 = {0.5f, 0.5f, 0.5f, 1.0f}}},	// grey, as before (behind the sky)
			.samples     = bp->msaaSamples,
			.loadOp      = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.refLayout   = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
		},
		{
			.type        = DEPTH_AT,
			.format      = bp->findDepthFormat(),
			.usage       = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
			.aspect      = VK_IMAGE_ASPECT_DEPTH_BIT,
			.clearValue  = {.depthStencil = {.depth = 1.0f, .stencil = 0}},
			.samples     = bp->msaaSamples,
			.loadOp      = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.refLayout   = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
			.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
		},
		{
			.type        = RESOLVE_AT,
			.format      = HDR_FORMAT,
			.usage       = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
			.aspect      = VK_IMAGE_ASPECT_COLOR_BIT,
			.clearValue  = {.color = {.float32 = {0.0f, 0.0f, 0.0f, 1.0f}}},
			.loadOp      = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
			.storeOp     = VK_ATTACHMENT_STORE_OP_STORE,
			.refLayout   = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
		}
	};
	/* The images are shared by the frames in flight:
	 *  - before: the previous frame's final pass must have read the resolved image (fragment shader) and its
	 *    scene pass written color and depth, before this frame writes them again;
	 *  - after: the resolved image must be written before the final pass samples it. */
	std::vector<VkSubpassDependency> sceneDeps = {
		{
			.srcSubpass      = VK_SUBPASS_EXTERNAL,
			.dstSubpass      = 0,
			.srcStageMask    = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
							   VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			.dstStageMask    = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
							   VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			.srcAccessMask   = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.dstAccessMask   = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
							   VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.dependencyFlags = 0
		},
		{
			.srcSubpass      = 0,
			.dstSubpass      = VK_SUBPASS_EXTERNAL,
			.srcStageMask    = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			.dstStageMask    = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			.srcAccessMask   = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
			.dstAccessMask   = VK_ACCESS_SHADER_READ_BIT,
			.dependencyFlags = 0
		}
	};
	RPscene.init(bp, -1, -1, -1, &sceneProps, &sceneDeps, false);
	// The final pass reads the resolved image texel by texel (texelFetch): the sampler does not filter
	FrameBufferAttachment &resolved = RPscene.attachments[SCENE_RESOLVED];
	resolved.createTextureSampler(VK_FILTER_NEAREST, VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
								  VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_FALSE, 1.0f, 0.0f);
	resolved.freeSampler = true;

	// ----- FINAL PASS: the swap chain, single sample, no depth -----
	// The fullscreen triangle writes every pixel: the previous content is not loaded
	std::vector<AttachmentProperties> finalProps = {
		{
			.type        = COLOR_AT,
			.format      = bp->swapChainImageFormat,
			.swapChain   = true,
			.clearValue  = {.color = {.float32 = {0.0f, 0.0f, 0.0f, 1.0f}}},
			.loadOp      = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
			.storeOp     = VK_ATTACHMENT_STORE_OP_STORE,
			.refLayout   = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
		}
	};
	// The swap-chain image is written after the acquire semaphore (waited at the color output stage)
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

	// ----- FINAL PIPELINE: fullscreen triangle sampling the HDR image -----
	VDnone.init(bp, {}, {});
	DSLfinal.init(bp, {
		{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT, 1}
	});
	Pfinal.init(bp, &VDnone, "shaders/post/fullscreen.vert.spv", "shaders/post/final.frag.spv", {&DSLfinal});
	Pfinal.setCullMode(VK_CULL_MODE_NONE);
	Pfinal.setCompareOp(VK_COMPARE_OP_ALWAYS);
	Pfinal.setDepthWrite(false);

	BP->DPSZs.setsInPool += 1;
	BP->DPSZs.texturesInPool += 1;
}

void PostProcess::create() {
	RPscene.create();
	RPfinal.create();
	Pfinal.create(&RPfinal);
	DSfinal = BP->allocateDescriptorSet(&DSLfinal, {RPscene.attachments[SCENE_RESOLVED].getViewAndSampler()});
}

void PostProcess::cleanup() {
	Pfinal.cleanup();
	RPscene.cleanup();
	RPfinal.cleanup();
	DSfinal = VK_NULL_HANDLE;		// (returned to the pool when it is reset)
}

void PostProcess::destroy() {
	Pfinal.destroy();
	DSLfinal.cleanup();
	VDnone.cleanup();
	RPscene.destroy();
	RPfinal.destroy();
}

void PostProcess::resize(int w, int h) {
	RPscene.width = RPfinal.width = w;
	RPscene.height = RPfinal.height = h;
}

void PostProcess::beginFinal(VkCommandBuffer cb, uint32_t currentImage) {
	RPfinal.begin(cb, currentImage);
	Pfinal.bind(cb);
	vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Pfinal.pipelineLayout, 0, 1, &DSfinal, 0, nullptr);
	vkCmdDraw(cb, 3, 1, 0, 0);
}
