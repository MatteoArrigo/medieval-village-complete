#include "scene/Environment.hpp"
#include "scene/Assets.hpp"
#include <iostream>
#include <map>
#include <cmath>

namespace {
	bool onlyKeys(const nlohmann::json &j, std::initializer_list<const char *> keys, const std::string &what) {
		for(auto it = j.begin(); it != j.end(); ++it) {
			bool known = false;
			for(const char *k : keys) known = known || it.key() == k;
			if(!known) {
				std::cout << what << ": unknown key '" << it.key() << "'\n";
				return false;
			}
		}
		return true;
	}

	glm::vec3 vec3Of(const nlohmann::json &j) {
		return glm::vec3(j[0].get<float>(), j[1].get<float>(), j[2].get<float>());
	}
}

bool Environment::load(const nlohmann::json &list, const AssetLibrary &assets) {
	envs.clear();
	current = 0;
	if(!list.is_array() || list.empty()) {
		std::cout << "environments: a non-empty list is required\n";
		return false;
	}
	if((int)list.size() > MAX) {
		std::cout << "environments: at most " << MAX << " (MAX_ENVIRONMENTS in common.glsl)\n";
		return false;
	}
	std::map<std::string, SkyMeasurement> measured;		// by texture id (environments may share a map)
	for(const auto &j : list) {
		Entry e;
		e.name = j.value("name", "environment " + std::to_string(envs.size()));
		const std::string what = "environment " + e.name;
		if(!onlyKeys(j, {"name", "sky", "sun", "skyIlluminance", "groundAlbedo", "ev100", "autoExposure", "night"}, what)) return false;

		// The sky maps
		const std::string skyId = j.value("sky", "");
		const FloatImage *pixels = assets.hdrImage(skyId);
		if(pixels == nullptr) {
			std::cout << what << ": sky '" << skyId << "' is not an HDR texture (format H), or its pixels were released\n";
			return false;
		}
		e.sky = assets.texture(skyId);
		if(!measured.count(skyId)) measured[skyId] = measureSky(*pixels, skyId);
		const SkyMeasurement &m = measured[skyId];
		if(!m.valid) return false;
		e.measurement = m;

		// The sun: "fromSky" takes its elevation and color from the map's disc
		const nlohmann::json sj = j.value("sun", nlohmann::json::object());
		if(!onlyKeys(sj, {"azimuth", "elevation", "color", "illuminance", "fromSky"}, what + " sun")) return false;
		const bool fromSky = sj.value("fromSky", false);
		const float illuminance = sj.value("illuminance", 0.0f);
		e.sun.azimuthDeg = sj.value("azimuth", 0.0f);
		e.sun.elevationDeg = fromSky ? m.sunElevationDeg : sj.value("elevation", 90.0f);
		glm::vec3 color = fromSky ? m.sunIlluminance : (sj.contains("color") ? vec3Of(sj["color"]) : glm::vec3(1.0f));
		const float Y = luminance(color);
		e.sun.color = Y > 0.0f ? color / Y * illuminance : glm::vec3(0.0f);		// luminance = the illuminance in lux
		// The sky turned so that its sun is at the sun's azimuth
		e.skyYawDeg = fromSky ? m.sunAzimuthDeg - e.sun.azimuthDeg : 0.0f;

		// The map's scale to nits: from the sky's illuminance in lux, or else from the sun's
		const float Esky = luminance(m.skyIlluminance), Esun = luminance(m.sunIlluminance);
		if(j.contains("skyIlluminance")) {
			e.skyScale = j["skyIlluminance"].get<float>() / std::max(Esky, 1e-6f);
		} else if(fromSky && illuminance > 0.0f) {
			e.skyScale = illuminance / std::max(Esun, 1e-6f);
		} else {
			std::cout << what << ": \"skyIlluminance\" is required (unless the sun comes from the sky)\n";
			return false;
		}
		// The part of the sun light that the map's own sun disc (scaled to lux) does not contain
		const float Emap = luminance(m.sunIlluminance) * e.skyScale;
		e.sunOutsideSky = illuminance > Emap ? (illuminance - Emap) / illuminance : 0.0f;
		// Ambient: the sky's illuminance on the ground (the shaders reflect albedo * occlusion * E_sky / pi)
		e.ambient = m.skyIlluminance * e.skyScale;

		/* Diffuse IBL: the sky's irradiance as SH9, in lux, in the world's axes (docs/improvements/02.ibl-pbr/
		 * 05-sun-sky-and-ground.md). The sky without the sun's disc when the sun light comes from it (it already
		 * carries the disc, with its shadow): the disc's pixels are replaced by the ring around it. The ground: the
		 * map's lower hemisphere, or a uniform radiance L_g = rho_g (E_sun sin(elevation) + E_sky) / pi, the light
		 * that a ground of albedo rho_g, lit by this environment's sun and sky, reflects upwards */
		if(j.contains("groundAlbedo")) {
			const nlohmann::json &g = j["groundAlbedo"];
			e.groundAlbedo = g.is_number() ? glm::vec3(g.get<float>()) : vec3Of(g);
		}
		const SH9 sky = (m.shSky + (fromSky ? SH9::uniform(m.ringRadiance, m.discBasis) : m.shDisc)) * e.skyScale;
		const float PI = 3.14159265358979f;
		const glm::vec3 groundLight = e.sun.color * std::max(std::sin(glm::radians(e.sun.elevationDeg)), 0.0f) + e.ambient;
		const glm::vec3 Lg = e.groundAlbedo * groundLight / PI;
		e.groundRadiance = Lg;
		e.sunFromSky = fromSky;
		// From the map's axes to the world's: skyRadiance() samples the map at R(yaw) * world direction
		const float yaw = glm::radians(e.skyYawDeg), c = std::cos(yaw), s = std::sin(yaw);
		const glm::mat3 mapToWorld(glm::vec3(c, 0.0f, s), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(-s, 0.0f, c));
		e.irradianceMapGround = (sky + m.shGround * e.skyScale).rotated(mapToWorld).irradiance();
		e.irradianceSynthetic = (sky + SH9::uniform(Lg, m.lowerBasis)).rotated(mapToWorld).irradiance();
		{
			// Checks in the log: E(up) must match E_sky (plus the ring that fills the disc); E(down) is the ground's;
			// the horizontal irradiance towards the sun and away from it shows the sky's direction
			const SH9 &E = e.irradianceSynthetic;
			const glm::vec3 toSun = e.sun.direction(), side = glm::normalize(glm::vec3(toSun.x, 0.0f, toSun.z) + glm::vec3(1e-6f, 0.0f, 0.0f));
			std::cout << "Environment " << e.name << ": diffuse IBL (lux) E(up) " << luminance(E.eval({0, 1, 0}))
					  << " vs E_sky " << luminance(e.ambient) << ", E(down) map " << luminance(e.irradianceMapGround.eval({0, -1, 0}))
					  << " / synthetic " << luminance(E.eval({0, -1, 0})) << " (ground albedo " << luminance(e.groundAlbedo)
					  << "), horizontal towards the sun " << luminance(E.eval(side)) << " / away " << luminance(E.eval(-side)) << "\n";
		}
		e.ev100 = j.value("ev100", 0.0f);
		// Automatic exposure: the range of EV100 it may choose (default: 4 stops around the fixed exposure) and a
		// compensation in stops (+ = brighter)
		const nlohmann::json aj = j.value("autoExposure", nlohmann::json::object());
		if(!onlyKeys(aj, {"range", "compensation"}, what + " autoExposure")) return false;
		e.autoMinEV = aj.contains("range") ? aj["range"][0].get<float>() : e.ev100 - 4.0f;
		e.autoMaxEV = aj.contains("range") ? aj["range"][1].get<float>() : e.ev100 + 4.0f;
		e.autoCompensation = aj.value("compensation", 0.0f);
		if(e.autoMinEV > e.autoMaxEV) {
			std::cout << what << ": autoExposure range [" << e.autoMinEV << ", " << e.autoMaxEV << "] is empty\n";
			return false;
		}
		e.night = j.value("night", false);
		envs.push_back(e);
	}
	return true;
}

Environment::IBLSource Environment::iblSource(int i) const {
	const Entry &e = envs[i];
	const SkyMeasurement &m = e.measurement;
	IBLSource src;
	src.sky = e.sky;
	src.yawRad = glm::radians(e.skyYawDeg);
	src.maskDisc = e.sunFromSky;
	src.discDirection = m.peakDirection;
	src.cosDiscRadius = std::cos(glm::radians(SkyMeasurement::DISC_RADIUS_DEG));
	src.discThreshold = SkyMeasurement::DISC_FRACTION * m.sunPeak;
	src.ringRadiance = m.ringRadiance;
	src.groundRadiance = e.groundRadiance / std::max(e.skyScale, 1e-30f);
	return src;
}
