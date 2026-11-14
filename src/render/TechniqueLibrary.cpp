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
		{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VS_FS, sizeof(FrameUBO), 1},
		{1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VS_FS, 0, 1},		// objects data
		{2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VS_FS, 0, 1},		// visible instances
		{3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VS_FS, 0, 1},		// joints
		{4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VS_FS, 0, 1},		// materials data
	});
	// Material layouts: {binding, type, stage, index of the image in TechniquePass::images, count}
	const VkDescriptorType TEX = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	const VkShaderStageFlags FS = VK_SHADER_STAGE_FRAGMENT_BIT;
	DSLmatShadow.init(bp, {{0, TEX, FS, 0, 1}});		// albedo, for the alpha test
	DSLmatChar.init(bp, {{0, TEX, FS, 0, 1}});
	DSLmatCharPbr.init(bp, {{0, TEX, FS, 0, 1}, {1, TEX, FS, 1, 1}, {2, TEX, FS, 2, 1}, {3, TEX, FS, 3, 1}});
	DSLmatSkybox.init(bp, {{0, TEX, FS, 0, nSunLights}});
	DSLmatTerrain.init(bp, {
		{0, TEX, FS, 0, 1}, {1, TEX, FS, 1, 1}, {2, TEX, FS, 2, 1}, {3, TEX, FS, 3, 1}, {4, TEX, FS, 4, 1},
		{5, TEX, FS, 5, 1}, {6, TEX, FS, 6, 1}, {7, TEX, FS, 7, 1}, {8, TEX, FS, 8, 1}, {9, TEX, FS, 9, 1},
	});
	DSLmatWater.init(bp, {{0, TEX, FS, 0, 2}, {1, TEX, FS, 2, nSunLights}});
	DSLmatGrass.init(bp, {{0, TEX, FS, 0, 1}, {1, TEX, FS, 1, 1}});
	DSLmatBuildings.init(bp, {{0, TEX, FS, 0, 1}, {1, TEX, FS, 1, 1}, {2, TEX, FS, 2, 1}, {3, TEX, FS, 3, 1}, {4, TEX, FS, 4, 1}});
	DSLmatProps.init(bp, {{0, TEX, FS, 0, 1}, {1, TEX, FS, 1, 1}, {2, TEX, FS, 2, 1}, {3, TEX, FS, 3, 1}});
	DSLmatTorches.init(bp, {{0, TEX, FS, 0, 1}});

	// --------- VERTEX FORMATS ---------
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
