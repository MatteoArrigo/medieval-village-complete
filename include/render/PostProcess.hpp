#pragma once

#include "modules/Starter.hpp"
#include "render/ComputePipeline.hpp"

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
 * and docs/improvements/01.hdr). The scene is PRE-EXPOSED (the scene shaders write their result times the exposure: toTarget in common.glsl), so
 * the values here are already exposed. With the Clamp operator it gives the same kind of image as the old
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
	enum class View : int { Normal = 0, PassThrough = 1, InvalidPixels = 2, FalseColor = 3, Bloom = 4 };
	View view = View::Normal;		// read when the final pass is recorded

	/** Tone mapping operators: the 1D curve T(x). Same values as the OP_ constants of final.frag */
	enum class ToneMapper : int { Clamp = 0, Reinhard = 1, ReinhardExtended = 2, Hable = 3, AcesNarkowicz = 4, AcesHill = 5, AgX = 6, PbrNeutral = 7, COUNT };
	/** How the curve is applied to a color (docs/improvements/01.hdr/07, section 7.3). Same values as MODE_ in final.frag.
	 *  PerChannel is the operator's native form: for the operators that work in their own color space (ACES Hill, AgX)
	 *  or that act on the whole color (PBR Neutral)
	 *  it includes their matrices; Luminance applies only their 1D curve */
	enum class ToneMapMode : int { PerChannel = 0, Luminance = 1, Mix = 2 };
	static const char *toneMapperName(ToneMapper op);

	/** Tone mapping of the final pass (read when it is recorded) */
	struct ToneMapping {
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

	/** Luminance histogram of the resolved image: log2 of each pixel's PHYSICAL luminance (its value divided by the
	 *  exposure it was rendered with), in HISTOGRAM_BINS bins from HISTOGRAM_LOG2_MIN to HISTOGRAM_LOG2_MAX
	 *  (log2 of nits: 6e-5 to 6.7e7 nits, 40 stops; darker pixels count in the first bin, brighter in the last) */
	static constexpr int HISTOGRAM_BINS = 128;
	static constexpr float HISTOGRAM_LOG2_MIN = -14.0f;
	static constexpr float HISTOGRAM_LOG2_MAX = 26.0f;
	/** Records the histogram (compute) into this frame in flight's buffer; exposure: the one the frame was rendered
	 *  with. The CPU reads it after the frame's fence (histogram(), MAX_FRAMES_IN_FLIGHT frames later) */
	void measureLuminance(VkCommandBuffer cb, int frameIndex, float exposure);
	const uint32_t *histogram(int frameIndex) const { return static_cast<const uint32_t *>(histogramBuffers[frameIndex].mapped); }

	/** Bloom (Jimenez 2014): the glow of the bright areas, as a camera's lens and the eye scatter part of the light
	 *  around them. A chain of half-size levels of the resolved image (downsample, then upsample with
	 *  accumulation: bloomDown.comp, bloomUp.comp), mixed into the image before tone mapping: mix(image, bloom,
	 *  intensity). Without threshold: every pixel scatters the same share of its light, the bright ones are simply
	 *  the only ones whose scattered light is visible. */
	bool bloom = true;
	float bloomIntensity = 0.04f;			// the share of the light scattered into the glow
	/** The first downsample (from the full-size image) weights its groups of taps by 1 / (1 + luminance) (Karis
	 *  2013): a single pixel far brighter than its neighbours (a sun glint) counts about as much as an ordinary one,
	 *  instead of becoming a bright block of the chain that flickers as it moves. Off: plain average */
	bool bloomKaris = true;
	static constexpr int BLOOM_MAX_LEVELS = 6;
	/** Records the bloom chain (compute), after the resolve and before the final pass */
	void recordBloom(VkCommandBuffer cb);
	int bloomLevelCount() const { return bloomLevels; }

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

	// Luminance histogram
	DescriptorSetLayout DSLhistogram;
	ComputePipeline Phistogram;
	HostBuffer histogramBuffers[MAX_FRAMES_IN_FLIGHT];
	VkDescriptorSet DShistogram[MAX_FRAMES_IN_FLIGHT] = {};
	// Bloom: one half-size image with a mip chain, its views (one storage view per level, a sampled one of all of them)
	DescriptorSetLayout DSLbloom;
	ComputePipeline PbloomDown, PbloomUp;
	VkSampler bloomSampler = VK_NULL_HANDLE;	// bilinear, clamp: the chain's levels and the resolved image
	VkImage bloomImage = VK_NULL_HANDLE;
	VkDeviceMemory bloomMemory = VK_NULL_HANDLE;
	VkImageView bloomAllLevels = VK_NULL_HANDLE;
	VkImageView bloomLevelViews[BLOOM_MAX_LEVELS] = {};
	int bloomLevels = 0;
	int bloomWidth[BLOOM_MAX_LEVELS] = {}, bloomHeight[BLOOM_MAX_LEVELS] = {};
	VkDescriptorSet DSbloomDown[BLOOM_MAX_LEVELS] = {}, DSbloomUp[BLOOM_MAX_LEVELS] = {};
	void createBloom();
	void destroyBloom();
	struct BloomPushConstants {			// same order as bloomDown.comp and bloomUp.comp
		glm::vec2 srcTexel;
		float srcLod;
		int karis;
		glm::ivec2 dstSize;
	};
	struct HistogramPushConstants {		// same order as histogram.comp
		float exposure;
		float log2Min;
		float log2Max;
		int width;
		int height;
	};

	/* Fullscreen triangle with its descriptor set (the passes' single input set) */
	static void drawFullscreen(VkCommandBuffer cb, Pipeline &P, VkDescriptorSet ds);

	struct ResolvePushConstants {
		int karis;
	};
	/* The final pass's parameters: scalars only, in the same order as the push_constant block of final.frag */
	struct FinalPushConstants {
		int view;
		int op;
		int mode;
		int maxRgbNorm;
		float mixFactor;
		float whitePoint;
		int agxPunchy;
		int dither;
		uint32_t frame;
		float bloomIntensity;		// 0: no bloom
		float bloomNormalization;	// 1 / the number of levels summed in the bloom image
	};
};
