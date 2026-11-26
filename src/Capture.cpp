#include "Capture.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>

namespace fs = std::filesystem;

namespace {
glm::vec3 vec3(const nlohmann::json &j) { return glm::vec3(j[0].get<float>(), j[1].get<float>(), j[2].get<float>()); }

/** Catmull-Rom interpolation between p1 and p2 (p0, p3: the neighbouring keys) */
template <class T>
T catmullRom(const T &p0, const T &p1, const T &p2, const T &p3, float t) {
	const float t2 = t * t, t3 = t2 * t;
	return 0.5f * ((2.0f * p1) + (-p0 + p2) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
				   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

double mean(const std::vector<double> &v, size_t from) {
	if(v.size() <= from) return 0.0;
	return std::accumulate(v.begin() + from, v.end(), 0.0) / double(v.size() - from);
}
double percentile(const std::vector<double> &v, size_t from, double p) {
	if(v.size() <= from) return 0.0;
	std::vector<double> s(v.begin() + from, v.end());
	std::sort(s.begin(), s.end());
	return s[std::min(s.size() - 1, size_t(p * s.size()))];
}
}

bool Capture::parseItem(const json &j, bool isPath, Item &it) {
	if(!j.contains("name")) {
		std::cout << "CG_CAPTURE: an item without \"name\"\n";
		return false;
	}
	it.name = j["name"].get<std::string>();
	it.isPath = isPath;
	it.sun = j.value("sun", 0);
	it.hidePlayer = j.value("hidePlayer", !j.contains("walk"));
	if(j.contains("settings")) it.settings = j["settings"];
	if(!isPath) {
		if(!j.contains("camera") || j["camera"].size() != 5) {
			std::cout << "CG_CAPTURE: shot " << it.name << ": \"camera\" must be [x, y, z, yawDeg, pitchDeg]\n";
			return false;
		}
		const json &c = j["camera"];
		it.pos = vec3(c);
		it.yaw = c[3].get<float>();
		it.pitch = c[4].get<float>();
		return true;
	}
	it.fps = j.value("fps", 30);
	if(j.contains("walk")) {
		// scripted walk: the player starts at "player" [x, y, z, yawDeg] and follows the CG_AUTOWALK script
		const json &w = j["walk"];
		if(!w.contains("player") || w["player"].size() != 4 || !w.contains("script")) {
			std::cout << "CG_CAPTURE: path " << it.name << ": \"walk\" needs \"player\" [x, y, z, yawDeg] and \"script\"\n";
			return false;
		}
		it.walk = true;
		it.player = glm::vec4(vec3(w["player"]), w["player"][3].get<float>());
		it.script = w["script"].get<std::string>();
		it.duration = j.value("duration", 10.0f);
		return true;
	}
	// camera keys: [t, x, y, z, yawDeg, pitchDeg]
	if(!j.contains("keys") || j["keys"].size() < 2) {
		std::cout << "CG_CAPTURE: path " << it.name << ": needs at least 2 \"keys\" [t, x, y, z, yawDeg, pitchDeg]\n";
		return false;
	}
	float lastYaw = 0.0f;
	for(const json &k : j["keys"]) {
		if(k.size() != 6) {
			std::cout << "CG_CAPTURE: path " << it.name << ": a key is not [t, x, y, z, yawDeg, pitchDeg]\n";
			return false;
		}
		it.keyTime.push_back(k[0].get<float>());
		it.keyPos.emplace_back(k[1].get<float>(), k[2].get<float>(), k[3].get<float>());
		// yaw unwrapped: the camera turns the short way between two keys
		float yaw = k[4].get<float>();
		if(!it.keyAngles.empty()) {
			while(yaw - lastYaw > 180.0f) yaw -= 360.0f;
			while(yaw - lastYaw < -180.0f) yaw += 360.0f;
		}
		lastYaw = yaw;
		it.keyAngles.emplace_back(yaw, k[5].get<float>());
	}
	it.duration = j.value("duration", it.keyTime.back());
	return true;
}

bool Capture::init(const char *shotsFile, const char *outDir, const Context &context) {
	if(shotsFile == nullptr || shotsFile[0] == 0) return false;
	ctx = context;
	std::ifstream f(shotsFile);
	if(!f) {
		std::cout << "CG_CAPTURE: cannot read " << shotsFile << "\n";
		return false;
	}
	json j;
	try {
		j = json::parse(f);
	} catch(const std::exception &e) {
		std::cout << "CG_CAPTURE: " << shotsFile << ": " << e.what() << "\n";
		return false;
	}
	settleFrames = j.value("settle", 90);
	measureFrames = j.value("measure", 120);
	for(const json &s : j.value("shots", json::array())) {
		Item it;
		if(!parseItem(s, false, it)) return false;
		items.push_back(it);
		// variants: the same shot with other settings (feature on/off), name__suffix
		for(const json &v : s.value("variants", json::array())) {
			Item vi = it;
			vi.variant = true;
			vi.name = it.name + "__" + v.value("suffix", "variant");
			const json vs = v.value("settings", json::object());	// (a named copy: items() of a temporary dangles)
			for(auto &[k, val] : vs.items()) vi.settings[k] = val;
			items.push_back(vi);
		}
	}
	for(const json &p : j.value("paths", json::array())) {
		Item it;
		if(!parseItem(p, true, it)) return false;
		items.push_back(it);
	}
	out = (outDir && outDir[0]) ? outDir : "captures/latest";
	fs::create_directories(out);
	framesOut = (getenv("CG_CAPTURE_FRAMES") && getenv("CG_CAPTURE_FRAMES")[0]) ? getenv("CG_CAPTURE_FRAMES") : out;
	on = !items.empty();
	std::cout << "CG_CAPTURE: " << items.size() << " shots and paths -> " << out << "\n";
	return on;
}

void Capture::start(Item &it) {
	// After a variant: the animation state where it would be without the replay (see Capture.hpp)
	if(replaying && ctx.restoreAnimation && ctx.advanceAnimation) {
		ctx.restoreAnimation(1);
		ctx.advanceAnimation(itemFrames);
	}
	replaying = it.variant && ctx.saveAnimation && ctx.restoreAnimation;
	if(replaying) {
		ctx.saveAnimation(1);
		ctx.restoreAnimation(0);		// the state its shot started from
	} else if(!it.isPath && ctx.saveAnimation) {
		ctx.saveAnimation(0);
	}
	// the settings the previous items changed go back to their values before the capture
	for(auto &[name, value] : defaults) settings[name].set(value);
	for(auto &[name, value] : it.settings.items()) {
		auto s = settings.find(name);
		if(s == settings.end()) {
			std::cout << "CG_CAPTURE: " << it.name << ": unknown setting \"" << name << "\" (ignored)\n";
			continue;
		}
		if(!defaults.count(name)) defaults[name] = s->second.get();
		s->second.set(value);
	}
	ctx.setSun(it.sun);
	ctx.hidePlayer(it.hidePlayer);
	if(it.isPath && it.walk) {
		ctx.placePlayer(glm::vec3(it.player), it.player.w);
		ctx.autowalk("");			// the walk starts after the settle frames
	} else if(it.isPath) {
		float yaw, pitch;
		glm::vec3 pos;
		pathPose(it, 0.0f, pos, yaw, pitch);
		ctx.setCamera(pos, yaw, pitch);
	} else {
		ctx.setCamera(it.pos, it.yaw, it.pitch);
	}
	std::cout << "CG_CAPTURE: " << it.name << "\n";
}

void Capture::pathPose(const Item &it, float t, glm::vec3 &pos, float &yaw, float &pitch) const {
	const auto &T = it.keyTime;
	const int n = int(T.size());
	int i = 0;
	while(i < n - 2 && t > T[i + 1]) i++;
	const float u = std::clamp((t - T[i]) / std::max(1e-6f, T[i + 1] - T[i]), 0.0f, 1.0f);
	const int i0 = std::max(0, i - 1), i3 = std::min(n - 1, i + 2);
	pos = catmullRom(it.keyPos[i0], it.keyPos[i], it.keyPos[i + 1], it.keyPos[i3], u);
	const glm::vec2 a = catmullRom(it.keyAngles[i0], it.keyAngles[i], it.keyAngles[i + 1], it.keyAngles[i3], u);
	yaw = a.x;
	pitch = a.y;
}

void Capture::finishShot(Item &it) {
	const auto &ft = ctx.frameTimes();
	json m;
	m["frame_ms"] = mean(ft, measureStart);
	m["frame_ms_p95"] = percentile(ft, measureStart, 0.95);
	for(size_t k = 0; k < gpuStart.size(); k++) {
		const std::string key = k == 0 ? "total" : ctx.gpuSectionNames[k - 1];
		m["gpu_" + key + "_ms"] = mean(ctx.gpuSection((int)k), gpuStart[k]);
	}
	m["sun"] = it.sun;
	if(!it.settings.empty()) m["settings"] = it.settings;
	metrics[it.name] = m;
}

void Capture::update() {
	if(!on) return;
	if(current >= items.size()) return;
	Item &it = items[current];
	if(frame < 0) {
		start(it);
		frame = 0;
		// a variant starts at the time its shot started; anything else continues the clock
		if(!it.variant) shotStart = elapsed;
		itemStart = it.variant ? shotStart : elapsed;
	}
	clock = (itemStart + frame) / 60.0;
	elapsed++;
	itemFrames = frame + 1;
	if(!it.isPath) {
		if(frame == settleFrames) {
			measureStart = ctx.frameTimes().size();
			gpuStart.clear();
			for(size_t k = 0; k <= ctx.gpuSectionNames.size(); k++) gpuStart.push_back(ctx.gpuSection((int)k).size());
		}
		if(frame == settleFrames + measureFrames) {
			finishShot(it);
			ctx.screenshot(out + "/" + it.name + ".png");
			current++;
			frame = -1;
		} else {
			frame++;
		}
	} else {
		// paths: settle at the first pose, then one image every 60/fps frames (the time step is 1/60 s)
		const int step = std::max(1, 60 / std::max(1, it.fps));
		const int total = int(std::ceil(it.duration * 60.0f));
		const int f = frame - settleFrames;
		if(f == 0) {
			fs::create_directories(framesOut + "/" + it.name);
			if(it.walk) ctx.autowalk(it.script);
		}
		if(f >= 0 && !it.walk) {
			float yaw, pitch;
			glm::vec3 pos;
			pathPose(it, f / 60.0f, pos, yaw, pitch);
			ctx.setCamera(pos, yaw, pitch);
		}
		if(f >= 0 && f % step == 0) {
			char name[32];
			snprintf(name, sizeof(name), "/%05d.tga", f / step);	// uncompressed: fast to write
			ctx.screenshot(framesOut + "/" + it.name + name);
		}
		if(f >= total) {
			if(it.walk) ctx.autowalk("");
			current++;
			frame = -1;
		} else {
			frame++;
		}
	}
	if(current >= items.size()) {
		// (The settings are NOT restored: the screenshot requested above is taken when this frame is rendered,
		// so a last shot with settings would be saved without them. The game quits anyway.)
		std::ofstream m(out + "/metrics.json");
		m << metrics.dump(1) << "\n";
		std::cout << "CG_CAPTURE: done, " << items.size() << " items in " << out << "\n";
		ctx.quit();
	}
}
