#pragma once

#include "modules/Starter.hpp"
#include "modules/Animations.hpp"

class PhysicsWorld;

/**
 * Foot inverse kinematics for a Mixamo skeleton (the player's): after the animation has been sampled,
 * each foot is moved onto the floor actually under it, and the pelvis is lowered when a foot must go down.
 *
 * The animation assumes a flat floor at the model's origin. For each foot, a ray finds the floor under it;
 * its height relative to the origin is the foot's correction (the animated lift of a swinging foot is kept).
 * The pelvis (mixamorig:Hips) is lowered by the larger downward correction, then each leg
 * (UpLeg - Leg - Foot) is solved analytically as a two-bone chain: the knee is bent to the distance
 * hip - target (law of cosines), then the hip is turned to aim at the target.
 * The corrections are smoothed over time, and the IK fades out while the character is in the air.
 */
class FootIK {
public:
	static constexpr float maxCorrection = 0.35f;	// largest foot correction, up or down (world units)
	static constexpr float smoothingTau = 0.05f;	// time constant of the corrections' smoothing (s)
	static constexpr float blendTime = 0.15f;		// fade in / out of the IK when landing / leaving the ground (s)

	/** Finds the leg joints; returns false if the skeleton has no Mixamo legs */
	bool init(SkeletalAnimation &ska);
	bool enabled() const { return ok && active; }
	void setActive(bool a) { active = a; }
	bool isActive() const { return active; }
	bool available() const { return ok; }

	/**
	 * Applies the IK to the sampled pose of `ska`.
	 * @param modelToWorld  matrix from the skinned mesh's space to the world (entity transform * AdaptMat)
	 * @param grounded      whether the character stands on the floor (the IK fades out in the air)
	 */
	void apply(SkeletalAnimation &ska, const glm::mat4 &modelToWorld, const PhysicsWorld &physics, bool grounded, float deltaTime);

	// Last corrections applied (debug): per foot and of the pelvis, in world units
	float getFootCorrection(int i) const { return footOffset[i] * weight; }
	float getPelvisCorrection() const { return pelvisOffset * weight; }

private:
	bool ok = false, active = true;
	int hips = -1;
	int upLeg[2] = {-1, -1}, leg[2] = {-1, -1}, foot[2] = {-1, -1}, toe[2] = {-1, -1};
	float footOffset[2] = {0.0f, 0.0f};		// smoothed corrections
	float pelvisOffset = 0.0f;
	float weight = 0.0f;						// IK blend weight (0 = animation only)

	/** Two-bone IK in world space: moves the chain so that the foot joint reaches `target` */
	void solveLeg(SkeletalAnimation &ska, const glm::mat4 &M, const glm::mat4 &invM, int i, const glm::vec3 &target);
};
