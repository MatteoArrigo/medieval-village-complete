#include "scene/Environment.hpp"
#include "scene/Assets.hpp"
#include <iostream>
#include <map>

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
		if(!onlyKeys(j, {"name", "sky", "sky8bit", "sun", "skyIlluminance", "exposureEV", "night"}, what)) return false;

		// The sky maps
		const std::string skyId = j.value("sky", "");
		const FloatImage *pixels = assets.hdrImage(skyId);
		if(pixels == nullptr) {
			std::cout << what << ": sky '" << skyId << "' is not an HDR texture (format H), or its pixels were released\n";
			return false;
		}
		e.sky = assets.texture(skyId);
		e.sky8bit = assets.texture(j.value("sky8bit", skyId));		// (without an 8-bit version: the HDR map)
		if(e.sky8bit == nullptr) {
			std::cout << what << ": unknown texture '" << j["sky8bit"] << "'\n";
			return false;
		}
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
		e.sun.color = Y > 0.0f ? color / Y * illuminance : glm::vec3(0.0f);		// luminance = the target illuminance
		// The sky turned so that its sun is at the sun's azimuth
		e.skyYawDeg = fromSky ? m.sunAzimuthDeg - e.sun.azimuthDeg : 0.0f;

		// The map's scale: from the target sky illuminance, or else from the target sun illuminance
		const float Esky = luminance(m.skyIlluminance), Esun = luminance(m.sunIlluminance);
		if(j.contains("skyIlluminance")) {
			e.skyScale = j["skyIlluminance"].get<float>() / std::max(Esky, 1e-6f);
		} else if(fromSky && illuminance > 0.0f) {
			e.skyScale = illuminance / std::max(Esun, 1e-6f);
		} else {
			std::cout << what << ": \"skyIlluminance\" is required (unless the sun comes from the sky)\n";
			return false;
		}
		/* Ambient: the radiance of a Lambertian surface lit by the whole sky is albedo * E_sky / pi. The shaders
		 * multiply the materials' ambient factor (aoFactor, 0.5 for most of them) by this, so the reference 0.5
		 * gives exactly albedo * E_sky / pi */
		e.ambient = m.skyIlluminance * e.skyScale / (glm::pi<float>() * 0.5f);
		e.exposureEV = j.value("exposureEV", 0.0f);
		e.night = j.value("night", false);
		envs.push_back(e);
	}
	return true;
}
