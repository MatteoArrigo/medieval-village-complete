#pragma once

#include <string>
#include <vector>
#include <json.hpp>
#include "modules/Starter.hpp"
#include "render/SkyIBL.hpp"

class Renderer;
struct FrameUBO;

/**
 * Local reflection probes (docs/improvements/02.ibl-pbr/06-occlusion-and-local-probes.md, 6.4): cube maps of the scene
 * itself, rendered by the engine from fixed points (scene.json "probes"), once per environment at load, and
 * prefiltered like the sky (SkyIBL::recordPrefilter). A surface inside a probe's influence box reflects the probe
 * instead of the sky: the yard, the stalls and, at night, the fires instead of a black sky.
 *
 * A probe: its capture point (position), the box its surroundings are approximated by for the PARALLAX CORRECTION
 * (box: the yard's palisade, the ground, a ceiling), and its INFLUENCE box with a fade margin (fade, metres inside
 * the box) where it blends with the next probes and the sky.
 *
 * A probe is exact only at its capture point: for a surface elsewhere, what stands between the two is seen from the
 * wrong place (it can even land on the wrong side of the reflection). So the shiny objects get their own probe, at
 * their center, with a small influence box, listed first; the object itself is hidden while its probe is captured
 * ("exclude": the probe stands inside it). A yard-wide probe catches the rest.
 *
 * CAPTURE (main.cpp, captureProbes; per environment, per probe):
 *   the sun's shadow map centered on the probe; for each of the 6 faces: the frame data of a 90-degree camera at the
 *   probe (faceViewProj), the renderer's probe pass (PASS_PROBE: the main pass's shaders on this class's
 *   single-sample SIZE^2 RGBA16F render pass) with the probes off (no recursion) and the sky from the masked
 *   prefiltered cube (no sun disc: the directional light carries it), at the environment's fixed exposure; the face
 *   is copied into a source cube (recordFace); then its mip chain and the prefiltered levels (finishCapture).
 *
 * The probes' cube maps hold pre-exposed values, like the screen (half floats): the shaders divide by the capture's
 * exposure (FrameUBO.probeExposure). They are bound in set 0, binding 8: probeMaps[environment * MAX + probe].
 *
 * What the probes do not see: what moves after the load (characters at their pose then), the torches' flicker
 * (their intensity at the capture), the probes' own reflections (only the sky's).
 */
class ReflectionProbes {
public:
	static constexpr int MAX = 4;						// per environment (= MAX_PROBES in common.glsl)
	static constexpr int SIZE = 256;					// texels per face side
	static constexpr int MAPS = Environment::MAX * MAX;	// = MAX_PROBE_MAPS in common.glsl
	static constexpr float NEAR = 0.05f, FAR = 400.0f;

	struct Probe {
		std::string name;
		glm::vec3 position;
		glm::vec3 boxMin, boxMax;		// parallax box
		// influence: an oriented box (center, half size, its axes: the rotation's columns); [min, max] in the scene
		// file is the same box without rotation
		glm::vec3 influenceCenter, influenceHalf;
		glm::mat3 influenceAxes{1.0f};
		float fade = 1.0f;				// metres inside the influence box over which the probe fades out
		std::vector<std::string> exclude;	// entities hidden while it is captured (the object it stands in)
	};

	/** scene.json "probes" (may be missing: no probes). Returns false (and prints why) on an error */
	bool load(const nlohmann::json &list);
	/** The render pass's description and the cube maps (cleared to black until captured) */
	void init(BaseProject *bp, SkyIBL *ibl, int environments);
	void create() { RP.create(); }			// pipelinesAndDescriptorSetsInit
	void cleanup() { RP.cleanup(); }		// pipelinesAndDescriptorSetsCleanup
	void destroy();

	RenderPass *renderPass() { return &RP; }
	int count() const { return (int)probes.size(); }
	const Probe &probe(int i) const { return probes[i]; }
	/** Set 0, binding 8 */
	std::vector<VkDescriptorImageInfo> maps() const;

	/** The view-projection of face `face` of a cube map at p: the face's texels hold the directions of
	 *  cubeFaceDirection() in shaders/lib/math.glsl, with its x mirrored (recordFace mirrors it back: so the
	 *  triangles keep the winding of the main camera) */
	static glm::mat4 faceViewProj(const glm::vec3 &p, int face);

	/* ---- Capture (main.cpp) ---- */
	void beginCapture();								// the source cube of one probe
	/** Records the probe pass of the renderer's last update() into face `face` of the source cube */
	void recordFace(VkCommandBuffer cb, Renderer &renderer, int face);
	/** Records the prefiltering of the source cube into the probe's map, and releases the source after the wait */
	void recordFinish(VkCommandBuffer cb, int environment, int probe);
	void endCapture();
	void setExposure(int environment, float e) { exposures[environment] = e; }

	/** The probes' data of the frame: geometry, the current environment's maps and exposure, on / off */
	void fill(FrameUBO &u, int environment, bool on, int debugProbe) const;

private:
	BaseProject *BP = nullptr;
	SkyIBL *ibl = nullptr;
	std::vector<Probe> probes;
	std::vector<SkyIBL::Image> cubes;		// [environment * MAX + probe]
	std::vector<float> exposures;			// per environment: the capture's exposure multiplier
	SkyIBL::Image source;
	RenderPass RP;
	std::vector<AttachmentProperties> props;
	std::vector<VkSubpassDependency> deps;
};
