#pragma once

#include <string>
#include <vector>
#include "modules/Starter.hpp"
#include "systems/PlayerSystem.hpp"

class PhysicsWorld;
class World;
class Character;

/**
 * Debug tools for the player's movement, enabled by environment variables (all off by default):
 *
 *  CG_AUTOWALK=<script>  drives the player instead of the keyboard. The script is a list of commands
 *                        separated by ';':  walk S | run S | wait S  (move forward / run / stand for S seconds),
 *                        turn D  (turn the camera, and so the walking direction, by D degrees; positive = left),
 *                        jump  (one jump, keeping the current motion).  E.g. "wait 2; turn 180; walk 8; jump; run 3"
 *                        With CG_BENCH_FRAMES the time step is fixed (1/60 s), so runs are reproducible.
 *  CG_PLAYERLOG=1        logs the player's state a few times per second, and a summary per script command
 *                        (automatically on with CG_AUTOWALK). Lines start with "PLOG" and "PSUM"; "PEVT" lines
 *                        mark the frames where the floor height jumps (> 5 cm), the grounded state changes, or the
 *                        capsule is lifted (grounded but more than 2 cm above the floor).
 *
 * Measured quantities (heights in world units, y up):
 *  bottom   lowest point of the capsule (center - half height - radius)
 *  ground   height of the floor under the capsule's center (downward ray ignoring the player)
 *  gap      bottom - highest floor under the capsule's footprint (5 rays, as the ground snapping):
 *           > 0 the capsule floats, < 0 it is in the floor
 *  lifted   frames that count as grounded but with gap > 2 cm (small floats, e.g. going down a slope)
 *  sole     estimated lowest point of the rendered feet (lowest of the toe joints and the ankle minus its height)
 *  soleGap  for the lower foot: sole - floor under that foot (the visible gap between the planted foot and the floor)
 *  slow     frames walking/running (after the first 0.5 s of the command) slower than 80% of the target
 *           speed: the capsule catching on edges, or blocked (a wall)
 *  pop      largest change of the model's height in one frame while grounded, beyond what a 25 degree slope
 *           gives for its horizontal motion: the steps that are not smoothed (0 = no pop)
 */
class PlayerDebug {
public:
	void init();
	/** Replaces the walk script (CG_AUTOWALK syntax) at run time; "" stops the scripted walk */
	void setScript(const std::string &script);
	bool autoWalk() const { return !commands.empty(); }
	bool logging() const { return logOn; }

	/**
	 * Advances the script by one frame. Fills the movement input (getSixAxis convention: forward = -z),
	 * the camera yaw change (radians) and the player's input. Does nothing without CG_AUTOWALK.
	 */
	void step(float deltaT, glm::vec3 &moveInput, float &yawDelta, PlayerInput &input);

	/** Measures and logs the player after the animations of the frame have been sampled */
	void measure(float deltaT, const PhysicsWorld &physics, const World &world, Character &player);

	/** Prints the summary of the last command (at the end of the script, or when the application quits) */
	void finish();

private:
	struct Command { std::string op; float value = 0.0f; };
	struct Stats {
		std::string label;
		int frames = 0, airFrames = 0, liftedFrames = 0;	// lifted: gap > 2 cm while grounded
		double gapSum = 0, gapMin = 1e9, gapMax = -1e9;
		double soleSum = 0, soleMin = 1e9, soleMax = -1e9, soleAbsSum = 0;
		double vySum2 = 0;			// for the RMS of the vertical velocity
		glm::vec3 start{0.0f}, end{0.0f};
		int soleFrames = 0;
		int snapStart = -1, snaps = 0;		// updates in which the controller snapped down / stepped up (> 2 cm)
		int stepStart = -1, steps = 0;
		int penStart = -1, pens = 0;		// pushes out of the geometry (PlayerController::getPenetrationFixes)
		double maxModelDy = 0;
		int slowFrames = 0;				// walking/running, after 0.5 s, slower than 80% of the target speed (catching)			// largest change of the model's height in one frame (pops)
	};

	std::vector<Command> commands;
	size_t current = 0;
	float commandTime = 0.0f;
	bool started = false;
	bool logOn = false;
	bool finished = false;
	double time = 0.0, lastLog = -1.0;
	Stats stats;
	float prevGround = 0.0f;
	glm::vec3 prevModelPos{0.0f};
	glm::vec3 prevCenter{0.0f};
	float segmentTime = 0.0f;
	bool hasPrevModelY = false;
	int prevGrounded = -1;
	std::string currentLabel = "start";

	// Joints of the player's feet (GLTF nodes), found at the first measure()
	bool jointsFound = false;
	int jointFoot[2] = {-1, -1}, jointToeBase[2] = {-1, -1}, jointToeEnd[2] = {-1, -1};

	void beginStats(const std::string &label, const glm::vec3 &pos);
	void printStats();
};
