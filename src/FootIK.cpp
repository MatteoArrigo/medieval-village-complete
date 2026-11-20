#include "FootIK.hpp"

#include <cmath>
#include <algorithm>
#include <glm/gtx/quaternion.hpp>

#include "PhysicsWorld.hpp"

namespace {

glm::vec3 position(const glm::mat4 &m) { return glm::vec3(m[3]); }

/* Rotation by q about the point p (world space) */
glm::mat4 rotateAbout(const glm::vec3 &p, const glm::quat &q) {
	return glm::translate(glm::mat4(1.0f), p) * glm::mat4_cast(q) * glm::translate(glm::mat4(1.0f), -p);
}

/* Local transform of `node` that gives it the world transform `world` (its parent's global is up to date) */
glm::mat4 localFor(const SkeletalAnimation &ska, int node, const glm::mat4 &invM, const glm::mat4 &world) {
	glm::mat4 model = invM * world;
	int parent = ska.jointParentOf(node);
	return parent >= 0 ? glm::inverse(ska.jointGlobal(parent)) * model : model;
}

} // namespace

bool FootIK::init(SkeletalAnimation &ska) {
	const char *side[2] = {"Left", "Right"};
	hips = ska.findJoint("mixamorig:Hips");
	ok = hips >= 0;
	for(int i = 0; i < 2; i++) {
		std::string s = std::string("mixamorig:") + side[i];
		upLeg[i] = ska.findJoint(s + "UpLeg");
		leg[i] = ska.findJoint(s + "Leg");
		foot[i] = ska.findJoint(s + "Foot");
		toe[i] = ska.findJoint(s + "ToeBase");
		ok = ok && upLeg[i] >= 0 && leg[i] >= 0 && foot[i] >= 0 && toe[i] >= 0;
	}
	return ok;
}

void FootIK::solveLeg(SkeletalAnimation &ska, const glm::mat4 &M, const glm::mat4 &invM, int i, const glm::vec3 &target) {
	glm::mat4 Wup = M * ska.jointGlobal(upLeg[i]);
	glm::mat4 Wleg = M * ska.jointGlobal(leg[i]);
	glm::mat4 Wfoot = M * ska.jointGlobal(foot[i]);
	glm::vec3 A = position(Wup), B = position(Wleg), C = position(Wfoot);
	float a = glm::length(B - A), b = glm::length(C - B);
	if(a < 1e-5f || b < 1e-5f) return;

	// 1. Knee: bend so that the distance hip - foot becomes the distance hip - target (law of cosines)
	float d = glm::clamp(glm::length(target - A), std::fabs(a - b) + 1e-4f, a + b - 1e-4f);
	glm::vec3 u = glm::normalize(A - B), v = glm::normalize(C - B);
	float current = std::acos(glm::clamp(glm::dot(u, v), -1.0f, 1.0f));
	float wanted = std::acos(glm::clamp((a * a + b * b - d * d) / (2.0f * a * b), -1.0f, 1.0f));
	glm::vec3 axis = glm::cross(u, v);
	if(glm::length(axis) < 1e-6f) axis = glm::vec3(M[0]);			// straight leg: bend about the model's X axis
	axis = glm::normalize(axis);
	glm::quat qKnee = glm::angleAxis(wanted - current, axis);	// rotating v about cross(u, v) opens the angle
	glm::mat4 Rk = rotateAbout(B, qKnee);
	glm::vec3 C1 = B + qKnee * (C - B);

	// 2. Hip: turn the whole leg about the hip so that the foot points at the target
	glm::mat4 Rh(1.0f);
	glm::vec3 from = C1 - A, to = target - A;
	if(glm::length(from) > 1e-5f && glm::length(to) > 1e-5f) Rh = rotateAbout(A, glm::rotation(glm::normalize(from), glm::normalize(to)));

	glm::mat4 WupNew = Rh * Wup;
	glm::mat4 WlegNew = Rh * Rk * Wleg;
	// 3. The foot keeps its animated orientation, at the new ankle position
	glm::mat4 WfootNew = Wfoot;
	WfootNew[3] = glm::vec4(position(Rh * Rk * Wfoot), 1.0f);

	ska.setJointLocal(upLeg[i], localFor(ska, upLeg[i], invM, WupNew));
	ska.recompose();
	ska.setJointLocal(leg[i], localFor(ska, leg[i], invM, WlegNew));
	ska.recompose();
	ska.setJointLocal(foot[i], localFor(ska, foot[i], invM, WfootNew));
	ska.recompose();
}

void FootIK::apply(SkeletalAnimation &ska, const glm::mat4 &M, const PhysicsWorld &physics, bool grounded, float deltaTime) {
	if(!enabled()) return;

	// Blend weight: 1 on the ground, 0 in the air (jumps, falls)
	weight = glm::clamp(weight + (grounded ? 1.0f : -1.0f) * deltaTime / blendTime, 0.0f, 1.0f);

	// Corrections: height of the floor under each foot relative to the model's origin (the animation's floor)
	glm::mat4 invM = glm::inverse(M);
	float baseY = M[3][1];
	float alpha = 1.0f - std::exp(-deltaTime / smoothingTau);
	for(int i = 0; i < 2; i++) {
		glm::vec3 ankle = position(M * ska.jointGlobal(foot[i]));
		glm::vec3 ball = position(M * ska.jointGlobal(toe[i]));
		glm::vec3 probe((ankle.x + ball.x) * 0.5f, baseY + maxCorrection + 0.05f, (ankle.z + ball.z) * 0.5f);
		float floorY, raw = 0.0f;
		if(physics.rayDown(probe, 2.0f * maxCorrection + 0.1f, floorY)) raw = glm::clamp(floorY - baseY, -maxCorrection, maxCorrection);
		footOffset[i] += (raw - footOffset[i]) * alpha;
	}
	pelvisOffset = std::min(0.0f, std::min(footOffset[0], footOffset[1]));
	if(weight <= 0.001f) return;

	// Animated ankle positions, before any change
	glm::vec3 ankle0[2];
	for(int i = 0; i < 2; i++) ankle0[i] = position(M * ska.jointGlobal(foot[i]));

	// Pelvis: lowered by the larger downward correction, so that the lower foot can reach its floor
	float p = pelvisOffset * weight;
	if(p < 0.0f) {
		glm::mat4 Whips = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, p, 0.0f)) * M * ska.jointGlobal(hips);
		ska.setJointLocal(hips, localFor(ska, hips, invM, Whips));
		ska.recompose();
	}
	// Legs: each ankle to its animated position plus its own correction
	for(int i = 0; i < 2; i++) {
		solveLeg(ska, M, invM, i, ankle0[i] + glm::vec3(0.0f, footOffset[i] * weight, 0.0f));
	}
}
