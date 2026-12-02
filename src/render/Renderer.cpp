#include "render/Renderer.hpp"
#include <algorithm>

void Renderer::init(BaseProject *bp, const AssetLibrary *a, const RendererConfig &c) {
	BP = bp;
	assets = a;
	cfg = c;
}

int Renderer::addObject(int model, const Material *material, const glm::mat4 &transform) {
	const TechniqueDef *T = material->technique;
	if(assets->model(model)->VD != T->VD) {
		throw std::runtime_error("Renderer: model " + assets->modelId(model) + " has a vertex format different from the one of technique " + T->name);
	}
	ObjectInfo oi;
	oi.mesh = model;
	oi.material = material;
	oi.cullable = T->cullable;
	oi.cullMargin = T->cullMargin;
	oi.jointBase = -1;
	if(T->skinned) {
		oi.jointBase = skinnedCount * cfg.maxJointsPerObject;
		skinnedCount++;
	}
	for(int p = 0; p < RENDER_PASSES; p++) oi.textureSet[p] = -1;
	info.push_back(oi);

	GPUObject o;
	o.model = transform;
	o.normal = glm::inverse(glm::transpose(transform));
	o.i0 = glm::ivec4(oi.jointBase >= 0 ? oi.jointBase : 0, 0, -1, material->index);		// user integer: -1 = none
	objects.push_back(o);
	dynamicObj.push_back(T->skinned ? 1 : 0);	// skinned objects change every frame
	return (int)objects.size() - 1;
}

void Renderer::build() {
	buildMeshPools();
	spheres.resize(objects.size());
	for(int i = 0; i < (int)objects.size(); i++) updateBounds(i);
	jointData.assign(std::max(1, skinnedCount * cfg.maxJointsPerObject), GPUJoint{glm::mat4(1.0f), glm::mat4(1.0f)});

	// Material table: static, uploaded once into device-local memory
	std::vector<GPUMaterial> mats(std::max<size_t>(1, assets->allMaterials().size()));
	for(const Material *m : assets->allMaterials()) {
		for(int k = 0; k < 4; k++) mats[m->index].p[k] = m->params[k];
	}
	BP->createDeviceLocalBuffer(mats.data(), mats.size() * sizeof(GPUMaterial), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
								materialBuffer, materialMemory);

	buildBatches();

	// Per-frame buffers (each frame in flight has its own copy, so the CPU can write the data of
	// frame N+1 while the GPU is still rendering frame N)
	visibleList.resize(std::max<size_t>(1, objects.size() * RENDER_PASSES));
	frames.resize(MAX_FRAMES_IN_FLIGHT);
	for(auto &f : frames) {
		f.frameUBO = BP->createHostBuffer(cfg.frameUBOSize, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
		f.objects  = BP->createHostBuffer(sizeof(GPUObject) * std::max<size_t>(1, objects.size()), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		f.visible  = BP->createHostBuffer(sizeof(uint32_t) * visibleList.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		f.joints   = BP->createHostBuffer(sizeof(GPUJoint) * jointData.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
	}

	// Descriptor pool requirements
	int nSets = MAX_FRAMES_IN_FLIGHT, nTextures = 0;
	for(auto &ps : textureSets) {
		nSets += (int)ps.size();
		for(auto &ms : ps) for(auto &b : ms.DSL->Bindings) nTextures += b.count;
	}
	nTextures += (int)(cfg.skyMaps.size() + cfg.prefilteredMaps.size() + 1 + cfg.probeMaps.size()) * MAX_FRAMES_IN_FLIGHT;	// (in the global sets)
	BP->DPSZs.setsInPool += nSets;
	BP->DPSZs.texturesInPool += nTextures;
	BP->DPSZs.uniformBlocksInPool += MAX_FRAMES_IN_FLIGHT;
	BP->DPSZs.storageBlocksInPool += 4 * MAX_FRAMES_IN_FLIGHT;
}

/* Packs the vertices and indices of all the models with the same vertex format in a single pair
 * of device-local buffers, and computes the local bounding sphere of each mesh */
void Renderer::buildMeshPools() {
	std::map<VertexDescriptor *, int> poolOf;
	std::vector<std::vector<unsigned char>> poolVertices;
	std::vector<std::vector<uint32_t>> poolIndices;
	meshes.resize(assets->modelCount());

	for(int k = 0; k < assets->modelCount(); k++) {
		Model *m = assets->model(k);
		auto it = poolOf.find(m->VD);
		int p;
		if(it == poolOf.end()) {
			p = (int)pools.size();
			poolOf[m->VD] = p;
			pools.push_back(MeshPool{m->VD});
			poolVertices.emplace_back();
			poolIndices.emplace_back();
		} else {
			p = it->second;
		}
		uint32_t stride = m->VD->Bindings[0].stride;
		MeshRange &R = meshes[k];
		R.pool = p;
		R.vertexOffset = (int32_t)(poolVertices[p].size() / stride);
		R.firstIndex = (uint32_t)poolIndices[p].size();
		R.indexCount = (uint32_t)m->indices.size();
		poolVertices[p].insert(poolVertices[p].end(), m->vertices.begin(), m->vertices.end());
		poolIndices[p].insert(poolIndices[p].end(), m->indices.begin(), m->indices.end());

		// local bounding sphere (from the axis-aligned bounding box)
		glm::vec3 bmin(1e30f), bmax(-1e30f);
		size_t nv = m->vertices.size() / stride;
		if(m->VD->Position.hasIt && nv > 0) {
			for(size_t v = 0; v < nv; v++) {
				glm::vec3 pos;
				memcpy(&pos, &m->vertices[v * stride + m->VD->Position.offset], sizeof(glm::vec3));
				bmin = glm::min(bmin, pos);
				bmax = glm::max(bmax, pos);
			}
			R.center = (bmin + bmax) * 0.5f;
			R.radius = glm::length(bmax - bmin) * 0.5f;
		} else {
			R.center = glm::vec3(0.0f);
			R.radius = 1e30f;	// unknown extent: never culled
		}
	}

	size_t totV = 0, totI = 0;
	for(int p = 0; p < (int)pools.size(); p++) {
		BP->createDeviceLocalBuffer(poolVertices[p].data(), poolVertices[p].size(),
									VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, pools[p].vertexBuffer, pools[p].vertexMemory);
		BP->createDeviceLocalBuffer(poolIndices[p].data(), poolIndices[p].size() * sizeof(uint32_t),
									VK_BUFFER_USAGE_INDEX_BUFFER_BIT, pools[p].indexBuffer, pools[p].indexMemory);
		totV += poolVertices[p].size();
		totI += poolIndices[p].size() * sizeof(uint32_t);
	}
	std::cout << "Mesh pools: " << pools.size() << ", vertex data " << totV / (1024 * 1024)
			  << " MB, index data " << totI / (1024 * 1024) << " MB (device local)\n";
}

/* The texture set (set 1) a material uses in a pass: index in textureSets[pass], created if needed.
 * Materials whose images are the same in that pass share it (e.g. in the shadow pass only the albedo is
 * used, so many materials share one set), even when their numeric parameters differ. */
int Renderer::textureSetFor(int pass, const Material *material) {
	const TechniqueDef *T = material->technique;
	const TechniquePass &tp = T->passes[pass];
	if(tp.pipeline == nullptr || tp.pipeline->D.size() < 2) return -1;
	TextureSet ms;
	ms.DSL = tp.pipeline->D[1];
	for(const std::string &img : tp.images) {
		if(img == IMAGE_BLANK) {
			ms.textures.push_back(-1);
		} else if(img == IMAGE_SHADOW_MAP) {
			ms.textures.push_back(-2);
		} else {
			int slot = T->slotIndex(img);
			if(slot < 0) throw std::runtime_error("Technique " + T->name + ": unknown image " + img);
			ms.textures.push_back(material->textures[slot]);
		}
	}
	auto &sets = textureSets[pass];
	for(int i = 0; i < (int)sets.size(); i++) {
		if(sets[i].DSL == ms.DSL && sets[i].textures == ms.textures) return i;
	}
	sets.push_back(ms);
	return (int)sets.size() - 1;
}

void Renderer::buildBatches() {
	textureSets.assign(RENDER_PASSES, {});
	batches.assign(RENDER_PASSES, {});
	transparentObjects.assign(RENDER_PASSES, {});
	drawLists.assign(RENDER_PASSES, {});

	// Techniques in drawing order: render queue first, then their order in the library
	std::vector<const TechniqueDef *> order;
	for(const Material *m : assets->allMaterials()) {
		if(std::find(order.begin(), order.end(), m->technique) == order.end()) order.push_back(m->technique);
	}
	std::sort(order.begin(), order.end(), [](const TechniqueDef *a, const TechniqueDef *b) {
		return a->queue != b->queue ? a->queue < b->queue : a->order < b->order;
	});

	for(int p = 0; p < RENDER_PASSES; p++) {
		for(const TechniqueDef *T : order) {
			Pipeline *P = T->passes[p].pipeline;
			if(P == nullptr) continue;
			TechniqueBatch tb{T, P, {}};
			std::map<int, int> setPos;						// texture set -> position in tb.sets
			std::map<std::pair<int, int>, int> drawPos;		// (texture set, mesh) -> position in draws
			for(int i = 0; i < (int)objects.size(); i++) {
				if(info[i].material->technique != T) continue;
				int ms = textureSetFor(p, info[i].material);
				info[i].textureSet[p] = ms;
				if(T->queue == RenderQueue::Transparent) {
					transparentObjects[p].push_back(i);
					continue;
				}
				auto sp = setPos.find(ms);
				if(sp == setPos.end()) {
					sp = setPos.insert({ms, (int)tb.sets.size()}).first;
					tb.sets.push_back(SetBatch{ms, {}});
				}
				SetBatch &sb = tb.sets[sp->second];
				auto key = std::make_pair(ms, info[i].mesh);
				auto dp = drawPos.find(key);
				if(dp == drawPos.end()) {
					dp = drawPos.insert({key, (int)sb.draws.size()}).first;
					sb.draws.push_back(DrawBatch{info[i].mesh, {}});
				}
				sb.draws[dp->second].objects.push_back(i);
			}
			if(!tb.sets.empty()) batches[p].push_back(tb);
		}
		size_t nDraws = 0;
		for(auto &tb : batches[p]) for(auto &sb : tb.sets) nDraws += sb.draws.size();
		std::cout << "Pass " << p << ": " << textureSets[p].size() << " texture sets, " << nDraws
				  << " instanced draw batches, " << transparentObjects[p].size() << " transparent objects\n";
	}
}

void Renderer::updateBounds(int i) {
	const glm::mat4 &Wm = objects[i].model;
	const MeshRange &R = meshes[info[i].mesh];
	float scale = std::max(glm::length(glm::vec3(Wm[0])), std::max(glm::length(glm::vec3(Wm[1])), glm::length(glm::vec3(Wm[2]))));
	glm::vec3 c = glm::vec3(Wm * glm::vec4(R.center, 1.0f));
	spheres[i] = glm::vec4(c, (R.radius + info[i].cullMargin) * scale);
}

void Renderer::pipelinesAndDescriptorSetsInit() {
	std::vector<VkDescriptorImageInfo> skies;
	for(Texture *T : cfg.skyMaps) skies.push_back(T->getViewAndSampler());
	skies.insert(skies.end(), cfg.prefilteredMaps.begin(), cfg.prefilteredMaps.end());
	skies.push_back(cfg.dfgLut);
	skies.insert(skies.end(), cfg.probeMaps.begin(), cfg.probeMaps.end());
	for(auto &f : frames) {
		f.globalSet = BP->allocateDescriptorSet(cfg.globalDSL, skies, {
			{.buffer = f.frameUBO.buffer, .offset = 0, .range = cfg.frameUBOSize},
			{.buffer = f.objects.buffer,  .offset = 0, .range = VK_WHOLE_SIZE},
			{.buffer = f.visible.buffer,  .offset = 0, .range = VK_WHOLE_SIZE},
			{.buffer = f.joints.buffer,   .offset = 0, .range = VK_WHOLE_SIZE},
			{.buffer = materialBuffer,    .offset = 0, .range = VK_WHOLE_SIZE}
		});
	}
	for(auto &ps : textureSets) {
		for(auto &ms : ps) {
			std::vector<VkDescriptorImageInfo> infos;
			for(int t : ms.textures) {
				infos.push_back(t == -1 ? cfg.blankTexture->getViewAndSampler() :
								t == -2 ? cfg.shadowMap->getViewAndSampler() :
										  assets->texture(t)->getViewAndSampler());
			}
			ms.set = BP->allocateDescriptorSet(ms.DSL, infos);
		}
	}
}

void Renderer::pipelinesAndDescriptorSetsCleanup() {
	// The descriptor sets are released together with the descriptor pool
	for(auto &f : frames) f.globalSet = VK_NULL_HANDLE;
	for(auto &ps : textureSets) for(auto &ms : ps) ms.set = VK_NULL_HANDLE;
}

void Renderer::cleanup() {
	VkDevice device = BP->getDevice();
	for(auto &f : frames) {
		BP->destroyHostBuffer(f.frameUBO);
		BP->destroyHostBuffer(f.objects);
		BP->destroyHostBuffer(f.visible);
		BP->destroyHostBuffer(f.joints);
	}
	for(auto &p : pools) {
		vkDestroyBuffer(device, p.vertexBuffer, nullptr);
		vkFreeMemory(device, p.vertexMemory, nullptr);
		vkDestroyBuffer(device, p.indexBuffer, nullptr);
		vkFreeMemory(device, p.indexMemory, nullptr);
	}
	vkDestroyBuffer(device, materialBuffer, nullptr);
	vkFreeMemory(device, materialMemory, nullptr);
}

void Renderer::setTransform(int i, const glm::mat4 &transform) {
	if(memcmp(&objects[i].model, &transform, sizeof(glm::mat4)) == 0) return;
	objects[i].model = transform;
	objects[i].normal = glm::inverse(glm::transpose(transform));
	updateBounds(i);
	if(!dynamicObj[i]) {
		dynamicObj[i] = 1;
		staticSetChanged = true;
	}
}

void Renderer::setMaterial(int material, const float *params) {
	BP->updateDeviceLocalBuffer(params, sizeof(GPUMaterial), sizeof(GPUMaterial) * material, materialBuffer);
}

GPUJoint *Renderer::joints(int i) {
	return info[i].jointBase >= 0 ? &jointData[info[i].jointBase] : nullptr;
}

void Renderer::setJointsCount(int i, int count) {
	objects[i].i0.y = std::min(count, cfg.maxJointsPerObject);
}

void Renderer::setUserInt(int i, int value) {
	objects[i].i0.z = value;
}

static void extractFrustumPlanes(const glm::mat4 &m, glm::vec4 planes[6]) {
	// Rows of the (column-major) matrix
	glm::vec4 r0(m[0][0], m[1][0], m[2][0], m[3][0]);
	glm::vec4 r1(m[0][1], m[1][1], m[2][1], m[3][1]);
	glm::vec4 r2(m[0][2], m[1][2], m[2][2], m[3][2]);
	glm::vec4 r3(m[0][3], m[1][3], m[2][3], m[3][3]);
	planes[0] = r3 + r0;	// left
	planes[1] = r3 - r0;	// right
	planes[2] = r3 + r1;	// bottom / top
	planes[3] = r3 - r1;
	planes[4] = r2;			// near (Vulkan clip space: 0 <= z <= w)
	planes[5] = r3 - r2;	// far
	for(int i = 0; i < 6; i++) {
		float l = glm::length(glm::vec3(planes[i]));
		if(l > 0.0f) planes[i] /= l;
	}
}

bool Renderer::visible(int i, const glm::vec4 planes[6]) const {
	if(!info[i].cullable) return true;
	const glm::vec4 &s = spheres[i];
	for(int pl = 0; pl < 6; pl++) {
		if(glm::dot(glm::vec3(planes[pl]), glm::vec3(s)) + planes[pl].w < -s.w) return false;
	}
	return true;
}

void Renderer::update(int frameIndex, const void *frameUBO, const glm::mat4 viewProj[RENDER_PASSES], const glm::vec3 &cameraPos,
					  bool probePass) {
	FrameResources &f = frames[frameIndex];
	memcpy(f.frameUBO.mapped, frameUBO, cfg.frameUBOSize);
	memcpy(f.objects.mapped, objects.data(), sizeof(GPUObject) * objects.size());
	memcpy(f.joints.mapped, jointData.data(), sizeof(GPUJoint) * jointData.size());

	uint32_t nVisible = 0;
	for(int p = 0; p < RENDER_PASSES; p++) {
		const uint32_t passStart = nVisible;
		glm::vec4 planes[6];
		drawLists[p].clear();
		if(p == PASS_PROBE && !probePass) {
			visibleCounts[p] = 0;
			continue;
		}
		extractFrustumPlanes(viewProj[p], planes);

		// Opaque queue: one instanced draw per (texture set, mesh) group of visible objects
		for(auto &tb : batches[p]) {
			for(auto &sb : tb.sets) {
				VkDescriptorSet texSet = sb.textureSet >= 0 ? textureSets[p][sb.textureSet].set : VK_NULL_HANDLE;
				for(auto &db : sb.draws) {
					const MeshRange &R = meshes[db.mesh];
					// two groups for each batch: static objects first, then dynamic ones
					for(int dyn = 0; dyn < 2; dyn++) {
						uint32_t first = nVisible;
						for(int i : db.objects) {
							if(dynamicObj[i] != dyn || !visible(i, planes)) continue;
							visibleList[nVisible++] = (uint32_t)i;
						}
						if(nVisible > first) {
							drawLists[p].push_back(DrawCmd{dyn == 1, tb.P, texSet, R.pool, R.indexCount, nVisible - first,
														   R.firstIndex, R.vertexOffset, first});
						}
					}
				}
			}
		}

		// (the sky is drawn here, between the opaque and the transparent objects: recordPass)
		skyDrawIndex[p] = drawLists[p].size();

		// Transparent queue: visible objects sorted back to front, one draw each
		std::vector<std::pair<float, int>> sorted;
		for(int i : transparentObjects[p]) {
			if(visible(i, planes)) sorted.push_back({glm::distance(glm::vec3(spheres[i]), cameraPos), i});
		}
		std::sort(sorted.begin(), sorted.end(), [](auto &a, auto &b) { return a.first > b.first; });
		for(auto &[d, i] : sorted) {
			const MeshRange &R = meshes[info[i].mesh];
			const TechniqueDef *T = info[i].material->technique;
			int ms = info[i].textureSet[p];
			visibleList[nVisible] = (uint32_t)i;
			drawLists[p].push_back(DrawCmd{dynamicObj[i] == 1, T->passes[p].pipeline,
										   ms >= 0 ? textureSets[p][ms].set : VK_NULL_HANDLE,
										   R.pool, R.indexCount, 1, R.firstIndex, R.vertexOffset, nVisible});
			nVisible++;
		}
		visibleCounts[p] = (int)(nVisible - passStart);
	}
	memcpy(f.visible.mapped, visibleList.data(), sizeof(uint32_t) * nVisible);
}

void Renderer::recordPass(VkCommandBuffer commandBuffer, int passId, int frameIndex, ObjectSet which) {
	Pipeline *boundP = nullptr;
	int boundPool = -1;
	VkDescriptorSet boundMat = VK_NULL_HANDLE;
	Pipeline *sky = passId == PASS_MAIN ? cfg.skyPipeline : passId == PASS_PROBE ? cfg.skyProbePipeline : nullptr;
	const bool drawSky = which == ObjectSet::All && sky != nullptr;
	const std::vector<DrawCmd> &list = drawLists[passId];
	for(size_t k = 0; k <= list.size(); k++) {
		if(drawSky && k == skyDrawIndex[passId]) {
			// The sky: a fullscreen triangle at depth 1, filling the pixels the opaque objects left empty
			sky->bind(commandBuffer);
			vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, sky->pipelineLayout,
									0, 1, &frames[frameIndex].globalSet, 0, nullptr);
			vkCmdDraw(commandBuffer, 3, 1, 0, 0);
			boundP = sky;
			boundMat = VK_NULL_HANDLE;
		}
		if(k == list.size()) break;
		const DrawCmd &c = list[k];
		if((which == ObjectSet::Static && c.dynamic) || (which == ObjectSet::Dynamic && !c.dynamic)) continue;
		if(c.P != boundP) {
			c.P->bind(commandBuffer);
			vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, c.P->pipelineLayout,
									0, 1, &frames[frameIndex].globalSet, 0, nullptr);
			boundP = c.P;
			boundMat = VK_NULL_HANDLE;
		}
		if(c.pool != boundPool) {
			VkDeviceSize offset = 0;
			vkCmdBindVertexBuffers(commandBuffer, 0, 1, &pools[c.pool].vertexBuffer, &offset);
			vkCmdBindIndexBuffer(commandBuffer, pools[c.pool].indexBuffer, 0, VK_INDEX_TYPE_UINT32);
			boundPool = c.pool;
		}
		if(c.material != VK_NULL_HANDLE && c.material != boundMat) {
			vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, c.P->pipelineLayout,
									1, 1, &c.material, 0, nullptr);
			boundMat = c.material;
		}
		vkCmdDrawIndexed(commandBuffer, c.indexCount, c.instanceCount, c.firstIndex, c.vertexOffset, c.firstInstance);
	}
}
