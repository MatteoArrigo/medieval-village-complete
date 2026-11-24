#include "PlayerDebug.hpp"

#include <cstdlib>
#include <cstdio>
#include <sstream>
#include <cmath>
#include <algorithm>

#include "PhysicsWorld.hpp"
#include "Character.hpp"
#include "scene/World.hpp"
#include "systems/CharacterSystem.hpp"

namespace {
// Height of the ankle joint (mixamorig:*Foot) above the sole in the bind pose of the player's mesh,
// in mesh units (the toe joints are at the sole, y = 0)
constexpr float ANKLE_HEIGHT_BIND = 0.11f;
constexpr double LOG_PERIOD = 0.2;		// seconds between two PLOG lines
}

void PlayerDebug::init() {
	const char *script = getenv("CG_AUTOWALK");
	const char *log = getenv("CG_PLAYERLOG");
	logOn = (log != nullptr && log[0] == '1');
	if(script == nullptr || script[0] == 0) return;
	setScript(script);
	logOn = true;
	std::cout << "CG_AUTOWALK: " << commands.size() << " commands\n";
}

void PlayerDebug::setScript(const std::string &script) {
	commands.clear();
	current = 0;
	commandTime = 0.0f;
	std::stringstream ss(script);
	std::string item;
	while(std::getline(ss, item, ';')) {
		std::stringstream is(item);
		Command c;
		if(!(is >> c.op)) continue;
		is >> c.value;
		if(c.op != "walk" && c.op != "run" && c.op != "wait" && c.op != "turn" && c.op != "jump") {
			std::cout << "CG_AUTOWALK: unknown command \"" << c.op << "\" (allowed: walk run wait turn jump)\n";
			continue;
		}
		commands.push_back(c);
	}
}

void PlayerDebug::step(float deltaT, glm::vec3 &moveInput, float &yawDelta, PlayerInput &input) {
	yawDelta = 0.0f;
	if(commands.empty()) return;
	moveInput = glm::vec3(0.0f);
	input = PlayerInput();

	// Instant commands (turn, jump) are executed together with the following timed command
	while(current < commands.size()) {
		const Command &c = commands[current];
		if(c.op == "turn") {
			yawDelta += glm::radians(c.value);
			current++;
		} else if(c.op == "jump") {
			input.jump = true;
			currentLabel = "jump";
			current++;
		} else break;
	}
	if(current >= commands.size()) return;		// script over: the player stands still

	Command &c = commands[current];
	if(!started) {
		started = true;
		commandTime = 0.0f;
		std::ostringstream os;
		os << c.op << " " << c.value << (input.jump ? " +jump" : "") << " (#" << current << ")";
		currentLabel = os.str();
	}
	if(c.op == "walk" || c.op == "run") {
		moveInput.z = -1.0f;		// forward, as the W key
		input.forward = true;
		input.run = (c.op == "run");
	}
	commandTime += deltaT;
	if(commandTime >= c.value) {
		current++;
		started = false;
	}
}

void PlayerDebug::beginStats(const std::string &label, const glm::vec3 &pos) {
	printStats();
	stats = Stats();
	stats.label = label;
	stats.start = stats.end = pos;
}

void PlayerDebug::printStats() {
	if(stats.frames == 0) return;
	const Stats &s = stats;
	printf("PSUM %-22s frames %4d  airborne %4d  lifted %4d  steps %3d  snaps %3d  gap mean %+.3f [%+.3f, %+.3f]  soleGap mean %+.3f |%.3f| [%+.3f, %+.3f]  vy rms %.3f  pen %3d  slow %3d  pop %.3f  moved %.2f\n",
		   s.label.c_str(), s.frames, s.airFrames, s.liftedFrames, s.steps, s.snaps,
		   s.gapSum / s.frames, s.gapMin, s.gapMax,
		   s.soleFrames ? s.soleSum / s.soleFrames : 0.0, s.soleFrames ? s.soleAbsSum / s.soleFrames : 0.0, s.soleMin, s.soleMax,
		   std::sqrt(s.vySum2 / s.frames), s.pens, s.slowFrames, s.maxModelDy, glm::length(glm::vec2(s.end.x - s.start.x, s.end.z - s.start.z)));
	fflush(stdout);
}

void PlayerDebug::measure(float deltaT, const PhysicsWorld &physics, const World &world, Character &player) {
	if(!logOn || finished) return;
	time += deltaT;

	SkeletalAnimation *SKA = player.getSkeletalAnimation();
	if(!jointsFound) {
		jointsFound = true;
		const char *side[2] = {"Left", "Right"};
		for(int i = 0; i < 2; i++) {
			jointFoot[i] = SKA->findJoint(std::string("mixamorig:") + side[i] + "Foot");
			jointToeBase[i] = SKA->findJoint(std::string("mixamorig:") + side[i] + "ToeBase");
			jointToeEnd[i] = SKA->findJoint(std::string("mixamorig:") + side[i] + "Toe_End");
		}
	}

	glm::vec3 c = physics.getPlayerPosition();
	float bottom = c.y - physics.getPlayerHalfExtent();
	float ground = 0.0f;
	bool hasGround = physics.rayDown(c, 10.0f, ground);
	// Highest floor under the capsule's footprint (center and 4 points at 70% of the radius, as the ground snapping)
	float footprint = ground;
	{
		float r = physics.getPlayerRadius() * 0.7f, y;
		const glm::vec3 offs[4] = {{r, 0, 0}, {-r, 0, 0}, {0, 0, r}, {0, 0, -r}};
		for(const glm::vec3 &o : offs) if(physics.rayDown(c + o, 10.0f, y)) footprint = hasGround ? std::max(footprint, y) : y;
	}
	float gap = hasGround ? bottom - footprint : 0.0f;
	bool grounded = physics.isPlayerGrounded();
	glm::vec3 vel = physics.getPlayerVelocity();

	// Feet: sole of each foot, and the floor under it
	const glm::mat4 &W = world.transform(player.getEntity());
	float entityScale = glm::length(glm::vec3(W[0]));
	float soleGap = 1e9f, soles[2] = {0, 0};
	bool feetOk = jointFoot[0] >= 0 && jointFoot[1] >= 0 && jointToeBase[0] >= 0 && jointToeBase[1] >= 0;
	if(feetOk) {
		for(int i = 0; i < 2; i++) {
			glm::vec3 ankle = CharacterSystem::jointWorldPosition(player, world, jointFoot[i]);
			glm::vec3 toe = CharacterSystem::jointWorldPosition(player, world, jointToeBase[i]);
			float sole = std::min(toe.y, ankle.y - ANKLE_HEIGHT_BIND * entityScale);
			if(jointToeEnd[i] >= 0) sole = std::min(sole, CharacterSystem::jointWorldPosition(player, world, jointToeEnd[i]).y);
			soles[i] = sole;
			float floorY;
			glm::vec3 probe((ankle.x + toe.x) * 0.5f, std::max(ankle.y, c.y), (ankle.z + toe.z) * 0.5f);
			if(physics.rayDown(probe, 10.0f, floorY)) soleGap = std::min(soleGap, sole - floorY);
		}
	}

	// Statistics per script command (the label changes when a new command starts)
	if(stats.label != currentLabel) { beginStats(currentLabel, c); segmentTime = 0.0f; }
	segmentTime += deltaT;
	{
		float target = currentLabel.rfind("walk", 0) == 0 ? 2.3f : (currentLabel.rfind("run", 0) == 0 ? 3.5f : 0.0f);
		float speed = deltaT > 0 ? glm::length(glm::vec2(c.x - prevCenter.x, c.z - prevCenter.z)) / deltaT : 0.0f;
		if(target > 0 && segmentTime > 0.5f && grounded && speed < 0.8f * target) stats.slowFrames++;
		prevCenter = c;
	}
	stats.frames++;
	if(!grounded) stats.airFrames++;
	else if(hasGround && gap > 0.02f) stats.liftedFrames++;
	if(hasGround) {
		stats.gapSum += gap;
		stats.gapMin = std::min<double>(stats.gapMin, gap);
		stats.gapMax = std::max<double>(stats.gapMax, gap);
	}
	if(soleGap < 1e8f) {
		stats.soleFrames++;
		stats.soleSum += soleGap;
		stats.soleAbsSum += std::fabs(soleGap);
		stats.soleMin = std::min<double>(stats.soleMin, soleGap);
		stats.soleMax = std::max<double>(stats.soleMax, soleGap);
	}
	stats.vySum2 += vel.y * vel.y;
	// Pop: change of the model's height in one frame beyond what a 25 degree slope gives for its horizontal motion
	glm::vec3 modelPos(W[3]);
	if(hasPrevModelY && grounded) {
		float h = glm::length(glm::vec2(modelPos.x - prevModelPos.x, modelPos.z - prevModelPos.z));
		float pop = std::fabs(modelPos.y - prevModelPos.y) - h * std::tan(glm::radians(25.0f));
		stats.maxModelDy = std::max<double>(stats.maxModelDy, pop);
	}
	prevModelPos = modelPos;
	hasPrevModelY = true;
	const PlayerController &pc = physics.getPlayerController();
	if(stats.snapStart < 0) { stats.snapStart = pc.getSnapDowns(); stats.stepStart = pc.getStepUps(); }
	stats.snaps = pc.getSnapDowns() - stats.snapStart;
	stats.steps = pc.getStepUps() - stats.stepStart;
	if(stats.penStart < 0) stats.penStart = pc.getPenetrationFixes();
	stats.pens = pc.getPenetrationFixes() - stats.penStart;
	stats.end = c;

	// Events: steps in the floor (an edge of a plank, a step) and changes of the grounded state
	int g = grounded ? 1 : 0;
	bool lifted = grounded && hasGround && gap > 0.02f;
	if(hasGround && prevGrounded >= 0 && (std::fabs(ground - prevGround) > 0.05f || g != prevGrounded || lifted)) {
		printf("PEVT t=%6.2f %-22s pos=(%7.2f %6.2f %7.2f) ground %6.3f -> %6.3f (footprint %6.3f)  grounded %d -> %d  gap=%+.3f vy=%+.3f%s\n",
			   time, currentLabel.c_str(), c.x, c.y, c.z, prevGround, ground, footprint, prevGrounded, g, gap, vel.y, lifted ? "  LIFTED" : "");
	}
	if(hasGround) prevGround = ground;
	prevGrounded = g;

	if(time - lastLog >= LOG_PERIOD) {
		lastLog = time;
		printf("PLOG t=%6.2f %-22s pos=(%7.2f %6.2f %7.2f) bottom=%6.3f ground=%6.3f gap=%+.3f soles=(%6.3f %6.3f) soleGap=%+.3f grounded=%d vy=%+.3f\n",
			   time, currentLabel.c_str(), c.x, c.y, c.z, bottom, ground, gap, soles[0], soles[1],
			   soleGap < 1e8f ? soleGap : 0.0f, grounded ? 1 : 0, vel.y);
		fflush(stdout);
	}
	if(autoWalk() && current >= commands.size() && currentLabel != "end") currentLabel = "end";
}

void PlayerDebug::finish() {
	if(finished || !logOn) return;
	printStats();
	finished = true;
}
