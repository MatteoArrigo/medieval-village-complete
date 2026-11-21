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

VertexDescriptor *TechniqueLibrary::addVertexFormat(const std::string &name, std::vector<VertexBindingDescriptorElement> B,
													 std::vector<VertexDescriptorElement> E) {
	auto *VD = new VertexDescriptor();
	VD->init(BP, B, E);
	vertexFormatIds[name] = (int)vertexFormats.size();
	vertexFormats.push_back(VD);
	return VD;
}

DescriptorSetLayout *TechniqueLibrary::addLayout(std::vector<DescriptorSetLayoutBinding> B) {
	auto *D = new DescriptorSetLayout();
	D->init(BP, B);
	layouts.push_back(D);
	return D;
}

Pipeline *TechniqueLibrary::addPipeline(int pass, VertexDescriptor *VD, const std::string &vertShader, const std::string &fragShader,
										std::vector<DescriptorSetLayout *> setLayouts) {
	auto *P = new Pipeline();
	P->init(BP, VD, vertShader, fragShader, setLayouts);
	pipelines.push_back({pass, P});
	return P;
}

TechniqueDef &TechniqueLibrary::add(const std::string &name, RenderQueue queue, VertexDescriptor *VD) {
	auto *T = new TechniqueDef();
	T->name = name;
	T->order = (int)techniques.size();
	T->queue = queue;
	T->VD = VD;
	for(auto &[vdName, i] : vertexFormatIds) {
		if(vertexFormats[i] == VD) T->vertexFormat = vdName;
	}
	techniqueIds[name] = (int)techniques.size();
	techniques.push_back(T);
	return *T;
}

void TechniqueLibrary::init(BaseProject *bp, int nSunLights, bool sampleShadingVegetation) {
	BP = bp;
	// --------- DESCRIPTOR SET LAYOUTS ---------
	const VkShaderStageFlags VS_FS = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	DSLglobal = addLayout({
		{.binding = 0, .type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .flags = VS_FS},
		{.binding = 1, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .flags = VS_FS},		// objects data
		{.binding = 2, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .flags = VS_FS},		// visible instances
		{.binding = 3, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .flags = VS_FS},		// joints
		{.binding = 4, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .flags = VS_FS}		// materials data
	});
	// Material layouts: the bindings take the images of TechniquePass::images in order
	const VkDescriptorType TEX = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	const VkShaderStageFlags FS = VK_SHADER_STAGE_FRAGMENT_BIT;
	DescriptorSetLayout *DSLmatShadow = addLayout({
		{.binding = 0, .type = TEX, .flags = FS}		// albedo, for the alpha test
	});
	DescriptorSetLayout *DSLmatChar = addLayout({
		{.binding = 0, .type = TEX, .flags = FS}
	});
	DescriptorSetLayout *DSLmatCharPbr = addLayout({
		{.binding = 0, .type = TEX, .flags = FS},
		{.binding = 1, .type = TEX, .flags = FS},
		{.binding = 2, .type = TEX, .flags = FS},
		{.binding = 3, .type = TEX, .flags = FS}
	});
	DescriptorSetLayout *DSLmatSkybox = addLayout({
		{.binding = 0, .type = TEX, .flags = FS, .count = nSunLights}
	});
	DescriptorSetLayout *DSLmatTerrain = addLayout({
		{.binding = 0, .type = TEX, .flags = FS},
		{.binding = 1, .type = TEX, .flags = FS},
		{.binding = 2, .type = TEX, .flags = FS},
		{.binding = 3, .type = TEX, .flags = FS},
		{.binding = 4, .type = TEX, .flags = FS},
		{.binding = 5, .type = TEX, .flags = FS},
		{.binding = 6, .type = TEX, .flags = FS},
		{.binding = 7, .type = TEX, .flags = FS},
		{.binding = 8, .type = TEX, .flags = FS},
		{.binding = 9, .type = TEX, .flags = FS}
	});
	DescriptorSetLayout *DSLmatWater = addLayout({
		{.binding = 0, .type = TEX, .flags = FS, .count = 2},
		{.binding = 1, .type = TEX, .flags = FS, .count = nSunLights}
	});
	DescriptorSetLayout *DSLmatGrass = addLayout({
		{.binding = 0, .type = TEX, .flags = FS},
		{.binding = 1, .type = TEX, .flags = FS}
	});
	DescriptorSetLayout *DSLmatBuildings = addLayout({
		{.binding = 0, .type = TEX, .flags = FS},
		{.binding = 1, .type = TEX, .flags = FS},
		{.binding = 2, .type = TEX, .flags = FS},
		{.binding = 3, .type = TEX, .flags = FS},
		{.binding = 4, .type = TEX, .flags = FS}
	});
	DescriptorSetLayout *DSLmatProps = addLayout({
		{.binding = 0, .type = TEX, .flags = FS},
		{.binding = 1, .type = TEX, .flags = FS},
		{.binding = 2, .type = TEX, .flags = FS},
		{.binding = 3, .type = TEX, .flags = FS}
	});
	DescriptorSetLayout *DSLmatTorches = addLayout({
		{.binding = 0, .type = TEX, .flags = FS}
	});

	// --------- VERTEX FORMATS ---------
	VertexDescriptor *VDchar = addVertexFormat("VDchar", {
		{.binding = 0, .stride = sizeof(VertexChar), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX}
	}, {
		{.binding = 0, .location = 0, .format = VK_FORMAT_R32G32B32_SFLOAT,    .offset = offsetof(VertexChar, pos),          .size = sizeof(glm::vec3),  .usage = POSITION},
		{.binding = 0, .location = 1, .format = VK_FORMAT_R32G32B32_SFLOAT,    .offset = offsetof(VertexChar, norm),         .size = sizeof(glm::vec3),  .usage = NORMAL},
		{.binding = 0, .location = 2, .format = VK_FORMAT_R32G32_SFLOAT,       .offset = offsetof(VertexChar, UV),           .size = sizeof(glm::vec2),  .usage = UV},
		{.binding = 0, .location = 3, .format = VK_FORMAT_R32G32B32A32_SFLOAT, .offset = offsetof(VertexChar, tan),          .size = sizeof(glm::vec4),  .usage = TANGENT},
		{.binding = 0, .location = 4, .format = VK_FORMAT_R32G32B32A32_UINT,   .offset = offsetof(VertexChar, jointIndices), .size = sizeof(glm::uvec4), .usage = JOINTINDEX},
		{.binding = 0, .location = 5, .format = VK_FORMAT_R32G32B32A32_SFLOAT, .offset = offsetof(VertexChar, weights),      .size = sizeof(glm::vec4),  .usage = JOINTWEIGHT}
	});
	VertexDescriptor *VDpos = addVertexFormat("VDpos", {
		{.binding = 0, .stride = sizeof(VertexPos), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX}
	}, {
		{.binding = 0, .location = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(VertexPos, pos), .size = sizeof(glm::vec3), .usage = POSITION}
	});
	VertexDescriptor *VDnormUV = addVertexFormat("VDnormUV", {
		{.binding = 0, .stride = sizeof(VertexNormUV), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX}
	}, {
		{.binding = 0, .location = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(VertexNormUV, pos),  .size = sizeof(glm::vec3), .usage = POSITION},
		{.binding = 0, .location = 1, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(VertexNormUV, norm), .size = sizeof(glm::vec3), .usage = NORMAL},
		{.binding = 0, .location = 2, .format = VK_FORMAT_R32G32_SFLOAT,    .offset = offsetof(VertexNormUV, UV),   .size = sizeof(glm::vec2), .usage = UV}
	});
	VertexDescriptor *VDtan = addVertexFormat("VDtan", {
		{.binding = 0, .stride = sizeof(VertexTan), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX}
	}, {
		{.binding = 0, .location = 0, .format = VK_FORMAT_R32G32B32_SFLOAT,    .offset = offsetof(VertexTan, pos),  .size = sizeof(glm::vec3), .usage = POSITION},
		{.binding = 0, .location = 1, .format = VK_FORMAT_R32G32B32_SFLOAT,    .offset = offsetof(VertexTan, norm), .size = sizeof(glm::vec3), .usage = NORMAL},
		{.binding = 0, .location = 2, .format = VK_FORMAT_R32G32_SFLOAT,       .offset = offsetof(VertexTan, UV),   .size = sizeof(glm::vec2), .usage = UV},
		{.binding = 0, .location = 3, .format = VK_FORMAT_R32G32B32A32_SFLOAT, .offset = offsetof(VertexTan, tan),  .size = sizeof(glm::vec4), .usage = TANGENT}
	});

	// --------- PIPELINES ---------
	// Set 0 is always DSLglobal, set 1 is the material of the technique in that pass
	Pipeline *PshadowMap = addPipeline(PASS_SHADOW, VDtan, "shaders/shadowMapShader.vert.spv", "shaders/shadowMapShader.frag.spv", {DSLglobal, DSLmatShadow});
	PshadowMap->setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);
	Pipeline *PshadowMapChar = addPipeline(PASS_SHADOW, VDchar, "shaders/shadowMapShaderChar.vert.spv", "shaders/shadowMapShader.frag.spv", {DSLglobal, DSLmatShadow});
	PshadowMapChar->setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);

	Pipeline *Pskybox = addPipeline(PASS_MAIN, VDpos, "shaders/SkyBoxShader.vert.spv", "shaders/SkyBoxShader.frag.spv", {DSLglobal, DSLmatSkybox});
	Pskybox->setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);	// the sky is at depth 1.0, the clear value
	Pipeline *Pchar = addPipeline(PASS_MAIN, VDchar, "shaders/CharacterVertex.vert.spv", "shaders/CharacterCookTorrance.frag.spv", {DSLglobal, DSLmatChar});
	Pipeline *PcharPbr = addPipeline(PASS_MAIN, VDchar, "shaders/CharacterVertex.vert.spv", "shaders/CharacterPBR_MR.frag.spv", {DSLglobal, DSLmatCharPbr});
	Pipeline *Pbuildings = addPipeline(PASS_MAIN, VDtan, "shaders/GeneralPBR.vert.spv", "shaders/BuildingPBR.frag.spv", {DSLglobal, DSLmatBuildings});
	Pipeline *Pprops = addPipeline(PASS_MAIN, VDtan, "shaders/GeneralPBR.vert.spv", "shaders/PropsPBR.frag.spv", {DSLglobal, DSLmatProps});
	Pipeline *Pterrain = addPipeline(PASS_MAIN, VDtan, "shaders/TerrainShader.vert.spv", "shaders/TerrainShader.frag.spv", {DSLglobal, DSLmatTerrain});
	Pipeline *Ptorches = addPipeline(PASS_MAIN, VDtan, "shaders/GeneralPBR.vert.spv", "shaders/TorchPinShader.frag.spv", {DSLglobal, DSLmatTorches});
	Pipeline *Pgrass = addPipeline(PASS_MAIN, VDtan, "shaders/GrassShader.vert.spv", "shaders/GrassShader.frag.spv", {DSLglobal, DSLmatGrass});
	Pgrass->setSampleShading(sampleShadingVegetation);
	Pipeline *Pwater = addPipeline(PASS_MAIN, VDnormUV, "shaders/WaterShader.vert.spv", "shaders/WaterShader.frag.spv", {DSLglobal, DSLmatWater});
	Pwater->setTransparency(true);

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
		TechniqueDef &T = add("CharCookTorrance", RenderQueue::Opaque, VDchar);
		T.textureSlots = {"albedo"};
		T.passes[PASS_SHADOW] = {PshadowMapChar, {"albedo"}};
		T.passes[PASS_MAIN] = {Pchar, {"albedo"}};
		T.skinned = true;
		T.cullable = false;
	}
	{
		TechniqueDef &T = add("CharPBR", RenderQueue::Opaque, VDchar);
		T.textureSlots = {"diffuse", "normal", "specular"};
		T.params = {{"metallicFactor", 3, 1, {0.5f}}, {"roughnessFactor", 7, 1, {0.5f}}};
		T.passes[PASS_SHADOW] = {PshadowMapChar, {"diffuse"}};
		T.passes[PASS_MAIN] = {PcharPbr, {"diffuse", "normal", "specular", IMAGE_SHADOW_MAP}};
		T.skinned = true;
		T.cullable = false;		// the extent of a skinned mesh depends on the animation
	}
	{
		// Sky queue: drawn after the opaque objects, it only fills the pixels they left empty
		TechniqueDef &T = add("SkyBox", RenderQueue::Sky, VDpos);
		T.textureSlots = skySlots;							// one sky for each sun light
		T.passes[PASS_MAIN] = {Pskybox, skySlots};		// no shadow pass
		T.cullable = false;
	}
	{
		TechniqueDef &T = add("Terrain", RenderQueue::Opaque, VDtan);
		T.textureSlots = {"mask", "mainAlbedo", "mainNormal", "mainSpecGloss",
						  "detailAlbedo", "detailNormal", "detailSpecGloss", "ao", "aoHighPass"};
		T.params = {{"maskBlendFactor", 3, 1, {0.5f}}, {"tilingFactor", 7, 1, {0.5f}}};
		T.passes[PASS_SHADOW] = {PshadowMap, {"mainAlbedo"}};
		std::vector<std::string> mainImages = T.textureSlots;
		mainImages.push_back(IMAGE_SHADOW_MAP);
		T.passes[PASS_MAIN] = {Pterrain, mainImages};
	}
	{
		// Transparent queue: drawn after everything else, so what is behind/under the water shows through it
		TechniqueDef &T = add("Water", RenderQueue::Transparent, VDnormUV);
		T.textureSlots = waterSlots;		// 2 normal maps + one environment map for each sun light
		T.passes[PASS_MAIN] = {Pwater, waterSlots};		// does not cast shadows
		T.cullable = false;
	}
	{
		TechniqueDef &T = add("Grass", RenderQueue::Opaque, VDtan);
		T.textureSlots = {"albedo", "normal"};
		T.passes[PASS_SHADOW] = {PshadowMap, {"albedo"}};
		T.passes[PASS_MAIN] = {Pgrass, {"albedo", "normal"}};
		T.cullMargin = 0.2f;	// the wind moves the vertices up to 0.2 units (see GrassShader.vert)
	}
	{
		TechniqueDef &T = add("Buildings", RenderQueue::Opaque, VDtan);
		T.textureSlots = {"albedo", "normal", "specGloss", "ao"};
		T.params = specGlossParams;
		T.passes[PASS_SHADOW] = {PshadowMap, {"albedo"}};
		T.passes[PASS_MAIN] = {Pbuildings, {"albedo", "normal", "specGloss", "ao", IMAGE_SHADOW_MAP}};
	}
	{
		TechniqueDef &T = add("Props", RenderQueue::Opaque, VDtan);
		T.textureSlots = {"albedo", "normal", "specGloss", "ao"};
		T.params = specGlossParams;
		T.passes[PASS_SHADOW] = {PshadowMap, {"albedo"}};
		T.passes[PASS_MAIN] = {Pprops, {"albedo", "normal", "specGloss", "ao"}};
	}
	{
		TechniqueDef &T = add("Torches", RenderQueue::Opaque, VDtan);
		T.textureSlots = {"flame"};
		T.passes[PASS_SHADOW] = {PshadowMap, {IMAGE_BLANK}};	// never discarded by the alpha test
		T.passes[PASS_MAIN] = {Ptorches, {"flame"}};
	}
	// A slot left empty by a material uses a built-in texture that means "no effect" for that kind of slot:
	//   normal maps (normal, mainNormal, detailNormal, normal0, ...)  @flatNormal  the surface's own normal
	//   ambient occlusion (ao, aoHighPass)                              @white       no occlusion
	//   anything else (albedo, specGloss, mask, ...)                    @black
	for(TechniqueDef *T : techniques) {
		T->slotDefaults.clear();
		for(const std::string &slot : T->textureSlots) {
			if(slot.find("normal") != std::string::npos || slot.find("Normal") != std::string::npos) {
				T->slotDefaults.push_back("@flatNormal");
			} else if(slot.rfind("ao", 0) == 0) {
				T->slotDefaults.push_back("@white");
			} else {
				T->slotDefaults.push_back("@black");
			}
		}
	}
}

const TechniqueDef *TechniqueLibrary::find(const std::string &name) const {
	auto it = techniqueIds.find(name);
	return it == techniqueIds.end() ? nullptr : techniques[it->second];
}

VertexDescriptor *TechniqueLibrary::vertexFormat(const std::string &name) const {
	auto it = vertexFormatIds.find(name);
	return it == vertexFormatIds.end() ? nullptr : vertexFormats[it->second];
}

void TechniqueLibrary::createPipelines(RenderPass *mainRP, RenderPass *shadowRP) {
	for(auto &pp : pipelines) pp.P->create(pp.pass == PASS_SHADOW ? shadowRP : mainRP);
}

void TechniqueLibrary::cleanupPipelines() {
	for(auto &pp : pipelines) pp.P->cleanup();
}

void TechniqueLibrary::destroy() {
	for(auto &pp : pipelines) { pp.P->destroy(); delete pp.P; }
	for(DescriptorSetLayout *D : layouts) { D->cleanup(); delete D; }
	for(VertexDescriptor *VD : vertexFormats) { VD->cleanup(); delete VD; }
	for(TechniqueDef *T : techniques) delete T;
	pipelines.clear();
	layouts.clear();
	vertexFormats.clear();
	vertexFormatIds.clear();
	techniques.clear();
	techniqueIds.clear();
	DSLglobal = nullptr;
}
