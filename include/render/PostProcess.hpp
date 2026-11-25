#pragma once

#include "modules/Starter.hpp"

/**
 * The HDR frame after the shadow map: the scene is rendered into a floating-point target, and a final pass
 * converts it to the display (swap chain).
 *
 *   scene pass   the scene (lit surfaces, sky, water) into R16G16B16A16_SFLOAT with MSAA; the samples are
 *                resolved (averaged) into a single-sample HDR image at the end of the pass
 *   final pass   a fullscreen triangle reads the HDR image and writes display values into the sRGB swap
 *                chain; the overlays (HUD text, ImGui) are drawn after it in the same pass, on top of the
 *                display image (they are never exposed or tone mapped)
 *
 * The values in the HDR image are scene radiance: they can be above 1. Today the final pass clamps them
 * to [0, 1], which gives the same image as the old pipeline (scene resolved directly onto the swap chain):
 * exposure and tone mapping come next (docs/improvements/01.hdr).
 *
 * The offscreen images are shared by the frames in flight (as the shadow map): the subpass dependencies of
 * the two passes order the writes of one frame after the reads of the previous one.
 *
 * Usage (like the other components of the application):
 *  init()     in localInit, before the techniques and the overlays (they are created against the passes)
 *  create()   in pipelinesAndDescriptorSetsInit (images, framebuffers, pipeline, descriptor set)
 *  cleanup()  in pipelinesAndDescriptorSetsCleanup;  destroy()  in localCleanup
 *  resize()   when the window changes size
 *  every frame: beginScene() ... endScene(), then beginFinal() (draws the image) ... overlays ... endFinal()
 */
class PostProcess {
public:
	static constexpr VkFormat HDR_FORMAT = VK_FORMAT_R16G16B16A16_SFLOAT;

	void init(BaseProject *bp);
	void create();
	void cleanup();
	void destroy();
	void resize(int w, int h);

	/** The pass the scene pipelines are created against (HDR, MSAA) */
	RenderPass *scenePass() { return &RPscene; }
	/** The pass the overlay pipelines are created against (swap chain, single sample) */
	RenderPass *finalPass() { return &RPfinal; }

	void beginScene(VkCommandBuffer cb, uint32_t currentImage) { RPscene.begin(cb, currentImage); }
	void endScene(VkCommandBuffer cb) { RPscene.end(cb); }
	/** Begins the final pass and draws the HDR image converted to display values: the overlays follow */
	void beginFinal(VkCommandBuffer cb, uint32_t currentImage);
	void endFinal(VkCommandBuffer cb) { RPfinal.end(cb); }

private:
	// Attachments of the scene pass
	enum { SCENE_COLOR = 0, SCENE_DEPTH = 1, SCENE_RESOLVED = 2 };

	BaseProject *BP = nullptr;
	RenderPass RPscene, RPfinal;
	VertexDescriptor VDnone;			// the fullscreen triangle has no vertex buffer
	DescriptorSetLayout DSLfinal;
	Pipeline Pfinal;
	VkDescriptorSet DSfinal = VK_NULL_HANDLE;
};
