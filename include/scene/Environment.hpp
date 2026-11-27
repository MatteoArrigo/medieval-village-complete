#pragma once

#include <string>
#include <vector>
#include <json.hpp>
#include "modules/Starter.hpp"
#include "render/SkyMeasure.hpp"

class AssetLibrary;

/**
 * The sun (or the moon): a directional light, given by where it is in the sky.
 * Azimuth: angle around the vertical axis, atan2(x, z) of the direction towards the sun (0 = towards +z, 90 =
 * towards +x). Elevation: above the horizon.
 */
struct Sun {
	float azimuthDeg = 0.0f;
	float elevationDeg = 90.0f;
	glm::vec3 color{0.0f};			// rgb illuminance in lux on a surface facing the sun

	/** Its frame: a rotation whose +z axis points towards the sun (the light looks along -z; for the shadow map) */
	glm::mat4 frame() const {
		return glm::rotate(glm::mat4(1.0f), glm::radians(azimuthDeg), glm::vec3(0.0f, 1.0f, 0.0f)) *
			   glm::rotate(glm::mat4(1.0f), glm::radians(-elevationDeg), glm::vec3(1.0f, 0.0f, 0.0f));
	}
	/** Direction towards the sun (unit) */
	glm::vec3 direction() const { return glm::vec3(frame() * glm::vec4(0.0f, 0.0f, 1.0f, 1.0f)); }
};

/**
 * The environments of the scene (the times of day: day, sunset, nights): scene.json's "environments" list, one
 * entry each (see docs/scene-reference.md). An environment is an HDR sky map, the sun derived from it, the ambient
 * light, and a default exposure; one is current at a time.
 *
 * UNITS (photometric, physical): illuminance in lux, luminance in cd/m^2 (nits), the point lights' intensity in
 * candela (scene.json "light"), emission in nits (the materials' emissiveStrength). Colors are linear Rec. 709
 * chromaticities normalized to luminance 1, times one of these magnitudes. The exposure is a camera's EV100
 * (higher = darker), applied as a PRE-EXPOSURE: the shaders compute in these physical units and multiply their result
 * by exposure(EV100) when they write it (toTarget in common.glsl), so the half-float render target holds values
 * around 1 whether the scene is lit by 100000 lux or by 0.002.
 *
 * load() MEASURES each sky map (measureSky: its sun disc's direction and illuminance, the sky's illuminance on the
 * ground) and derives:
 *  - the scale that turns the map's pixels into luminance in nits (each map has its own arbitrary exposure): from
 *    the entry's sky illuminance in lux ("skyIlluminance"), or else from its sun's illuminance in lux
 *  - the sun: it keeps the entry's azimuth (the composition of the shots); with "fromSky" its elevation and color
 *    are the map's disc's, and the sky is turned around the vertical axis to bring the map's sun to that azimuth
 *  - the ambient light: the sky's illuminance on the ground (the constant of the "constant ambient" comparison): a
 *    Lambertian surface reflects albedo * occlusion * E_sky / pi of it
 *  - the diffuse image-based lighting: the sky's irradiance for every normal, as SH9 coefficients in lux in the
 *    world's axes (SphericalHarmonics.hpp), without the sun's disc when the sun light comes from the map, with the
 *    map's ground or a synthetic one ("groundAlbedo", default 0.18)
 *
 * The sky maps are bound with the frame data (set 0, bindings 5 and 6: skyRadiance() in common.glsl), at most MAX.
 */
class Environment {
public:
	static constexpr int MAX = 8;		// = MAX_ENVIRONMENTS in shaders/lib/common.glsl

	/** Reads the list, measures the sky maps (their pixels: AssetLibrary::hdrImage) and derives the lights.
	 *  Returns false (and prints why) on an error in the list */
	bool load(const nlohmann::json &list, const AssetLibrary &assets);

	int count() const { return (int)envs.size(); }
	const std::string &name(int i) const { return envs[i].name; }
	float defaultEV100(int i) const { return envs[i].ev100; }
	/** Automatic exposure in the current environment: the EV100 range it may choose, and its compensation (stops) */
	float autoMinEV100() const { return envs[current].autoMinEV; }
	float autoMaxEV100() const { return envs[current].autoMaxEV; }
	float autoCompensation() const { return envs[current].autoCompensation; }

	/** The exposure multiplier of a camera exposure EV100: 1 / (1.2 * 2^EV100), i.e. the luminance that
	 *  saturates the sensor (ISO 12232, Lagarde and de Rousiers 2014) becomes 1 */
	static float exposure(float ev100) { return 1.0f / (1.2f * std::exp2(ev100)); }

	void select(int i) { if(i >= 0 && i < count()) current = i; }
	int index() const { return current; }

	/** At night the "nightAuto" lights (torches, lanterns) are on */
	bool isNight() const { return envs[current].night; }
	const Sun &sun() const { return envs[current].sun; }
	/** Scale from the current sky map's pixels to nits, and its rotation around the vertical axis (degrees) */
	float skyScale() const { return envs[current].skyScale; }
	float skyYawDeg() const { return envs[current].skyYawDeg; }
	/** Ambient light (rgb): the sky's illuminance on the ground, E_sky, in lux */
	const glm::vec3 &ambient() const { return envs[current].ambient; }
	/** Share of the sun light that the sky map does not contain (0..1): its sun disc carries E_map, so a sun light
	 *  of E_sun > E_map has (E_sun - E_map) / E_sun more. 0 when the sun comes from the map at its own level (day,
	 *  moon); at sunset the clear-sky sun is far stronger than the map's hazy disc. Reflections of the sky (the water)
	 *  add this part as a highlight, so that the sun is reflected once with its full energy */
	float sunOutsideSky() const { return envs[current].sunOutsideSky; }
	/** The sky's irradiance (SH9, lux, world axes: E(n) = sum c_i Y_i(n)), with the synthetic ground or the map's */
	const SH9 &irradiance(bool syntheticGround) const {
		return syntheticGround ? envs[current].irradianceSynthetic : envs[current].irradianceMapGround;
	}
	const glm::vec3 &groundAlbedo() const { return envs[current].groundAlbedo; }
	/** What the specular IBL's cube map of the i-th environment is made of (render/SkyIBL): its sky map turned by its
	 *  yaw, without the sun's disc when the sun light carries it, and with the synthetic ground (map units) */
	struct IBLSource {
		Texture *sky;
		float yawRad;
		bool maskDisc;
		glm::vec3 discDirection;			// the map's axes
		float cosDiscRadius, discThreshold;	// measureSky's criterion: within the radius and above the threshold
		glm::vec3 ringRadiance;				// what replaces the disc (map units)
		glm::vec3 groundRadiance;			// the synthetic ground (map units)
	};
	IBLSource iblSource(int i) const;
	/** The measurement of the current sky map */
	const SkyMeasurement &measurement() const { return envs[current].measurement; }

	/** The sky map to bind: the i-th environment's HDR map, for i < MAX (the slots without an environment repeat
	 *  the first one) */
	Texture *skyTexture(int i) const { return envs[i < count() ? i : 0].sky; }

private:
	struct Entry {
		std::string name;
		Texture *sky = nullptr;
		Sun sun;
		float skyScale = 1.0f, skyYawDeg = 0.0f;
		glm::vec3 ambient{0.0f};
		float ev100 = 0.0f;
		float autoMinEV = 0.0f, autoMaxEV = 0.0f, autoCompensation = 0.0f;
		float sunOutsideSky = 0.0f;
		glm::vec3 groundAlbedo{0.18f};
		glm::vec3 groundRadiance{0.0f};		// L_g of the synthetic ground, nits
		bool sunFromSky = false;
		SH9 irradianceSynthetic, irradianceMapGround;
		bool night = false;
		SkyMeasurement measurement;
	};
	std::vector<Entry> envs;
	int current = 0;
};
