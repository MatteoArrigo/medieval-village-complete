#pragma once

#include <btBulletDynamicsCommon.h>
#include "modules/Starter.hpp"		// GLM configuration

/* Tunables of the player's movement (all in world units, seconds, degrees) */
struct PlayerConfig {
    // Capsule: Bullet's height excludes the two hemispheres, so the capsule spans
    // capsuleHeight + 2 * capsuleRadius = 2.0, about the height of the player's model (the Paladin: 1.98 m with the
    // horns of its helmet)
    static constexpr float capsuleRadius = 0.3f;
    static constexpr float capsuleHeight = 1.4f;

    static constexpr float moveSpeed = 2.3f;        // walking speed
    static constexpr float runSpeed = 3.5f;         // running speed
    static constexpr float flySpeedBonus = 5.0f;    // added to the speed in FLY_MODE
    static constexpr float jumpHeight = 0.55f;      // height of a jump (as measured with the old dynamic body)
    static constexpr float gravity = 9.81f;
    static constexpr float maxFallSpeed = 20.0f;

    // Horizontal velocity smoothing, per 1/60 s (frame-rate independent): the fraction of the difference
    // to the desired velocity recovered in 1/60 s, on the ground and in the air; damping when stopping
    static constexpr float groundAccel = 10.0f / 60.0f;
    static constexpr float runAccelFactor = 1.3f;   // running reacts a bit faster
    static constexpr float airAccel = 2.0f / 60.0f;
    static constexpr float groundDamping = 0.5f;    // velocity kept in 1/60 s without input on the ground

    static constexpr float stepHeight = 0.35f;      // obstacles up to this height are stepped onto
    static constexpr float maxSlopeDeg = 45.0f;     // steeper floors are not walkable: the player slides down
    static constexpr float snapDistance = 0.35f;    // while walking, floors up to this distance below are snapped to
                                                    // (= stepHeight: walking down a step is as smooth as up)
    static constexpr float coyoteTime = 0.1f;       // a jump is still allowed this long after leaving the ground
    static constexpr float skinWidth = 0.02f;       // distance kept from the surfaces after every sweep
    static constexpr int maxSlideIterations = 4;    // collide-and-slide: sweeps per move
};

/**
 * Kinematic character controller: the player is a capsule that is MOVED (not simulated) with convex sweeps
 * against the static colliders of the world:
 *  - collide and slide: a move stops at the first hit, and the rest of it is projected on the hit plane
 *    (iterated a few times, for corners);
 *  - on the ground every move is "up, forward, down": up by stepHeight, forward, then down by the same height
 *    plus snapDistance. Steps up to stepHeight are climbed, and slopes and small bumps going down are followed
 *    (ground snapping). Landing on a floor steeper than maxSlopeDeg cancels the step-up (the slope acts as a wall);
 *  - in the air: gravity, and a landing test after the move. A capsule that cannot fall any further (wedged on
 *    an edge too steep to be a floor) counts as supported, so that it can walk away instead of hanging;
 *  - before moving, the capsule is pushed out of the geometry it overlaps, if any.
 * Its position is the capsule's CENTER. The controller is not in the collision world.
 */
class PlayerController {
public:
    void init(btCollisionWorld *world, const glm::vec3 &spawn, bool flyMode);
    void cleanup();

    /** Desired movement for the next updates: unit direction in world space (or zero), walking or running */
    void setInput(const glm::vec3 &direction, bool running);
    /** Jumps at the next update, if on the ground (or just left it, see coyoteTime) */
    void requestJump() { jumpRequested = true; }
    /** Fly mode (debug): no gravity nor inertia, vertical movement allowed, still colliding. Switching it
     *  resets the velocity, so the player neither keeps a fall's speed nor drifts after landing. */
    void setFlyMode(bool fly) { flyMode = fly; vel = glm::vec3(0.0f); airTime = 0.0f; }
    bool isFlyMode() const { return flyMode; }
    void update(float deltaTime);

    glm::vec3 getPosition() const { return pos; }
    void setPosition(const glm::vec3 &p) { pos = p; vel = glm::vec3(0.0f); }
    glm::vec3 getVelocity() const { return vel; }
    bool isGrounded() const { return grounded; }
    glm::vec3 getGroundNormal() const { return groundNormal; }
    /** Distance from the center to the lowest point of the capsule */
    static float halfExtent() { return PlayerConfig::capsuleHeight * 0.5f + PlayerConfig::capsuleRadius; }

    // Statistics (debug): updates in which the controller stepped up / snapped down by more than 2 cm
    int getStepUps() const { return stepUps; }
    int getSnapDowns() const { return snapDowns; }
    int getPenetrationFixes() const { return penetrationFixes; }   // pushes out of the geometry (> 1 mm)

private:
    btCollisionWorld *world = nullptr;
    btCapsuleShape *shape = nullptr;
    btCollisionObject probe;            // the capsule, for the overlap tests (not added to the world)
    bool flyMode = false;

    glm::vec3 pos{0.0f}, vel{0.0f};
    glm::vec3 inputDir{0.0f};
    bool inputRun = false;
    bool jumpRequested = false;
    bool grounded = false;
    glm::vec3 groundNormal{0, 1, 0};
    float airTime = 0.0f;               // time since the player left the ground
    int stepUps = 0, snapDowns = 0, penetrationFixes = 0;

    /** Sweeps the capsule from `from` to `to`; false if nothing is hit. Surfaces facing away from the motion are ignored. */
    bool sweep(const btVector3 &from, const btVector3 &to, float &fraction, btVector3 &normal, btVector3 &point) const;
    /** Collide and slide; flattenSteep: steep surfaces are treated as vertical walls (no climbing them) */
    btVector3 slideMove(const btVector3 &start, const btVector3 &delta, bool flattenSteep, bool *hitCeiling = nullptr) const;
    /** Whether a hit can be stood on: its normal, or the face under the contact point, is not too steep */
    bool walkable(const btVector3 &normal, const btVector3 &point, const btVector3 &center) const;
    void recoverFromPenetration();
    void moveOnGround(const btVector3 &horizontal);
    void moveInAir(const btVector3 &horizontal, float deltaTime);
};
