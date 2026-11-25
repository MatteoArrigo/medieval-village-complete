#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include <json.hpp>
#include "modules/Starter.hpp"
#include "render/TechniqueLibrary.hpp"

/*
 * ASSETS: the resources the scene is made of, loaded from scene.json and referenced by id.
 *
 *   assetfiles  big GLTF/OBJ files, each containing many meshes (and the animations of the characters)
 *   models      one mesh each (a primitive of a GLTF mesh, or a whole OBJ/GLTF file), with a vertex
 *               format and an optional default material
 *   textures    images, loaded as sRGB (color, "C") or linear (data, "D")
 *   materials   a technique + the textures of its named slots + its named parameters
 *
 * The entities of the scene (see World.hpp) reference models and materials by id.
 */

/* A material: HOW a surface looks. Its technique decides the shaders; the rest is the technique's input. */
struct Material {
	std::string id;
	const TechniqueDef *technique = nullptr;
	std::vector<int> textures;		// texture index for each slot of the technique (technique->textureSlots)
	glm::vec4 params[4] = {};		// packed parameters (see TechniqueParam and MaterialData in lib/common.glsl)
	int index = -1;					// position in AssetLibrary::allMaterials(), = index in the GPU material table
};

class AssetLibrary {
public:
	/** Loads assetfiles, models, textures and materials. Returns 0 on success. */
	int load(BaseProject *bp, const nlohmann::json &scene, const TechniqueLibrary &techniques);
	void cleanup();

	// Models
	int modelCount() const { return (int)models.size(); }
	int modelIndex(const std::string &id) const;			// -1 if unknown
	Model *model(int i) const { return models[i]; }
	const std::string &modelId(int i) const { return modelIds[i]; }
	const Material *modelMaterial(int i) const { return modelMaterials[i]; }	// default material (may be null)
	AssetFile *modelAssetFile(int i) const { return modelAssets[i]; }		// asset file of an ASSET model (else null)
	const std::string &modelNode(int i) const { return modelNodes[i]; }		// its "node" ("" if none)

	// Textures
	int textureIndex(const std::string &id) const;			// -1 if unknown
	Texture *texture(int i) const { return textures[i]; }
	Texture *texture(const std::string &id) const;
	/** The float pixels of an HDR texture (format "H"), kept after the loading for the CPU code that needs them
	 *  (the sky calibration) until releaseHDRImages(); nullptr if unknown, not HDR or released */
	const FloatImage *hdrImage(const std::string &textureId) const;
	void releaseHDRImages() { hdrImages.clear(); }

	// Materials
	const Material *material(const std::string &id) const;	// nullptr if unknown
	const std::vector<Material *> &allMaterials() const { return materials; }

	// Asset files (used also by the character animations)
	AssetFile *assetFile(const std::string &id) const;		// nullptr if unknown

private:
	std::vector<AssetFile *> assetFiles;
	std::unordered_map<std::string, int> assetFileIds;
	std::vector<Model *> models;
	std::vector<std::string> modelIds;
	std::vector<const Material *> modelMaterials;
	std::vector<AssetFile *> modelAssets;
	std::vector<std::string> modelNodes;
	std::unordered_map<std::string, int> modelIndices;
	std::vector<Texture *> textures;
	std::unordered_map<std::string, int> textureIds;
	std::unordered_map<std::string, FloatImage> hdrImages;		// by texture id
	std::vector<Material *> materials;
	std::unordered_map<std::string, int> materialIds;

	int loadMaterial(const nlohmann::json &m, const TechniqueLibrary &techniques);
};
