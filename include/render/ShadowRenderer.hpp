#pragma once

#include "modules/Starter.hpp"
#include "render/Renderer.hpp"

/**
 * Renders the shadow map of the sun (pass 0 of the Renderer), caching the shadows of the static objects.
 *
 * Two render passes are used:
 *  - static pass: shadow map of the static objects only. It is rendered only when needed (the sun changed,
 *    the shadow box moved with the camera, some object started to move, or the images were re-created),
 *    not at every frame.
 *  - final pass: the shadow map sampled by the main pass. At every frame it is initialized with a copy of
 *    the static shadow map, then only the dynamic objects (characters, rotating wheels) are drawn on top.
 * The result is identical to drawing all the objects every frame, at a fraction of the cost.
 *
 * Usage:
 *  init()     in localInit, before creating pipelines and techniques (they need renderPass() / shadowMap())
 *  create()   in pipelinesAndDescriptorSetsInit, before creating the descriptor sets sampling the shadow map
 *  update()   every frame, after Renderer::update()
 *  record()   every frame, at the beginning of the command buffer
 *  cleanup() / destroy()  in pipelinesAndDescriptorSetsCleanup() / localCleanup()
 */
class ShadowRenderer {
public:
	static const uint32_t SIZE = 4096;		// resolution of the (square) shadow map

	void init(BaseProject *bp);
	void create();
	void cleanup();
	void destroy();

	/** Render pass to create the shadow pipelines with (both passes are compatible with it) */
	RenderPass *renderPass() { return &RPshadow; }
	/** The shadow map sampled by the main pass */
	FrameBufferAttachment *shadowMap() { return &RPshadow.attachments[0]; }

	/** Checks whether the cached static shadows are still valid
	 *  @param shadowVersion  SunLightManager::getShadowVersion(): changes with the sun's view-projection */
	void update(Renderer &renderer, uint32_t shadowVersion);
	/** Records the shadow rendering of the frame */
	void record(VkCommandBuffer commandBuffer, uint32_t currentImage, int frameIndex, Renderer &renderer);

private:
	RenderPass RPshadowStatic, RPshadow;
	bool staticDirty = true;
	uint32_t lastShadowVersion = UINT32_MAX;

	void copyStaticShadowMap(VkCommandBuffer commandBuffer);
};
