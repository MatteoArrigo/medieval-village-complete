#pragma once

#include "modules/Starter.hpp"

/**
 * The HDR frame after the shadow map: the scene is rendered into a floating-point target, and a final pass
 * converts it to the display (swap chain).
 *
 *   scene pass    the scene (lit surfaces, sky, water) into R16G16B16A16_SFLOAT color + depth, with MSAA.
 *                 Both multisampled images are stored for the resolve pass.
 *   resolve pass  a fullscreen triangle reads every sample (texelFetch on sampler2DMS) and writes:
 *                  - the single-sample HDR color: the average of the samples (the same as the hardware
 *                    resolve; a shader resolve makes the tone-mapped weighting of Karis 2013 possible later)
 *                  - the single-sample depth (gl_FragDepth = sample 0), for the debug lines of the final pass
 *   final pass    a fullscreen triangle reads the HDR image and writes display values into the sRGB swap
 *                 chain. The resolved depth is bound READ-ONLY, so the overlays drawn after the triangle can be
 *                 depth-tested against the scene: the debug lines, then the HUD text and ImGui. None of them is
 *                 exposed or tone mapped: their colors are display colors.
 *
 * The values in the HDR image are scene radiance: they can be above 1. Today the final pass clamps them
 * to [0, 1], which gives the same image as the old pipeline (scene resolved directly onto the swap chain):
 * exposure and tone mapping come next (docs/improvements/01.hdr).
 *
 * The offscreen images are shared by the frames in flight (as the shadow map): the subpass dependencies of
 * the passes order the writes of one frame after the reads of the previous one.
 *
 * Usage (like the other components of the application):
 *  init()     in localInit, before the techniques and the overlays (they are created against the passes)
 *  create()   in pipelinesAndDescriptorSetsInit (images, framebuffers, pipelines, descriptor sets)
 *  cleanup()  in pipelinesAndDescriptorSetsCleanup;  destroy()  in localCleanup
 *  resize()   when the window changes size
 *  every frame: beginScene() ... endScene(), resolve(), then beginFinal() (draws the image) ... overlays ...
 *  endFinal()
 */
class PostProcess {
public:
	static constexpr VkFormat HDR_FORMAT = VK_FORMAT_R16G16B16A16_SFLOAT;

	/** What the final pass shows (see shaders/post/final.frag) */
	enum class View : int { Normal = 0, PassThrough = 1, InvalidPixels = 2, FalseColor = 3 };
	View view = View::Normal;		// read when the final pass is recorded

	void init(BaseProject *bp);
	void create();
	void cleanup();
	void destroy();
	void resize(int w, int h);

	/** The pass the scene pipelines are created against (HDR, MSAA) */
	RenderPass *scenePass() { return &RPscene; }
	/** The pass the overlay pipelines are created against (swap chain, single sample, read-only scene depth) */
	RenderPass *finalPass() { return &RPfinal; }

	void beginScene(VkCommandBuffer cb, uint32_t currentImage) { RPscene.begin(cb, currentImage); }
	void endScene(VkCommandBuffer cb) { RPscene.end(cb); }
	/** Records the resolve pass: MSAA color and depth -> single-sample color and depth */
	void resolve(VkCommandBuffer cb, uint32_t currentImage);
	/** Begins the final pass and draws the HDR image converted to display values: the overlays follow */
	void beginFinal(VkCommandBuffer cb, uint32_t currentImage);
	void endFinal(VkCommandBuffer cb) { RPfinal.end(cb); }

private:
	// Attachments of the scene and resolve passes
	enum { SCENE_COLOR = 0, SCENE_DEPTH = 1 };
	enum { RESOLVED_COLOR = 0, RESOLVED_DEPTH = 1 };

	BaseProject *BP = nullptr;
	RenderPass RPscene, RPresolve, RPfinal;
	VertexDescriptor VDnone;			// the fullscreen triangles have no vertex buffer
	DescriptorSetLayout DSLresolve, DSLfinal;
	Pipeline Presolve, Pfinal;
	VkDescriptorSet DSresolve = VK_NULL_HANDLE, DSfinal = VK_NULL_HANDLE;

	/* Fullscreen triangle with its descriptor set (the passes' single input set) */
	static void drawFullscreen(VkCommandBuffer cb, Pipeline &P, VkDescriptorSet ds);

	struct FinalPushConstants {
		int view;
	};
};
