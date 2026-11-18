#include "render/TechniqueLibrary.hpp"
#include "render/FrameData.hpp"

int TechniqueDef::slotIndex(const std::string &slot) const {
	for(size_t i = 0; i < textureSlots.size(); i++) {
		if(textureSlots[i] == slot) return (int)i;
	}
	return -1;
}

const TechniqueParam *TechniqueDef::param(const std::string &n) const {
	for(auto &p : params) {
		if(p.name == n) return &p;
	}
	return nullptr;
}

TechniqueDef &TechniqueLibrary::add(const std::string &name, RenderQueue queue, VertexDescriptor *VD, const std::string &vdName) {
	techniques.emplace_back();
	TechniqueDef &T = techniques.back();
	T.name = name;
	T.order = (int)techniques.size() - 1;
	T.queue = queue;
	T.VD = VD;
	T.vertexFormat = vdName;
	return T;
}

void TechniqueLibrary::init(BaseProject *bp, int nSunLights, bool sampleShadingVegetation) {
	// --------- DESCRIPTOR SET LAYOUTS ---------
	const VkShaderStageFlags VS_FS = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	DSLglobal.init(bp, {
		{.binding = 0, .type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .flags = VS_FS, .linkSize = sizeof(FrameUBO), .count = 1},
		{.binding = 1, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .flags = VS_FS, .linkSize = 0,                .count = 1},		// objects data
		{.binding = 2, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .flags = VS_FS, .linkSize = 0,                .count = 1},		// visible instances
		{.binding = 3, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .flags = VS_FS, .linkSize = 0,                .count = 1},		// joints
		{.binding = 4, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .flags = VS_FS, .linkSize = 0,                .count = 1}		// materials data
	});
	// Material layouts: linkSize is the index of the (first) image in TechniquePass::images
	const VkDescriptorType TEX = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	const VkShaderStageFlags FS = VK_SHADER_STAGE_FRAGMENT_BIT;
	DSLmatShadow.init(bp, {
		{.binding = 0, .type = TEX, .flags = FS, .linkSize = 0, .count = 1}		// albedo, for the alpha test
	});
	DSLmatChar.init(bp, {
		{.binding = 0, .type = TEX, .flags = FS, .linkSize = 0, .count = 1}
	});
	DSLmatCharPbr.init(bp, {
		{.binding = 0, .type = TEX, .flags = FS, .linkSize = 0, .count = 1},
		{.binding = 1, .type = TEX, .flags = FS, .linkSize = 1, .count = 1},
		{.binding = 2, .type = TEX, .flags = FS, .linkSize = 2, .count = 1},
		{.binding = 3, .type = TEX, .flags = FS, .linkSize = 3, .count = 1}
	});
	DSLmatSkybox.init(bp, {
		{.binding = 0, .type = TEX, .flags = FS, .linkSize = 0, .count = nSunLights}
	});
	DSLmatTerrain.init(bp, {
		{.binding = 0, .type = TEX, .flags = FS, .linkSize = 0, .count = 1},
		{.binding = 1, .type = TEX, .flags = FS, .linkSize = 1, .count = 1},
		{.binding = 2, .type = TEX, .flags = FS, .linkSize = 2, .count = 1},
		{.binding = 3, .type = TEX, .flags = FS, .linkSize = 3, .count = 1},
		{.binding = 4, .type = TEX, .flags = FS, .linkSize = 4, .count = 1},
		{.binding = 5, .type = TEX, .flags = FS, .linkSize = 5, .count = 1},
		{.binding = 6, .type = TEX, .flags = FS, .linkSize = 6, .count = 1},
		{.binding = 7, .type = TEX, .flags = FS, .linkSize = 7, .count = 1},
		{.binding = 8, .type = TEX, .flags = FS, .linkSize = 8, .count = 1},
		{.binding = 9, .type = TEX, .flags = FS, .linkSize = 9, .count = 1}
	});
	DSLmatWater.init(bp, {
		{.binding = 0, .type = TEX, .flags = FS, .linkSize = 0, .count = 2},
		{.binding = 1, .type = TEX, .flags = FS, .linkSize = 2, .count = nSunLights}
	});
	DSLmatGrass.init(bp, {
		{.binding = 0, .type = TEX, .flags = FS, .linkSize = 0, .count = 1},
		{.binding = 1, .type = TEX, .flags = FS, .linkSize = 1, .count = 1}
	});
	DSLmatBuildings.init(bp, {
		{.binding = 0, .type = TEX, .flags = FS, .linkSize = 0, .count = 1},
		{.binding = 1, .type = TEX, .flags = FS, .linkSize = 1, .count = 1},
		{.binding = 2, .type = TEX, .flags = FS, .linkSize = 2, .count = 1},
		{.binding = 3, .type = TEX, .flags = FS, .linkSize = 3, .count = 1},
		{.binding = 4, .type = TEX, .flags = FS, .linkSize = 4, .count = 1}
	});
	DSLmatProps.init(bp, {
		{.binding = 0, .type = TEX, .flags = FS, .linkSize = 0, .count = 1},
		{.binding = 1, .type = TEX, .flags = FS, .linkSize = 1, .count = 1},
		{.binding = 2, .type = TEX, .flags = FS, .linkSize = 2, .count = 1},
		{.binding = 3, .type = TEX, .flags = FS, .linkSize = 3, .count = 1}
	});
	DSLmatTorches.init(bp, {
		{.binding = 0, .type = TEX, .flags = FS, .linkSize = 0, .count = 1}
	});

	// --------- VERTEX FORMATS ---------
	VDchar.init(bp, {
		{.binding = 0, .stride = sizeof(VertexChar), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX}
	}, {
		{.binding = 0, .location = 0, .format = VK_FORMAT_R32G32B32_SFLOAT,    .offset = offsetof(VertexChar, pos),          .size = sizeof(glm::vec3),  .usage = POSITION},
		{.binding = 0, .location = 1, .format = VK_FORMAT_R32G32B32_SFLOAT,    .offset = offsetof(VertexChar, norm),         .size = sizeof(glm::vec3),  .usage = NORMAL},
		{.binding = 0, .location = 2, .format = VK_FORMAT_R32G32_SFLOAT,       .offset = offsetof(VertexChar, UV),           .size = sizeof(glm::vec2),  .usage = UV},
		{.binding = 0, .location = 3, .format = VK_FORMAT_R32G32B32A32_SFLOAT, .offset = offsetof(VertexChar, tan),          .size = sizeof(glm::vec4),  .usage = TANGENT},
		{.binding = 0, .location = 4, .format = VK_FORMAT_R32G32B32A32_UINT,   .offset = offsetof(VertexChar, jointIndices), .size = sizeof(glm::uvec4), .usage = JOINTINDEX},
		{.binding = 0, .location = 5, .format = VK_FORMAT_R32G32B32A32_SFLOAT, .offset = offsetof(VertexChar, weights),      .size = sizeof(glm::vec4),  .usage = JOINTWEIGHT}
	});
	VDpos.init(bp, {
		{.binding = 0, .stride = sizeof(VertexPos), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX}
	}, {
		{.binding = 0, .location = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(VertexPos, pos), .size = sizeof(glm::vec3), .usage = POSITION}
	});
	VDnormUV.init(bp, {
		{.binding = 0, .stride = sizeof(VertexNormUV), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX}
	}, {
		{.binding = 0, .location = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(VertexNormUV, pos),  .size = sizeof(glm::vec3), .usage = POSITION},
		{.binding = 0, .location = 1, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(VertexNormUV, norm), .size = sizeof(glm::vec3), .usage = NORMAL},
		{.binding = 0, .location = 2, .format = VK_FORMAT_R32G32_SFLOAT,    .offset = offsetof(VertexNormUV, UV),   .size = sizeof(glm::vec2), .usage = UV}
	});
	VDtan.init(bp, {
		{.binding = 0, .stride = sizeof(VertexTan), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX}
	}, {
		{.binding = 0, .location = 0, .format = VK_FORMAT_R32G32B32_SFLOAT,    .offset = offsetof(VertexTan, pos),  .size = sizeof(glm::vec3), .usage = POSITION},
		{.binding = 0, .location = 1, .format = VK_FORMAT_R32G32B32_SFLOAT,    .offset = offsetof(VertexTan, norm), .size = sizeof(glm::vec3), .usage = NORMAL},
		{.binding = 0, .location = 2, .format = VK_FORMAT_R32G32_SFLOAT,       .offset = offsetof(VertexTan, UV),   .size = sizeof(glm::vec2), .usage = UV},
		{.binding = 0, .location = 3, .format = VK_FORMAT_R32G32B32A32_SFLOAT, .offset = offsetof(VertexTan, tan),  .size = sizeof(glm::vec4), .usage = TANGENT}
	});

	// --------- PIPELINES ---------
	// Set 0 is always DSLglobal, set 1 is the material of the technique in that pass
	PshadowMap.init(bp, &VDtan, "shaders/shadowMapShader.vert.spv", "shaders/shadowMapShader.frag.spv", {&DSLglobal, &DSLmatShadow});
	PshadowMap.setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);
	PshadowMapChar.init(bp, &VDchar, "shaders/shadowMapShaderChar.vert.spv", "shaders/shadowMapShader.frag.spv", {&DSLglobal, &DSLmatShadow});
	PshadowMapChar.setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);

	Pskybox.init(bp, &VDpos, "shaders/SkyBoxShader.vert.spv", "shaders/SkyBoxShader.frag.spv", {&DSLglobal, &DSLmatSkybox});
	Pskybox.setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);	// the sky is at depth 1.0, the clear value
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

	// --------- TECHNIQUES (the registry used by the materials) ---------
	// Parameters of the specular-glossiness materials, packed as in the shaders (see common.glsl):
	//   p[0] = (diffuseFactor.rgb, glossinessFactor), p[1] = (specularFactor.rgb, aoFactor)
	const std::vector<TechniqueParam> specGlossParams = {
		{"diffuseFactor", 0, 3, {1.0f, 1.0f, 1.0f}},
		{"glossinessFactor", 3, 1, {0.5f}},
		{"specularFactor", 4, 3, {1.0f, 1.0f, 1.0f}},
		{"aoFactor", 7, 1, {0.5f}},
	};
	std::vector<std::string> skySlots, waterSlots = {"normal0", "normal1"};
	for(int i = 0; i < nSunLights; i++) {
		skySlots.push_back("sky" + std::to_string(i));
		waterSlots.push_back("env" + std::to_string(i));
	}

	{
		TechniqueDef &T = add("CharCookTorrance", RenderQueue::Opaque, &VDchar, "VDchar");
		T.textureSlots = {"albedo"};
		T.passes[PASS_SHADOW] = {&PshadowMapChar, {"albedo"}};
		T.passes[PASS_MAIN] = {&Pchar, {"albedo"}};
		T.skinned = true;
		T.cullable = false;
	}
	{
		TechniqueDef &T = add("CharPBR", RenderQueue::Opaque, &VDchar, "VDchar");
		T.textureSlots = {"diffuse", "normal", "specular"};
		T.params = {{"metallicFactor", 3, 1, {0.5f}}, {"roughnessFactor", 7, 1, {0.5f}}};
		T.passes[PASS_SHADOW] = {&PshadowMapChar, {"diffuse"}};
		T.passes[PASS_MAIN] = {&PcharPbr, {"diffuse", "normal", "specular", IMAGE_SHADOW_MAP}};
		T.skinned = true;
		T.cullable = false;		// the extent of a skinned mesh depends on the animation
	}
	{
		// Sky queue: drawn after the opaque objects, it only fills the pixels they left empty
		TechniqueDef &T = add("SkyBox", RenderQueue::Sky, &VDpos, "VDpos");
		T.textureSlots = skySlots;							// one sky for each sun light
		T.passes[PASS_MAIN] = {&Pskybox, skySlots};		// no shadow pass
		T.cullable = false;
	}
	{
		TechniqueDef &T = add("Terrain", RenderQueue::Opaque, &VDtan, "VDtan");
		T.textureSlots = {"mask", "mainAlbedo", "mainNormal", "mainSpecGloss",
						  "detailAlbedo", "detailNormal", "detailSpecGloss", "ao", "aoHighPass"};
		T.params = {{"maskBlendFactor", 3, 1, {0.5f}}, {"tilingFactor", 7, 1, {0.5f}}};
		T.passes[PASS_SHADOW] = {&PshadowMap, {"mainAlbedo"}};
		std::vector<std::string> mainImages = T.textureSlots;
		mainImages.push_back(IMAGE_SHADOW_MAP);
		T.passes[PASS_MAIN] = {&Pterrain, mainImages};
	}
	{
		// Transparent queue: drawn after everything else, so what is behind/under the water shows through it
		TechniqueDef &T = add("Water", RenderQueue::Transparent, &VDnormUV, "VDnormUV");
		T.textureSlots = waterSlots;		// 2 normal maps + one environment map for each sun light
		T.passes[PASS_MAIN] = {&Pwater, waterSlots};		// does not cast shadows
		T.cullable = false;
	}
	{
		TechniqueDef &T = add("Grass", RenderQueue::Opaque, &VDtan, "VDtan");
		T.textureSlots = {"albedo", "normal"};
		T.passes[PASS_SHADOW] = {&PshadowMap, {"albedo"}};
		T.passes[PASS_MAIN] = {&Pgrass, {"albedo", "normal"}};
		T.cullMargin = 0.2f;	// the wind moves the vertices up to 0.2 units (see GrassShader.vert)
	}
	{
		TechniqueDef &T = add("Buildings", RenderQueue::Opaque, &VDtan, "VDtan");
		T.textureSlots = {"albedo", "normal", "specGloss", "ao"};
		T.params = specGlossParams;
		T.passes[PASS_SHADOW] = {&PshadowMap, {"albedo"}};
		T.passes[PASS_MAIN] = {&Pbuildings, {"albedo", "normal", "specGloss", "ao", IMAGE_SHADOW_MAP}};
	}
	{
		TechniqueDef &T = add("Props", RenderQueue::Opaque, &VDtan, "VDtan");
		T.textureSlots = {"albedo", "normal", "specGloss", "ao"};
		T.params = specGlossParams;
		T.passes[PASS_SHADOW] = {&PshadowMap, {"albedo"}};
		T.passes[PASS_MAIN] = {&Pprops, {"albedo", "normal", "specGloss", "ao"}};
	}
	{
		TechniqueDef &T = add("Torches", RenderQueue::Opaque, &VDtan, "VDtan");
		T.textureSlots = {"flame"};
		T.passes[PASS_SHADOW] = {&PshadowMap, {IMAGE_BLANK}};	// never discarded by the alpha test
		T.passes[PASS_MAIN] = {&Ptorches, {"flame"}};
	}
	// A slot left empty by a material uses the blank texture
	for(auto &T : techniques) {
		T.slotDefaults.assign(T.textureSlots.size(), "void");
	}
}

const TechniqueDef *TechniqueLibrary::find(const std::string &name) const {
	for(auto &T : techniques) {
		if(T.name == name) return &T;
	}
	return nullptr;
}

VertexDescriptor *TechniqueLibrary::vertexFormat(const std::string &name) const {
	if(name == "VDchar") return const_cast<VertexDescriptor *>(&VDchar);
	if(name == "VDnormUV") return const_cast<VertexDescriptor *>(&VDnormUV);
	if(name == "VDpos") return const_cast<VertexDescriptor *>(&VDpos);
	if(name == "VDtan") return const_cast<VertexDescriptor *>(&VDtan);
	return nullptr;
}

std::vector<DescriptorSetLayout *> TechniqueLibrary::allLayouts() {
	return {&DSLglobal, &DSLmatShadow, &DSLmatChar, &DSLmatCharPbr, &DSLmatSkybox, &DSLmatTerrain,
			&DSLmatWater, &DSLmatGrass, &DSLmatBuildings, &DSLmatProps, &DSLmatTorches};
}

std::vector<Pipeline *> TechniqueLibrary::mainPipelines() {
	return {&Pchar, &PcharPbr, &Pskybox, &Pwater, &Pgrass, &Pterrain, &Pprops, &Ptorches, &Pbuildings};
}

std::vector<Pipeline *> TechniqueLibrary::shadowPipelines() {
	return {&PshadowMap, &PshadowMapChar};
}

void TechniqueLibrary::createPipelines(RenderPass *mainRP, RenderPass *shadowRP) {
	for(Pipeline *P : mainPipelines()) P->create(mainRP);
	for(Pipeline *P : shadowPipelines()) P->create(shadowRP);
}

void TechniqueLibrary::cleanupPipelines() {
	for(Pipeline *P : mainPipelines()) P->cleanup();
	for(Pipeline *P : shadowPipelines()) P->cleanup();
}

void TechniqueLibrary::destroy() {
	for(DescriptorSetLayout *D : allLayouts()) D->cleanup();
	VDtan.cleanup();
	VDpos.cleanup();
	VDnormUV.cleanup();
	VDchar.cleanup();
	for(Pipeline *P : mainPipelines()) P->destroy();
	for(Pipeline *P : shadowPipelines()) P->destroy();
}
