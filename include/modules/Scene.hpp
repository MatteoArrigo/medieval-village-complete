#pragma once
#include "Starter.hpp"

/*
 * SCENE - data-driven, instanced renderer
 *
 * The scene file format is unchanged, but the way the instances are rendered has been redesigned
 * for performance. The previous version had, for EVERY instance (1500+ in this project):
 *   - its own descriptor sets (3 per pass) with its own uniform buffers, for each swap-chain image;
 *   - its own copy of all the per-frame uniforms (light, camera, ...), written every frame;
 *   - a pipeline bind + vertex/index buffer bind + 3 descriptor-set binds + 1 draw call per pass.
 *
 * Now:
 *   - All the meshes sharing the same vertex format are packed in ONE device-local vertex buffer
 *     and ONE index buffer (MeshPool): a draw call just selects firstIndex / vertexOffset.
 *   - The per-frame data that is equal for everybody (camera, lights, time, ...) is in a single
 *     uniform buffer, written once per frame (set 0, binding 0).
 *   - The per-object data (world matrix, normal matrix, material factors) is stored in a storage
 *     buffer (ObjectData[], set 0, binding 1). The normal matrices are computed only when an object
 *     actually moves, not at every frame for every object.
 *   - Textures are grouped in "materials": a material is a unique combination of textures for a
 *     technique, with ONE descriptor set shared by all the instances using it (set 1).
 *   - Instances with the same material and mesh are drawn with a single instanced draw call.
 *     The vertex shader finds its object through gl_InstanceIndex -> VisibleList[] -> ObjectData[].
 *   - Every frame, the instances outside the view frustum (or outside the light frustum, for the
 *     shadow pass) are culled on the CPU, and the draw calls are recorded only for the visible ones.
 *   - Skinned characters read their joint matrices from a storage buffer (set 0, binding 3).
 *   - Objects are classified as STATIC or DYNAMIC (skinned, or whose world matrix changed at least
 *     once). recordPass() can record only one of the two groups: this allows the application to
 *     cache the shadow map of the static objects, which is the vast majority of the scene.
 */

/* Subset of the objects to record in recordPass() */
enum SceneObjects {SO_ALL, SO_STATIC, SO_DYNAMIC};

struct TechniqueInstances;

struct Instance {
	std::string *id;
	int Mid;
	int NTx;
	int Iid;
	int *Tid;

    bool usedForPhysics;

    glm::vec3 diffuseFactor;
    glm::vec3 specularFactor;

    /**
     * Factor 1 is used for
     *  - glossiness in PBR SpecularGlossiness
     *  - metallic in PBR MetallicRoughness
     *  - mask blend factor in Terrain
     * Factor 2 is used for
     *  - ambient occlusion in PBR SpecularGlossiness
     *  - roughness in PBR MetallicRoughness
     *  - tiling factor in Terrain
     * */
    float factor1;
    float factor2;

	glm::mat4 Wm;
	TechniqueInstances *TIp;
} ;

struct TextureDefs {
	bool fromInstance;
	int pos;
	VkDescriptorImageInfo info;
	/* If not null, the image info is read from this attachment when the descriptor sets are created
	 * (e.g. the shadow map): this way it stays valid also after a swap-chain re-creation */
	FrameBufferAttachment *attachment = nullptr;
} ;

struct PipelineAndTexturesDefs {
	/* Pipeline used by the technique in this pass. nullptr = the technique is not drawn in this pass */
	Pipeline *P;
	/* Textures of the material descriptor set (set 1 of the pipeline). Image bindings of the
	 * material layout with linkSize = k take texDefs[k] */
	std::vector<TextureDefs> texDefs;
} ;

struct TechniqueRef {
	std::string *id;
	std::vector<PipelineAndTexturesDefs>PT;
	int Ntextures;
	VertexDescriptor *VD;

	/* The vertex shader uses per-joint matrices from the Joints buffer (skeletal animation) */
	bool skinned = false;
	/* The instances can be frustum-culled (false for the skybox, the water, the characters, ...) */
	bool cullable = true;
	/* Extra bounding-sphere radius (in local units) for techniques whose vertex shader moves the
	 * vertices (e.g. the wind on the grass) */
	float cullMargin = 0.0f;

	void init(const char *_id, std::vector<PipelineAndTexturesDefs> _PT, int _Ntextures, VertexDescriptor * _VD);
} ;

struct VertexDescriptorRef {
	std::string *id;
	VertexDescriptor *VD;

	void init(const char *_id, VertexDescriptor * _VD);
} ;

struct TechniqueInstances {
	Instance *I;
	int InstanceCount;

	TechniqueRef *T;
} ;

/* Per-object data, as seen by the shaders (std430 layout, see shaders/common.glsl) */
struct GPUObject {
	glm::mat4 model;	// world matrix
	glm::mat4 normal;	// inverse transpose of the world matrix
	glm::vec4 f0;		// diffuseFactor.rgb, factor1
	glm::vec4 f1;		// specularFactor.rgb, factor2
	glm::ivec4 i0;		// x: first joint (skinned), y: joints count, z: user integer, w: unused
};

/* Per-joint data of the skinned instances (std430) */
struct GPUJoint {
	glm::mat4 model;
	glm::mat4 normal;
};

/* Configuration of the GPU side of the scene, provided by the application */
struct SceneGPUConfig {
	/* Layout of set 0, shared by all the pipelines. Expected bindings:
	 *  0: per-frame uniform buffer, 1: ObjectData[] storage buffer,
	 *  2: visible-instances storage buffer, 3: joints storage buffer */
	DescriptorSetLayout *globalDSL;
	size_t frameUBOSize;
	int maxJointsPerInstance;
};

class Scene {
	public:

	BaseProject *BP;

	// Models, textures and Descriptors (values assigned to the uniforms)
	// Please note that Model objects depends on the corresponding vertex structure
	// Asset files
	int AssetFileCount = 0;
	AssetFile **As;
	std::unordered_map<std::string, int> AsIds;

	// Models
	int ModelCount = 0;
	Model **M;
	std::unordered_map<std::string, int> MeshIds;

	// Textures
	int TextureCount = 0;
	Texture **T;
	std::unordered_map<std::string, int> TextureIds;

	// Instances
	int InstanceCount = 0;

	Instance **I;
	VertexDescriptorRef *VRef;
	std::unordered_map<std::string, int> InstanceIds;

    Instance **I_physics;
    int InstancePhysicsCount = 0;

	// Pipelines, DSL and Vertex Formats
	std::unordered_map<std::string, TechniqueRef *> TechniqueIds;
	int TechniqueInstanceCount = 0;
	TechniqueInstances *TI;
	std::unordered_map<std::string, VertexDescriptor *> VDIds;
	int Npasses;

	int init(BaseProject *_BP,  int _Npasses, std::vector<VertexDescriptorRef>  &VDRs, std::vector<TechniqueRef> &PRs,
			 std::string file, const SceneGPUConfig &gpuConfig);

	void pipelinesAndDescriptorSetsInit();
	void pipelinesAndDescriptorSetsCleanup();
	void localCleanup();

	/* ---- Per-frame interface ---- */
	/* Returns the joints array of a skinned instance, where the application writes the joint matrices */
	GPUJoint *getJoints(const Instance *inst);
	/* Sets how many joints of a skinned instance are valid */
	void setJointsCount(const Instance *inst, int count);
	/* Sets the generic integer passed to the shaders for an instance (ObjectData.i0.z) */
	void setUserInt(const Instance *inst, int value);
	/* Uploads the data of the frame (frame uniforms, moved objects, joints), performs the frustum
	 * culling of each pass and prepares the draw calls. viewProj[p] is the matrix used to cull pass p */
	void update(int frameIndex, const void *frameUBO, const std::vector<glm::mat4> &viewProj);
	/* Records the draw calls of a pass (to be called inside the corresponding render pass).
	 * With SO_ALL the techniques are drawn in their scene order (important for transparencies) */
	void recordPass(VkCommandBuffer commandBuffer, int passId, int frameIndex, SceneObjects which = SO_ALL);
	/* True if the set of static objects changed since the last call (an object became dynamic):
	 * anything cached from the static objects (e.g. the shadow map) must be regenerated */
	bool consumeStaticSetChanged() { bool r = staticSetChanged; staticSetChanged = false; return r; }
	/* Statistics of the last update */
	int drawCallsCount(int passId) const { return (int)drawLists[passId].size(); }
	int visibleCount(int passId) const { return visibleCounts[passId]; }

	private:
	struct MeshPool {
		VertexDescriptor *VD;
		VkBuffer vertexBuffer = VK_NULL_HANDLE, indexBuffer = VK_NULL_HANDLE;
		VkDeviceMemory vertexMemory = VK_NULL_HANDLE, indexMemory = VK_NULL_HANDLE;
	};
	struct MeshRange {
		int pool;
		uint32_t firstIndex, indexCount;
		int32_t vertexOffset;
		glm::vec3 center;	// local bounding sphere
		float radius;
	};
	struct MaterialDef {
		DescriptorSetLayout *DSL;
		std::vector<TextureDefs> defs;	// resolved (instance textures replaced by their infos)
		VkDescriptorSet set = VK_NULL_HANDLE;
	};
	struct DrawBatch {
		int mesh;
		std::vector<int> objects;	// instance ids (Iid)
	};
	struct MaterialBatch {
		int material;				// index in materials[pass], -1 if the pipeline has no material set
		std::vector<DrawBatch> draws;
	};
	struct TechniquePass {
		int technique;
		Pipeline *P;
		std::vector<MaterialBatch> materials;
	};
	struct DrawCmd {
		bool dynamic;
		Pipeline *P;
		VkDescriptorSet material;
		int pool;
		uint32_t indexCount, instanceCount, firstIndex;
		int32_t vertexOffset;
		uint32_t firstInstance;
	};
	struct FrameResources {
		HostBuffer frameUBO, objects, visible, joints;
		VkDescriptorSet globalSet = VK_NULL_HANDLE;
	};

	SceneGPUConfig cfg;
	std::vector<MeshPool> pools;
	std::vector<MeshRange> meshes;		// one per model
	std::vector<std::vector<MaterialDef>> materials;	// [pass][material]
	std::vector<std::vector<TechniquePass>> passes;		// [pass][technique, in scene order]
	std::vector<FrameResources> frames;

	std::vector<GPUObject> objects;		// [Iid]
	std::vector<glm::mat4> lastWm;		// to detect the objects that moved
	std::vector<glm::vec4> spheres;		// world bounding spheres (xyz center, w radius)
	std::vector<char> cullable;
	std::vector<char> dynamicObj;		// skinned, or moved at least once after the loading
	bool staticSetChanged = true;
	std::vector<float> cullMargins;
	std::vector<GPUJoint> joints;
	std::vector<int> jointBase;			// [Iid] -> first joint, -1 if not skinned
	std::vector<uint32_t> visibleList;
	std::vector<std::vector<DrawCmd>> drawLists;	// [pass]
	std::vector<int> visibleCounts;

	void buildMeshPools();
	void buildBatches();
	void updateObject(int iid);
};

#ifdef SCENE_IMPLEMENTATION

void TechniqueRef::init(const char *_id, std::vector<PipelineAndTexturesDefs> _PT, int _Ntextures, VertexDescriptor * _VD) {
	id = new std::string(_id);
	PT = _PT;
	Ntextures = _Ntextures;
	VD = _VD;
}

void VertexDescriptorRef::init(const char *_id, VertexDescriptor * _VD) {
	id = new std::string(_id);
	VD = _VD;
}

int Scene::init(BaseProject *_BP,  int _Npasses, std::vector<VertexDescriptorRef>  &VDRs,
		  std::vector<TechniqueRef> &PRs, std::string file, const SceneGPUConfig &gpuConfig) {
	BP = _BP;
	Npasses = _Npasses;
	cfg = gpuConfig;

	for(int i = 0; i < VDRs.size(); i++) {
		VDIds[*VDRs[i].id] = VDRs[i].VD;
	}
	for(int i = 0; i < PRs.size(); i++) {
		if(PRs[i].PT.size() != Npasses) {
			std::cout << "Scene Error: the number of pipelines for technique " << *PRs[i].id << " does not correspond to the number of passes : " << PRs[i].PT.size() << " != " << Npasses << "\n";
			exit(0);
		}
		TechniqueIds[*PRs[i].id] = &PRs[i];
	}

	// Models, textures and Descriptors (values assigned to the uniforms)
	nlohmann::json js;
	std::ifstream ifs(file);
	if (!ifs.is_open()) {
	  std::cout << "Error! Scene file >" << file << "< not found!";
	  exit(-1);
	}
		std::cout << "Parsing JSON\n";
		ifs >> js;
		ifs.close();
		std::cout << "\nScene contains " << js.size() << " definitions sections\n\n";

		// ASSET FILES
		// NOTE: the previous version loaded every GLTF file a second time just to print debug info:
		// removed, since it doubled the loading time of the biggest assets
		nlohmann::json afs = js["assetfiles"];
		AssetFileCount = afs.size();
		std::cout << "Asset Files count: " << AssetFileCount << "\n";

		As = (AssetFile **)calloc(AssetFileCount, sizeof(AssetFile *));
		for(int k = 0; k < AssetFileCount; k++) {
			AsIds[afs[k]["id"]] = k;
			std::string MT = afs[k]["format"].template get<std::string>();

			As[k] = new AssetFile();
			As[k]->init(afs[k]["file"], (MT[0] == 'O') ? OBJ : ((MT[0] == 'G') ? GLTF : MGCG));
		}

		// MODELS
		nlohmann::json ms = js["models"];
		ModelCount = ms.size();
		std::cout << "Models count: " << ModelCount << "\n";

		M = (Model **)calloc(ModelCount, sizeof(Model *));
		for(int k = 0; k < ModelCount; k++) {
			MeshIds[ms[k]["id"]] = k;
			std::string MT = ms[k]["format"].template get<std::string>();
			std::string VDN = ms[k]["VD"].template get<std::string>();
			M[k] = new Model();
			// GPU buffers are not created per model: meshes are packed in the MeshPools
			M[k]->createGPUBuffers = false;
			if(MT[0] == 'A') {
				// init from asset file
				std::string AN = ms[k]["asset"].template get<std::string>();
				int aId = AsIds[AN];
				M[k]->initFromAsset(BP, VDIds[VDN], As[aId], ms[k]["model"], ms[k]["meshId"], ms[k]["node"]);
			} else {
				M[k]->init(BP, VDIds[VDN], ms[k]["model"], (MT[0] == 'O') ? OBJ : ((MT[0] == 'G') ? GLTF : MGCG));
			}
		}

		// TEXTURES
		nlohmann::json ts = js["textures"];
		TextureCount = ts.size();
		std::cout << "Textures count: " << TextureCount << "\n";

		// Decode all the image files in parallel first (this is the slowest part of the loading)
		{
			std::vector<std::string> files;
			for(int k = 0; k < TextureCount; k++) {
				files.push_back(ts[k]["texture"].template get<std::string>());
			}
			auto t0 = std::chrono::high_resolution_clock::now();
			Texture::predecode(files);
			auto t1 = std::chrono::high_resolution_clock::now();
			std::cout << "Decoded " << files.size() << " texture files in "
					  << std::chrono::duration<double>(t1 - t0).count() << " s\n";
		}

		T = (Texture **)calloc(TextureCount, sizeof(Texture *));
		for(int k = 0; k < TextureCount; k++) {
			TextureIds[ts[k]["id"]] = k;
			std::string TT = ts[k]["format"].template get<std::string>();

			T[k] = new Texture();
			if(TT[0] == 'C') {
				T[k]->init(BP, ts[k]["texture"]);
			} else if(TT[0] == 'D') {
				T[k]->init(BP, ts[k]["texture"], VK_FORMAT_R8G8B8A8_UNORM);
			} else {
				std::cout << "FORMAT UNKNOWN: " << TT << "\n";
			}
std::cout << ts[k]["id"] << "(" << k << ") " << TT << "\n";
		}
		Texture::clearDecodedCache();

		// INSTANCES TextureCount
		nlohmann::json pis = js["instances"];
		TechniqueInstanceCount = pis.size();
std::cout << "Technique Instances count: " << TechniqueInstanceCount << "\n";
		TI = (TechniqueInstances *)calloc(TechniqueInstanceCount, sizeof(TechniqueInstances));
		InstanceCount = 0;

		for(int k = 0; k < TechniqueInstanceCount; k++) {
			std::string Pid = pis[k]["technique"].template get<std::string>();

			TI[k].T = TechniqueIds[Pid];
			nlohmann::json is = pis[k]["elements"];
			TI[k].InstanceCount = is.size();
std::cout << "Technique: " << Pid << "(" << k << "), Instances count: " << TI[k].InstanceCount << "\n";
			TI[k].I = (Instance *)calloc(TI[k].InstanceCount, sizeof(Instance));

			for(int j = 0; j < TI[k].InstanceCount; j++) {
				TI[k].I[j].id  = new std::string(is[j]["id"]);
				TI[k].I[j].Mid = MeshIds[is[j]["model"]];
				int NTextures = is[j]["texture"].size();
				if(NTextures != TI[k].T->Ntextures) {
					std::cout << "Wrong number of textures for " << is[j]["id"] << "!\n";
					exit(0);
				}
				TI[k].I[j].NTx = NTextures;
				TI[k].I[j].Tid = (int *)calloc(NTextures, sizeof(int));
				for(int h = 0; h < NTextures; h++) {
					TI[k].I[j].Tid[h] = TextureIds[is[j]["texture"][h]];
				}

                if(is[j].contains("physics") && is[j]["physics"].get<bool>()) {
                    TI[k].I[j].usedForPhysics = true;
                } else {
                    TI[k].I[j].usedForPhysics = false;
                }

                if (is[j].contains("diffuseFactor"))
                    for (int d = 0; d < 3; ++d)
                        TI[k].I[j].diffuseFactor[d] = is[j]["diffuseFactor"][d];
                else
                    TI[k].I[j].diffuseFactor = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f); // Default diffuse factor
                if (is[j].contains("specularFactor"))
                    for (int d = 0; d < 3; ++d)
                        TI[k].I[j].specularFactor[d] = is[j]["specularFactor"][d];
                else
                    TI[k].I[j].specularFactor = glm::vec3(1.0f, 1.0f, 1.0f); // Default specular factor
                if (is[j].contains("glossinessFactor"))
                    TI[k].I[j].factor1 = is[j]["glossinessFactor"];
                else if( is[j].contains("metallicFactor") )
                	TI[k].I[j].factor1 = is[j]["metallicFactor"];
                else if( is[j].contains("maskBlendFactor") )
                    TI[k].I[j].factor1 = is[j]["maskBlendFactor"];
                else
                    TI[k].I[j].factor1 = 0.5f; // Default glossiness factor
                if (is[j].contains("aoFactor"))
                    TI[k].I[j].factor2 = is[j]["aoFactor"];
				else if(is[j].contains("roughnessFactor"))
					TI[k].I[j].factor2 = is[j]["roughnessFactor"];
                else if( is[j].contains("tilingFactor") )
                    TI[k].I[j].factor2 = is[j]["tilingFactor"];
                else
                    TI[k].I[j].factor2 = 0.5f; // Default ambient occlusion factor --> half contribution of ambient occlusion

				nlohmann::json TMjson = is[j]["transform"];
				if(TMjson.is_null()) {
					bool manualPos = false;

					glm::vec3 trT = glm::vec3(0.0f);
					glm::mat4 trR = glm::mat4(1.0f);
					glm::vec3 trS = glm::vec3(1.0f);
					nlohmann::json Tr_Tjson = is[j]["translate"];
					if(!Tr_Tjson.is_null()) {
						trT.x = Tr_Tjson[0];
						trT.y = Tr_Tjson[1];
						trT.z = Tr_Tjson[2];
						manualPos = true;
					}

					nlohmann::json Tr_REjson = is[j]["eulerAngles"];
					if(!Tr_REjson.is_null()) {
						trR = glm::rotate(glm::mat4(1.0f),
										  glm::radians((float)Tr_REjson[1]),
										  glm::vec3(0.0f,1.0f,0.0f)) *
							  glm::rotate(glm::mat4(1.0f),
										  glm::radians((float)Tr_REjson[0]),
										  glm::vec3(1.0f,0.0f,0.0f)) *
							  glm::rotate(glm::mat4(1.0f),
										  glm::radians((float)Tr_REjson[2]),
										  glm::vec3(0.0f,0.0f,1.0f));
						manualPos = true;
					} else {
						nlohmann::json Tr_RQjson = is[j]["quaternion"];
						if(!Tr_RQjson.is_null()) {
							glm::quat trQ = glm::quat(Tr_RQjson[0],
													  Tr_RQjson[1],
													  Tr_RQjson[2],
													  Tr_RQjson[3]);
							trR = glm::mat4(trQ);
							manualPos = true;
						}
					}

					nlohmann::json Tr_Sjson = is[j]["scale"];
					if(!Tr_Sjson.is_null()) {
						trS.x = Tr_Sjson[0];
						trS.y = Tr_Sjson[1];
						trS.z = Tr_Sjson[2];
						manualPos = true;
					}

					if(manualPos) {
						TI[k].I[j].Wm = glm::translate(glm::mat4(1.0f), trT) *
										trR *
										glm::scale(glm::mat4(1.0f), trS);
					} else {
						TI[k].I[j].Wm = M[TI[k].I[j].Mid]->Wm;
					}
				} else {
					float TMj[16];
					for(int h = 0; h < 16; h++) {TMj[h] = TMjson[h];}
					TI[k].I[j].Wm = glm::mat4(TMj[0],TMj[4],TMj[8],TMj[12],TMj[1],TMj[5],TMj[9],TMj[13],TMj[2],TMj[6],TMj[10],TMj[14],TMj[3],TMj[7],TMj[11],TMj[15]);
				}
				TI[k].I[j].TIp = &TI[k];
				InstanceCount++;
			}
		}

std::cout << "Creating instances\n";
		I =  (Instance **)calloc(InstanceCount, sizeof(Instance *));

		int i = 0;
		for(int k = 0; k < TechniqueInstanceCount; k++) {
			for(int j = 0; j < TI[k].InstanceCount; j++) {
				I[i] = &TI[k].I[j];
				InstanceIds[*I[i]->id] = i;
				I[i]->Iid = i;

				i++;
			}
		}
std::cout << i << " instances created\n";

std::cout << "Creating physics-only instances\n";

        nlohmann::json jsonInstancesPhysics = js["instances_no_visible"];
        InstancePhysicsCount = jsonInstancesPhysics.size();
		I_physics =  (Instance **)calloc(InstancePhysicsCount, sizeof(Instance*));

        for(int j = 0; j < InstancePhysicsCount; j++) {
            I_physics[j] = (Instance*) calloc(1, sizeof(Instance));

            I_physics[j]->id = new std::string(jsonInstancesPhysics[j]["id"]);
            I_physics[j]->Mid = MeshIds[jsonInstancesPhysics[j]["model"]];
            I_physics[j]->usedForPhysics = true;

            glm::vec3 trT = glm::vec3(0.0f);
            glm::mat4 trR = glm::mat4(1.0f);
            glm::vec3 trS = glm::vec3(1.0f);
            nlohmann::json Tr_Tjson = jsonInstancesPhysics[j]["translate"];
            if(!Tr_Tjson.is_null()) {
                trT.x = Tr_Tjson[0];
                trT.y = Tr_Tjson[1];
                trT.z = Tr_Tjson[2];
            }
            nlohmann::json Tr_REjson = jsonInstancesPhysics[j]["eulerAngles"];
            if(!Tr_REjson.is_null()) {
                trR = glm::rotate(glm::mat4(1.0f),
                                  glm::radians((float)Tr_REjson[1]),
                                  glm::vec3(0.0f,1.0f,0.0f)) *
                      glm::rotate(glm::mat4(1.0f),
                                  glm::radians((float)Tr_REjson[0]),
                                  glm::vec3(1.0f,0.0f,0.0f)) *
                      glm::rotate(glm::mat4(1.0f),
                                  glm::radians((float)Tr_REjson[2]),
                                  glm::vec3(0.0f,0.0f,1.0f));
            }
            nlohmann::json Tr_Sjson = jsonInstancesPhysics[j]["scale"];
            if(!Tr_Sjson.is_null()) {
                trS.x = Tr_Sjson[0];
                trS.y = Tr_Sjson[1];
                trS.z = Tr_Sjson[2];
            }
            I_physics[j]->Wm = glm::translate(glm::mat4(1.0f), trT) *
                                 trR *
                                 glm::scale(glm::mat4(1.0f), trS);
		}
std::cout << " Physics-only instances created\n";

	buildMeshPools();
	buildBatches();
	return 0;
}

/* Packs the vertices and indices of all the models with the same vertex format in a single pair
 * of device-local buffers, and computes the local bounding sphere of each mesh */
void Scene::buildMeshPools() {
	std::unordered_map<VertexDescriptor *, int> poolOf;
	std::vector<std::vector<unsigned char>> poolVertices;
	std::vector<std::vector<uint32_t>> poolIndices;
	meshes.resize(ModelCount);

	for(int k = 0; k < ModelCount; k++) {
		Model *m = M[k];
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

/* Groups the instances of each technique by material and mesh, creates the per-object data and
 * the per-frame GPU buffers */
void Scene::buildBatches() {
	objects.resize(InstanceCount);
	lastWm.resize(InstanceCount);
	spheres.resize(InstanceCount);
	cullable.resize(InstanceCount);
	cullMargins.resize(InstanceCount);
	dynamicObj.assign(InstanceCount, 0);
	jointBase.assign(InstanceCount, -1);
	int skinnedCount = 0;

	for(int i = 0; i < InstanceCount; i++) {
		Instance *inst = I[i];
		TechniqueRef *Tr = inst->TIp->T;
		GPUObject &o = objects[i];
		o.f0 = glm::vec4(inst->diffuseFactor, inst->factor1);
		o.f1 = glm::vec4(inst->specularFactor, inst->factor2);
		o.i0 = glm::ivec4(0, 0, 0, 0);
		if(Tr->skinned) {
			jointBase[i] = skinnedCount * cfg.maxJointsPerInstance;
			o.i0.x = jointBase[i];
			skinnedCount++;
			dynamicObj[i] = 1;
		}
		cullable[i] = Tr->cullable ? 1 : 0;
		cullMargins[i] = Tr->cullMargin;
		updateObject(i);
	}
	joints.assign(std::max(1, skinnedCount * cfg.maxJointsPerInstance), GPUJoint{glm::mat4(1.0f), glm::mat4(1.0f)});

	// Materials and batches, for each pass
	materials.assign(Npasses, {});
	passes.assign(Npasses, {});
	drawLists.assign(Npasses, {});
	visibleCounts.assign(Npasses, 0);
	for(int p = 0; p < Npasses; p++) {
		std::map<std::string, int> materialIds;
		for(int k = 0; k < TechniqueInstanceCount; k++) {
			TechniqueRef *Tr = TI[k].T;
			Pipeline *P = Tr->PT[p].P;
			if(P == nullptr || TI[k].InstanceCount == 0) continue;
			bool hasMaterialSet = P->D.size() > 1;

			TechniquePass tp;
			tp.technique = k;
			tp.P = P;
			std::map<int, int> batchOfMaterial;		// material -> position in tp.materials
			std::map<std::pair<int,int>, int> drawOf;	// (material, mesh) -> position in draws

			for(int j = 0; j < TI[k].InstanceCount; j++) {
				Instance *inst = &TI[k].I[j];
				int mat = -1;
				if(hasMaterialSet) {
					// the key of a material is the technique + the instance textures it uses
					const auto &defs = Tr->PT[p].texDefs;
					std::string key = std::to_string(k);
					for(auto &d : defs) {
						key += "," + std::to_string(d.fromInstance ? inst->Tid[d.pos] : -1);
					}
					auto it = materialIds.find(key);
					if(it == materialIds.end()) {
						MaterialDef md;
						md.DSL = P->D[1];
						for(auto &d : defs) {
							TextureDefs r = d;
							if(d.fromInstance) {
								r.info = T[inst->Tid[d.pos]]->getViewAndSampler();
								r.fromInstance = false;
							}
							md.defs.push_back(r);
						}
						mat = (int)materials[p].size();
						materials[p].push_back(md);
						materialIds[key] = mat;
					} else {
						mat = it->second;
					}
				}
				auto bm = batchOfMaterial.find(mat);
				if(bm == batchOfMaterial.end()) {
					bm = batchOfMaterial.insert({mat, (int)tp.materials.size()}).first;
					tp.materials.push_back(MaterialBatch{mat, {}});
				}
				MaterialBatch &mb = tp.materials[bm->second];
				auto dk = std::make_pair(mat, inst->Mid);
				auto dd = drawOf.find(dk);
				if(dd == drawOf.end()) {
					dd = drawOf.insert({dk, (int)mb.draws.size()}).first;
					mb.draws.push_back(DrawBatch{inst->Mid, {}});
				}
				mb.draws[dd->second].objects.push_back(inst->Iid);
			}
			passes[p].push_back(tp);
		}
		size_t nDraws = 0;
		for(auto &tp : passes[p]) for(auto &mb : tp.materials) nDraws += mb.draws.size();
		std::cout << "Pass " << p << ": " << materials[p].size() << " materials, " << nDraws
				  << " instanced draw batches (was " << InstanceCount << " single draws)\n";
	}

	// Per-frame buffers (each frame in flight has its own copy, so the CPU can write the data of
	// frame N+1 while the GPU is still rendering frame N)
	visibleList.resize((size_t)InstanceCount * Npasses);
	frames.resize(MAX_FRAMES_IN_FLIGHT);
	for(auto &f : frames) {
		f.frameUBO = BP->createHostBuffer(cfg.frameUBOSize, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
		f.objects  = BP->createHostBuffer(sizeof(GPUObject) * std::max(1, InstanceCount), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		f.visible  = BP->createHostBuffer(sizeof(uint32_t) * std::max<size_t>(1, visibleList.size()), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
		f.joints   = BP->createHostBuffer(sizeof(GPUJoint) * joints.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
	}

	// Descriptor pool requirements
	int matTextures = 0;
	for(auto &mp : materials) for(auto &m : mp) for(auto &b : m.DSL->Bindings) matTextures += b.count;
	int nMaterials = 0;
	for(auto &mp : materials) nMaterials += (int)mp.size();
	BP->DPSZs.setsInPool += nMaterials + MAX_FRAMES_IN_FLIGHT;
	BP->DPSZs.texturesInPool += matTextures;
	BP->DPSZs.uniformBlocksInPool += MAX_FRAMES_IN_FLIGHT;
	BP->DPSZs.storageBlocksInPool += 3 * MAX_FRAMES_IN_FLIGHT;
}

void Scene::updateObject(int i) {
	const glm::mat4 &Wm = I[i]->Wm;
	GPUObject &o = objects[i];
	o.model = Wm;
	o.normal = glm::inverse(glm::transpose(Wm));
	lastWm[i] = Wm;

	const MeshRange &R = meshes[I[i]->Mid];
	float scale = std::max(glm::length(glm::vec3(Wm[0])), std::max(glm::length(glm::vec3(Wm[1])), glm::length(glm::vec3(Wm[2]))));
	glm::vec3 c = glm::vec3(Wm * glm::vec4(R.center, 1.0f));
	spheres[i] = glm::vec4(c, (R.radius + cullMargins[i]) * scale);
}

void Scene::pipelinesAndDescriptorSetsInit() {
	// Global (set 0) descriptor sets, one per frame in flight
	for(auto &f : frames) {
		f.globalSet = BP->allocateDescriptorSet(cfg.globalDSL, {}, {
			{f.frameUBO.buffer, 0, cfg.frameUBOSize},
			{f.objects.buffer,  0, VK_WHOLE_SIZE},
			{f.visible.buffer,  0, VK_WHOLE_SIZE},
			{f.joints.buffer,   0, VK_WHOLE_SIZE}
		});
	}
	// Material (set 1) descriptor sets
	for(auto &mp : materials) {
		for(auto &m : mp) {
			std::vector<VkDescriptorImageInfo> infos;
			for(auto &d : m.defs) {
				infos.push_back(d.attachment != nullptr ? d.attachment->getViewAndSampler() : d.info);
			}
			m.set = BP->allocateDescriptorSet(m.DSL, infos);
		}
	}
	std::cout << "Scene DS init Done\n";
}

void Scene::pipelinesAndDescriptorSetsCleanup() {
	// The descriptor sets are released together with the descriptor pool
	for(auto &f : frames) f.globalSet = VK_NULL_HANDLE;
	for(auto &mp : materials) for(auto &m : mp) m.set = VK_NULL_HANDLE;
}

void Scene::localCleanup() {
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

	// Cleanup textures
	for(int i = 0; i < TextureCount; i++) {
		T[i]->cleanup();
		delete T[i];
	}
	free(T);

	// Cleanup models
	for(int i = 0; i < ModelCount; i++) {
		M[i]->cleanup();
		delete M[i];
	}
	free(M);

	for(int i = 0; i < InstanceCount; i++) {
		delete I[i]->id;
		free(I[i]->Tid);
	}
	free(I);

	for(int i = 0; i < TechniqueInstanceCount; i++) {
		free(TI[i].I);
	}
	free(TI);
}

GPUJoint *Scene::getJoints(const Instance *inst) {
	int b = jointBase[inst->Iid];
	return b >= 0 ? &joints[b] : nullptr;
}

void Scene::setJointsCount(const Instance *inst, int count) {
	objects[inst->Iid].i0.y = std::min(count, cfg.maxJointsPerInstance);
}

void Scene::setUserInt(const Instance *inst, int value) {
	objects[inst->Iid].i0.z = value;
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

void Scene::update(int frameIndex, const void *frameUBO, const std::vector<glm::mat4> &viewProj) {
	FrameResources &f = frames[frameIndex];
	memcpy(f.frameUBO.mapped, frameUBO, cfg.frameUBOSize);

	// Recompute the data only for the objects that moved since the last frame
	for(int i = 0; i < InstanceCount; i++) {
		if(memcmp(&I[i]->Wm, &lastWm[i], sizeof(glm::mat4)) != 0) {
			updateObject(i);
			if(!dynamicObj[i]) {
				dynamicObj[i] = 1;
				staticSetChanged = true;
			}
		}
	}
	memcpy(f.objects.mapped, objects.data(), sizeof(GPUObject) * InstanceCount);
	memcpy(f.joints.mapped, joints.data(), sizeof(GPUJoint) * joints.size());

	// Frustum culling and generation of the draw calls of each pass
	uint32_t nVisible = 0;
	for(int p = 0; p < Npasses; p++) {
		glm::vec4 planes[6];
		extractFrustumPlanes(viewProj[p], planes);
		drawLists[p].clear();
		uint32_t passStart = nVisible;
		for(auto &tp : passes[p]) {
			for(auto &mb : tp.materials) {
				VkDescriptorSet matSet = mb.material >= 0 ? materials[p][mb.material].set : VK_NULL_HANDLE;
				for(auto &db : mb.draws) {
					const MeshRange &R = meshes[db.mesh];
					// two groups for each batch: static objects first, then dynamic ones
					for(int dyn = 0; dyn < 2; dyn++) {
						uint32_t first = nVisible;
						for(int iid : db.objects) {
							if(dynamicObj[iid] != dyn) continue;
							if(cullable[iid]) {
								const glm::vec4 &s = spheres[iid];
								bool inside = true;
								for(int pl = 0; pl < 6 && inside; pl++) {
									inside = glm::dot(glm::vec3(planes[pl]), glm::vec3(s)) + planes[pl].w >= -s.w;
								}
								if(!inside) continue;
							}
							visibleList[nVisible++] = (uint32_t)iid;
						}
						if(nVisible > first) {
							drawLists[p].push_back(DrawCmd{dyn == 1, tp.P, matSet, R.pool, R.indexCount, nVisible - first,
														   R.firstIndex, R.vertexOffset, first});
						}
					}
				}
			}
		}
		visibleCounts[p] = (int)(nVisible - passStart);
	}
	memcpy(f.visible.mapped, visibleList.data(), sizeof(uint32_t) * nVisible);
}

void Scene::recordPass(VkCommandBuffer commandBuffer, int passId, int frameIndex, SceneObjects which) {
	if(passId >= Npasses) {
		std::cout << "Scene Error: requested a pass too high in scene : " << passId << " >= " << Npasses << "\n";
		exit(0);
	}
	Pipeline *boundP = nullptr;
	int boundPool = -1;
	VkDescriptorSet boundMat = VK_NULL_HANDLE;
	for(const DrawCmd &c : drawLists[passId]) {
		if((which == SO_STATIC && c.dynamic) || (which == SO_DYNAMIC && !c.dynamic)) continue;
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

#endif
