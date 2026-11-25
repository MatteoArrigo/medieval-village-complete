#pragma once

#include "modules/Starter.hpp"

/**
 * The HDR frame after the shadow map: the scene is rendered into a floating-point target, and a final pass
 * converts it to the display (swap chain).
 *
 *   scene pass    the scene (lit surfaces, sky, water) into R16G16B16A16_SFLOAT color + depth, with MSAA.
 *                 Both multisampled images are stored for the resolve pass.
 *   resolve pass  a fullscreen triangle reads every sample (texelFetch on sampler2DMS) and writes:
 *                  - the single-sample HDR color: the average of the samples, either plain (as the hardware
 *                    resolve) or weighted as in Karis 2013 (karisResolve, see shaders/post/resolve.frag)
 *                  - the single-sample depth (gl_FragDepth = sample 0), for the debug lines of the final pass
 *   final pass    a fullscreen triangle reads the HDR image and writes display values into the sRGB swap
 *                 chain. The resolved depth is bound READ-ONLY, so the overlays drawn after the triangle can be
 *                 depth-tested against the scene: the debug lines, then the HUD text and ImGui. None of them is
 *                 exposed or tone mapped: their colors are display colors.
 *
 * The values in the HDR image are scene radiance: they can be above 1. The final pass multiplies them by the
 * exposure and compresses them into [0, 1] with a tone mapping curve (toneMapping, see shaders/post/final.frag
 * and docs/improvements/01.hdr). With the Clamp operator and exposure 0 EV it gives the same image as the old
 * pipeline (scene resolved directly onto the swap chain).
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

	/** Tone mapping operators: the 1D curve T(x). Same values as the OP_ constants of final.frag */
	enum class ToneMapper : int { Clamp = 0, Reinhard = 1, ReinhardExtended = 2, Hable = 3, AcesNarkowicz = 4, AcesHill = 5, AgX = 6, PbrNeutral = 7, COUNT };
	/** How the curve is applied to a color (docs/improvements/01.hdr/07, section 7.3). Same values as MODE_ in final.frag.
	 *  PerChannel is the operator's native form: for the operators that work in their own color space (ACES Hill, AgX)
	 *  or that act on the whole color (PBR Neutral)
	 *  it includes their matrices; Luminance applies only their 1D curve */
	enum class ToneMapMode : int { PerChannel = 0, Luminance = 1, Mix = 2 };
	static const char *toneMapperName(ToneMapper op);

	/** Exposure and tone mapping of the final pass (read when it is recorded) */
	struct ToneMapping {
		float exposureEV = 0.0f;				// the HDR values are multiplied by 2^EV
		ToneMapper op = ToneMapper::Clamp;
		ToneMapMode mode = ToneMapMode::PerChannel;
		bool maxRgbNorm = false;				// luminance mode: scale by the largest channel instead of Y
		float mixFactor = 0.5f;					// mix mode: 0 = luminance, 1 = per channel
		float whitePoint = 4.0f;				// Reinhard extended: the (exposed) value that becomes white
		bool agxPunchy = false;					// AgX: the "Punchy" look (more contrast and saturation)
	};
	ToneMapping toneMapping;
	/** MSAA resolve: samples weighted by 1 / (1 + max channel) of their exposed value (Karis 2013), so that edges
	 *  between very bright and dark areas keep their antialiasing after tone mapping; false: plain average */
	bool karisResolve = true;
	/** Dithering of the 8-bit output (hides the banding of smooth dark gradients) */
	bool dither = true;
	/** Frame number: seeds the dithering noise (deterministic in capture mode, where the frames are fixed) */
	uint32_t frameIndex = 0;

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

	struct ResolvePushConstants {
		int karis;
		float exposure;			// 2^EV: the weights are computed on the exposed values
	};
	/* The final pass's parameters: scalars only, in the same order as the push_constant block of final.frag */
	struct FinalPushConstants {
		int view;
		int op;
		int mode;
		int maxRgbNorm;
		float exposure;			// 2^EV, computed here rather than for every pixel
		float mixFactor;
		float whitePoint;
		int agxPunchy;
		int dither;
		uint32_t frame;
	};
};
