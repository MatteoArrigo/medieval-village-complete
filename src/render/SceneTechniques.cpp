#include "render/SceneTechniques.hpp"
#include "render/FrameData.hpp"

void SceneTechniques::init(BaseProject *bp, int nSunLights, FrameBufferAttachment *shadowMap, Texture &voidTexture,
						   bool sampleShadingVegetation) {
	// --------- DESCRIPTOR SET LAYOUTS ---------
	const VkShaderStageFlags VS_FS = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	DSLglobal.init(bp, {
		{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VS_FS, sizeof(FrameUBO), 1},
		{1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VS_FS, 0, 1},		// objects data
		{2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VS_FS, 0, 1},		// visible instances
		{3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VS_FS, 0, 1},		// joints
	});
	// Material layouts: {binding, type, stage, index of the first texture in the technique list, count}
	const VkDescriptorType TEX = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	const VkShaderStageFlags FS = VK_SHADER_STAGE_FRAGMENT_BIT;
	DSLmatShadow.init(bp, {{0, TEX, FS, 0, 1}});		// albedo, for the alpha test
	DSLmatChar.init(bp, {{0, TEX, FS, 0, 1}});
	DSLmatCharPbr.init(bp, {
		{0, TEX, FS, 0, 1},		// diffuse
		{1, TEX, FS, 1, 1},		// normal
		{2, TEX, FS, 2, 1},		// specular
		{3, TEX, FS, 3, 1},		// shadow map
	});
	DSLmatSkybox.init(bp, {{0, TEX, FS, 0, nSunLights}});
	DSLmatTerrain.init(bp, {
		{0, TEX, FS, 0, 1}, {1, TEX, FS, 1, 1}, {2, TEX, FS, 2, 1}, {3, TEX, FS, 3, 1}, {4, TEX, FS, 4, 1},
		{5, TEX, FS, 5, 1}, {6, TEX, FS, 6, 1}, {7, TEX, FS, 7, 1}, {8, TEX, FS, 8, 1},
		{9, TEX, FS, 9, 1},		// shadow map
	});
	DSLmatWater.init(bp, {
		{0, TEX, FS, 0, 2},					// normal maps
		{1, TEX, FS, 2, nSunLights}			// environment maps
	});
	DSLmatGrass.init(bp, {{0, TEX, FS, 0, 1}, {1, TEX, FS, 1, 1}});
	DSLmatBuildings.init(bp, {
		{0, TEX, FS, 0, 1},		// albedo
		{1, TEX, FS, 1, 1},		// normal
		{2, TEX, FS, 2, 1},		// specular / glossiness
		{3, TEX, FS, 3, 1},		// ambient occlusion
		{4, TEX, FS, 4, 1},		// shadow map
	});
	DSLmatProps.init(bp, {{0, TEX, FS, 0, 1}, {1, TEX, FS, 1, 1}, {2, TEX, FS, 2, 1}, {3, TEX, FS, 3, 1}});
	DSLmatTorches.init(bp, {{0, TEX, FS, 0, 1}});

	// --------- VERTEX DESCRIPTORS ---------
	VDchar.init(bp, {
			{0, sizeof(VertexChar), VK_VERTEX_INPUT_RATE_VERTEX}
		}, {
			{0, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(VertexChar, pos),            sizeof(glm::vec3),  POSITION},
			{0, 1, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(VertexChar, norm),           sizeof(glm::vec3),  NORMAL},
			{0, 2, VK_FORMAT_R32G32_SFLOAT,       offsetof(VertexChar, UV),             sizeof(glm::vec2),  UV},
			{0, 3, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(VertexChar, tan),            sizeof(glm::vec4),  TANGENT},
			{0, 4, VK_FORMAT_R32G32B32A32_UINT,   offsetof(VertexChar, jointIndices),   sizeof(glm::uvec4), JOINTINDEX},
			{0, 5, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(VertexChar, weights),        sizeof(glm::vec4),  JOINTWEIGHT}
	});
	VDpos.init(bp, {
			{0, sizeof(VertexPos), VK_VERTEX_INPUT_RATE_VERTEX}
		}, {
			{0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(VertexPos, pos), sizeof(glm::vec3), POSITION}
	});
	VDnormUV.init(bp, {
			{0, sizeof(VertexNormUV), VK_VERTEX_INPUT_RATE_VERTEX}
		}, {
			{0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(VertexNormUV, pos),  sizeof(glm::vec3), POSITION},
			{0, 1, VK_FORMAT_R32G32B32_SFLOAT, offsetof(VertexNormUV, norm), sizeof(glm::vec3), NORMAL},
			{0, 2, VK_FORMAT_R32G32_SFLOAT,    offsetof(VertexNormUV, UV),   sizeof(glm::vec2), UV}
	});
	VDtan.init(bp, {
			{0, sizeof(VertexTan), VK_VERTEX_INPUT_RATE_VERTEX}
		}, {
			{0, 0, VK_FORMAT_R32G32B32_SFLOAT,      offsetof(VertexTan, pos),   sizeof(glm::vec3), POSITION},
			{0, 1, VK_FORMAT_R32G32B32_SFLOAT,      offsetof(VertexTan, norm),  sizeof(glm::vec3), NORMAL},
			{0, 2, VK_FORMAT_R32G32_SFLOAT,         offsetof(VertexTan, UV),    sizeof(glm::vec2), UV},
			{0, 3, VK_FORMAT_R32G32B32A32_SFLOAT,   offsetof(VertexTan, tan),   sizeof(glm::vec4), TANGENT}
	});

	// The names are the ones used in the "VD" field of the models in scene.json
	VDRs.resize(4);
	VDRs[0].init("VDchar",  &VDchar);
	VDRs[1].init("VDnormUV",&VDnormUV);
	VDRs[2].init("VDpos",   &VDpos);
	VDRs[3].init("VDtan",   &VDtan);

	// --------- PIPELINES ---------
	// Set 0 is always DSLglobal, set 1 is the material of the technique
	PshadowMap.init(bp, &VDtan, "shaders/shadowMapShader.vert.spv", "shaders/shadowMapShader.frag.spv", {&DSLglobal, &DSLmatShadow});
	PshadowMap.setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);
	PshadowMap.setCullMode(VK_CULL_MODE_BACK_BIT);
	PshadowMap.setPolygonMode(VK_POLYGON_MODE_FILL);

	PshadowMapChar.init(bp, &VDchar, "shaders/shadowMapShaderChar.vert.spv", "shaders/shadowMapShader.frag.spv", {&DSLglobal, &DSLmatShadow});
	PshadowMapChar.setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);
	PshadowMapChar.setCullMode(VK_CULL_MODE_BACK_BIT);
	PshadowMapChar.setPolygonMode(VK_POLYGON_MODE_FILL);

	Pskybox.init(bp, &VDpos, "shaders/SkyBoxShader.vert.spv", "shaders/SkyBoxShader.frag.spv", {&DSLglobal, &DSLmatSkybox});
	Pskybox.setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);
	Pskybox.setCullMode(VK_CULL_MODE_BACK_BIT);
	Pskybox.setPolygonMode(VK_POLYGON_MODE_FILL);

	Pchar.init(bp, &VDchar, "shaders/CharacterVertex.vert.spv", "shaders/CharacterCookTorrance.frag.spv", {&DSLglobal, &DSLmatChar});
	PcharPbr.init(bp, &VDchar, "shaders/CharacterVertex.vert.spv", "shaders/CharacterPBR_MR.frag.spv", {&DSLglobal, &DSLmatCharPbr});
	Pbuildings.init(bp, &VDtan, "shaders/GeneralPBR.vert.spv", "shaders/BuildingPBR.frag.spv", {&DSLglobal, &DSLmatBuildings});
	Pprops.init(bp, &VDtan, "shaders/GeneralPBR.vert.spv", "shaders/PropsPBR.frag.spv", {&DSLglobal, &DSLmatProps});
	Pterrain.init(bp, &VDtan, "shaders/TerrainShader.vert.spv", "shaders/TerrainShader.frag.spv", {&DSLglobal, &DSLmatTerrain});
	Ptorches.init(bp, &VDtan, "shaders/GeneralPBR.vert.spv", "shaders/TorchPinShader.frag.spv", {&DSLglobal, &DSLmatTorches});
	Pgrass.init(bp, &VDtan, "shaders/GrassShader.vert.spv", "shaders/GrassShader.frag.spv", {&DSLglobal, &DSLmatGrass});
	Pgrass.setSampleShading(sampleShadingVegetation);
	Pwater.init(bp, &VDnormUV, "shaders/WaterShader.vert.spv", "shaders/WaterShader.frag.spv", {&DSLglobal, &DSLmatWater});
	Pwater.setTransparency(true);

	// --------- TECHNIQUES ---------
	// The names are the ones used in the "technique" field of the instances in scene.json.
	// The shadow map is referenced through its attachment, so that the descriptor sets always
	// use its current image view (also after a swap-chain re-creation)
	std::vector<TextureDefs> skyboxTexs;        // automatic fill-up of textures for skybox
	for (int i = 0; i < nSunLights; ++i)
		skyboxTexs.push_back({true, i, VkDescriptorImageInfo{}});
	std::vector<TextureDefs> waterTexs;         // automatic fill-up of textures for water
	waterTexs.push_back({true, 0, VkDescriptorImageInfo{}});
	waterTexs.push_back({true, 1, VkDescriptorImageInfo{}});
	for(int i = 0; i < nSunLights; ++i)
		waterTexs.push_back({true, 2 + i, VkDescriptorImageInfo{}});

	/* For each technique: {pipeline of the shadow pass, textures}, {pipeline of the main pass, textures}
	 * A nullptr pipeline means that the technique is not drawn in that pass.
	 * {true, k, {}} = k-th texture of the instance; {false, -1, info} or {false, -1, {}, attachment} = fixed texture
	 * NOTE: the order of the techniques is the drawing order (important for the transparent water) */
	PRs.resize(9);
	PRs[0].init("CharCookTorrance", {
		{&PshadowMapChar, {{true, 0, {}}}},		// albedo for the alpha test
		{&Pchar, {{true, 0, {}}}}
	}, 1, &VDchar);
	PRs[0].skinned = true;
	PRs[0].cullable = false;
	PRs[1].init("CharPBR", {
		{&PshadowMapChar, {{true, 0, {}}}},
		{&PcharPbr, {
			{true,  0, {}},     // diffuse
			{true,  1, {}},     // normal
			{true,  2, {}},     // specular
			{false, -1, {}, shadowMap}
		}}
	}, 3, &VDchar);
	PRs[1].skinned = true;
	PRs[1].cullable = false;
	PRs[2].init("SkyBox", {
		{nullptr, {}},
		{&Pskybox, skyboxTexs}
	}, static_cast<int>(skyboxTexs.size()), &VDpos);
	PRs[2].cullable = false;
	PRs[3].init("Terrain", {
		{&PshadowMap, {{true, 1, {}}}},
		{&Pterrain, {
			{true,  0, {}}, {true,  1, {}}, {true,  2, {}}, {true,  3, {}}, {true,  4, {}},
			{true,  5, {}}, {true,  6, {}}, {true,  7, {}}, {true,  8, {}},
			{false, 9, {}, shadowMap}
		}}
	}, 9, &VDtan);
	PRs[4].init("Water", {
		{nullptr, {}},
		/* water textures, with expected order: 2 normal maps, then one environment map for each sun light */
		{&Pwater, waterTexs}
	}, static_cast<int>(waterTexs.size()), &VDnormUV);
	PRs[4].cullable = false;
	PRs[5].init("Grass", {
		{&PshadowMap, {{true, 0, {}}}},
		{&Pgrass, {{true, 0, {}}, {true, 1, {}}}}
	}, 2, &VDtan);
	PRs[5].cullMargin = 0.2f;	// the wind moves the vertices up to 0.2 units (see GrassShader.vert)
	PRs[6].init("Buildings", {
		{&PshadowMap, {{true, 0, {}}}},
		{&Pbuildings, {
			{true,  0, {}},     // albedo
			{true,  1, {}},     // normal
			{true,  2, {}},     // specular / glossiness
			{true,  3, {}},     // ambient occlusion
			{false, -1, {}, shadowMap}
		}}
	}, 4, &VDtan);
	PRs[7].init("Props", {
		{&PshadowMap, {{true, 0, {}}}},
		{&Pprops, {
			{true,  0, {}},     // albedo
			{true,  1, {}},     // normal
			{true,  2, {}},     // specular / glossiness
			{true,  3, {}}      // ambient occlusion
		}}
	}, 4, &VDtan);
	PRs[8].init("Torches", {
		{&PshadowMap, {{false, 0, voidTexture.getViewAndSampler()}}},
		{&Ptorches, {{true, 0, {}}}}
	}, 1, &VDtan);
}

std::vector<DescriptorSetLayout *> SceneTechniques::allLayouts() {
	return {&DSLglobal, &DSLmatShadow, &DSLmatChar, &DSLmatCharPbr, &DSLmatSkybox, &DSLmatTerrain,
			&DSLmatWater, &DSLmatGrass, &DSLmatBuildings, &DSLmatProps, &DSLmatTorches};
}

std::vector<Pipeline *> SceneTechniques::mainPipelines() {
	return {&Pchar, &PcharPbr, &Pskybox, &Pwater, &Pgrass, &Pterrain, &Pprops, &Ptorches, &Pbuildings};
}

std::vector<Pipeline *> SceneTechniques::shadowPipelines() {
	return {&PshadowMap, &PshadowMapChar};
}

void SceneTechniques::createPipelines(RenderPass *mainRP, RenderPass *shadowRP) {
	for(Pipeline *P : mainPipelines()) P->create(mainRP);
	for(Pipeline *P : shadowPipelines()) P->create(shadowRP);
}

void SceneTechniques::cleanupPipelines() {
	for(Pipeline *P : mainPipelines()) P->cleanup();
	for(Pipeline *P : shadowPipelines()) P->cleanup();
}

void SceneTechniques::destroy() {
	for(DescriptorSetLayout *D : allLayouts()) D->cleanup();
	VDtan.cleanup();
	VDpos.cleanup();
	VDnormUV.cleanup();
	VDchar.cleanup();
	for(Pipeline *P : mainPipelines()) P->destroy();
	for(Pipeline *P : shadowPipelines()) P->destroy();
}
