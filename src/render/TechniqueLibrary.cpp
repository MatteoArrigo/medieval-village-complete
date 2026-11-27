#include "render/TechniqueLibrary.hpp"
#include "render/ReflectionProbes.hpp"
#include <map>
#include "render/FrameData.hpp"
#include "scene/Environment.hpp"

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
	pipelines.push_back({pass, P, VD, vertShader, fragShader, setLayouts});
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

void TechniqueLibrary::init(BaseProject *bp, bool sampleShadingVegetation) {
	BP = bp;
	// --------- DESCRIPTOR SET LAYOUTS ---------
	const VkShaderStageFlags VS_FS = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	DSLglobal = addLayout({
		{.binding = 0, .type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .flags = VS_FS},
		{.binding = 1, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .flags = VS_FS},		// objects data
		{.binding = 2, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .flags = VS_FS},		// visible instances
		{.binding = 3, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .flags = VS_FS},		// joints
		{.binding = 4, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .flags = VS_FS},		// materials data
		// the environments' sky maps (skyRadiance() in common.glsl)
		{.binding = 5, .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .flags = VK_SHADER_STAGE_FRAGMENT_BIT, .count = Environment::MAX},
		// the specular IBL (render/SkyIBL): the environments' prefiltered cube maps and the DFG lookup table
		{.binding = 6, .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .flags = VK_SHADER_STAGE_FRAGMENT_BIT, .count = Environment::MAX},
		{.binding = 7, .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .flags = VK_SHADER_STAGE_FRAGMENT_BIT},
		// the reflection probes' prefiltered cube maps (render/ReflectionProbes)
		{.binding = 8, .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .flags = VK_SHADER_STAGE_FRAGMENT_BIT, .count = ReflectionProbes::MAPS}
	});
	// Material layouts: the bindings take the images of TechniquePass::images in order
	const VkDescriptorType TEX = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	const VkShaderStageFlags FS = VK_SHADER_STAGE_FRAGMENT_BIT;
	DescriptorSetLayout *DSLmatShadow = addLayout({
		{.binding = 0, .type = TEX, .flags = FS}		// albedo, for the alpha test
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
		{.binding = 0, .type = TEX, .flags = FS, .count = 2},		// normal maps (the sky it reflects: set 0)
		{.binding = 1, .type = TEX, .flags = FS}					// the sun's shadow map (shadowed glints)
	});
	DescriptorSetLayout *DSLmatGrass = addLayout({		// albedo, normal, shadow map
		{.binding = 0, .type = TEX, .flags = FS},
		{.binding = 1, .type = TEX, .flags = FS},
		{.binding = 2, .type = TEX, .flags = FS}
	});
	DescriptorSetLayout *DSLmatSpecGloss = addLayout({		// albedo, normal, specGloss, ao, shadow map, emissive
		{.binding = 0, .type = TEX, .flags = FS},
		{.binding = 1, .type = TEX, .flags = FS},
		{.binding = 2, .type = TEX, .flags = FS},
		{.binding = 3, .type = TEX, .flags = FS},
		{.binding = 4, .type = TEX, .flags = FS},
		{.binding = 5, .type = TEX, .flags = FS}
	});
	DescriptorSetLayout *DSLmatTorches = addLayout({
		{.binding = 0, .type = TEX, .flags = FS},
		{.binding = 1, .type = TEX, .flags = FS}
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
	VertexDescriptor *VDnone = addVertexFormat("VDnone", {}, {});		// fullscreen triangles: no vertex input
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
	Pipeline *PshadowMap = addPipeline(PASS_SHADOW, VDtan, "shaders/shadow/rigid.vert.spv", "shaders/shadow/alphaTest.frag.spv", {DSLglobal, DSLmatShadow});
	PshadowMap->setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);
	Pipeline *PshadowMapSkinned = addPipeline(PASS_SHADOW, VDchar, "shaders/shadow/skinned.vert.spv", "shaders/shadow/alphaTest.frag.spv", {DSLglobal, DSLmatShadow});
	PshadowMapSkinned->setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);
	Pipeline *PshadowMapSkinnedTwoSided = addPipeline(PASS_SHADOW, VDchar, "shaders/shadow/skinned.vert.spv", "shaders/shadow/alphaTest.frag.spv", {DSLglobal, DSLmatShadow});
	PshadowMapSkinnedTwoSided->setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);
	PshadowMapSkinnedTwoSided->setCullMode(VK_CULL_MODE_NONE);
	// Thin surfaces seen from both sides (leaves, cloth, cards): no back-face culling, in the shadow pass too
	Pipeline *PshadowMapTwoSided = addPipeline(PASS_SHADOW, VDtan, "shaders/shadow/rigid.vert.spv", "shaders/shadow/alphaTest.frag.spv", {DSLglobal, DSLmatShadow});
	PshadowMapTwoSided->setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);
	PshadowMapTwoSided->setCullMode(VK_CULL_MODE_NONE);

	// The sky (drawn by the Renderer, not by a material): a fullscreen triangle at depth 1.0, the clear value, so it
	// only fills the pixels that the opaque objects left empty; no vertex buffer
	Psky = addPipeline(PASS_MAIN, VDnone, "shaders/environment/sky.vert.spv", "shaders/environment/sky.frag.spv", {DSLglobal});
	Psky->setCompareOp(VK_COMPARE_OP_LESS_OR_EQUAL);
	Psky->setDepthWrite(false);
	Psky->setCullMode(VK_CULL_MODE_NONE);
	// The same fragment shader for rigid and skinned meshes: surface/rigid.vert and surface/skinned.vert have the same outputs
	Pipeline *PspecGloss = addPipeline(PASS_MAIN, VDtan, "shaders/surface/rigid.vert.spv", "shaders/surface/specGloss.frag.spv", {DSLglobal, DSLmatSpecGloss});
	Pipeline *PspecGlossSkinned = addPipeline(PASS_MAIN, VDchar, "shaders/surface/skinned.vert.spv", "shaders/surface/specGloss.frag.spv", {DSLglobal, DSLmatSpecGloss});
	Pipeline *PspecGlossSkinnedTwoSided = addPipeline(PASS_MAIN, VDchar, "shaders/surface/skinned.vert.spv", "shaders/surface/specGloss.frag.spv", {DSLglobal, DSLmatSpecGloss});
	PspecGlossSkinnedTwoSided->setCullMode(VK_CULL_MODE_NONE);
	Pipeline *PspecGlossTwoSided = addPipeline(PASS_MAIN, VDtan, "shaders/surface/rigid.vert.spv", "shaders/surface/specGloss.frag.spv", {DSLglobal, DSLmatSpecGloss});
	PspecGlossTwoSided->setCullMode(VK_CULL_MODE_NONE);
	Pipeline *Pterrain = addPipeline(PASS_MAIN, VDtan, "shaders/surface/rigid.vert.spv", "shaders/surface/terrain.frag.spv", {DSLglobal, DSLmatTerrain});
	Pipeline *Ptorches = addPipeline(PASS_MAIN, VDtan, "shaders/surface/rigid.vert.spv", "shaders/surface/torchFlame.frag.spv", {DSLglobal, DSLmatTorches});
	Pipeline *Pgrass = addPipeline(PASS_MAIN, VDtan, "shaders/surface/grass.vert.spv", "shaders/surface/grass.frag.spv", {DSLglobal, DSLmatGrass});
	Pgrass->setSampleShading(sampleShadingVegetation);
	Pipeline *Pwater = addPipeline(PASS_MAIN, VDnormUV, "shaders/environment/water.vert.spv", "shaders/environment/water.frag.spv", {DSLglobal, DSLmatWater});
	Pwater->setTransparency(true);

	// --------- TECHNIQUES (the registry used by the materials) ---------
	// Specular-glossiness techniques (surface/specGloss.frag): same textures and parameters, packed as in the shader:
	//   p[0] = (diffuseFactor.rgb, glossinessFactor), p[1].rgb = specularFactor
	//   p[2] = (emissiveFactor.rgb, emissiveStrength), p[3].x = emissiveFollowsLight
	// Emission = emissiveFactor * emissiveStrength (nits) * emissive texture (white when the material has none: a factor
	// alone makes a uniform glow); with emissiveFollowsLight it is on only while the light of the object's own
	// entity is on
	auto addSpecGloss = [&](const std::string &name, bool skinned, bool twoSided = false) {
		TechniqueDef &T = add(name, RenderQueue::Opaque, skinned ? VDchar : VDtan);
		T.textureSlots = {"albedo", "normal", "specGloss", "ao", "emissive"};
		T.params = {
			{"diffuseFactor", 0, 3, {1.0f, 1.0f, 1.0f}},
			{"glossinessFactor", 3, 1, {0.5f}},
			{"specularFactor", 4, 3, {1.0f, 1.0f, 1.0f}},
			{"emissiveFactor", 8, 3, {0.0f, 0.0f, 0.0f}},
			{"emissiveStrength", 11, 1, {1.0f}},		// nits
			{"emissiveFollowsLight", 12, 1, {0.0f}},
		};
		T.passes[PASS_SHADOW] = {skinned ? (twoSided ? PshadowMapSkinnedTwoSided : PshadowMapSkinned)
										 : (twoSided ? PshadowMapTwoSided : PshadowMap), {"albedo"}};
		T.passes[PASS_MAIN] = {skinned ? (twoSided ? PspecGlossSkinnedTwoSided : PspecGlossSkinned)
									   : (twoSided ? PspecGlossTwoSided : PspecGloss),
							   {"albedo", "normal", "specGloss", "ao", IMAGE_SHADOW_MAP, "emissive"}};
		T.skinned = skinned;
		T.cullable = !skinned;		// the extent of a skinned mesh depends on the animation
	};
	const std::vector<std::string> waterSlots = {"normal0", "normal1"};

	addSpecGloss("CharPBR", true);
	{
		TechniqueDef &T = add("Terrain", RenderQueue::Opaque, VDtan);
		T.textureSlots = {"mask", "mainAlbedo", "mainNormal", "mainSpecGloss",
						  "detailAlbedo", "detailNormal", "detailSpecGloss", "ao", "aoHighPass"};
		T.params = {{"aoMapWeight", 0, 1, {1.0f}}, {"aoHighPassWeight", 1, 1, {0.0f}},
					{"maskBlendFactor", 3, 1, {0.5f}}, {"tilingFactor", 7, 1, {0.5f}},
					{"diffuseFactor", 8, 3, {1.0f, 1.0f, 1.0f}}, {"glossinessFactor", 11, 1, {1.0f}},
					{"specularFactor", 12, 3, {1.0f, 1.0f, 1.0f}}};
		T.passes[PASS_SHADOW] = {PshadowMap, {"mainAlbedo"}};
		std::vector<std::string> mainImages = T.textureSlots;
		mainImages.push_back(IMAGE_SHADOW_MAP);
		T.passes[PASS_MAIN] = {Pterrain, mainImages};
	}
	{
		// Transparent queue: drawn after everything else, so what is behind/under the water shows through it
		TechniqueDef &T = add("Water", RenderQueue::Transparent, VDnormUV);
		T.textureSlots = waterSlots;		// 2 normal maps (the sky it reflects: set 0)
		std::vector<std::string> mainImages = waterSlots;
		mainImages.push_back(IMAGE_SHADOW_MAP);
		T.passes[PASS_MAIN] = {Pwater, mainImages};		// receives the sun's shadow, does not cast one
		T.cullable = false;
	}
	{
		TechniqueDef &T = add("Grass", RenderQueue::Opaque, VDtan);
		T.textureSlots = {"albedo", "normal"};
		T.passes[PASS_SHADOW] = {PshadowMap, {"albedo"}};
		T.params = {{"specular", 0, 1, {0.04f}}, {"glossiness", 1, 1, {0.3f}}};		// F0 (a dielectric), glossiness
		T.passes[PASS_MAIN] = {Pgrass, {"albedo", "normal", IMAGE_SHADOW_MAP}};
		T.cullMargin = 0.2f;	// the wind moves the vertices up to 0.2 units (see surface/grass.vert)
	}
	addSpecGloss("Buildings", false);
	addSpecGloss("Props", false);
	addSpecGloss("PropsTwoSided", false, true);	// leaves, cloth, cards: both faces drawn (and lit)
	{
		TechniqueDef &T = add("Torches", RenderQueue::Opaque, VDtan);
		T.textureSlots = {"flame"};
		T.params = {
			{"luminance", 0, 1, {5000.0f}},						// p[0].x: the flame's luminance in nits
			{"coldAlbedo", 1, 3, {0.05f, 0.04f, 0.035f}},		// p[0].yzw: the head's albedo when unlit (charred)
		};
		T.passes[PASS_SHADOW] = {PshadowMap, {IMAGE_BLANK}};	// never discarded by the alpha test
		T.passes[PASS_MAIN] = {Ptorches, {"flame", IMAGE_SHADOW_MAP}};
	}
	addSpecGloss("CharPBRTwoSided", true, true);	// skinned cut-out cards seen from both sides: hair, beards, lashes
	// --------- PROBE PASS: a twin of every main-pass pipeline, created on the probes' single-sample render pass ---------
	// (a pipeline is tied to the sample count and the size of its render pass). The same shaders, layouts and states,
	// the same images: the probes see the scene exactly as the camera does
	{
		std::map<Pipeline *, Pipeline *> twin;
		const size_t n = pipelines.size();
		for(size_t k = 0; k < n; k++) {
			const PassPipeline pp = pipelines[k];		// (a copy: addPipeline grows the list)
			if(pp.pass != PASS_MAIN) continue;
			Pipeline *Q = addPipeline(PASS_PROBE, pp.VD, pp.vert, pp.frag, pp.layouts);
			Q->compareOp = pp.P->compareOp;
			Q->polyModel = pp.P->polyModel;
			Q->CM = pp.P->CM;
			Q->transp = pp.P->transp;
			Q->depthWrite = pp.P->depthWrite;
			Q->topology = pp.P->topology;
			twin[pp.P] = Q;
		}
		PskyProbe = twin[Psky];
		for(TechniqueDef *T : techniques) {
			const TechniquePass &main = T->passes[PASS_MAIN];
			if(main.pipeline != nullptr) T->passes[PASS_PROBE] = {twin[main.pipeline], main.images};
		}
	}

	// A slot left empty by a material uses a built-in texture that means "no effect" for that kind of slot:
	//   normal maps (normal, mainNormal, detailNormal, normal0, ...)  @flatNormal  the surface's own normal
	//   ambient occlusion (ao, aoHighPass)                              @white       no occlusion
	//   emission (emissive)                                             @white       the factor alone (0 by default)
	//   anything else (albedo, specGloss, mask, ...)                    @black
	for(TechniqueDef *T : techniques) {
		T->slotDefaults.clear();
		for(const std::string &slot : T->textureSlots) {
			if(slot.find("normal") != std::string::npos || slot.find("Normal") != std::string::npos) {
				T->slotDefaults.push_back("@flatNormal");
			} else if(slot.rfind("ao", 0) == 0 || slot == "emissive") {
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

void TechniqueLibrary::createPipelines(RenderPass *mainRP, RenderPass *shadowRP, RenderPass *probeRP) {
	for(auto &pp : pipelines) pp.P->create(pp.pass == PASS_SHADOW ? shadowRP : pp.pass == PASS_PROBE ? probeRP : mainRP);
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
