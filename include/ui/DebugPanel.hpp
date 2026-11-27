#pragma once

#include <functional>
#include "modules/Starter.hpp"

class ViewControls;
class PhysicsWorld;
class PlayerSystem;
class FootIK;
class Environment;
class ExposureMeter;
class AutoExposure;
class Renderer;
class Hud;

/** State of the debug tools that the application reads every frame (edited by the DebugPanel) */
struct DebugSettings {
	bool flyMode = false;			// no gravity nor inertia, R/F move up and down (the player still collides)
	bool showFrustumLines = true;	// culling frustum, its footprint and the shadow box (free camera or frozen culling)
	bool showFrustumFaces = true;	// the same volumes filled with translucent color
	int lightingView = 0;			// FrameUBO.lightingView: 0 off, 1 sun shadow, 2 point-light range, 3-8 material, 9-15 sky light / furnace / spec. occlusion / probes (lighting.glsl)
	int displayView = 0;			// final pass (PostProcess::View): 0 normal, 2 invalid pixels, 3 false color, 4 bloom
	bool hdrSky = true;				// the HDR sky; off: the same sky as an 8-bit image would hold it (comparisons)
	bool emissive = true;			// emissive materials (statue, lantern glass)
	bool materialTest = false;		// shows the material test spheres (entities "debug_material_*", by the archery field)
	int brdf = 2;					// FrameUBO.brdf: the specular distribution (brdfCos in shaders/lib/brdf.glsl)
	int ibl = 2;					// FrameUBO.ibl: the sky's light, 0 constant ambient, 1 SH9 irradiance, 2 + specular IBL
	bool iblSyntheticGround = true;	// the IBL's ground: synthetic (scene.json "groundAlbedo") or the sky map's own
	bool multiScatter = true;
	bool specOcclusion = true;
	bool probes = true;			// FrameUBO.probesOn: the reflections read the local reflection probes
	int probeDebug = 0;				// FrameUBO.probeDebug: the probe of lighting view 13		// FrameUBO.specOcclusion: the specular IBL attenuated by the specular and horizon occlusion		// FrameUBO.multiScatter: the GGX lobe's multiple scattering compensated
	float skyLod = -1.0f;			// FrameUBO.skyLod: >= 0 draws the sky from that level of the prefiltered cube map
	// Exposure (pre-exposure, see main.cpp) and tone mapping (PostProcess::ToneMapping)
	bool autoExposure = true;			// the EV100 adapted to the metered luminance (AutoExposure); off: ev100 below
	std::vector<float> ev100;			// the camera's fixed EV100, one per environment (from their defaults)
	float exposureCompensation = 0.0f;	// stops, brighter when positive (capture variants: "one stop brighter" on any shot)
	int toneMapper = 6;					// PostProcess::ToneMapper (AgX)
	int toneMapMode = 0;				// PostProcess::ToneMapMode
	bool maxRgbNorm = false;
	float toneMapMix = 0.5f;
	float whitePoint = 4.0f;
	bool agxPunchy = true;
	bool dither = true;					// PostProcess::dither
	bool karisResolve = true;			// PostProcess::karisResolve
	bool bloom = true;					// PostProcess::bloom
	float bloomIntensity = 0.04f;		// PostProcess::bloomIntensity
	bool bloomKaris = true;				// PostProcess::bloomKaris
};

/**
 * The debug window (Dear ImGui): every debug tool of the demo in one place, plus live measures.
 *
 * Sections:
 *  Performance       FPS, frame-time graph, CPU time of each phase of the frame, GPU time of the passes,
 *                    objects drawn and draw calls per pass
 *  Lighting          environment (time of day), lighting debug view, display view of the HDR image
 *  Tone mapping      exposure of the current environment, operator and how it is applied
 *  Camera & culling  view mode, free camera (with its pose, copyable as a CG_FREECAM value for scripted
 *                    screenshots), frozen culling, frustum volumes
 *  Player            position, fly mode, foot IK, step smoothing, animation clips
 *  Display           HUD on / off
 *  Controls          the keys of the game
 *
 * The panel changes the systems directly through the pointers in Context; what needs the application's
 * logic (the environment, whose change also switches the torches) goes through the Context's callbacks.
 * F1 shows / hides it (handled by the application).
 */
class DebugPanel {
public:
	struct Context {
		BaseProject *app;
		ViewControls *view;
		PhysicsWorld *physics;
		PlayerSystem *player;
		FootIK *footIK;
		Environment *environment;
		const ExposureMeter *meter;			// the luminance histogram of a recent frame
		const float *exposure;				// the exposure multiplier of the current frame
		AutoExposure *autoExposure;
		const Renderer *renderer;
		Hud *hud;
		std::function<void(int)> setEnvironment;	// selects the i-th environment
		bool *placementVisible;				// the placement tool's window (PlacementTool::visible)
	};

	void init(const Context &context, bool startVisible);
	/** Builds the window of this frame (between ImGuiLayer::beginFrame and endFrame) */
	void draw();

	void toggleVisible() { visible = !visible; }
	bool isVisible() const { return visible; }
	/** Applies a fly-mode change to the physics and the camera (also used for the CG_FLY start-up flag) */
	void setFlyMode(bool fly);

	DebugSettings settings;

private:
	Context ctx{};
	bool visible = false;

	// Frame-time history (wall clock, ms) for the graph, and smoothed values for the numbers
	static constexpr int HISTORY = 240;
	float frameMs[HISTORY] = {};
	int historyPos = 0;
	float fpsSmooth = 0.0f, frameMsSmooth = 0.0f;
	double cpuSmooth[BaseProject::PH_COUNT] = {};
	double gpuSmooth[BaseProject::MAX_GPU_TIMESTAMPS] = {};
	int animClip = 0;

	void updateMeasures();
	void performanceSection();
	void lightingSection();
	void toneMappingSection();
	void histogramPlot();
	void cameraSection();
	void playerSection();
	void displaySection();
	void controlsSection();
};
