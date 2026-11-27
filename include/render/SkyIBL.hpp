#pragma once

#include <vector>
#include "modules/Starter.hpp"
#include "render/ComputePipeline.hpp"
#include "scene/Environment.hpp"

/**
 * The specular image-based lighting of the sky (docs/improvements/02.ibl-pbr/04-specular-ibl.md): the two
 * precomputed factors of the split sum, made on the GPU at load by compute shaders (shaders/ibl):
 *
 *  - per environment, a PREFILTERED CUBE MAP (CUBE_SIZE^2, LEVELS mips, RGBA16F, the map's own units, the world's
 *    axes): mip m holds the environment convolved with the GGX lobe of perceptual roughness r = m / (LEVELS - 1).
 *      1. equirectToCube.comp: the equirectangular sky -> a source cube's mip 0, with the sky's yaw, without the
 *         sun's disc when the sun light carries it, and with the synthetic ground below the horizon: the same light
 *         as the SH9 irradiance (Environment), so the diffuse and the specular IBL see one environment
 *      2. the source's mip chain, by blits (box filter): the filtered importance sampling reads it
 *      3. prefilter.comp, once per level: GGX importance sampling, PREFILTER_SAMPLES samples per texel
 *  - one DFG LOOKUP TABLE (LUT_SIZE^2, (A, B) in rg): the GGX lobe's directional albedo F0 A + B over (N.V, r),
 *    dfgLut.comp, LUT_SAMPLES samples per texel. Checked at load against the same integral on the CPU (the log).
 *
 * The shaders read them in set 0 (bindings 6 and 7: common.glsl): prefilteredMaps[frame.environment] at lod
 * r * (LEVELS - 1), times frame.skyScale; dfgLut at (N.V, r).
 *
 * The bake happens in init() (before the main descriptor pool exists: it has its own small pool, reset after each
 * bake), and again in rebake() when the ground of the IBL is switched (the images and their views stay, so the
 * descriptor sets that read them need no update).
 */
class SkyIBL {
public:
	static constexpr int CUBE_SIZE = 256;
	static constexpr int LEVELS = 6;				// 256 .. 8: r = 0, 0.2, ..., 1
	static constexpr int PREFILTER_SAMPLES = 64;
	static constexpr int LUT_SIZE = 128;
	static constexpr int LUT_SAMPLES = 8192;

	/** Creates the images and bakes them for every environment, with the synthetic or the map's ground */
	void init(BaseProject *bp, const Environment &env, bool syntheticGround);
	/** Bakes the cube maps again with the other ground (waits for the GPU to be idle) */
	void rebake(const Environment &env, bool syntheticGround);
	void destroy();

	bool syntheticGround() const { return bakedSyntheticGround; }
	/** Set 0, binding 6: one prefiltered cube per array slot (the slots without an environment repeat the first) */
	std::vector<VkDescriptorImageInfo> prefilteredMaps() const;
	/** Set 0, binding 7 */
	VkDescriptorImageInfo dfgLut() const;

	/* ---- Shared with the reflection probes (render/ReflectionProbes): the same cube maps and prefiltering ---- */
	struct Image {
		VkImage image = VK_NULL_HANDLE;
		VkDeviceMemory memory = VK_NULL_HANDLE;
		VkImageView view = VK_NULL_HANDLE;				// sampled: the cube (or the 2D LUT), all levels
		std::vector<VkImageView> levelViews;			// storage: one 2D-array view per level (6 layers)
	};
	/** A size^2 RGBA16F cube map with `levels` mips (levelViews: a 2D-array view per level) */
	Image createCube(int size, int levels, VkImageUsageFlags usage, bool levelViews);
	void destroyImage(Image &img);
	/** Records: the mip chain of `source` (its mip 0 written, in TRANSFER_DST_OPTIMAL; every other level any layout),
	 *  then the LEVELS prefiltered levels of `dst` (size^2), left SHADER_READ_ONLY. Uses the bake's descriptor pool:
	 *  at most Environment::MAX calls between two resetPool() */
	void recordPrefilter(VkCommandBuffer cb, const Image &source, const Image &dst, int size);
	void resetPool();
	/** The cube maps' sampler (trilinear, clamped) */
	VkSampler sampler() const { return cubeSampler; }

private:
	// Same order as the shaders' push constants
	struct CubePushConstants {
		glm::vec4 disc, ring, ground;
		float yaw;
		int32_t size;
	};
	struct PrefilterPushConstants {
		float roughness;
		int32_t size, srcSize, samples;
		float srcMaxLod;
	};
	struct LutPushConstants {
		int32_t size, samples;
	};

	VkDescriptorSet allocateSet(DescriptorSetLayout &DSL, const std::vector<VkDescriptorImageInfo> &images);
	void bakeCubes(VkCommandBuffer cb, const Environment &env, bool syntheticGround, std::vector<Image> &sources);
	void bakeLut(VkCommandBuffer cb, HostBuffer &readback);
	void checkLut(const HostBuffer &readback) const;

	BaseProject *BP = nullptr;
	std::vector<Image> prefiltered;		// one per environment
	Image lut;
	VkSampler cubeSampler = VK_NULL_HANDLE, lutSampler = VK_NULL_HANDLE;
	DescriptorSetLayout DSLcube, DSLprefilter, DSLlut;
	ComputePipeline Pcube, Pprefilter, Plut;
	VkDescriptorPool pool = VK_NULL_HANDLE;
	bool bakedSyntheticGround = true;
};
