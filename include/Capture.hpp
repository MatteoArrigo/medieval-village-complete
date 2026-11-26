#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include <json.hpp>

/**
 * Capture mode (CG_CAPTURE=shots.json, CG_CAPTURE_OUT=directory): renders a list of fixed shots and camera paths in
 * one run, for before/after comparisons of the rendering features. Everything is deterministic: fixed time step of
 * 1/60 s from the start (the same shot list gives the same frames), no HUD, no debug UI, no debug lines.
 *
 *  shot     camera pose + time of day (+ optional settings): it waits "settle" frames (shadows, animations),
 *           measures frame and GPU times over "measure" frames, then saves <out>/<name>.png
 *  variant  the same shot with other settings (feature toggles): <out>/<name>__<suffix>.png
 *  path     a camera path (key poses, Catmull-Rom) or a scripted walk of the player (third person): one image per
 *           frame of the video, <frames>/<name>/00000.tga ... (CG_CAPTURE_FRAMES, default CG_CAPTURE_OUT: made into
 *           a video by tools/capture/capture.py, which puts them on a fast local disk)
 *
 * A variant replays its shot exactly, so that the two differ only by their settings:
 *  - the scene's clock (time()) runs at 1/60 s per frame through the capture, and a variant starts at the time its
 *    shot started: what depends on time (the water's waves, the wind, the flames, the lights' flicker) is the same;
 *  - what is integrated frame by frame (the characters' and props' animations, the rotating props) starts from the
 *    state its shot started from (Context::saveAnimation / restoreAnimation). When the variant ends, the state goes
 *    back to where it would be without the replay (restored, then advanced by the variant's frames): every item
 *    after it sees the same state as in a capture without variants of the same length, e.g. an older version's.
 *
 * At the end it writes <out>/metrics.json (frame and GPU times per shot) and quits.
 * The file format is described in tools/capture/README.md.
 */
class Capture {
public:
	using json = nlohmann::json;

	/** What the capture drives in the application (set by main.cpp) */
	struct Context {
		std::function<void(const glm::vec3 &pos, float yawDeg, float pitchDeg)> setCamera;	// free camera pose
		std::function<void(int)> setSun;					// time of day (index in scene.json's "environments")
		std::function<void(bool)> hidePlayer;
		std::function<void(const glm::vec3 &pos, float yawDeg)> placePlayer;	// player at a place, game camera
		std::function<void(const std::string &)> autowalk;	// scripted walk (CG_AUTOWALK syntax), "" stops it
		std::function<void(const std::string &file)> screenshot;	// saves the image of the current frame
		std::function<const std::vector<double> &()> frameTimes;	// frame times (ms), one per frame
		std::function<const std::vector<double> &(int)> gpuSection;	// GPU ms per frame of a profiled section
		std::vector<std::string> gpuSectionNames;					// names of the sections 1, 2, ... (0 is the total)
		std::function<void()> quit;
		// the animation state integrated frame by frame (slot 0: a shot's start, 1: the continuous one), and its
		// fast-forward by a number of frames of 1/60 s (optional)
		std::function<void(int slot)> saveAnimation, restoreAnimation;
		std::function<void(int frames)> advanceAnimation;
	};
	/** A setting a shot can change (a feature toggle, a debug view): its current value and a setter */
	struct Setting {
		std::function<json()> get;
		std::function<void(const json &)> set;
	};

	/** Reads the shot list; false if capture mode is off or the file is invalid */
	bool init(const char *shotsFile, const char *outDir, const Context &context);
	bool active() const { return on; }
	/** Settings the shots may change (registered by the features, e.g. "bloom": true/false) */
	void addSetting(const std::string &name, Setting setting) { settings[name] = std::move(setting); }
	/** Called once per frame, before the game logic (it moves the camera) */
	void update();
	/** The scene's time of the current frame, in seconds (see above) */
	double time() const { return clock; }

private:
	struct Item {
		std::string name;
		bool isPath = false;
		bool variant = false;				// a variant of the shot before it: replays its clock
		int sun = 0;
		bool hidePlayer = true;
		json settings = json::object();
		// shot
		glm::vec3 pos{0.0f};
		float yaw = 0.0f, pitch = 0.0f;
		// path
		std::vector<float> keyTime;
		std::vector<glm::vec3> keyPos;
		std::vector<glm::vec2> keyAngles;	// yaw, pitch (degrees)
		float duration = 0.0f;
		int fps = 30;
		bool walk = false;					// scripted walk of the player instead of camera keys
		glm::vec4 player{0.0f};				// x, y, z, yaw (degrees)
		std::string script;
	};

	bool on = false;
	Context ctx;
	std::string out;
	std::string framesOut;					// root of the paths' frames (CG_CAPTURE_FRAMES, default: out)
	int settleFrames = 90, measureFrames = 120;
	std::vector<Item> items;
	std::map<std::string, Setting> settings;
	std::map<std::string, json> defaults;	// settings' values before the capture changed them
	size_t current = 0;
	int frame = -1;							// frame of the current item (-1: not started)
	long elapsed = 0;						// frames since the capture started
	bool replaying = false;					// the current item is a variant: the animation state was replaced
	int itemFrames = 0;						// frames the current item has run (its last frame included)
	long itemStart = 0, shotStart = 0;		// frame (of the clock) where the current item / its shot started
	double clock = 0.0;
	size_t measureStart = 0;
	std::vector<size_t> gpuStart;
	json metrics = json::object();

	bool parseItem(const json &j, bool isPath, Item &it);
	void start(Item &it);
	void finishShot(Item &it);
	void pathPose(const Item &it, float t, glm::vec3 &pos, float &yaw, float &pitch) const;
};
