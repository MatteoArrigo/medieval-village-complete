#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include "modules/Starter.hpp"

/*
 * TECHNIQUES: how a material is rendered.
 *
 * A technique (a.k.a. "shader" or "material type" in other engines) is the code side of a material:
 *   - the vertex format of the meshes it can draw
 *   - its pipelines, one for each render pass (nullptr = not drawn in that pass)
 *   - the named TEXTURE SLOTS its materials fill ("albedo", "normal", ...) and the images bound in each
 *     pass (slot names, plus the special images "@shadowMap" and "@blank")
 *   - the named PARAMETERS its materials can set ("glossinessFactor", ...) and where they are packed in
 *     the material data read by the shaders
 *   - flags: render queue (opaque / sky / transparent), skinning, culling
 *
 * Materials (scene.json, "materials") reference a technique by name: the TechniqueLibrary is the registry
 * that maps those names to these definitions. To add a new rendering technique: write its shaders,
 * create its pipelines and material layout in TechniqueLibrary::init, and register a TechniqueDef.
 */

/* Number of render passes of the renderer: 0 = shadow map, 1 = main pass, 2 = reflection probes (the main pass's
 * shaders on a single-sample cube face: render/ReflectionProbes) */
constexpr int RENDER_PASSES = 3;
constexpr int PASS_SHADOW = 0;
constexpr int PASS_MAIN = 1;
constexpr int PASS_PROBE = 2;

/* Order in which the groups of objects are drawn in the main pass */
enum class RenderQueue {
	Opaque = 0,			// solid and alpha-tested objects
	Transparent = 2		// blended objects, drawn last, sorted back to front (the sky is drawn before them: Renderer)
};

/* Special image names usable in TechniquePass::images */
#define IMAGE_SHADOW_MAP "@shadowMap"
#define IMAGE_BLANK "@blank"

struct TechniquePass {
	Pipeline *pipeline = nullptr;		// nullptr: the technique is not drawn in this pass
	/* Images of the material descriptor set (set 1) of this pass, in the order expected by its layout
	 * (the bindings take them in binding order, count images each): material slot names or special images */
	std::vector<std::string> images;
};

/* A material parameter, packed in the 16 floats of the material data (see lib/common.glsl, MaterialData) */
struct TechniqueParam {
	std::string name;				// name used in scene.json ("params" of a material)
	int offset;						// first float (0..15): p[offset / 4][offset % 4]
	int size;						// number of floats (1..4)
	std::vector<float> defaults;	// value used when the material does not set it
};

struct TechniqueDef {
	std::string name;							// name used in scene.json
	int order = 0;								// drawing order inside the render queue
	VertexDescriptor *VD = nullptr;
	std::string vertexFormat;					// name of VD, as used in the "VD" field of the models
	std::vector<std::string> textureSlots;		// named texture slots of the materials
	std::vector<std::string> slotDefaults;		// texture id used when a material leaves a slot empty
	std::vector<TechniqueParam> params;
	TechniquePass passes[RENDER_PASSES];
	RenderQueue queue = RenderQueue::Opaque;
	bool skinned = false;		// the vertex shader uses per-joint matrices (Joints buffer)
	bool cullable = true;		// the objects can be frustum-culled
	float cullMargin = 0.0f;	// extra bounding radius (local units) for shaders that move the vertices

	int slotIndex(const std::string &slot) const;
	const TechniqueParam *param(const std::string &n) const;
};

/**
 * Creates and owns the pipelines, layouts and vertex formats of all the techniques, and the registry
 * that maps technique names to their definitions.
 *
 * Usage:
 *  init()              in localInit, before loading the materials
 *  createPipelines()   in pipelinesAndDescriptorSetsInit, after the render passes have been created
 *  cleanupPipelines()  in pipelinesAndDescriptorSetsCleanup
 *  destroy()           in localCleanup
 */
class TechniqueLibrary {
public:
	/**
	 * @param sampleShadingVegetation  enables sample-rate shading for the grass (see main.cpp)
	 */
	void init(BaseProject *bp, bool sampleShadingVegetation);
	void createPipelines(RenderPass *mainRP, RenderPass *shadowRP, RenderPass *probeRP);
	void cleanupPipelines();
	void destroy();

	/** Technique with the given name, nullptr if unknown */
	const TechniqueDef *find(const std::string &name) const;
	/** Vertex format with the given name ("VD" field of the models), nullptr if unknown */
	VertexDescriptor *vertexFormat(const std::string &name) const;
	const std::vector<TechniqueDef *> &all() const { return techniques; }
	/** Layout of set 0, shared by all the pipelines */
	DescriptorSetLayout *globalLayout() { return DSLglobal; }
	/** The sky's pipeline (main pass): a fullscreen triangle, drawn by the Renderer before the transparent objects */
	Pipeline *skyPipeline() { return Psky; }
	/** The sky's pipeline in the probe pass */
	Pipeline *skyProbePipeline() { return PskyProbe; }

private:
	BaseProject *BP = nullptr;

	/* Registration helpers used by init(): each one creates an object, takes ownership of it (it is
	 * destroyed by destroy()) and returns a pointer that stays valid until then. The containers below are
	 * the only list of these objects: createPipelines(), cleanupPipelines() and destroy() just walk them. */
	VertexDescriptor *addVertexFormat(const std::string &name, std::vector<VertexBindingDescriptorElement> B,
									  std::vector<VertexDescriptorElement> E);
	DescriptorSetLayout *addLayout(std::vector<DescriptorSetLayoutBinding> B);
	/* A pipeline of the given pass (PASS_SHADOW / PASS_MAIN): createPipelines() creates it on that pass's render pass */
	Pipeline *addPipeline(int pass, VertexDescriptor *VD, const std::string &vertShader, const std::string &fragShader,
						  std::vector<DescriptorSetLayout *> layouts);
	/* Registers a technique and returns it, to be completed by the caller */
	TechniqueDef &add(const std::string &name, RenderQueue queue, VertexDescriptor *VD);

	std::vector<TechniqueDef *> techniques;
	std::unordered_map<std::string, int> techniqueIds;
	std::vector<VertexDescriptor *> vertexFormats;
	std::unordered_map<std::string, int> vertexFormatIds;
	std::vector<DescriptorSetLayout *> layouts;
	struct PassPipeline {
		int pass;
		Pipeline *P;
		// what made it (for its twin in the probe pass)
		VertexDescriptor *VD;
		std::string vert, frag;
		std::vector<DescriptorSetLayout *> layouts;
	};
	std::vector<PassPipeline> pipelines;

	// Set 0, common to all the pipelines: frame uniforms, objects, visible list, joints, materials
	DescriptorSetLayout *DSLglobal = nullptr;
	Pipeline *Psky = nullptr;
	Pipeline *PskyProbe = nullptr;
};
