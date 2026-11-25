#pragma once

#include <functional>
#include "modules/Starter.hpp"

class ViewControls;
class PhysicsWorld;
class PlayerSystem;
class FootIK;
class SunLightManager;
class Renderer;
class Hud;

/** State of the debug tools that the application reads every frame (edited by the DebugPanel) */
struct DebugSettings {
	bool flyMode = false;			// no gravity nor inertia, R/F move up and down (the player still collides)
	bool showFrustumLines = true;	// culling frustum, its footprint and the shadow box (free camera or frozen culling)
	bool showFrustumFaces = true;	// the same volumes filled with translucent color
	int lightingView = 0;			// FrameUBO.debug.x: 0 off, 1 sun shadow only, 2 point-light range
	int displayView = 0;			// final pass (PostProcess::View): 0 normal, 2 invalid pixels, 3 false color
	bool hdrSky = true;				// HDR sky maps (radiance) instead of the old 8-bit ones
	bool skyLighting = true;		// sun and ambient light calibrated on the HDR skies (SunLightManager::calibrate)
	bool emissive = true;			// emissive materials (statue, lantern glass)
	// Exposure and tone mapping (PostProcess::ToneMapping)
	static constexpr int SUN_PRESETS = 4;
	float exposureEV[SUN_PRESETS] = {};	// one per sun preset (SunLightManager::lightName order)
	float exposureOffsetEV = 0.0f;		// added to the preset's EV (capture variants: "one stop brighter" on any shot)
	int toneMapper = 6;					// PostProcess::ToneMapper (AgX)
	int toneMapMode = 0;				// PostProcess::ToneMapMode
	bool maxRgbNorm = false;
	float toneMapMix = 0.5f;
	float whitePoint = 4.0f;
	bool agxPunchy = true;
	bool dither = true;					// PostProcess::dither
	bool karisResolve = true;			// PostProcess::karisResolve
};

/**
 * The debug window (Dear ImGui): every debug tool of the demo in one place, plus live measures.
 *
 * Sections:
 *  Performance       FPS, frame-time graph, CPU time of each phase of the frame, GPU time of the passes,
 *                    objects drawn and draw calls per pass
 *  Lighting          sun preset, lighting debug view, display view of the HDR image
 *  Tone mapping      exposure of the current sun preset, operator and how it is applied
 *  Camera & culling  view mode, free camera (with its pose, copyable as a CG_FREECAM value for scripted
 *                    screenshots), frozen culling, frustum volumes
 *  Player            position, fly mode, foot IK, step smoothing, animation clips
 *  Display           HUD on / off
 *  Controls          the keys of the game
 *
 * The panel changes the systems directly through the pointers in Context; what needs the application's
 * logic (the sun, whose change also switches the torches) goes through the Context's callbacks.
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
		SunLightManager *sun;
		const Renderer *renderer;
		Hud *hud;
		std::function<void(int)> setSun;	// selects the i-th sun (see SunLightManager::lightName)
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
	void cameraSection();
	void playerSection();
	void displaySection();
	void controlsSection();
};
