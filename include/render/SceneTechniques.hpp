#pragma once

#include "modules/Starter.hpp"
#include "modules/Scene.hpp"

/**
 * Everything that defines HOW the scene is rendered:
 *  - the descriptor set layouts (set 0 shared by all the pipelines, set 1 = material of each technique)
 *  - the vertex formats
 *  - the pipelines of the two passes (pass 0: shadow map, pass 1: main)
 *  - the technique table, binding each technique name used in scene.json to its pipelines and textures
 *
 * Usage:
 *  init()              in localInit, before Scene::init (which needs vertexDescriptors(), techniques(), globalLayout())
 *  createPipelines()   in pipelinesAndDescriptorSetsInit, after the render passes have been created
 *  cleanupPipelines()  in pipelinesAndDescriptorSetsCleanup
 *  destroy()           in localCleanup
 *
 * NOTE: the technique table stores pointers to the pipelines of this object: it must not be moved or copied.
 */
class SceneTechniques {
public:
	/**
	 * @param nSunLights   number of sun lights (= sky / environment textures of the skybox and the water)
	 * @param shadowMap    shadow map sampled by the main pass
	 * @param voidTexture  blank texture (used for the alpha test of the torches in the shadow pass)
	 * @param sampleShadingVegetation  enables sample-rate shading for the grass (see main.cpp)
	 */
	void init(BaseProject *bp, int nSunLights, FrameBufferAttachment *shadowMap, Texture &voidTexture,
			  bool sampleShadingVegetation);
	void createPipelines(RenderPass *mainRP, RenderPass *shadowRP);
	void cleanupPipelines();
	void destroy();

	DescriptorSetLayout *globalLayout() { return &DSLglobal; }
	std::vector<VertexDescriptorRef> &vertexDescriptors() { return VDRs; }
	std::vector<TechniqueRef> &techniques() { return PRs; }

private:
	// Set 0, common to all the pipelines: frame uniforms + objects, visible list, joints storage buffers
	DescriptorSetLayout DSLglobal;
	// Set 1: materials (textures) of each technique
	DescriptorSetLayout DSLmatShadow, DSLmatChar, DSLmatCharPbr, DSLmatSkybox, DSLmatTerrain, DSLmatWater,
						DSLmatGrass, DSLmatBuildings, DSLmatProps, DSLmatTorches;
	VertexDescriptor VDchar, VDnormUV, VDpos, VDtan;

	// Shadow pass pipelines (the skybox and the water do not cast shadows: they are not drawn in this pass)
	Pipeline PshadowMap, PshadowMapChar;
	// Main pass pipelines
	Pipeline Pchar, PcharPbr, Pskybox, Pwater, Pgrass, Pterrain, Pprops, Pbuildings, Ptorches;

	std::vector<VertexDescriptorRef> VDRs;
	std::vector<TechniqueRef> PRs;

	std::vector<DescriptorSetLayout *> allLayouts();
	std::vector<Pipeline *> mainPipelines();
	std::vector<Pipeline *> shadowPipelines();
};
