// This has been adapted from the Vulkan tutorial
#include <json.hpp>

#include "modules/Starter.hpp"
#include "modules/Scene.hpp"
#include "modules/Animations.hpp"
#include "render/FrameData.hpp"
#include "render/SceneTechniques.hpp"
#include "render/ShadowRenderer.hpp"
#include "Hud.hpp"
#include "AnimatedProps.hpp"
#include "character/char_manager.hpp"
#include "character/character.hpp"
#include "PhysicsManager.hpp"
#include "Player.hpp"
#include "Utils.hpp"
#include "sun_light.hpp"
#include "InteractionsManager.hpp"
#include "ViewControls.hpp"

/** If true, gravity and inertia are disabled
 And vertical movement (along y, thus actual fly) is enabled.
 */
const bool FLY_MODE = false;
const std::string SCENE_FILEPATH = "assets/scene.json";

/** Sample-rate shading (fragment shader executed for every MSAA sample instead of once per pixel)
 * for the alpha-tested vegetation. It was enabled for every pipeline before, multiplying by 4 the
 * cost of all the fragment shaders.
 * With the WSL Dozen (Vulkan on D3D12) driver it produces exactly the same image (measured: zero
 * different pixels) while costing ~1 ms of GPU time per frame, hence it is disabled.
 * With a native driver it can smooth the edges of the grass blades: set it to true there if wanted. */
const bool SAMPLE_SHADING_VEGETATION = false;

/*
 * Structure of the application:
 *  - SceneTechniques:  layouts, vertex formats, pipelines and techniques (HOW things are drawn)
 *  - Scene:            the content of scene.json on the GPU, culling and instanced drawing (WHAT is drawn)
 *  - ShadowRenderer:   the shadow map of the sun, with the cached static shadows
 *  - Hud:              all the text on screen
 *  - game logic:       physics, player, camera, characters, interactions, animated props
 * This class creates them in the right order and runs the frame:
 *  updateUniformBuffer() (game logic + frame data) and then recordCommandBuffer() (GPU commands).
 */
class CGProject : public BaseProject {
	protected:

	// --- RENDERING ---
	SceneTechniques techniques;		// pipelines and techniques of the scene
	Scene SC;						// models, textures, instances
	ShadowRenderer shadows;			// pass 0: shadow map
	RenderPass RP;					// pass 1: main pass (scene + text)
	Hud hud;						// text on screen
    Texture Tvoid;					// Blank texture
    FrameUBO frameUbo{};			// data of the frame, shared by all the shaders

	// --- GAME LOGIC ---
	PhysicsManager physicsMgr;					// Physics manager
    ViewControls* viewControls;					// Camera and view controls
    SunLightManager sunLightManager;			// Sunlight manager
	CharManager charManager;					// Character manager for animations
	Player* player;								// Player manger
    InteractionsManager interactionsManager;	// Interactions manager
    InteractableState interactableState;		// State of the interactions
	AnimatedProps* animatedProps;				// Animated props manager

	float ar;					// Aspect ratio

    /** Debug vector present in DSL for shadow map. Basic version is vec4(0,0,0,0)
     * if debugLightView.x == 1.0, the terrain and buildings render only white if lit and black if in shadow
     * if debugLightView.x == 2.0, the terrain and buildings show only the point lights illumination
     */
    glm::vec4 debugLightView = glm::vec4(0.0);

    // Here you set the main application parameters
	void setWindowParameters() {
		// window size, title
		windowWidth = 1500;
		windowHeight = 1000;
		windowTitle = "CGProject - Medieval Village Sim";
    	windowResizable = GLFW_FALSE;

		// Initial aspect ratio
		ar = (float)windowWidth / (float)windowHeight;
	}

	// What to do when the window changes size
	void onWindowResize(int w, int h) {
		std::cout << "Window resized to: " << w << " x " << h << "\n";
        ar = (float)w / (float)h;
		// Update Render Pass
		RP.width = w;
		RP.height = h;
        // Note: the shadow render pass has fixed square resolution, doesn't need to be resized
		hud.resize(w, h);
	}

	void localInit() {
        Tvoid.init(this, "assets/textures/void.png", VK_FORMAT_R8G8B8A8_SRGB, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);

        // --------- RENDER PASSES ---------
        shadows.init(this);
		/* Main pass: default options of starter.hpp (color with MSAA + depth, resolved on the swap chain) */
        RP.init(this);
		RP.properties[0].clearValue = {0.5f,0.5f,0.5f,1.0f};	// Grey as default clear value

        // --------- PIPELINES AND TECHNIQUES ---------
        techniques.init(this, sunLightManager.getNumLights(), shadows.shadowMap(), Tvoid, SAMPLE_SHADING_VEGETATION);

        // --------- SCENE ---------
        std::cout << "\nLoading the scene\n\n";
		if(SC.init(this, 2, techniques.vertexDescriptors(), techniques.techniques(), SCENE_FILEPATH,
				   {techniques.globalLayout(), sizeof(FrameUBO), MAX_JOINTS}) != 0) {
			std::cout << "ERROR LOADING THE SCENE\n";
			exit(0);
		}

		// Characters and animations initialization
		if (charManager.init(SCENE_FILEPATH, SC) != 0) {
			std::cout << "ERROR LOADING CHARACTERs\n";
			exit(0);
		}

        if (interactionsManager.init(SCENE_FILEPATH) != 0) {
			std::cout << "ERROR LOADING INTERACTION POINTS\n";
			exit(0);
		}
        std::cout << "Scanned " << interactionsManager.getAllInteractions().size() << " interactable points\n";

		// Text on screen (drawn inside the main render pass)
		hud.init(this, windowWidth, windowHeight, &RP);

		// --------- PHYSICS AND PLAYER ---------
		if(!physicsMgr.initialize(FLY_MODE)) {
			exit(0);
		}
		/*
		 * TODO: PhysicsMgr.addPlayerFromModel() creates a player object based on a model reference. The problem is that, at the current state of
		 * this project, getShapeFromModel() is not able to correctly extract a collision shape from the player model we are using.
		 * That method should be re-implemented to better support different model types.
		 */
		physicsMgr.addCapsulePlayer();
		// Add static meshes to the PhysicsManager for collision detection
		physicsMgr.addStaticMeshes(SC.M, SC.I, SC.InstanceCount);
		// NOTE: the first character in scene.json is supposed to be the player character
		player = new Player(charManager.getCharacters()[0], &physicsMgr);

		// --------- TORCHES, ANIMATED PROPS, CAMERA ---------
		initPointLights();
		animatedProps = new AnimatedProps(&interactionsManager, &interactableState, &SC);
        viewControls = new ViewControls(FLY_MODE, window, ar, physicsMgr, sunLightManager);

        // Optional start-up configuration (useful for benchmarks and screenshots)
		if(getenv("CG_SUN")) for(int i = atoi(getenv("CG_SUN")); i > 0; i--) sunLightManager.nextLight(interactableState);
		if(getenv("CG_VIEW")) for(int i = atoi(getenv("CG_VIEW")); i > 0; i--) viewControls->nextViewMode();
	}

	/* One point light for each torch interaction point; each torch pin selects the color of its light */
	void initPointLights() {
        int nPointLights = 0;
        for (const auto& interaction : interactionsManager.getAllInteractions()) {
            if (interaction.id.find("torch_fire") != std::string::npos) {
                interactableState.torchesOn.push_back(false);
                if (nPointLights >= MAX_POINT_LIGHTS) {
                    std::cout << "ERROR: Too many point lights in the scene.\n";
                    std::exit(-1);
                }
                frameUbo.pointLightPositions[nPointLights] = glm::vec4(interaction.position, 1.0f);
                frameUbo.pointLightColors[nPointLights] = glm::vec4(0,0,0,1);
                std::cout << "PointLight " << nPointLights << ": (" << interaction.position.x << ", "
                		  << interaction.position.y << ", " << interaction.position.z << ")\n";
                nPointLights++;
            }
        }
        frameUbo.iparams.y = nPointLights;

        // The index of the light of each torch is passed to the shader per object (expects ids "...#")
        for (int k = 0; k < SC.TechniqueInstanceCount; k++) {
            if (*SC.TI[k].T->id != "Torches") continue;
            for (int j = 0; j < SC.TI[k].InstanceCount; j++) {
                const std::string &torchId = *SC.TI[k].I[j].id;
                SC.setUserInt(&SC.TI[k].I[j], std::stoi(torchId.substr(torchId.find_last_of('.') + 1)));
            }
        }
	}

	// Here you create your pipelines and Descriptor Sets!
	void pipelinesAndDescriptorSetsInit() {
        std::cout << "Creating render passes, pipelines and descriptor sets\n";
        // The shadow map must exist before the descriptor sets that sample it are created
        shadows.create();
        RP.create();
        techniques.createPipelines(&RP, shadows.renderPass());
		SC.pipelinesAndDescriptorSetsInit();
		hud.pipelinesAndDescriptorSetsInit();
        std::cout << "pipelinesAndDescriptorSetsInit done\n";
    }

	void pipelinesAndDescriptorSetsCleanup() {
		techniques.cleanupPipelines();
		shadows.cleanup();
        RP.cleanup();
		SC.pipelinesAndDescriptorSetsCleanup();
		hud.pipelinesAndDescriptorSetsCleanup();
	}

	void localCleanup() {
		Tvoid.cleanup();
		charManager.cleanup();
		techniques.destroy();
		shadows.destroy();
		RP.destroy();
		SC.localCleanup();
		hud.localCleanup();
	}

	/* Records the GPU commands of the frame: shadow map, then scene and text in the main pass.
	 * Only the visible objects are drawn, with one instanced draw call per group of objects
	 * sharing the same mesh and material (prepared by SC.update()). */
	void recordCommandBuffer(VkCommandBuffer commandBuffer, uint32_t currentImage) {
        gpuTimestamp(commandBuffer, 0);		// (GPU profiling, active only with CG_PROFILE=1)
        shadows.record(commandBuffer, currentImage, (int)currentFrame, SC);
        gpuTimestamp(commandBuffer, 1);		// section 1: shadow map

		RP.begin(commandBuffer, currentImage);
		SC.recordPass(commandBuffer, 1, (int)currentFrame);
		hud.draw(commandBuffer, (int)currentFrame);
        RP.end(commandBuffer);
        gpuTimestamp(commandBuffer, 2);		// section 2: main pass
	}

	/* Game logic and data of the frame (called every frame, before recordCommandBuffer) */
	void updateUniformBuffer(uint32_t currentImage) {
		glm::vec3 playerPos = physicsMgr.getPlayerPosition();
        interactionsManager.updateNearInteractable(playerPos);
		handleKeys(playerPos);

		// when a player walks away from a character he interacted with, it stops the interaction
		if (lastCharInteracted != nullptr && glm::distance(lastCharInteracted->getPosition(), playerPos) > charManager.getMaxDistance()) {
			lastCharInteracted->setIdle();
			lastCharInteracted = nullptr;
			hud.hideDialogue();
		}

		// moves the view
		float deltaT = GameLogic();
		player->handleKeyActions(window, deltaT);

        // ----- FRAME UNIFORMS -----
        const float time = static_cast<float>(appTime());
        const glm::mat4 &viewPrj = viewControls->getViewPrj();
        const glm::mat4 &lightVP = sunLightManager.getLightVP();
        frameUbo.viewProj = viewPrj;
        frameUbo.lightVP = lightVP;
        frameUbo.skyMVP = viewPrj * glm::translate(glm::mat4(1), viewControls->getCameraPos()) * glm::scale(glm::mat4(1), glm::vec3(100.0f));
        frameUbo.lightDir = glm::vec4(sunLightManager.getDirection(), 0.0f);
        frameUbo.lightColor = sunLightManager.getColor();
        frameUbo.eyePos = glm::vec4(viewControls->getCameraPos(), 1.0f);
        frameUbo.debug = debugLightView;
        frameUbo.params = glm::vec4(time, 0.0f, 0.0f, 0.0f);
        frameUbo.iparams.x = sunLightManager.getIndex();
        for(int i = 0; i < frameUbo.iparams.y; i++) {
            frameUbo.pointLightColors[i] = interactableState.torchesOn[i] ?
            		// red							  black
                    glm::vec4(5 + 0.1*std::sin(time*1.5f+i),0.4 + 0.15*std::cos(time*0.8f+i),0.3,1) :
					glm::vec4(0,0,0,1);
        }

		// ----- CHARACTERS: skeletal animation (joint matrices written in the Scene) -----
		charManager.updateAnimations(deltaT, SC, viewControls->getViewMode() == ViewMode::FIRST_PERSON);

		// ----- SCENE: upload of the frame data, frustum culling of both passes -----
		SC.update((int)currentFrame, &frameUbo, {lightVP, viewPrj});
		shadows.update(SC, sunLightManager.getIndex());

		// ----- TEXT ON SCREEN -----
		auto nearestCharacter = charManager.getNearestCharacter(physicsMgr.getPlayerPosition());	// (position after the move)
		std::string nearName = nearestCharacter ? nearestCharacter->getName() : "";
		std::string interactionLabel = interactionsManager.isNearInteractable() ?
									   interactionsManager.getNearInteractable().label : "";
		hud.update(deltaT, viewControls->getViewModeStr(),
				   nearestCharacter ? &nearName : nullptr,
				   interactionsManager.isNearInteractable() ? &interactionLabel : nullptr);
    }

	std::shared_ptr<Character> lastCharInteracted = nullptr;

	/* Command keys (debounced: one action per key press) */
	void handleKeys(const glm::vec3 &playerPos) {
		static bool debounce = false;
		static int curDebounce = 0;

		handleKeyToggle(window, GLFW_KEY_0, debounce, curDebounce, [&]() {
			sunLightManager.nextLight(interactableState);
		});
		handleKeyToggle(window, GLFW_KEY_1, debounce, curDebounce, [&]() {
			debugLightView.x = static_cast<int>(debugLightView.x + 1) % 3;
		});
		handleKeyToggle(window, GLFW_KEY_2, debounce, curDebounce, [&]() {
			viewControls->nextViewMode();
		});

		static int curAnim = 0;
		static AnimBlender *AB = charManager.getCharacters()[0]->getAnimBlender();
		handleKeyToggle(window, GLFW_KEY_9, debounce, curDebounce, [&]() {
			curAnim = (curAnim + 1) % 5;
			AB->Start(curAnim, 0.5);
			std::cout << "Playing anim: " << curAnim << "\n";
		});

		// Handle the E key for Character interaction
		handleKeyToggle(window, GLFW_KEY_E, debounce, curDebounce, [&]() {
			auto nearestCharacter = charManager.getNearestCharacter(playerPos);
			if (nearestCharacter) {
				nearestCharacter->interact();
				lastCharInteracted = nearestCharacter;
				hud.showDialogue(nearestCharacter->getCurrentDialogue());
				std::cout << "Character in state : " << nearestCharacter->getCurrentState() << "\n";
			} else {
				std::cout << "No Character nearby to interact with.\n";
			}
		});

		// Handle the Z key for interaction with interaction point (if any in the nearby)
		handleKeyToggle(window, GLFW_KEY_Z, debounce, curDebounce, [&]() {
			interactionsManager.interact(interactableState);
		});
	}

	float GameLogic() {
		// Integration with the timers and the controllers
		float deltaT;
		glm::vec3 m = glm::vec3(0.0f), r = glm::vec3(0.0f);
		bool fire = false;
		getSixAxis(deltaT, m, r, fire);

		physicsMgr.update(deltaT);
        viewControls->updateFrame(deltaT, m, r, fire);

		// Move the player in the correct position (physics + model update)
        // Note: + 180 degrees to rotate so that he sees in direction of movement
		player->move(viewControls->getMoveDir(), viewControls->getPlayerYaw() + glm::radians(180.0f));

		// Update animated props
		animatedProps->update(deltaT);

		return deltaT;
	}
};

// This is the main: probably you do not need to touch this!
int main() {
    CGProject app;

    try {
        app.run();
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
