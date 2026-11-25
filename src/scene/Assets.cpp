#include "scene/Assets.hpp"
#include <chrono>
#include <thread>
#include <atomic>
#include <sstream>
#include <exception>

int AssetLibrary::load(BaseProject *bp, const nlohmann::json &js, const TechniqueLibrary &techniques) {
	// ---- ASSET FILES (parsed in parallel: each file is independent, and has its own parser)
	{
		struct Pending { std::string id, file; ModelType type; AssetFile *A; std::ostringstream log; std::exception_ptr error; };
		std::vector<Pending> todo;
		todo.reserve(js["assetfiles"].size());
		for(const auto &af : js["assetfiles"]) {
			std::string fmt = af["format"];
			Pending &P = todo.emplace_back();
			P.id = af["id"];
			P.file = af["file"];
			P.type = (fmt[0] == 'O') ? OBJ : ((fmt[0] == 'G') ? GLTF : MGCG);
			P.A = new AssetFile();
		}
		auto t0 = std::chrono::high_resolution_clock::now();
		std::atomic<size_t> next{0};
		unsigned nThreads = std::max(1u, std::min<unsigned>(std::thread::hardware_concurrency(), (unsigned)todo.size()));
		std::vector<std::thread> workers;
		for(unsigned t = 0; t < nThreads; t++) {
			workers.emplace_back([&]() {
				for(size_t i = next++; i < todo.size(); i = next++) {
					try { todo[i].A->init(todo[i].file, todo[i].type, todo[i].log); }
					catch(...) { todo[i].error = std::current_exception(); }
				}
			});
		}
		for(auto &w : workers) w.join();
		auto t1 = std::chrono::high_resolution_clock::now();
		// Logs and registration in file order, as if they had been loaded one after the other
		std::exception_ptr firstError = nullptr;
		for(auto &P : todo) {
			std::cout << P.log.str();
			if(P.error && !firstError) firstError = P.error;
			assetFileIds[P.id] = (int)assetFiles.size();
			assetFiles.push_back(P.A);
		}
		if(firstError) std::rethrow_exception(firstError);
		std::cout << "Asset files: " << assetFiles.size() << " parsed in "
				  << std::chrono::duration<double>(t1 - t0).count() << " s\n";
	}

	// ---- TEXTURES (decoded in parallel first: the slowest part of the loading)
	{
		std::vector<std::string> files;
		for(const auto &t : js["textures"]) files.push_back(t["texture"]);	// (the .hdr files are decoded to floats)
		auto t0 = std::chrono::high_resolution_clock::now();
		Texture::predecode(files);
		auto t1 = std::chrono::high_resolution_clock::now();
		std::cout << "Decoded " << files.size() << " texture files in "
		<< std::chrono::duration<double>(t1 - t0).count() << " s\n";
	}
	{
		// The GPU uploads are recorded in batches, without waiting for each texture (see beginUploadBatch)
		auto tu0 = std::chrono::high_resolution_clock::now();
		bp->beginUploadBatch();

		// Built-in textures, created from memory (no file). Their ids start with '@', which scene.json may not use.
		//  @black, @white   constant colors (alpha 255)
		//  @flatNormal      "no normal map": the tangent-space normal (0, 0, 1), stored as 0.5 * n + 0.5
		const std::pair<const char *, glm::u8vec4> builtins[] = {
			{"@black",      {0, 0, 0, 255}},
			{"@white",      {255, 255, 255, 255}},
			{"@flatNormal", {128, 128, 255, 255}},
		};
		Texture *T;
		for(const auto &[id, rgba] : builtins) {
			T = new Texture();
			T->initFromPixel(bp, rgba);
			textureIds[id] = (int)textures.size();
			textures.push_back(T);
		}

		for(const auto &t : js["textures"]) {
			std::string id = t["id"];
			if(!id.empty() && id[0] == '@') {
				std::cout << "Texture " << id << ": id cannot start with @ (reserved built-ins / specials)" << std::endl;
				bp->endUploadBatch();
				return 1;
			}
			std::string fmt = t["format"];
			T = new Texture();
			if(fmt[0] == 'C') T->init(bp, t["texture"]);								// color: sRGB
			else if(fmt[0] == 'D') T->init(bp, t["texture"], VK_FORMAT_R8G8B8A8_UNORM);	// data: linear
			else if(fmt[0] == 'H') T->initHDR(bp, t["texture"], true, &hdrImages[id]);		// HDR (.hdr): half float, linear
			else {
				std::cout << "Texture " << id << ": unknown format " << fmt << "\n";
				bp->endUploadBatch();
				return 1;
			}
			textureIds[id] = (int)textures.size();
			textures.push_back(T);
		}
		bp->endUploadBatch();
		std::cout << "Created and uploaded " << textures.size() << " textures in "
				<< std::chrono::duration<double>(std::chrono::high_resolution_clock::now() - tu0).count() << " s\n";
		Texture::clearDecodedCache();
		std::cout << "Textures: " << textures.size() << "\n";
	}

	// ---- MATERIALS (they need the textures)
	if(js.contains("materials")) {
		for(const auto &m : js["materials"]) {
			if(loadMaterial(m, techniques) != 0) return 1;
		}
	}
	std::cout << "Materials: " << materials.size() << "\n";

	// ---- MODELS (CPU data only: the Renderer packs them into shared GPU buffers)
	for(const auto &m : js["models"]) {
		std::string id = m["id"];
		std::string fmt = m["format"];
		std::string vdName = m["VD"];
		VertexDescriptor *VD = techniques.vertexFormat(vdName);
		if(VD == nullptr) {
			std::cout << "Model " << id << ": unknown vertex format " << vdName << "\n";
			return 1;
		}
		auto *M = new Model();
		M->createGPUBuffers = false;
		AssetFile *A = nullptr;
		if(fmt[0] == 'A') {
			A = assetFile(m["asset"]);
			if(A == nullptr) {
				std::cout << "Model " << id << ": unknown asset file " << m["asset"] << "\n";
				return 1;
			}
			M->initFromAsset(bp, VD, A, m["model"], m["meshId"], m["node"]);
		} else {
			M->init(bp, VD, m["model"], (fmt[0] == 'O') ? OBJ : ((fmt[0] == 'G') ? GLTF : MGCG));
		}
		const Material *mat = nullptr;
		if(m.contains("material")) {
			mat = material(m["material"]);
			if(mat == nullptr) {
				std::cout << "Model " << id << ": unknown material " << m["material"] << "\n";
				return 1;
			}
		}
		modelIndices[id] = (int)models.size();
		models.push_back(M);
		modelIds.push_back(id);
		modelMaterials.push_back(mat);
		modelAssets.push_back(A);
		modelNodes.push_back(m.value("node", ""));
	}
	std::cout << "Models: " << models.size() << "\n";
	return 0;
}

int AssetLibrary::loadMaterial(const nlohmann::json &m, const TechniqueLibrary &techniques) {
	Material mat;
	mat.id = m["id"];
	std::string techName = m["technique"];
	mat.technique = techniques.find(techName);
	if(mat.technique == nullptr) {
		std::cout << "Material " << mat.id << ": unknown technique " << techName << "\n";
		return 1;
	}
	const TechniqueDef &T = *mat.technique;

	// Textures: named slots, defaults for the slots left empty
	mat.textures.resize(T.textureSlots.size());
	for(size_t s = 0; s < T.textureSlots.size(); s++) {
		mat.textures[s] = textureIndex(T.slotDefaults[s]);
	}
	if(m.contains("textures")) {
		for(auto it = m["textures"].begin(); it != m["textures"].end(); ++it) {
			int slot = T.slotIndex(it.key());
			if(slot < 0) {
				std::cout << "Material " << mat.id << ": technique " << T.name << " has no texture slot '" << it.key() << "'\n";
				return 1;
			}
			int tex = textureIndex(it.value().get<std::string>());
			if(tex < 0) {
				std::cout << "Material " << mat.id << ": unknown texture " << it.value() << "\n";
				return 1;
			}
			mat.textures[slot] = tex;
		}
	}
	for(size_t s = 0; s < mat.textures.size(); s++) {
		if(mat.textures[s] < 0) {
			std::cout << "Material " << mat.id << ": no texture for slot '" << T.textureSlots[s]
					  << "' and its default '" << T.slotDefaults[s] << "' does not exist\n";
			return 1;
		}
	}

	// Parameters: defaults, then the values of the material, packed in 16 floats
	float *p = &mat.params[0].x;
	for(const auto &P : T.params) {
		for(int k = 0; k < P.size; k++) p[P.offset + k] = P.defaults[k];
	}
	if(m.contains("params")) {
		for(auto it = m["params"].begin(); it != m["params"].end(); ++it) {
			const TechniqueParam *P = T.param(it.key());
			if(P == nullptr) {
				std::cout << "Material " << mat.id << ": technique " << T.name << " has no parameter '" << it.key() << "'\n";
				return 1;
			}
			if(it.value().is_array()) {
				for(int k = 0; k < P->size && k < (int)it.value().size(); k++) p[P->offset + k] = it.value()[k];
			} else {
				p[P->offset] = it.value();
			}
		}
	}

	mat.index = (int)materials.size();
	materialIds[mat.id] = mat.index;
	materials.push_back(new Material(std::move(mat)));
	return 0;
}

const FloatImage *AssetLibrary::hdrImage(const std::string &textureId) const {
	auto it = hdrImages.find(textureId);
	return it == hdrImages.end() ? nullptr : &it->second;
}

void AssetLibrary::cleanup() {
	hdrImages.clear();
	for(auto *T : textures) { T->cleanup(); delete T; }
	for(auto *M : models) { M->cleanup(); delete M; }
	for(auto *A : assetFiles) { A->cleanup(); delete A; }
	for(auto *M : materials) delete M;
	textures.clear();
	materials.clear();
	materialIds.clear();
	models.clear();
	assetFiles.clear();
}

int AssetLibrary::modelIndex(const std::string &id) const {
	auto it = modelIndices.find(id);
	return it == modelIndices.end() ? -1 : it->second;
}

int AssetLibrary::textureIndex(const std::string &id) const {
	auto it = textureIds.find(id);
	return it == textureIds.end() ? -1 : it->second;
}
Texture* AssetLibrary::texture(const std::string &id) const {
	int idx = textureIndex(id);
	return idx!=-1 ? textures[idx] : nullptr;
}

const Material *AssetLibrary::material(const std::string &id) const {
	auto it = materialIds.find(id);
	return it == materialIds.end() ? nullptr : materials[it->second];
}

AssetFile *AssetLibrary::assetFile(const std::string &id) const {
	auto it = assetFileIds.find(id);
	return it == assetFileIds.end() ? nullptr : assetFiles[it->second];
}
