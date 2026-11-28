// This has been adapted from the Vulkan tutorial
#include <fstream>
#include <json.hpp>

#include "modules/Starter.hpp"
#include "modules/Animations.hpp"
#include "render/FrameData.hpp"
#include "render/TechniqueLibrary.hpp"
#include "render/Renderer.hpp"
#include "render/ShadowRenderer.hpp"
#include "scene/Assets.hpp"
#include "scene/World.hpp"
#include "scene/Components.hpp"
#include "systems/RenderSystem.hpp"
#include "systems/LightSystem.hpp"
#include "systems/InteractionSystem.hpp"
#include "systems/RotatorSystem.hpp"
#include "systems/PhysicsSystem.hpp"
#include "systems/CharacterSystem.hpp"
#include "systems/AnimationSystem.hpp"
#include "Character.hpp"
#include "Hud.hpp"
#include "PhysicsWorld.hpp"
#include "systems/PlayerSystem.hpp"
#include "Utils.hpp"
#include "scene/Environment.hpp"
#include "render/SunShadowBox.hpp"
#include "ViewControls.hpp"
#include "PlayerDebug.hpp"
#include "FootIK.hpp"
#include "render/DebugLines.hpp"
#include "render/PostProcess.hpp"
#include "render/SkyIBL.hpp"
#include "render/ReflectionProbes.hpp"
#include <chrono>
#include "render/ExposureMeter.hpp"
#include "render/AutoExposure.hpp"
#include "ui/ImGuiLayer.hpp"
#include "ui/DebugPanel.hpp"
#include "ui/PlacementTool.hpp"
#include "Capture.hpp"

const std::string SCENE_FILEPATH = "assets/scene.json";
/** Optional, not in the repository: the part of the scene made of assets whose license forbids publishing them
 *  (assets/models/local/, see assets/README.md). Its sections are appended to scene.json's when the file exists */
const std::string LOCAL_SCENE_FILEPATH = "assets/scene.local.json";

/** Sample-rate shading (fragment shader executed for every MSAA sample instead of once per pixel)
 * for the alpha-tested vegetation. It was enabled for every pipeline before, multiplying by 4 the
 * cost of all the fragment shaders.
 * With the WSL Dozen (Vulkan on D3D12) driver it produces exactly the same image (measured: zero
 * different pixels) while costing ~1 ms of GPU time per frame, hence it is disabled.
 * With a native driver it can smooth the edges of the grass blades: set it to true there if wanted. */
const bool SAMPLE_SHADING_VEGETATION = false;

/*
 * Structure of the application (data-driven: scene.json says WHAT exists, the code says HOW it behaves):
 *
 *  - TechniqueLibrary  rendering techniques: pipelines, material layouts, named texture slots and parameters
 *  - AssetLibrary      models, textures and materials of scene.json (a material = technique + its inputs)
 *  - World             the entities of scene.json, each with a transform and a list of components
 *  - systems           the code processing each kind of component:
 *                        RenderSystem (render) -> Renderer, LightSystem (light), InteractionSystem
 *                        (interactable), RotatorSystem (rotator), PhysicsSystem (collider),
 *                        CharacterSystem (character), PlayerSystem (player), AnimationSystem (animation)
 *  - Renderer          instanced, culled drawing of the render objects; ShadowRenderer for the sun's shadows
 *  - Hud               the game's text on screen
 *  - PostProcess       the HDR scene pass and the final pass to the display (overlays drawn there)
 *  - ImGuiLayer        Dear ImGui on the final render pass
 *  - DebugPanel        the debug window (F1): measures and every debug tool (fly mode, free camera, frozen
 *                      culling, frustum volumes, lighting debug views, ...)
 * This class creates everything in the right order and runs the frame:
 *  updateUniformBuffer() (game logic + frame data) and then recordCommandBuffer() (GPU commands).
 */
class CGProject : public BaseProject {
	protected:

	// --- DATA ---
	TechniqueLibrary techniques;	// how materials are rendered
	AssetLibrary assets;			// models, textures, materials
	World world;					// entities and components

	// --- RENDERING ---
	Renderer renderer;				// instanced drawing of the render objects
	ShadowRenderer shadows;			// pass 0: shadow map
	PostProcess post;				// pass 1: scene (HDR), pass 2: final (display + overlays)
	ExposureMeter meter;			// the luminance histogram of the rendered frames, read back
	long histogramFrame[MAX_FRAMES_IN_FLIGHT] = {-1, -1};	// the frame measured in each frame-in-flight slot
	AutoExposure autoExposure;		// the camera's EV100 adapted to the metered luminance
	Hud hud;						// text on screen
	DebugLines debugLines;			// frustum lines of the debug tools
	ImGuiLayer imgui;				// Dear ImGui (drawn last in the final pass)
	DebugPanel debugPanel;			// the debug window: its settings are read every frame
	PlacementTool placementTool;	// moves entities live and saves them into scene.json (opened from the debug panel)
    FrameUBO frameUbo{};			// data of the frame, shared by all the shaders

	// --- SYSTEMS AND GAME LOGIC ---
	LightSystem lights;
	InteractionSystem interactions;
	CharacterSystem characterSystem;
	PhysicsWorld physicsWorld;
    ViewControls* viewControls;
    Environment environment;		// the times of day: sky, sun, ambient light, default exposure
    SkyIBL skyIBL;					// the specular IBL of the environments: prefiltered cube maps, DFG lookup table
    ReflectionProbes probes;		// the local reflection probes (scene.json "probes"), captured at the first frame
    bool probesCaptured = false;
	SunShadowBox shadowBox;			// the box covered by the sun's shadow map (follows the camera)
	PlayerSystem playerSystem;
	FootIK playerFootIK;			// the player's feet on the floor (CG_NOIK=1 disables it)
	PlayerDebug playerDebug;		// CG_AUTOWALK / CG_PLAYERLOG (see PlayerDebug.hpp)
	PlayerInput autoInput;			// input of the scripted walk in the current frame
	bool night = false;			// current night state (the "nightAuto" lights follow it)
	std::shared_ptr<Character> lastCharInteracted = nullptr;

	/* Debug tools: see DebugPanel (F1). Their initial state can be set with environment variables
	 * (CG_FLY, CG_FREECAM, CG_FREEZE, CG_UI, ... see the README) */
	float footprintHeight = 0.0f;		// height of the footprint of the culling frustum (frozen with it)
	std::string startFreeCam;		// applied at the first frame, when the player's camera is known
	Capture capture;				// CG_CAPTURE: shot list rendered for the before/after comparisons (Capture.hpp)
	/* The animation state integrated frame by frame, saved by the capture so that a variant replays its shot: the
	 * characters' blenders, the animated props' clip times, the rotating props' transforms */
	struct AnimationState {
		std::vector<AnimBlender> blenders;
		std::vector<std::pair<Entity, float>> clipTimes;
		std::vector<std::pair<Entity, glm::mat4>> rotators;
	};
	AnimationState captureAnimation[2];
	bool captureHidesPlayer = false;
	/* The material test grid (docs/improvements/02.ibl-pbr/02-materials.md, 2.6): the entities whose id starts with
	 * "debug_material_", with their transforms. They are kept 100 m underground (as a hidden player) unless
	 * DebugSettings::materialTest is on, so that they never appear in the other images */
	std::vector<std::pair<Entity, glm::mat4>> materialTest;
	bool materialTestShown = true;
	void showMaterialTest(bool show) {
		if(show == materialTestShown) return;
		const glm::mat4 underground = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -100.0f, 0.0f));
		for(auto &[e, m] : materialTest) world.setTransform(e, show ? m : underground * m);
		materialTestShown = show;
	}

	float ar;					// Aspect ratio

    // Here you set the main application parameters
	void setWindowParameters() {
		// window size, title
		windowWidth = 1500;
		windowHeight = 1000;
		// CG_WINDOW=WxH: another size (e.g. 1920x1080 for the captures)
		if(getenv("CG_WINDOW")) sscanf(getenv("CG_WINDOW"), "%dx%d", &windowWidth, &windowHeight);
		windowTitle = "CGProject - Medieval Village Sim";
    	windowResizable = GLFW_FALSE;

		// Initial aspect ratio
		ar = (float)windowWidth / (float)windowHeight;
	}

	// What to do when the window changes size
	void onWindowResize(int w, int h) {
		std::cout << "Window resized to: " << w << " x " << h << "\n";
        ar = (float)w / (float)h;
		post.resize(w, h);
        // Note: the shadow render pass has fixed square resolution, doesn't need to be resized
		hud.resize(w, h);
		imgui.resize(w, h);
	}

	static void fail(const std::string &what) {
		std::cout << "ERROR: " << what << "\n";
		exit(1);
	}

	void localInit() {
        // --------- RENDER PASSES AND TECHNIQUES ---------
        shadows.init(this);
        post.init(this);	// HDR scene pass (MSAA) + final pass on the swap chain
		gpuSectionNames = {"shadow", "scene", "resolve", "post", "final"};	// the sections of recordCommandBuffer
        techniques.init(this, SAMPLE_SHADING_VEGETATION);

        // --------- SCENE FILE ---------
        std::cout << "\nLoading the scene\n\n";
        nlohmann::json sceneJson;
        {
        	std::ifstream ifs(SCENE_FILEPATH);
        	if(!ifs.is_open()) fail("scene file " + SCENE_FILEPATH + " not found");
        	ifs >> sceneJson;
        }
        {
        	std::ifstream lfs(LOCAL_SCENE_FILEPATH);
        	if(lfs.is_open()) {
        		nlohmann::json local;
        		lfs >> local;
        		for(const char *section : {"textures", "materials", "assetfiles", "models", "entities"}) {
        			if(!local.contains(section)) continue;
        			for(const auto &item : local[section]) sceneJson[section].push_back(item);
        		}
        		std::cout << "Local scene " << LOCAL_SCENE_FILEPATH << ": " << local.value("entities", nlohmann::json::array()).size() << " entities added\n";
        	}
        }
        if(assets.load(this, sceneJson, techniques) != 0) fail("loading the assets");
        // The environments: their sky maps are measured (the textures' float pixels, released after) for their lights
        if(!environment.load(sceneJson["environments"], assets)) fail("loading the environments");
        autoExposure.start(environment.defaultEV100(environment.index()));		// until the first measurement
        skyIBL.init(this, environment, debugPanel.settings.iblSyntheticGround);	// (GPU, at load: the sky maps are uploaded)
        if(!probes.load(sceneJson.contains("probes") ? sceneJson["probes"] : nlohmann::json())) fail("loading the reflection probes");
        probes.init(this, &skyIBL, environment.count());
        assets.releaseHDRImages();
        ComponentRegistry registry;
        registerStandardComponents(registry, assets);
        if(world.load(sceneJson["entities"], registry) != 0) fail("loading the entities");
        for(Entity e = 0; e < world.count(); e++) {
        	if(world.id(e).rfind("debug_material_", 0) == 0) materialTest.push_back({e, world.transform(e)});
        }
        showMaterialTest(false);

        // --------- SYSTEMS (order matters: each one uses the results of the previous ones) ---------
        if(!lights.init(world)) fail("initializing the lights");
        if(!AnimationSystem::init(world, assets)) fail("initializing the animations");	// poses the parts: before RenderSystem::init
        renderer.init(this, &assets, {
            .globalDSL          = techniques.globalLayout(),
            .frameUBOSize       = sizeof(FrameUBO),
            .maxJointsPerObject = MAX_JOINTS,
            .blankTexture       = assets.texture("@black"),
            .shadowMap          = shadows.shadowMap(),
            .skyMaps            = skyMapList(),
            .prefilteredMaps    = skyIBL.prefilteredMaps(),
            .dfgLut             = skyIBL.dfgLut(),
            .skyPipeline        = techniques.skyPipeline(),
            .skyProbePipeline   = techniques.skyProbePipeline(),
            .probeMaps          = probes.maps()
        });
        RenderSystem::init(world, assets, renderer);	// needs the light indices
        renderer.build();
        if(characterSystem.init(world, assets) != 0) fail("loading the characters");
        if(!playerSystem.init(world, physicsWorld)) fail("finding the player");	// needs the characters

		hud.init(this, windowWidth, windowHeight, post.finalPass());	// text: display space, after tone mapping

		// Physics: the player's capsule at its spawn point (the transform of the player's entity),
		// then the static colliders
		glm::vec3 spawn = world.position(playerSystem.getEntity());
		const bool flyMode = getenv("CG_FLY") && getenv("CG_FLY")[0] == '1';
		if(!physicsWorld.initialize(flyMode)) fail("initializing the physics");
		physicsWorld.addCapsulePlayer(spawn);
		if(!PhysicsSystem::init(world, assets, physicsWorld)) fail("creating the colliders");
		if(playerFootIK.init(*playerSystem.getCharacter()->getSkeletalAnimation())) {
			playerFootIK.setActive(!(getenv("CG_NOIK") && getenv("CG_NOIK")[0] == '1'));
			characterSystem.setFootIK(playerSystem.getEntity(), &playerFootIK, &physicsWorld);
		} else {
			std::cout << "Foot IK: the player's skeleton has no Mixamo legs, disabled\n";
		}

        viewControls = new ViewControls(flyMode, window, ar, physicsWorld, environment, shadowBox, spawn);
		debugLines.init(this);

		// Debug UI: shown at start-up, except in benchmark mode (clean screenshots); CG_UI=0/1 forces it
		imgui.init(this);
		bool showUi = false;
		if(getenv("CG_UI")) showUi = getenv("CG_UI")[0] == '1';
		debugPanel.init({
			.app      = this,
			.view     = viewControls,
			.physics  = &physicsWorld,
			.player   = &playerSystem,
			.footIK   = &playerFootIK,
			.environment = &environment,
			.meter    = &meter,
			.exposure = &frameUbo.exposure,
			.autoExposure = &autoExposure,
			.renderer = &renderer,
			.hud      = &hud,
			.setEnvironment = [this](int i) { setEnvironment(i); },
			.placementVisible = &placementTool.visible
		}, showUi);
		placementTool.init({.world = &world, .renderer = &renderer, .physics = &physicsWorld, .view = viewControls, .assets = &assets});
		placementTool.visible = getenv("CG_PLACEMENT") && getenv("CG_PLACEMENT")[0] == '1';
		debugPanel.settings.flyMode = flyMode;
		for(int i = 0; i < environment.count(); i++) debugPanel.settings.ev100.push_back(environment.defaultEV100(i));

        // Optional start-up configuration (useful for benchmarks and screenshots)
		if(getenv("CG_SUN")) for(int i = atoi(getenv("CG_SUN")); i > 0; i--) nextEnvironment();
		if(getenv("CG_VIEW")) for(int i = atoi(getenv("CG_VIEW")); i > 0; i--) viewControls->nextViewMode();
		playerDebug.init();
		if(getenv("CG_FREECAM")) startFreeCam = getenv("CG_FREECAM");
		if(getenv("CG_FREEZE") && getenv("CG_FREEZE")[0] == '1') viewControls->setCullingFrozen(true);
		if(getenv("CG_FREECAM_CULL") && getenv("CG_FREECAM_CULL")[0] == '1') viewControls->setCullingWithFreeCamera(true);
		initCapture();
	}

	/* Capture mode (CG_CAPTURE=shots.json, CG_CAPTURE_OUT=dir): what the shots drive, and the settings they may
	 * change. A new feature registers its toggle here, so that a shot can render it on and off (variants) */
	void initCapture() {
		Capture::Context c;
		c.setCamera = [this](const glm::vec3 &p, float yaw, float pitch) {
			viewControls->setFreeCameraPose(p, yaw, pitch);
			viewControls->setCullingWithFreeCamera(true);	// culling and shadows follow the shot's camera
		};
		c.setSun = [this](int i) { setEnvironment(i); };
		c.hidePlayer = [this](bool h) { captureHidesPlayer = h; };
		c.placePlayer = [this](const glm::vec3 &p, float yawDeg) {
			viewControls->setFreeCamera(false);
			viewControls->setViewMode(ViewMode::THIRD_PERSON);
			physicsWorld.setPlayerPosition(p);
			viewControls->addYaw(glm::radians(yawDeg) - viewControls->getYaw());
			viewControls->cut();
		};
		c.autowalk = [this](const std::string &s) { playerDebug.setScript(s); };
		c.screenshot = [this](const std::string &file) { benchShot = file; benchShotFrame = (int)frameCounter; };
		c.frameTimes = [this]() -> const std::vector<double> & { return frameTimes; };
		c.gpuSection = [this](int k) -> const std::vector<double> & { return gpuSectionMs[k]; };
		c.gpuSectionNames = gpuSectionNames;
		c.quit = [this]() { glfwSetWindowShouldClose(window, GLFW_TRUE); };
		c.saveAnimation = [this](int slot) {
			AnimationState &a = captureAnimation[slot];
			a.blenders.clear();
			for(const auto &C : characterSystem.getCharacters()) a.blenders.push_back(*C->getAnimBlender());
			a.clipTimes = AnimationSystem::times(world);
			a.rotators.clear();
			world.each<RotatorComponent>([&](Entity e, RotatorComponent &) { a.rotators.emplace_back(e, world.transform(e)); });
		};
		c.restoreAnimation = [this](int slot) {
			const AnimationState &a = captureAnimation[slot];
			const auto &chars = characterSystem.getCharacters();
			for(size_t i = 0; i < chars.size() && i < a.blenders.size(); i++) chars[i]->setAnimBlender(a.blenders[i]);
			AnimationSystem::setTimes(world, a.clipTimes);
			for(const auto &[e, T] : a.rotators) world.setTransform(e, T);
		};
		c.advanceAnimation = [this](int frames) {
			// the same steps as the frames would have taken (fixed time step in capture mode)
			const float dt = 1.0f / 60.0f;
			for(int i = 0; i < frames; i++) {
				RotatorSystem::update(world, dt);
				characterSystem.advanceAnimations(dt);
				AnimationSystem::advance(world, dt);
			}
		};
		if(!capture.init(getenv("CG_CAPTURE"), getenv("CG_CAPTURE_OUT"), c)) {
			if(getenv("CG_CAPTURE") && getenv("CG_CAPTURE")[0]) fail("reading the capture's shot list");
			return;
		}
		capture.addSetting("lightingView", {
			[this]() { return Capture::json(debugPanel.settings.lightingView); },
			[this](const Capture::json &v) { debugPanel.settings.lightingView = v.get<int>(); }});
		capture.addSetting("brdf", {
			[this]() { return Capture::json(debugPanel.settings.brdf); },
			[this](const Capture::json &v) { debugPanel.settings.brdf = v.get<int>(); }});
		// Sky light: "ibl" 0 constant ambient, 1 SH9 irradiance, 2 + specular IBL; "iblGround" "synthetic" or "map"
		capture.addSetting("ibl", {
			[this]() { return Capture::json(debugPanel.settings.ibl); },
			[this](const Capture::json &v) { debugPanel.settings.ibl = v.get<int>(); }});
		capture.addSetting("probes", {
			[this]() { return Capture::json(debugPanel.settings.probes); },
			[this](const Capture::json &v) { debugPanel.settings.probes = v.get<bool>(); }});
		capture.addSetting("probeDebug", {
			[this]() { return Capture::json(debugPanel.settings.probeDebug); },
			[this](const Capture::json &v) { debugPanel.settings.probeDebug = v.get<int>(); }});
		capture.addSetting("specOcclusion", {
			[this]() { return Capture::json(debugPanel.settings.specOcclusion); },
			[this](const Capture::json &v) { debugPanel.settings.specOcclusion = v.get<bool>(); }});
		capture.addSetting("multiScatter", {
			[this]() { return Capture::json(debugPanel.settings.multiScatter); },
			[this](const Capture::json &v) { debugPanel.settings.multiScatter = v.get<bool>(); }});
		capture.addSetting("skyLod", {
			[this]() { return Capture::json(debugPanel.settings.skyLod); },
			[this](const Capture::json &v) { debugPanel.settings.skyLod = v.get<float>(); }});
		capture.addSetting("iblGround", {
			[this]() { return Capture::json(debugPanel.settings.iblSyntheticGround ? "synthetic" : "map"); },
			[this](const Capture::json &v) { debugPanel.settings.iblSyntheticGround = v.get<std::string>() != "map"; }});
		capture.addSetting("materialTest", {
			[this]() { return Capture::json(debugPanel.settings.materialTest); },
			[this](const Capture::json &v) { debugPanel.settings.materialTest = v.get<bool>(); }});
		capture.addSetting("emissive", {
			[this]() { return Capture::json(debugPanel.settings.emissive); },
			[this](const Capture::json &v) { debugPanel.settings.emissive = v.get<bool>(); }});
		capture.addSetting("hdrSky", {
			[this]() { return Capture::json(debugPanel.settings.hdrSky); },
			[this](const Capture::json &v) { debugPanel.settings.hdrSky = v.get<bool>(); }});
		capture.addSetting("displayView", {
			[this]() { return Capture::json(debugPanel.settings.displayView); },
			[this](const Capture::json &v) { debugPanel.settings.displayView = v.get<int>(); }});
		// Tone mapping: operator (PostProcess::ToneMapper), mode (PostProcess::ToneMapMode), mix factor, white
		// point, max-RGB norm, and an exposure COMPENSATION in stops on the shot's environment (+1: twice as bright)
		capture.addSetting("tonemap", {
			[this]() { return Capture::json(debugPanel.settings.toneMapper); },
			[this](const Capture::json &v) { debugPanel.settings.toneMapper = v.get<int>(); }});
		capture.addSetting("tonemapMode", {
			[this]() { return Capture::json(debugPanel.settings.toneMapMode); },
			[this](const Capture::json &v) { debugPanel.settings.toneMapMode = v.get<int>(); }});
		capture.addSetting("tonemapMix", {
			[this]() { return Capture::json(debugPanel.settings.toneMapMix); },
			[this](const Capture::json &v) { debugPanel.settings.toneMapMix = v.get<float>(); }});
		capture.addSetting("whitePoint", {
			[this]() { return Capture::json(debugPanel.settings.whitePoint); },
			[this](const Capture::json &v) { debugPanel.settings.whitePoint = v.get<float>(); }});
		capture.addSetting("maxRgbNorm", {
			[this]() { return Capture::json(debugPanel.settings.maxRgbNorm); },
			[this](const Capture::json &v) { debugPanel.settings.maxRgbNorm = v.get<bool>(); }});
		capture.addSetting("agxPunchy", {
			[this]() { return Capture::json(debugPanel.settings.agxPunchy); },
			[this](const Capture::json &v) { debugPanel.settings.agxPunchy = v.get<bool>(); }});
		capture.addSetting("karisResolve", {
			[this]() { return Capture::json(debugPanel.settings.karisResolve); },
			[this](const Capture::json &v) { debugPanel.settings.karisResolve = v.get<bool>(); }});
		capture.addSetting("dither", {
			[this]() { return Capture::json(debugPanel.settings.dither); },
			[this](const Capture::json &v) { debugPanel.settings.dither = v.get<bool>(); }});
		capture.addSetting("bloom", {
			[this]() { return Capture::json(debugPanel.settings.bloom); },
			[this](const Capture::json &v) { debugPanel.settings.bloom = v.get<bool>(); }});
		capture.addSetting("bloomIntensity", {
			[this]() { return Capture::json(debugPanel.settings.bloomIntensity); },
			[this](const Capture::json &v) { debugPanel.settings.bloomIntensity = v.get<float>(); }});
		capture.addSetting("bloomKaris", {
			[this]() { return Capture::json(debugPanel.settings.bloomKaris); },
			[this](const Capture::json &v) { debugPanel.settings.bloomKaris = v.get<bool>(); }});
		capture.addSetting("autoExposure", {
			[this]() { return Capture::json(debugPanel.settings.autoExposure); },
			[this](const Capture::json &v) { debugPanel.settings.autoExposure = v.get<bool>(); }});
		capture.addSetting("exposureEV", {
			[this]() { return Capture::json(debugPanel.settings.exposureCompensation); },
			[this](const Capture::json &v) { debugPanel.settings.exposureCompensation = v.get<float>(); }});
		capture.addSetting("footIK", {
			[this]() { return Capture::json(playerFootIK.isActive()); },
			[this](const Capture::json &v) { playerFootIK.setActive(v.get<bool>()); }});
	}

	/* The frame data that depends on the environment and on the lighting settings (not on the camera): the main frames'
	 * and the reflection probes' captures */
	void environmentUniforms(FrameUBO &u) const {
		const Sun &sun = environment.sun();
		const DebugSettings &s = debugPanel.settings;
		u.sunDirection = sun.direction();
		u.sunIlluminance = sun.color;
		u.ambient = environment.ambient();
		u.skyScale = environment.skyScale();
		u.skyYaw = glm::radians(environment.skyYawDeg());
		u.environment = environment.index();
		u.hdrSky = s.hdrSky ? 1 : 0;
		u.emission = s.emissive ? 1.0f : 0.0f;
		u.brdf = s.brdf;
		u.ibl = s.ibl;
		u.specularLevels = (float)(SkyIBL::LEVELS - 1);
		u.multiScatter = s.multiScatter ? 1 : 0;
		u.specOcclusion = s.specOcclusion ? 1 : 0;
		const SH9 &E = environment.irradiance(s.iblSyntheticGround);
		for(int i = 0; i < SH9::SIZE; i++) u.irradianceSH[i] = glm::vec4(E.c[i], 0.0f);
		u.shadowDistance = SunShadowBox::DISTANCE;
	}

	/* The reflection probes (render/ReflectionProbes), captured once at load (the first frame: everything is created):
	 * for every environment and probe, the sun's shadow map centered on the probe, then its 6 faces through the probe
	 * pass, each with its own frame data and culling (submitted and waited one at a time: the frame data is in the
	 * renderer's buffers of frame slot 0), then their prefiltering. The probes are off while capturing (no recursion),
	 * the sky is the masked prefiltered cube's level 0 (no sun disc), the exposure the environment's default */
	void captureProbes() {
		probesCaptured = true;
		if(probes.count() == 0) return;
		vkDeviceWaitIdle(device);
		const auto t0 = std::chrono::steady_clock::now();
		const int keep = environment.index();
		for(int e = 0; e < environment.count(); e++) {
			setEnvironment(e);
			FrameUBO u{};
			environmentUniforms(u);
			const float exposure = Environment::exposure(environment.defaultEV100(e));
			probes.setExposure(e, exposure);
			u.exposure = exposure;
			u.lightingView = 0;
			u.skyLod = 0.0f;				// the sky without its disc: the sun light carries it
			u.time = 0.0f;
			probes.fill(u, e, false, 0);	// (off: the probes see the sky's reflections only)
			lights.fill(world, u, 0.0f);
			for(int p = 0; p < probes.count(); p++) {
				const glm::vec3 pos = probes.probe(p).position;
				// The object the probe stands in: hidden while it is captured (moved far underground)
				std::vector<std::pair<Entity, glm::mat4>> hidden;
				for(const std::string &id : probes.probe(p).exclude) {
					const Entity x = world.find(id);
					if(x == NO_ENTITY) { std::cout << "probe " << probes.probe(p).name << ": no entity " << id << " to exclude\n"; continue; }
					hidden.emplace_back(x, world.transform(x));
					world.setTransform(x, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -1000.0f, 0.0f)) * world.transform(x));
				}
				if(!hidden.empty()) RenderSystem::sync(world, renderer);
				shadowBox.update(environment.sun().frame(), pos, ShadowRenderer::SIZE);
				u.lightVP = shadowBox.lightVP();
				u.shadowFocus = pos;
				u.eyePos = pos;
				probes.beginCapture();
				for(int f = 0; f < 6; f++) {
					const glm::mat4 VP = ReflectionProbes::faceViewProj(pos, f);
					u.viewProj = VP;
					u.skyInvViewProj = glm::mat4(glm::inverse(glm::dmat4(VP * glm::translate(glm::mat4(1), pos))));
					const glm::mat4 cull[RENDER_PASSES] = {u.lightVP, VP, VP};
					renderer.update(0, &u, cull, pos, true);
					shadows.update(renderer, shadowBox.version());
					VkCommandBuffer cb = beginSingleTimeCommands();
					if(f == 0) shadows.record(cb, 0, 0, renderer);	// the shadow map around this probe
					probes.recordFace(cb, renderer, f);
					if(f == 5) probes.recordFinish(cb, e, p);
					endSingleTimeCommands(cb);
				}
				probes.endCapture();
				for(const auto &[x, T] : hidden) world.setTransform(x, T);
				if(!hidden.empty()) RenderSystem::sync(world, renderer);
			}
		}
		setEnvironment(keep);
		std::cout << "Reflection probes: " << probes.count() << " x " << environment.count() << " environments captured in "
				  << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() << " ms\n";
	}

	/* The environments' sky maps for set 0 (binding 5): one per array slot */
	std::vector<Texture *> skyMapList() const {
		std::vector<Texture *> maps;
		for(int i = 0; i < Environment::MAX; i++) maps.push_back(environment.skyTexture(i));
		return maps;
	}

	/* Selects an environment; the "nightAuto" lights (torches, lanterns) follow the transitions between day and night */
	void setEnvironment(int i) {
		environment.select(i);
		// A cut (another time of day, or a capture item, which always selects its environment): the exposure jumps to
		// the new view's instead of adapting from the previous one
		autoExposure.snap((long)frameCounter);
		if(environment.isNight() != night) {
			night = environment.isNight();
			lights.setNight(world, night);
		}
	}
	void nextEnvironment() {
		setEnvironment((environment.index() + 1) % environment.count());
	}

	// Here you create your pipelines and Descriptor Sets!
	void pipelinesAndDescriptorSetsInit() {
        std::cout << "Creating render passes, pipelines and descriptor sets\n";
        // The shadow map must exist before the descriptor sets that sample it are created
        shadows.create();
        post.create();
        probes.create();
        techniques.createPipelines(post.scenePass(), shadows.renderPass(), probes.renderPass());
		imgui.createPipelines(post.finalPass());	// (its pipeline is re-created here after a swap-chain re-creation)
		renderer.pipelinesAndDescriptorSetsInit();
		hud.pipelinesAndDescriptorSetsInit();
		debugLines.pipelinesAndDescriptorSetsInit(post.finalPass());	// depth-tested against the resolved scene depth
    }

	void pipelinesAndDescriptorSetsCleanup() {
		techniques.cleanupPipelines();
		shadows.cleanup();
        post.cleanup();
        probes.cleanup();
		renderer.pipelinesAndDescriptorSetsCleanup();
		hud.pipelinesAndDescriptorSetsCleanup();
		debugLines.pipelinesAndDescriptorSetsCleanup();
	}

	void localCleanup() {
		playerDebug.finish();
		debugLines.localCleanup();
		characterSystem.cleanup();
		techniques.destroy();
		shadows.destroy();
		post.destroy();
		renderer.cleanup();
		probes.destroy();
		skyIBL.destroy();
		assets.cleanup();
		hud.localCleanup();
		imgui.cleanup();
	}

	/* Records the GPU commands of the frame: shadow map, scene (HDR), then the final pass with the overlays.
	 * Only the visible objects are drawn, with one instanced draw call per group of objects
	 * sharing the same mesh and material (prepared by renderer.update()). */
	void recordCommandBuffer(VkCommandBuffer commandBuffer, uint32_t currentImage) {
        gpuTimestamp(commandBuffer, 0);		// (GPU profiling, active only with CG_PROFILE=1)
        shadows.record(commandBuffer, currentImage, (int)currentFrame, renderer);
        gpuTimestamp(commandBuffer, 1);		// section 1: shadow map

		// The captures are clean images: no debug lines, text or UI
		post.beginScene(commandBuffer, currentImage);
		renderer.recordPass(commandBuffer, PASS_MAIN, (int)currentFrame);
		post.endScene(commandBuffer);
        gpuTimestamp(commandBuffer, 2);		// section 2: scene pass
		post.resolve(commandBuffer, currentImage);		// MSAA color and depth -> single sample
        gpuTimestamp(commandBuffer, 3);		// section 3: resolve
		// The luminance histogram of this frame (read back MAX_FRAMES_IN_FLIGHT frames later: the exposure meter)
		post.measureLuminance(commandBuffer, (int)currentFrame, frameUbo.exposure);
		histogramFrame[currentFrame] = frameCounter;
		post.recordBloom(commandBuffer);				// the bloom chain, mixed in by the final pass
        gpuTimestamp(commandBuffer, 4);		// section 4: post-processing (histogram, bloom)

		post.beginFinal(commandBuffer, currentImage);	// HDR image -> display, then the overlays in display colors
		if(!capture.active()) {
			debugLines.draw(commandBuffer, (int)currentFrame, viewControls->getViewPrj());	// (tested against the scene depth)
			hud.draw(commandBuffer, (int)currentFrame);
			imgui.draw(commandBuffer);
		}
		post.endFinal(commandBuffer);
        gpuTimestamp(commandBuffer, 5);		// section 5: final pass (and overlays)
	}

	/* Game logic and data of the frame (called every frame, before recordCommandBuffer) */
	void updateUniformBuffer(uint32_t currentImage) {
		// The histogram measured the last time this frame-in-flight slot was used: its fence has been waited
		// Except for the limit cases (first frames after start or swapchain re-creation), it is always (current) frameCounter - MAX_FRAMES_IN_FLIGHT
		if(histogramFrame[currentFrame] >= 0) meter.read(post.histogram((int)currentFrame), histogramFrame[currentFrame]);

		// First: it decides whether the game or the UI gets the mouse and keyboard in this frame
		imgui.beginFrame();
		const bool keyboardFree = !imgui.wantsKeyboard();

		glm::vec3 playerPos = physicsWorld.getPlayerPosition();
        interactions.update(world, playerPos);
		if(keyboardFree) handleKeys(playerPos);

		// when a player walks away from a character he interacted with, it stops the interaction
		if (lastCharInteracted != nullptr && glm::distance(lastCharInteracted->getPosition(), playerPos) > characterSystem.getMaxDistance()) {
			lastCharInteracted->setIdle();
			lastCharInteracted = nullptr;
			hud.hideDialogue();
		}

		// Capture mode: camera, time of day and screenshots of the shot list. Before the view moves: a shot's camera
		// (and a path's pose) is the one this frame is rendered from, so the frame of a cut already shows the new view
		capture.update();
		// moves the view
		float deltaT = GameLogic();
		if(!startFreeCam.empty()) {
			// CG_FREECAM: "1" starts from the player's camera, "x,y,z,yawDeg,pitchDeg" at that pose
			float v[5];
			if(sscanf(startFreeCam.c_str(), "%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4]) == 5) {
				viewControls->setFreeCameraPose(glm::vec3(v[0], v[1], v[2]), v[3], v[4]);
			} else {
				viewControls->setFreeCamera(true);
			}
			startFreeCam.clear();
		}
		if(playerDebug.autoWalk()) playerSystem.handleInput(autoInput, deltaT);
		else if(keyboardFree) playerSystem.handleKeyActions(window, deltaT);
		else playerSystem.handleInput(PlayerInput{}, deltaT);	// typing in the UI: the player stands still

        // The reflection probes, once (the scene is complete; this frame's data is written after)
        if(!probesCaptured) captureProbes();

        // ----- FRAME UNIFORMS -----
        const float time = static_cast<float>(capture.active() ? capture.time() : appTime());
        const glm::mat4 &viewPrj = viewControls->getViewPrj();
        // The shadow box follows the (culling) camera: every point closer than SunShadowBox::DISTANCE has shadows
        const glm::vec3 &shadowFocus = viewControls->getShadowFocus();
        const Sun &sun = environment.sun();
        shadowBox.update(sun.frame(), shadowFocus, ShadowRenderer::SIZE);
        const glm::mat4 &lightVP = shadowBox.lightVP();
        frameUbo.viewProj = viewPrj;
        frameUbo.lightVP = lightVP;
        // The sky's view directions: the inverse of the camera's rotation and projection (no translation: the sky is
        // infinitely far), in double precision (the inverse of a perspective projection is badly conditioned in float)
        frameUbo.skyInvViewProj = glm::mat4(glm::inverse(glm::dmat4(viewPrj * glm::translate(glm::mat4(1), viewControls->getCameraPos()))));
        /* The camera's exposure: EV100 of the environment, minus the capture's compensation in stops. The frame's light
         * values are physical; the shaders apply the exposure when they write their result (toTarget in common.glsl:
         * pre-exposure, so that the half-float target holds values around 1). The final pass only tone maps */
        // Automatic: adapted to the metered luminance, within the environment's range; fixed: the environment's EV100
        const DebugSettings &ds = debugPanel.settings;
        autoExposure.update(meter, deltaT, environment.autoMinEV100(), environment.autoMaxEV100(),
        					environment.autoCompensation() + ds.exposureCompensation);
        const float ev100 = ds.autoExposure ? autoExposure.ev100() : ds.ev100[environment.index()] - ds.exposureCompensation;
        const float exposure = Environment::exposure(ev100);
        // The specular IBL's cube maps follow the choice of the ground (baked again: a pause of a few ms)
        if(debugPanel.settings.iblSyntheticGround != skyIBL.syntheticGround())
        	skyIBL.rebake(environment, debugPanel.settings.iblSyntheticGround);
        environmentUniforms(frameUbo);
        frameUbo.exposure = exposure;
        frameUbo.eyePos = viewControls->getCameraPos();
        frameUbo.time = time;
        frameUbo.lightingView = debugPanel.settings.lightingView;
        frameUbo.skyLod = debugPanel.settings.skyLod;
        frameUbo.shadowFocus = shadowFocus;
        probes.fill(frameUbo, environment.index(), debugPanel.settings.probes, debugPanel.settings.probeDebug);
        // Final pass: the chosen display view; the lighting debug views of values pass through unchanged (the others,
        // 9, 10, 13, 14: light, exposed and tone mapped like the image)
        {
        	const int v = debugPanel.settings.lightingView;
        	const bool values = (v >= 1 && v <= 8) || v == 11 || v == 12 || v == 15;
        	if(debugPanel.settings.displayView != 0) post.view = (PostProcess::View)debugPanel.settings.displayView;
        	else post.view = values ? PostProcess::View::PassThrough : PostProcess::View::Normal;
        }
        {
        	const DebugSettings &s = debugPanel.settings;
        	post.toneMapping = {
        		.op         = (PostProcess::ToneMapper)s.toneMapper,
        		.mode       = (PostProcess::ToneMapMode)s.toneMapMode,
        		.maxRgbNorm = s.maxRgbNorm,
        		.mixFactor  = s.toneMapMix,
        		.whitePoint = s.whitePoint,
        		.agxPunchy  = s.agxPunchy
        	};
        	post.dither = s.dither;
        	post.karisResolve = s.karisResolve;
        	post.bloom = s.bloom;
        	post.bloomIntensity = s.bloomIntensity;
        	post.bloomKaris = s.bloomKaris;
        	// (the capture's clock in capture mode: a variant replays the noise of its shot)
        	post.frameIndex = capture.active() ? (uint32_t)std::lround(capture.time() * 60.0) : (uint32_t)frameCounter;
        }
        lights.fill(world, frameUbo, time);

		// ----- CHARACTERS: skeletal animation (joint matrices written in the Renderer) -----
		characterSystem.updateAnimations(deltaT, world, renderer, (viewControls->hidesPlayer() || captureHidesPlayer) ? playerSystem.getEntity() : NO_ENTITY);
		playerDebug.measure(deltaT, physicsWorld, world, *playerSystem.getCharacter());

		// ----- ANIMATED PROPS (their parts move or their joints change), then the moved entities to the Renderer -----
		AnimationSystem::update(world, renderer, deltaT);
		// ----- RENDERING: moved entities, frame data upload, frustum culling of both passes -----
		showMaterialTest(debugPanel.settings.materialTest);
		RenderSystem::sync(world, renderer);
		// The main pass is culled with the player's camera, which differs from viewPrj only with the debug tools
		const glm::mat4 cullMatrices[RENDER_PASSES] = {lightVP, viewControls->getCullViewPrj()};
		renderer.update((int)currentFrame, &frameUbo, cullMatrices, viewControls->getCameraPos());
		shadows.update(renderer, shadowBox.version());

		// ----- DEBUG LINES: what the culling uses, seen from the free camera or after freezing it -----
		debugLines.clear();
		const DebugSettings &dbg = debugPanel.settings;
		// (Not while the free camera culls with itself: the culling frustum would be the view, covering the image)
		const bool cullIsView = viewControls->isFreeCamera() && viewControls->isCullingWithFreeCamera() && !viewControls->isCullingFrozen();
		if(dbg.showFrustumLines && !cullIsView && (viewControls->isFreeCamera() || viewControls->isCullingFrozen())) {
			const glm::vec3 cullColor = viewControls->isCullingFrozen() ? glm::vec3(1.0f, 0.15f, 0.1f) : glm::vec3(1.0f, 0.9f, 0.1f);
			const glm::vec3 shadowColor(0.1f, 0.9f, 1.0f);
			if(dbg.showFrustumFaces) {
				// Translucent faces: the inside stays visible; they stop where they enter the scene
				debugLines.addFrustumFaces(viewControls->getCullViewPrj(), cullColor, 0.12f);
				debugLines.addFrustumFaces(lightVP, shadowColor, 0.06f);
			}
			debugLines.addFrustum(viewControls->getCullViewPrj(), cullColor);
			// Its footprint just above the player's feet (magenta): where ground-level objects are inside.
			// (The frustum's edges are in the air or underground: they do not mark where it cuts the ground.)
			if(!viewControls->isCullingFrozen()) footprintHeight = physicsWorld.getPlayerPosition().y - physicsWorld.getPlayerHalfExtent() + 0.3f;
			debugLines.addFrustumSlice(viewControls->getCullViewPrj(), footprintHeight, glm::vec3(1.0f, 0.2f, 1.0f));
			debugLines.addFrustum(lightVP, shadowColor);
		}
		placementTool.drawMarker(debugLines);
		debugLines.upload((int)currentFrame);

		// ----- TEXT ON SCREEN -----
		auto nearestCharacter = characterSystem.getNearestCharacter(physicsWorld.getPlayerPosition());	// (position after the move)
		std::string nearName = nearestCharacter ? nearestCharacter->getName() : "";
		std::string interactionLabel = interactions.nearLabel(world);
		hud.update(viewControls->getViewModeStr(),
				   nearestCharacter ? &nearName : nullptr,
				   interactions.isNearInteractable() ? &interactionLabel : nullptr);

		// ----- DEBUG UI (last: it shows the state of this frame) -----
		debugPanel.draw();
		placementTool.draw();
		imgui.endFrame();
    }

	/* Command keys (debounced: one action per key press). The debug tools are in the DebugPanel (F1) */
	void handleKeys(const glm::vec3 &playerPos) {
		static bool debounce = false;
		static int curDebounce = 0;

		handleKeyToggle(window, GLFW_KEY_0, debounce, curDebounce, [&]() {
			nextEnvironment();
		});
		handleKeyToggle(window, GLFW_KEY_2, debounce, curDebounce, [&]() {
			viewControls->nextViewMode();
		});
		// Debug panel (every debug tool is there)
		handleKeyToggle(window, GLFW_KEY_F1, debounce, curDebounce, [&]() {
			debugPanel.toggleVisible();
		});

		// Handle the E key for Character interaction
		handleKeyToggle(window, GLFW_KEY_E, debounce, curDebounce, [&]() {
			// Already talking with a character: continue the dialogue
			if (lastCharInteracted != nullptr) {
				lastCharInteracted->nextDialogue();
				hud.showDialogue(lastCharInteracted->getCurrentDialogue());
				return;
			}
			auto nearestCharacter = characterSystem.getNearestCharacter(playerPos);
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
			interactions.interact(world);
		});
	}

	float GameLogic() {
		// Integration with the timers and the controllers
		float deltaT;
		glm::vec3 m = glm::vec3(0.0f), r = glm::vec3(0.0f);
		bool fire = false;
		getSixAxis(deltaT, m, r, fire);
		if(playerDebug.autoWalk()) {
			// Scripted walk (CG_AUTOWALK): replaces the keyboard
			float yawDelta = 0.0f;
			r = glm::vec3(0.0f);
			fire = false;
			playerDebug.step(deltaT, m, yawDelta, autoInput);
			viewControls->addYaw(yawDelta);
		}

		physicsWorld.update(deltaT);
        viewControls->updateFrame(deltaT, m, r, fire);

		// Move the player in the correct position (physics + model update)
        // Note: + 180 degrees to rotate so that he sees in direction of movement
		playerSystem.move(viewControls->getMoveDir(), viewControls->getPlayerYaw() + glm::radians(180.0f), deltaT);

		// Animated props
		RotatorSystem::update(world, deltaT);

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
