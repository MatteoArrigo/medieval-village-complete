#include "render/ShadowRenderer.hpp"

void ShadowRenderer::init(BaseProject *bp) {
	/* The two passes must be "compatible" (they use the same pipelines), hence they must have identical
	 * subpass dependencies: these cover both the uses
	 *  - before: previous reads of the image (shader sampling or copy) must complete before writing it
	 *  - after: the depth must be written before it is sampled by the main pass or copied */
	std::vector<VkSubpassDependency> deps = {
		{
			.srcSubpass      = VK_SUBPASS_EXTERNAL,
			.dstSubpass      = 0,
			.srcStageMask    = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
			.dstStageMask    = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			.srcAccessMask   = 0,
			.dstAccessMask   = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.dependencyFlags = 0
		},
		{
			.srcSubpass      = 0,
			.dstSubpass      = VK_SUBPASS_EXTERNAL,
			.srcStageMask    = VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			.dstStageMask    = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
			.srcAccessMask   = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.dstAccessMask   = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT,
			.dependencyFlags = 0
		}
	};

	// Static shadow map: written by its render pass, then only read as the source of a copy
	std::vector<AttachmentProperties> staticProps = *RenderPass::getStandardAttachmentsProperties(StockAttchmentsConfiguration::AT_DEPTH_ONLY, bp);
	staticProps[0].usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	staticProps[0].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
	RPshadowStatic.init(bp, SIZE, SIZE, -1, &staticProps, &deps, false);

	// Final shadow map: loaded with the copy of the static one (no clear), sampled by the main pass.
	// Since count = -1, it has as many framebuffers as the swap chain (all on the same image).
	std::vector<AttachmentProperties> props = *RenderPass::getStandardAttachmentsProperties(StockAttchmentsConfiguration::AT_DEPTH_ONLY, bp);
	props[0].usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	props[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
	props[0].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	RPshadow.init(bp, SIZE, SIZE, -1, &props, &deps, false);
	RPshadow.attachments[0].createShadowSampler();		// sampled with sampler2DShadow (hardware PCF)
}

void ShadowRenderer::create() {
	RPshadowStatic.create();
	RPshadow.create();
	staticDirty = true;		// new images: the static shadows must be rendered again
}

void ShadowRenderer::cleanup() {
	RPshadowStatic.cleanup();
	RPshadow.cleanup();
}

void ShadowRenderer::destroy() {
	RPshadowStatic.destroy();
	RPshadow.destroy();
}

void ShadowRenderer::update(Renderer &renderer, uint32_t shadowVersion) {
	// The static shadow map must be regenerated if the sun's view-projection changed (other sun, or the box
	// re-centered on the camera) or some object started moving
	if(renderer.consumeStaticSetChanged() || shadowVersion != lastShadowVersion) {
		staticDirty = true;
		lastShadowVersion = shadowVersion;
	}
}

void ShadowRenderer::record(VkCommandBuffer commandBuffer, uint32_t currentImage, int frameIndex, Renderer &renderer) {
	// 1. Shadows of the static objects: only when something changed
	if(staticDirty) {
		RPshadowStatic.begin(commandBuffer, currentImage);
		renderer.recordPass(commandBuffer, PASS_SHADOW, frameIndex, ObjectSet::Static);
		RPshadowStatic.end(commandBuffer);
		staticDirty = false;
	}
	// 2. Shadow map of the frame = copy of the static one ...
	copyStaticShadowMap(commandBuffer);
	// 3. ... plus the dynamic objects
	RPshadow.begin(commandBuffer, currentImage);
	renderer.recordPass(commandBuffer, PASS_SHADOW, frameIndex, ObjectSet::Dynamic);
	RPshadow.end(commandBuffer);
}

void ShadowRenderer::copyStaticShadowMap(VkCommandBuffer commandBuffer) {
	VkImage src = RPshadowStatic.attachments[0].image;
	VkImage dst = RPshadow.attachments[0].image;
	const VkImageSubresourceRange depthRange = {.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT, .baseMipLevel = 0, .levelCount = 1, .baseArrayLayer = 0, .layerCount = 1};
	const VkImageSubresourceLayers depthLayers = {.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT, .mipLevel = 0, .baseArrayLayer = 0, .layerCount = 1};

	// The previous frame must have finished writing and reading the shadow map (its content is replaced)
	VkImageMemoryBarrier toTransfer{
		.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
		.srcAccessMask       = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		.dstAccessMask       = VK_ACCESS_TRANSFER_WRITE_BIT,
		.oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED,
		.newLayout           = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image               = dst,
		.subresourceRange    = depthRange
	};
	vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
						 VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toTransfer);

	VkImageCopy region{
		.srcSubresource = depthLayers,
		.dstSubresource = depthLayers,
		.extent         = {SIZE, SIZE, 1}
	};
	vkCmdCopyImage(commandBuffer, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

	VkImageMemoryBarrier toAttachment{
		.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
		.srcAccessMask       = VK_ACCESS_TRANSFER_WRITE_BIT,
		.dstAccessMask       = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		.oldLayout           = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		.newLayout           = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image               = dst,
		.subresourceRange    = depthRange
	};
	vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
						 0, 0, nullptr, 0, nullptr, 1, &toAttachment);
}
