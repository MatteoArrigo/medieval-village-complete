#include "ui/DebugPanel.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <imgui.h>

#include "ViewControls.hpp"
#include "PhysicsWorld.hpp"
#include "scene/Environment.hpp"
#include "render/SkyIBL.hpp"
#include "render/ReflectionProbes.hpp"
#include "FootIK.hpp"
#include "Hud.hpp"
#include "render/PostProcess.hpp"
#include "render/ExposureMeter.hpp"
#include "render/AutoExposure.hpp"
#include <cmath>
#include "Character.hpp"
#include "systems/PlayerSystem.hpp"
#include "render/TechniqueLibrary.hpp"
#include "render/Renderer.hpp"

namespace {
const float PANEL_WIDTH = 380.0f;
const float SMOOTHING = 0.05f;		// weight of the new value in the moving averages of the numbers

/** Small "(?)" marker with a tooltip */
void helpMarker(const char *text) {
	ImGui::SameLine();
	ImGui::TextDisabled("(?)");
	if(ImGui::BeginItemTooltip()) {
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * 25.0f);
		ImGui::TextUnformatted(text);
		ImGui::PopTextWrapPos();
		ImGui::EndTooltip();
	}
}

/** One row of a two-column table: label, then a formatted value */
void row(const char *label, const char *fmt, ...) {
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(label);
	ImGui::TableNextColumn();
	va_list args;
	va_start(args, fmt);
	ImGui::TextV(fmt, args);
	va_end(args);
}
}

void DebugPanel::init(const Context &context, bool startVisible) {
	ctx = context;
	visible = startVisible;
}

void DebugPanel::setFlyMode(bool fly) {
	settings.flyMode = fly;
	ctx.physics->setFlyMode(fly);
	ctx.view->setFlying(fly);
}

void DebugPanel::updateMeasures() {
	// Wall-clock frame time (ImGui measures it with glfwGetTime): real also in benchmark mode,
	// where the simulation advances by a fixed 1/60 s per frame
	const float ms = ImGui::GetIO().DeltaTime * 1000.0f;
	frameMs[historyPos] = ms;
	historyPos = (historyPos + 1) % HISTORY;
	frameMsSmooth = frameMsSmooth == 0.0f ? ms : frameMsSmooth + SMOOTHING * (ms - frameMsSmooth);
	fpsSmooth = frameMsSmooth > 0.0f ? 1000.0f / frameMsSmooth : 0.0f;

	for(int i = 0; i < BaseProject::PH_COUNT; i++) cpuSmooth[i] += SMOOTHING * (ctx.app->cpuLastMs[i] - cpuSmooth[i]);
	for(int i = 0; i < ctx.app->gpuLastSections; i++) gpuSmooth[i] += SMOOTHING * (ctx.app->gpuLastMs[i] - gpuSmooth[i]);
}

void DebugPanel::draw() {
	updateMeasures();	// also while hidden, so the numbers are already settled when it is shown
	if(!visible) return;

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - PANEL_WIDTH - 10.0f, vp->WorkPos.y + 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(PANEL_WIDTH, vp->WorkSize.y * 0.85f), ImGuiCond_FirstUseEver);
	if(!ImGui::Begin("Debug tools  (F1)", &visible)) {
		ImGui::End();
		return;
	}
	ImGui::PushItemWidth(-ImGui::GetFontSize() * 9.0f);	// room for the labels on the right
	performanceSection();
	lightingSection();
	toneMappingSection();
	cameraSection();
	playerSection();
	displaySection();
	controlsSection();
	ImGui::PopItemWidth();
	ImGui::End();
}

void DebugPanel::performanceSection() {
	if(!ImGui::CollapsingHeader("Performance", ImGuiTreeNodeFlags_DefaultOpen)) return;

	ImGui::Text("%.0f FPS   %.2f ms", fpsSmooth, frameMsSmooth);
	// Graph of the last HISTORY frames, oldest on the left; the scale grows with the worst frame
	float maxMs = 1.0f;
	for(float v : frameMs) maxMs = std::max(maxMs, v);
	char overlay[32];
	snprintf(overlay, sizeof(overlay), "max %.1f ms", maxMs);
	ImGui::PlotLines("##frametime", frameMs, HISTORY, historyPos, overlay, 0.0f, maxMs * 1.1f,
					 ImVec2(-FLT_MIN, ImGui::GetFontSize() * 4.0f));

	if(ImGui::BeginTable("cpu", 2, ImGuiTableFlags_SizingStretchProp)) {
		static const char *names[BaseProject::PH_COUNT] = {"wait for GPU", "acquire image", "update (game)", "record commands", "submit", "present"};
		static const char *tips[BaseProject::PH_COUNT] = {
			"Waiting for the frame in flight's fence: the GPU, or v-sync, is the bottleneck when this is high",
			"vkAcquireNextImageKHR",
			"updateUniformBuffer: game logic, physics, animation, culling, this panel",
			"recordCommandBuffer",
			"vkQueueSubmit",
			"vkQueuePresentKHR (on WSL it includes a copy of the image, ~4.5 ms)"};
		ImGui::TableNextRow();
		ImGui::TableNextColumn(); ImGui::TextDisabled("CPU");
		for(int i = 0; i < BaseProject::PH_COUNT; i++) {
			row(names[i], "%.2f ms", cpuSmooth[i]);
			if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tips[i]);
		}
		ImGui::TableNextRow();
		ImGui::TableNextColumn(); ImGui::TextDisabled("GPU");
		if(ctx.app->gpuLastSections > 1) {
			// Sections marked with gpuTimestamp() in recordCommandBuffer
			for(int k = 1; k < ctx.app->gpuLastSections && k <= (int)ctx.app->gpuSectionNames.size(); k++) {
				row((ctx.app->gpuSectionNames[k - 1] + " pass").c_str(), "%.2f ms", gpuSmooth[k]);
			}
			row("total", "%.2f ms", gpuSmooth[0]);
		} else {
			row("(no timestamps on this device)", "");
		}
		ImGui::EndTable();
	}

	if(ImGui::BeginTable("renderer", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH)) {
		ImGui::TableSetupColumn("");
		ImGui::TableSetupColumn("visible objects");
		ImGui::TableSetupColumn("draw calls");
		ImGui::TableHeadersRow();
		const char *passNames[RENDER_PASSES] = {"shadow", "main", "probe"};
		for(int p = 0; p < PASS_PROBE; p++) {		// (the probe pass runs only at load)
			ImGui::TableNextRow();
			ImGui::TableNextColumn(); ImGui::TextUnformatted(passNames[p]);
			ImGui::TableNextColumn(); ImGui::Text("%d / %d", ctx.renderer->visibleCount(p), ctx.renderer->objectCount());
			ImGui::TableNextColumn(); ImGui::Text("%d", ctx.renderer->drawCallsCount(p));
		}
		ImGui::EndTable();
	}
}

void DebugPanel::lightingSection() {
	if(!ImGui::CollapsingHeader("Lighting", ImGuiTreeNodeFlags_DefaultOpen)) return;

	const Environment &env = *ctx.environment;
	const int current = env.index();
	if(ImGui::BeginCombo("Environment", env.name(current).c_str())) {
		for(int i = 0; i < env.count(); i++) {
			if(ImGui::Selectable(env.name(i).c_str(), i == current)) ctx.setEnvironment(i);
		}
		ImGui::EndCombo();
	}
	helpMarker("The time of day: sky, sun, ambient light (scene.json \"environments\").\n"
			   "Also key 0 (next one). The torches switch on at night.");
	ImGui::Checkbox("HDR sky", &settings.hdrSky);
	helpMarker("The sky and its reflection on the water from HDR radiance maps (Poly Haven .hdr),\n"
			   "with the real brightness of the sun. Off: the same sky as an 8-bit image would hold it, clipped at\n"
			   "white and quantized at the current exposure (for comparisons: only the dynamic range changes).");
	ImGui::Checkbox("Emissive materials", &settings.emissive);
	helpMarker("Light emitted by the materials themselves: the statue's glow, the lanterns' glass (only while\n"
			   "their light is on). It lights nothing else: the lanterns have their point lights for that.");
	{
		const SkyMeasurement &m = env.measurement();
		ImGui::TextDisabled("map's sun: elevation %.1f deg, E_sun/E_sky %.2f", m.sunElevationDeg,
							luminance(m.sunIlluminance) / std::max(luminance(m.skyIlluminance), 1e-6f));
		ImGui::TextDisabled("sun light %.2f  ambient %.3f  sky scale %.3f  sky yaw %.1f deg", luminance(env.sun().color),
							luminance(env.ambient()), env.skyScale(), env.skyYawDeg());
		const SH9 &E = env.irradiance(settings.iblSyntheticGround);
		ImGui::TextDisabled("sky irradiance (lux): up %.3g  down %.3g  ground albedo %.2f", luminance(E.eval({0, 1, 0})),
							luminance(E.eval({0, -1, 0})), luminance(env.groundAlbedo()));
	}
	ImGui::TextUnformatted("Sky light");
	ImGui::RadioButton("constant", &settings.ibl, 0);
	ImGui::SameLine();
	ImGui::RadioButton("SH9 irradiance", &settings.ibl, 1);
	ImGui::SameLine();
	ImGui::RadioButton("+ specular IBL", &settings.ibl, 2);

	ImGui::Checkbox("synthetic ground", &settings.iblSyntheticGround);
	helpMarker("The sky's light (shaders/lib/lighting.glsl, skyLighting).\n"
			   "constant: E_sky, the sky's illuminance on the horizontal ground, for every normal, on the diffuse albedo.\n"
			   "SH9 irradiance: the environment projected on spherical harmonics (diffuse image-based lighting):\n"
			   "every normal gets the light of the sky it faces, with its color, without the sun's disc (the\n"
			   "sun light carries it, with its shadow).\n"
			   "+ specular IBL: the sky also reflected by the specular lobe (split sum: the prefiltered cube map at\n"
			   "the roughness's level times the lobe's albedo F0 A + B from the DFG table); the diffuse gets 1 - (F0 A + B).\n"
			   "synthetic ground: below the horizon a uniform ground of albedo \"groundAlbedo\" (scene.json, default\n"
			   "0.18), lit by this environment's sun and sky; off: the sky map's own ground (the specular IBL's\n"
			   "cube maps are baked again: a short pause).");
	{
		bool prefilteredSky = settings.skyLod >= 0.0f;
		if(ImGui::Checkbox("sky from the prefiltered cube", &prefilteredSky)) settings.skyLod = prefilteredSky ? 0.0f : -1.0f;
		if(prefilteredSky) {
			ImGui::SameLine();
			ImGui::SetNextItemWidth(160);
			ImGui::SliderFloat("level", &settings.skyLod, 0.0f, (float)(SkyIBL::LEVELS - 1), "%.2f");
		}
		helpMarker("The sky drawn from the specular IBL's prefiltered cube map (render/SkyIBL): what the reflections\n"
				   "see. Level 0: the sky itself without the sun's disc and with the synthetic ground; level m: blurred\n"
				   "by the GGX lobe of roughness m / 5 (no seams between the cube's faces, no sun).");
	}

	ImGui::TextUnformatted("Debug view");
	ImGui::RadioButton("off", &settings.lightingView, 0);
	ImGui::SameLine();
	ImGui::RadioButton("sun shadow", &settings.lightingView, 1);
	ImGui::SameLine();
	ImGui::RadioButton("torch range", &settings.lightingView, 2);
	helpMarker("sun shadow: white where the sun lights the surface, black in shadow.\n"
			   "torch range: white within 4 units of a point light.\n"
			   "Applies to buildings, props, characters, terrain and grass.");
	ImGui::TextUnformatted("Specular distribution");
	ImGui::RadioButton("Blinn-Phong", &settings.brdf, 0);
	ImGui::SameLine();
	ImGui::RadioButton("GGX (Blinn-Phong's size)", &settings.brdf, 1);
	ImGui::SameLine();
	ImGui::RadioButton("GGX", &settings.brdf, 2);
	helpMarker("The microfacet distribution of the BRDF (shaders/lib/brdf.glsl).\n"
			   "Blinn-Phong: normalized, exponent 256 * (1 - roughness).\n"
			   "GGX (Blinn-Phong's size): GGX with the alpha whose highlight core matches that exponent,\n"
			   "alpha = sqrt(2 / (n + 2)): the same highlights, with GGX's long tail.\n"
			   "GGX: alpha = roughness^2, the roughness the materials are authored for, with the exact\n"
			   "height-correlated Smith visibility of the same alpha (the default).");
	ImGui::Checkbox("multiple scattering", &settings.multiScatter);
	helpMarker("The energy that single-scattering GGX loses between the microfacets (up to ~40% for a rough metal)\n"
			   "given back: the lights' lobe scaled by 1 + F0 (1 / E_ss - 1) (Turquin 2019), the sky's by the\n"
			   "multiple-scattering term of Fdez-Aguera 2019. Check it with the furnace view: rough white metal\n"
			   "spheres turn grey without it, white with it.");
	ImGui::Checkbox("reflection probes", &settings.probes);
	helpMarker("Local reflection probes (scene.json \"probes\", render/ReflectionProbes): cube maps of the yard captured\n"
			   "at load for every environment. Inside their influence boxes the reflections show the yard, the stalls and,\n"
			   "at night, the fires (box-projected: parallax-corrected on the box of the yard), blended with the sky\n"
			   "towards their edges. Off: the sky everywhere. Views: \"probe influence\", \"mirror\", \"probe capture\".");
	ImGui::Checkbox("specular occlusion", &settings.specOcclusion);
	helpMarker("The sky's reflection attenuated where the surface cannot see the sky (shaders/lib/lighting.glsl,\n"
			   "specularOcclusion): from the AO map, the view angle and the roughness (Lagarde 2014), and where the\n"
			   "normal map bends the reflection below the surface (horizon occlusion). Without it, crevices of\n"
			   "metals and the lower side of bumps show thin bright rims of sky. View: \"spec. occlusion\".");
	ImGui::TextUnformatted("Material view");
	ImGui::RadioButton("diffuse", &settings.lightingView, 3);
	ImGui::SameLine();
	ImGui::RadioButton("F0", &settings.lightingView, 4);
	ImGui::SameLine();
	ImGui::RadioButton("roughness", &settings.lightingView, 5);
	ImGui::SameLine();
	ImGui::RadioButton("occlusion", &settings.lightingView, 6);
	ImGui::SameLine();
	ImGui::RadioButton("normal", &settings.lightingView, 7);
	ImGui::SameLine();
	ImGui::RadioButton("validation", &settings.lightingView, 8);
	ImGui::SameLine();
	ImGui::RadioButton("sky light", &settings.lightingView, 9);
	ImGui::SameLine();
	ImGui::RadioButton("sky reflections", &settings.lightingView, 10);
	ImGui::SameLine();
	ImGui::RadioButton("furnace", &settings.lightingView, 11);
	ImGui::SameLine();
	ImGui::RadioButton("spec. occlusion", &settings.lightingView, 12);
	ImGui::RadioButton("probe influence", &settings.lightingView, 15);
	ImGui::SameLine();
	ImGui::RadioButton("mirror", &settings.lightingView, 14);
	ImGui::SameLine();
	ImGui::RadioButton("probe capture", &settings.lightingView, 13);
	if(settings.lightingView == 13) {
		ImGui::SameLine();
		ImGui::SetNextItemWidth(120);
		ImGui::SliderInt("probe", &settings.probeDebug, 0, ReflectionProbes::MAX - 1);
	}
	helpMarker("What the BRDF receives, decoded from each material's textures and factors, shown as it is\n"
			   "(no exposure, no tone mapping).\n"
			   "diffuse: the diffuse albedo, as the texture looks.\n"
			   "F0, roughness, occlusion: the value itself (a pixel of code 10 is 10/255).\n"
			   "normal: the shading normal in world space, n * 0.5 + 0.5 (x red, y green, z blue).\n"
			   "validation: values no real material has. Magenta: F0 between 0.08 and 0.5 (neither a\n"
			   "dielectric nor a metal). Yellow: a metal (F0 >= 0.5) with a diffuse color. Red: diffuse\n"
			   "albedo above 0.9; blue: below 0.03. Grey: plausible (the albedo's luminance).\n"
			   "sky light: only the sky's diffuse light, on white surfaces (occlusion * E(n) / pi), exposed and\n"
			   "tone mapped like the image: the shape of the ambient light.\n"
			   "sky reflections: only the sky's specular reflection (the split sum), exposed and tone mapped.\n"
			   "furnace: every surface a white metal (F0 = 1, its own roughness) in a uniform white environment:\n"
			   "white where the BRDF conserves energy, grey where it loses some (the value: code 255 = 1).\n"
			   "spec. occlusion: the share of the sky's reflection kept by the specular and horizon occlusion.\n"
			   "probe capture: what a reflection probe saw (scene.json \"probes\", captured at load), projected back on\n"
			   "the scene from its capture point: around the probe the image must look like the normal one.\n"
			   "probe influence: red, green, blue, yellow where probes 0, 1, 2, 3 (scene.json order) are reflected,\n"
			   "grey where the sky is.\n"
			   "mirror: every surface a smooth white metal lit by its reflections only (probes and sky).");
	ImGui::Checkbox("material test spheres", &settings.materialTest);
	helpMarker("A grid of spheres by the archery field (x 45..49, z -94.5..-97.5): roughness 0 to 1 from left\n"
			   "to right; rows from the front: dielectric grey (albedo 0.5), iron, gold, and dielectric albedos\n"
			   "0.04, 0.17, 0.40, 0.55, 0.85. Hidden underground otherwise.");

	ImGui::TextUnformatted("Display view (HDR image)");
	ImGui::RadioButton("normal", &settings.displayView, 0);
	ImGui::SameLine();
	ImGui::RadioButton("invalid pixels", &settings.displayView, 2);
	ImGui::SameLine();
	ImGui::RadioButton("false color", &settings.displayView, 3);
	ImGui::SameLine();
	ImGui::RadioButton("bloom", &settings.displayView, 4);
	helpMarker("invalid pixels: NaN, infinite or negative values of the HDR image in magenta.\n"
			   "false color: luminance in stops (EV) relative to mid-grey (0.18), one color per stop.\n"
			   "bloom: the glow image alone, at full strength (with the bloom on).");
	if(settings.displayView == 3) {
		// The colors of falseColor() in shaders/post/final.frag
		static const ImVec4 FALSE_COLOR_BANDS[11] = {
			{0.10f, 0.00f, 0.20f, 1}, {0.35f, 0.00f, 0.60f, 1}, {0.00f, 0.10f, 0.90f, 1}, {0.00f, 0.50f, 1.00f, 1},
			{0.00f, 0.80f, 0.80f, 1}, {0.10f, 0.80f, 0.10f, 1}, {0.70f, 0.90f, 0.10f, 1}, {1.00f, 0.90f, 0.00f, 1},
			{1.00f, 0.55f, 0.00f, 1}, {1.00f, 0.10f, 0.00f, 1}, {1.00f, 1.00f, 1.00f, 1}
		};
		for(int i = 0; i < 11; i++) {
			if(i > 0) ImGui::SameLine(0.0f, 2.0f);
			ImGui::PushID(i);
			// (The swatches are display colors: the UI does not encode them, as the final pass does not)
			ImGui::ColorButton("##ev", FALSE_COLOR_BANDS[i], ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoBorder, ImVec2(18, 18));
			ImGui::PopID();
			if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s%d EV%s", i - 5 > 0 ? "+" : "", i - 5, i == 0 ? " or less" : i == 10 ? " or more" : "");
		}
		ImGui::SameLine();
		ImGui::TextDisabled("-5 .. +5 EV");
	}
}

void DebugPanel::toneMappingSection() {
	if(!ImGui::CollapsingHeader("Tone mapping", ImGuiTreeNodeFlags_DefaultOpen)) return;

	const int env = ctx.environment->index();
	AutoExposure &ae = *ctx.autoExposure;
	ImGui::Checkbox("Automatic exposure", &settings.autoExposure);
	helpMarker("The camera's EV100 follows the image: the average luminance of the pixels between two percentiles\n"
			   "of the histogram (the band) is exposed at the mid-tones, within the environment's range, and the\n"
			   "exposure adapts over time (faster towards brighter scenes). Off: the fixed EV100 below.");
	if(settings.autoExposure) {
		ImGui::Text("EV100 %.2f  (target %.2f, range %.1f .. %.1f)", ae.ev100(), ae.targetEV100(),
					ctx.environment->autoMinEV100(), ctx.environment->autoMaxEV100());
		float band[2] = {ae.settings.lowPercentile * 100.0f, ae.settings.highPercentile * 100.0f};
		if(ImGui::SliderFloat2("Metered band (%)", band, 0.0f, 100.0f, "%.0f")) {
			ae.settings.lowPercentile = std::min(band[0], band[1] - 1.0f) / 100.0f;
			ae.settings.highPercentile = std::max(band[1], band[0] + 1.0f) / 100.0f;
		}
		ImGui::SliderFloat("Adaptation to brighter (1/s)", &ae.settings.speedBrighter, 0.1f, 10.0f, "%.1f");
		ImGui::SliderFloat("Adaptation to darker (1/s)", &ae.settings.speedDarker, 0.1f, 10.0f, "%.1f");
	} else if(env >= 0 && env < (int)settings.ev100.size()) {
		ImGui::SliderFloat("Exposure (EV100)", &settings.ev100[env], -12.0f, 18.0f, "%.1f");
		helpMarker("The camera's exposure value at ISO 100, as on a light meter: HIGHER = DARKER image.\n"
				   "Sunny day ~15, sunset ~9, a lit room ~7, moonlight ~-3. The shaders multiply their result by\n"
				   "1 / (1.2 * 2^EV100) when they write it (pre-exposure).\n"
				   "Each environment keeps its own value (this one: the current one). Ctrl+click to type a value.");
	}
	ImGui::SliderFloat("Exposure compensation (EV)", &settings.exposureCompensation, -4.0f, 4.0f, "%+.1f");
	helpMarker("Stops added to the exposure: +1 = twice as bright. Applies to both modes.");

	histogramPlot();

	using Op = PostProcess::ToneMapper;
	if(ImGui::BeginCombo("Operator", PostProcess::toneMapperName((Op)settings.toneMapper))) {
		for(int i = 0; i < (int)Op::COUNT; i++) {
			if(ImGui::Selectable(PostProcess::toneMapperName((Op)i), i == settings.toneMapper)) settings.toneMapper = i;
		}
		ImGui::EndCombo();
	}
	helpMarker("Clamp: values above 1 are cut (the old pipeline).\n"
			   "Reinhard: x / (1 + x), white only at infinity: low contrast, greyish.\n"
			   "Reinhard extended: reaches white at the white point.\n"
			   "Hable (Uncharted 2): the first filmic game curve; toe (deeper shadows) and soft shoulder.\n"
			   "ACES (Narkowicz): a cheap fit of the film-industry ACES look: contrasty and saturated.\n"
			   "ACES (Hill): a closer fit, in ACES' own color space (two matrices around the curve).\n"
			   "AgX: Blender's default view (4.0+): a log-space sigmoid on slightly desaturated primaries;\n"
			   "  the most stable hues on the way to white, low contrast without a look.\n"
			   "Khronos PBR Neutral: identity up to ~0.8 (base colors shown as they are), then a shoulder\n"
			   "  that desaturates towards white. Low contrast by design.");
	if(settings.toneMapper == (int)Op::AgX) {
		ImGui::Checkbox("Punchy look", &settings.agxPunchy);
		helpMarker("AgX's Punchy look: more contrast (power 1.35) and saturation (1.4). Per-channel mode only.");
	}
	if(settings.toneMapper == (int)Op::ReinhardExtended) {
		ImGui::SliderFloat("White point", &settings.whitePoint, 1.0f, 32.0f, "%.1f", ImGuiSliderFlags_Logarithmic);
		helpMarker("The exposed value that becomes white: everything above it is clipped.");
	}

	ImGui::TextUnformatted("Applied");
	ImGui::RadioButton("per channel", &settings.toneMapMode, (int)PostProcess::ToneMapMode::PerChannel);
	ImGui::SameLine();
	ImGui::RadioButton("luminance", &settings.toneMapMode, (int)PostProcess::ToneMapMode::Luminance);
	ImGui::SameLine();
	ImGui::RadioButton("mix", &settings.toneMapMode, (int)PostProcess::ToneMapMode::Mix);
	helpMarker("per channel: the operator's own form: the curve on R, G and B separately (with its color matrices,\n"
			   "  for ACES Hill and AgX; PBR Neutral works on the whole color). Bright colors go to white,\n"
			   "  but their hue drifts.\n"
			   "luminance: the color is scaled by T(Y)/Y. The hue is kept exactly, but bright saturated colors\n"
			   "  never reach white and clip on their strongest channel.\n"
			   "mix: a blend of the two (0 = luminance, 1 = per channel).");
	if(settings.toneMapMode != (int)PostProcess::ToneMapMode::PerChannel) {
		ImGui::Checkbox("Max-RGB norm", &settings.maxRgbNorm);
		helpMarker("Scale by the curve of the largest channel instead of the luminance Y:\n"
				   "no channel ever exceeds 1, but saturated colors never reach white.");
	}
	if(settings.toneMapMode == (int)PostProcess::ToneMapMode::Mix) {
		ImGui::SliderFloat("Mix", &settings.toneMapMix, 0.0f, 1.0f, "%.2f");
	}

	ImGui::Checkbox("Bloom", &settings.bloom);
	helpMarker("The glow around bright areas: a share of every pixel's light spread over a wide area, as the lens\n"
			   "and the eye scatter it (a chain of half-size levels, Jimenez 2014). No threshold: only the bright\n"
			   "areas' glow is visible. Mixed in before the tone mapping.");
	if(settings.bloom) {
		ImGui::SliderFloat("Bloom intensity", &settings.bloomIntensity, 0.0f, 0.3f, "%.3f");
		ImGui::Checkbox("Bloom: Karis-weighted first downsample", &settings.bloomKaris);
		helpMarker("Weights the first downsample by 1 / (1 + brightness): a single very bright pixel (a sun glint\n"
				   "on the water) does not become a bright block of the glow that flickers as it moves.\n"
				   "The difference shows in motion, with the bloom display view.");
	}
	ImGui::Checkbox("Karis-weighted MSAA resolve", &settings.karisResolve);
	helpMarker("Averages the MSAA samples weighted by 1 / (1 + brightness) of their exposed value, so that edges\n"
			   "against bright areas (the sky, fires) keep their antialiasing after tone mapping.\n"
			   "Off: plain average, which lets the bright side dominate the edge pixels.");
	ImGui::Checkbox("Dithering", &settings.dither);
	helpMarker("Adds noise of about one 8-bit step before the output is quantized: the steps (banding) of\n"
			   "smooth dark gradients, such as the night sky, turn into an invisible fine grain.");
}

/* The luminance histogram of a recent frame (bars: the share of the pixels per bin, on a square-root scale so that
 * the small groups stay visible), with the luminance that the current exposure maps to middle grey */
void DebugPanel::histogramPlot() {
	const ExposureMeter &m = *ctx.meter;
	if(!m.valid()) return;
	float values[ExposureMeter::BINS];
	float peak = 0.0f;
	for(int i = 0; i < ExposureMeter::BINS; i++) {
		values[i] = std::sqrt((float)m.bins()[i] / (float)m.pixels());
		peak = std::max(peak, values[i]);
	}
	ImGui::TextUnformatted("Luminance histogram");
	helpMarker("The pixels of the image by their luminance (log2 of nits, from 6e-5 to 6.7e7: 40 stops),\n"
			   "measured on the GPU and read back a couple of frames later. Square-root scale.\n"
			   "White line: the luminance the current exposure shows as middle grey (0.18).\n"
			   "Automatic exposure: the metered band (blue) and its average (yellow).");
	ImGui::PlotHistogram("##luminance", values, ExposureMeter::BINS, 0, nullptr, 0.0f, peak, ImVec2(-1.0f, 70.0f));
	const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
	auto xOf = [&](float log2L) {
		return lo.x + (hi.x - lo.x) * std::clamp(ExposureMeter::log2ToBin(log2L) / ExposureMeter::BINS, 0.0f, 1.0f);
	};
	ImDrawList *dl = ImGui::GetWindowDrawList();
	if(settings.autoExposure) {
		// The metered band (between the two percentiles) and its average
		const AutoExposure &ae = *ctx.autoExposure;
		const float a = xOf(m.percentile(ae.settings.lowPercentile)), b = xOf(m.percentile(ae.settings.highPercentile));
		dl->AddRectFilled(ImVec2(a, lo.y), ImVec2(b, hi.y), IM_COL32(80, 160, 255, 60));
		dl->AddLine(ImVec2(xOf(ae.meteredLog2()), lo.y), ImVec2(xOf(ae.meteredLog2()), hi.y), IM_COL32(255, 210, 60, 230), 2.0f);
	}
	const float midGrey = std::log2(0.18f / *ctx.exposure);		// the luminance shown as 0.18
	dl->AddLine(ImVec2(xOf(midGrey), lo.y), ImVec2(xOf(midGrey), hi.y), IM_COL32(255, 255, 255, 220), 2.0f);
	ImGui::TextDisabled("middle grey at %.3g nits", std::exp2(midGrey));
}

void DebugPanel::cameraSection() {
	if(!ImGui::CollapsingHeader("Camera & culling", ImGuiTreeNodeFlags_DefaultOpen)) return;
	ViewControls &view = *ctx.view;

	int mode = (int)view.getViewMode();
	if(ImGui::BeginCombo("View mode", ViewControls::viewModeName(view.getViewMode()))) {
		for(int i = 0; i < (int)ViewMode::COUNT; i++) {
			if(ImGui::Selectable(ViewControls::viewModeName((ViewMode)i), i == mode)) view.setViewMode((ViewMode)i);
		}
		ImGui::EndCombo();
	}
	helpMarker("Also key 2 (next view mode).");

	bool freeCam = view.isFreeCamera();
	if(ImGui::Checkbox("Free camera", &freeCam)) view.setFreeCamera(freeCam);
	helpMarker("A camera detached from the player, who stands still: W/A/S/D move, R/F up and down, "
			   "mouse or arrows look, Shift 4x faster.\nThe scene is drawn from it but still CULLED with the "
			   "player's camera, so you can see what the culling removes.");
	if(freeCam) {
		const glm::vec3 p = view.getFreeCameraPos();
		ImGui::Text("pos (%.2f, %.2f, %.2f)  yaw %.1f  pitch %.1f", p.x, p.y, p.z,
					view.getFreeCameraYawDeg(), view.getFreeCameraPitchDeg());
		if(ImGui::Button("Copy pose as CG_FREECAM")) {
			char buf[128];
			snprintf(buf, sizeof(buf), "CG_FREECAM=%.2f,%.2f,%.2f,%.1f,%.1f", p.x, p.y, p.z,
					 view.getFreeCameraYawDeg(), view.getFreeCameraPitchDeg());
			ImGui::SetClipboardText(buf);
		}
		helpMarker("Copies the pose in the format of the CG_FREECAM environment variable, to take the same "
				   "screenshot again (with CG_BENCH_FRAMES, CG_SHOT and CG_SHOT_FRAME).");
		bool cullFree = view.isCullingWithFreeCamera();
		if(ImGui::Checkbox("Cull with the free camera", &cullFree)) view.setCullingWithFreeCamera(cullFree);
		helpMarker("Culling and shadows follow the free camera instead of the player's camera, to look at places "
				   "far from the player (CG_FREECAM_CULL=1 at start-up).");
	}

	bool frozen = view.isCullingFrozen();
	if(ImGui::Checkbox("Freeze culling", &frozen)) view.setCullingFrozen(frozen);
	helpMarker("The culling camera stops and keeps the visible set of this moment.");

	ImGui::Checkbox("Frustum volumes", &settings.showFrustumLines);
	helpMarker("Shown with the free camera or the frozen culling: culling frustum (yellow, red when frozen), "
			   "its footprint on the ground (magenta), the shadow-map box (cyan).");
	ImGui::BeginDisabled(!settings.showFrustumLines);
	ImGui::SameLine();
	ImGui::Checkbox("filled", &settings.showFrustumFaces);
	ImGui::EndDisabled();
}

void DebugPanel::playerSection() {
	if(!ImGui::CollapsingHeader("Player")) return;

	const glm::vec3 p = ctx.physics->getPlayerPosition();
	ImGui::Text("position (%.2f, %.2f, %.2f)", p.x, p.y, p.z);

	bool fly = settings.flyMode;
	if(ImGui::Checkbox("Fly mode", &fly)) setFlyMode(fly);
	helpMarker("No gravity nor inertia, R / F move up and down; the player still collides.");

	FootIK &ik = *ctx.footIK;
	ImGui::BeginDisabled(!ik.available());
	bool ikOn = ik.isActive();
	if(ImGui::Checkbox("Foot IK", &ikOn)) ik.setActive(ikOn);
	ImGui::EndDisabled();
	helpMarker("Two-bone IK placing the feet on the ground (CG_NOIK=1 starts with it off).");
	if(ik.enabled()) {
		ImGui::SameLine();
		ImGui::TextDisabled("L %+.2f  R %+.2f  pelvis %+.2f", ik.getFootCorrection(0), ik.getFootCorrection(1), ik.getPelvisCorrection());
	}

	bool smoothing = ctx.player->getStepSmoothing();
	if(ImGui::Checkbox("Step smoothing", &smoothing)) ctx.player->setStepSmoothing(smoothing);
	helpMarker("Smooths the visual jump of the model when the capsule climbs a step (CG_NOSTEPSMOOTH=1 starts with it off).");

	// Animation clips of the player (the game's own logic switches them again when the player moves)
	Character &character = *ctx.player->getCharacter();
	const std::vector<std::string> clips = character.getStateNames();
	if(!clips.empty()) {
		animClip = std::min(animClip, (int)clips.size() - 1);
		if(ImGui::BeginCombo("##clip", clips[animClip].c_str())) {
			for(int i = 0; i < (int)clips.size(); i++) {
				if(ImGui::Selectable(clips[i].c_str(), i == animClip)) animClip = i;
			}
			ImGui::EndCombo();
		}
		ImGui::SameLine();
		if(ImGui::Button("Play clip")) character.getAnimBlender()->Start(animClip, 0.5);
		helpMarker("Plays an animation clip of the player, to check it. Moving switches back to the game's animations.");
	}
}

void DebugPanel::displaySection() {
	if(!ImGui::CollapsingHeader("Display")) return;
	bool hud = ctx.hud->isVisible();
	if(ImGui::Checkbox("HUD text", &hud)) ctx.hud->setVisible(hud);
	helpMarker("The game's text: view mode, interaction prompts, dialogues.");
	if(ctx.placementVisible) {
		ImGui::Checkbox("Placement tool", ctx.placementVisible);
		helpMarker("Move objects live (right-click to select) and save their positions into scene.json.");
	}
}

void DebugPanel::controlsSection() {
	if(!ImGui::CollapsingHeader("Controls")) return;
	if(ImGui::BeginTable("keys", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
		const char *keys[][2] = {
			{"W A S D", "move (the camera's direction is forward)"},
			{"Shift (held)", "run"},
			{"Space", "jump"},
			{"Mouse drag, arrows", "rotate the camera"},
			{"E", "talk to the nearest character / continue"},
			{"Z", "use the nearest interactive object"},
			{"2", "next camera mode"},
			{"0", "next environment (time of day)"},
			{"F1", "show / hide this panel"},
		};
		for(auto &k : keys) row(k[0], "%s", k[1]);
		ImGui::EndTable();
	}
}
