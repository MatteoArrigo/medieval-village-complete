#pragma once

#include <vector>
#include <map>
#include "modules/Starter.hpp"
#include "render/TechniqueLibrary.hpp"
#include "scene/Assets.hpp"

/*
 * RENDERER: draws "render objects" (a model + a material + a world matrix) with instancing and culling.
 *
 * It knows nothing about entities, JSON or gameplay: the RenderSystem creates one render object for each
 * mesh of each entity with a "render" component, and keeps their transforms up to date.
 *
 * GPU data (set 0, shared by all the pipelines, see shaders/common.glsl):
 *   binding 0  FrameUBO       per frame: camera, sun, point lights, time            (written by the app)
 *   binding 1  Objects[]      per frame: world and normal matrix, joints, material and user indices
 *   binding 2  Visible[]      per frame: the visible objects of each instanced draw call
 *   binding 3  Joints[]       per frame: joint matrices of the skinned objects
 *   binding 4  Materials[]    static:    the packed parameters of every material
 *   binding 5  skyMaps[]      static:    the environments' HDR sky maps (RendererConfig::skyMaps)
 *   binding 6  prefilteredMaps[] static: the environments' prefiltered cube maps (RendererConfig::prefilteredMaps)
 *   binding 7  dfgLut         static:    the DFG lookup table of the specular IBL (RendererConfig::dfgLut)
 *   binding 8  probeMaps[]    static:    the reflection probes' prefiltered cube maps (RendererConfig::probeMaps)
 * Set 1 holds the textures of the material, one descriptor set for each distinct set of images.
 *
 * Drawing (each pass): objects are grouped by render queue -> technique -> material descriptor set -> mesh;
 * each group of visible objects becomes ONE instanced draw call. The vertex shader finds its object with
 * Objects[Visible[gl_InstanceIndex]]. Transparent objects are drawn last, one by one, sorted back to front.
 *
 * Objects are STATIC or DYNAMIC (skinned, or moved at least once after the loading); recordPass can record
 * only one of the two groups, which lets the ShadowRenderer cache the shadows of the static objects.
 */

/* Per-object data, as seen by the shaders (std430, see ObjectData in lib/common.glsl) */
struct GPUObject {
	glm::mat4 model;	// world matrix
	glm::mat4 normal;	// inverse transpose of the world matrix
	glm::ivec4 i0;		// x: first joint, y: joints count, z: user integer, w: material index
};

/* Per-joint data of the skinned objects (std430, JointData) */
struct GPUJoint {
	glm::mat4 model;
	glm::mat4 normal;
};

/* Per-material data (std430, MaterialData) */
struct GPUMaterial {
	glm::vec4 p[4];
};

/* Which objects recordPass() draws */
enum class ObjectSet { All, Static, Dynamic };

struct RendererConfig {
	DescriptorSetLayout *globalDSL;		// layout of set 0 (bindings 0-8 as described above)
	size_t frameUBOSize;				// size of the application's FrameUBO
	int maxJointsPerObject;
	Texture *blankTexture;				// image used for IMAGE_BLANK
	FrameBufferAttachment *shadowMap;	// image used for IMAGE_SHADOW_MAP
	std::vector<Texture *> skyMaps;		// set 0, binding 5: the environments' HDR sky maps (one per array slot)
	std::vector<VkDescriptorImageInfo> prefilteredMaps;	// set 0, binding 6: their prefiltered cube maps (SkyIBL)
	VkDescriptorImageInfo dfgLut{};		// set 0, binding 7 (SkyIBL)
	Pipeline *skyPipeline = nullptr;	// the sky: a fullscreen triangle drawn in the main pass before the transparent objects
	Pipeline *skyProbePipeline = nullptr;	// the same in the probe pass
	std::vector<VkDescriptorImageInfo> probeMaps;	// set 0, binding 8: the reflection probes' prefiltered cube maps
};

class Renderer {
public:
	void init(BaseProject *bp, const AssetLibrary *assets, const RendererConfig &cfg);

	/* ---- Loading: add all the objects, then build() ---- */
	/** Adds an object and returns its index. The material's technique must match the model's vertex format. */
	int addObject(int model, const Material *material, const glm::mat4 &transform);
	/** Creates the GPU buffers, the batches, and registers the descriptor pool requirements */
	void build();

	void pipelinesAndDescriptorSetsInit();
	void pipelinesAndDescriptorSetsCleanup();
	void cleanup();

	/* ---- Per-frame interface ---- */
	/** Moves an object. The first time a static object moves, it becomes dynamic. */
	void setTransform(int object, const glm::mat4 &transform);
	/** Loads the 16 packed parameters of a material (Material::index) into the GPU material table */
	void setMaterial(int material, const float *params);
	/** Joint matrices of a skinned object (written by the application), and how many are valid */
	GPUJoint *joints(int object);
	void setJointsCount(int object, int count);
	/** Generic integer passed to the shaders for an object (ObjectData.i0.z), e.g. the index of a light */
	void setUserInt(int object, int value);
	/**
	 * Uploads the data of the frame, performs the frustum culling of each pass and prepares the draw calls.
	 * @param viewProj   the matrix used to cull each pass (sun for the shadow pass, camera for the main)
	 * @param cameraPos  used to sort the transparent objects
	 * @param probePass  also prepare the probe pass (a reflection probe's face: render/ReflectionProbes); otherwise
	 *                   its draw list is left empty
	 */
	void update(int frameIndex, const void *frameUBO, const glm::mat4 viewProj[RENDER_PASSES], const glm::vec3 &cameraPos,
				bool probePass = false);
	/** Records the draw calls of a pass (inside the corresponding render pass) */
	void recordPass(VkCommandBuffer commandBuffer, int passId, int frameIndex, ObjectSet which = ObjectSet::All);
	/** True if the set of static objects changed since the last call (cached data must be regenerated) */
	bool consumeStaticSetChanged() { bool r = staticSetChanged; staticSetChanged = false; return r; }

	int objectCount() const { return (int)objects.size(); }
	int drawCallsCount(int passId) const { return (int)drawLists[passId].size(); }
	/** World bounding sphere of an object (xyz center, w radius), kept up to date when it moves */
	glm::vec4 objectBounds(int object) const { return spheres[object]; }
	const glm::mat4 &objectModel(int object) const { return objects[object].model; }
	/** Objects that passed the frustum culling of a pass in the last update() */
	int visibleCount(int passId) const { return visibleCounts[passId]; }

private:
	struct MeshPool {
		VertexDescriptor *VD;
		VkBuffer vertexBuffer = VK_NULL_HANDLE, indexBuffer = VK_NULL_HANDLE;
		VkDeviceMemory vertexMemory = VK_NULL_HANDLE, indexMemory = VK_NULL_HANDLE;
	};
	struct MeshRange {
		int pool;
		uint32_t firstIndex, indexCount;
		int32_t vertexOffset;
		glm::vec3 center;	// local bounding sphere
		float radius;
	};
	/* The textures that one pass binds in set 1 for a group of materials: one descriptor set with the
	 * pass's material layout. It holds only textures (the numeric material parameters are in the material
	 * table), it depends on the pass, and materials whose images for that pass are the same share it. */
	struct TextureSet {
		DescriptorSetLayout *DSL;
		std::vector<int> textures;		// texture index, or -1 = blank, -2 = shadow map
		VkDescriptorSet set = VK_NULL_HANDLE;
	};
	struct DrawBatch {
		int mesh;
		std::vector<int> objects;
	};
	struct SetBatch {
		int textureSet;				// index in textureSets[pass], -1 = the pipeline has no set 1
		std::vector<DrawBatch> draws;
	};
	struct TechniqueBatch {
		const TechniqueDef *technique;
		Pipeline *P;
		std::vector<SetBatch> sets;
	};
	struct DrawCmd {
		bool dynamic;
		Pipeline *P;
		VkDescriptorSet material;
		int pool;
		uint32_t indexCount, instanceCount, firstIndex;
		int32_t vertexOffset;
		uint32_t firstInstance;
	};
	struct FrameResources {
		HostBuffer frameUBO, objects, visible, joints;
		VkDescriptorSet globalSet = VK_NULL_HANDLE;
	};
	struct ObjectInfo {
		int mesh;
		const Material *material;
		bool cullable;
		float cullMargin;
		int jointBase;		// -1 if not skinned
		int textureSet[RENDER_PASSES];
	};

	BaseProject *BP = nullptr;
	const AssetLibrary *assets = nullptr;
	RendererConfig cfg;

	std::vector<MeshPool> pools;
	std::vector<MeshRange> meshes;					// one per model of the asset library
	std::vector<std::vector<TextureSet>> textureSets;	// [pass][set]
	std::vector<std::vector<TechniqueBatch>> batches;	// [pass], opaque and sky queues, in drawing order
	std::vector<std::vector<int>> transparentObjects;	// [pass]
	std::vector<FrameResources> frames;
	VkBuffer materialBuffer = VK_NULL_HANDLE;
	VkDeviceMemory materialMemory = VK_NULL_HANDLE;

	std::vector<ObjectInfo> info;
	std::vector<GPUObject> objects;
	std::vector<glm::vec4> spheres;		// world bounding spheres (xyz center, w radius)
	std::vector<char> dynamicObj;
	bool staticSetChanged = true;
	std::vector<GPUJoint> jointData;
	int skinnedCount = 0;
	std::vector<uint32_t> visibleList;
	std::vector<std::vector<DrawCmd>> drawLists;	// [pass]
	int visibleCounts[RENDER_PASSES] = {};
	size_t skyDrawIndex[RENDER_PASSES] = {};	// where the sky is drawn in the main and probe passes' draw lists: before the transparent objects

	void buildMeshPools();
	void buildBatches();
	void updateBounds(int object);
	int textureSetFor(int pass, const Material *material);
	bool visible(int object, const glm::vec4 planes[6]) const;
};
