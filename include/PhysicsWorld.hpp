#pragma once

#include <btBulletDynamicsCommon.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>
#include <memory>
#include <unordered_map>
#include "modules/Starter.hpp"
#include "ColliderShape.hpp"
#include <map>
#include <tuple>

// Structure to hold Bullet Physics objects
struct PhysicsObject {
    btRigidBody* body;
    btCollisionShape* shape;
    bool ownsShape = true;      // false for shapes shared between objects (owned by the PhysicsWorld)
    btDefaultMotionState* motionState;
    glm::vec3 initialPosition;

    PhysicsObject() : body(nullptr), shape(nullptr), motionState(nullptr) {}
    PhysicsObject(const PhysicsObject &) = delete;
    PhysicsObject &operator=(const PhysicsObject &) = delete;
    ~PhysicsObject();
};

// Physical parameters for the player
struct PlayerConfig {
    static constexpr float capsuleRadius = 0.15f;
    static constexpr float capsuleHeight = 1.3f;
    static constexpr float mass = 100.0f;

    static constexpr float moveSpeed = 2.3f;
    static constexpr float runSpeed = 3.5f;
    static constexpr float jumpForce = 350.0f;
    static constexpr float airControl = 0.3f; // On-air control factor
    static constexpr float groundDamping = 0.5f; // Damping factor when grounded
    static constexpr float friction = 2.5f; // Friction coefficient
    static constexpr float rollingFriction = 5.1f; // Rolling friction coefficient
};

// Background terrain configuration.
// NOTE: This is a large flat plane which serves as "fallback" ground in case no terrain is loaded.
struct BackgroundTerrainConfig {
    float size = 500.0f; // Side length of the terrain square
    glm::vec3 position = glm::vec3(0, 0, 0);
};

class PhysicsWorld {
private:
    // Bullet Physics core objects
    btBroadphaseInterface* broadphase;
    btDefaultCollisionConfiguration* collisionConfig;
    btCollisionDispatcher* dispatcher;
    btSequentialImpulseConstraintSolver* solver;
    btDiscreteDynamicsWorld* dynamicsWorld;

    // Game objects
    std::unique_ptr<PhysicsObject> player;
    std::unique_ptr<PhysicsObject> terrain;
    std::vector<std::unique_ptr<PhysicsObject>> staticObjects;

    /* Triangle-mesh shapes shared by all the static objects using the same model: the bounding volume
     * hierarchy is built once per model, and each object only adds its scale (btScaledBvhTriangleMeshShape) */
    struct SharedMeshShape {
        btTriangleMesh *mesh;
        btBvhTriangleMeshShape *shape;
    };
    std::unordered_map<const Model *, SharedMeshShape> sharedMeshShapes;
    /* Convex shapes (box, hull, parts...) shared by all the static objects with the same model, shape and scale
     * (the scale is built into them). ownedShapes holds every shape to delete, compound children included. */
    std::map<std::tuple<const Model *, int, int, int, int>, btCollisionShape *> sharedConvexShapes;
    std::vector<btCollisionShape *> ownedShapes;

    // Configuration
    PlayerConfig playerConfig;
    BackgroundTerrainConfig terrainConfig;

    // Internal state
    bool isGrounded;
    float groundCheckDistance;
    bool flyMode; // If true, player can fly and has no gravity nor inertia, for debug purposes
    float slopeAngle;
    bool canClimbStep;
    float coyoteTime;
    float lastGroundedTime;
    float velocitySmoothing;
    glm::vec3 groundNormal;
    glm::vec3 lastVelocity;

    // Helper methods
    void initializePhysicsWorld();
    void createTerrain();
    bool checkGrounded();
    /** Builds a triangle mesh with all the triangles of a model (positions read from its CPU vertex data) */
    static btTriangleMesh * buildTriangleMesh(const Model* modelRef);
    static btCollisionShape * getShapeFromModel(const Model* modelRef);
    glm::vec3 projectMovementOntoSlope(const glm::vec3& movement);
    void handleSlopeMovement(float deltaTime);
    void handleStepClimbing(float deltaTime);
    void applyMovementCorrections(float deltaTime);
    float getGroundSlopeAngle() const;
    glm::vec3 getGroundNormal() const;
    bool canJump() const;

public:
    PhysicsWorld();
    ~PhysicsWorld();

    // Initialization
    bool initialize(bool flyMode_, const PlayerConfig& playerCfg = PlayerConfig(),
                   const BackgroundTerrainConfig& terrainCfg = BackgroundTerrainConfig());
    void cleanup();

    // Update
    void update(float deltaTime);

    // Player control
    /**
     * Moves the player.
     * @param moveDirection  unit direction in world space (zero = no movement): the speed comes from PlayerConfig
     * @param deltaTime      duration of the frame (the smoothing is frame-rate independent)
     */
    void movePlayer(const glm::vec3& moveDirection, bool isRunning, float deltaTime);
    void jumpPlayer();
    glm::vec3 getPlayerPosition() const;
    glm::vec3 getPlayerVelocity() const;
    bool isPlayerGrounded() const { return isGrounded; }

    // Object management
    PhysicsObject* addStaticBox(const glm::vec3& position, const glm::vec3& size);
    PhysicsObject* addStaticSphere(const glm::vec3& position, float radius);
    /** Adds a static (immovable) collider built from a model with the given shape, placed with a world matrix
     *  (translation, rotation and scale, also negative). Returns false if the model has no triangles. */
    bool addStaticCollider(const Model *model, ColliderShape shape, const glm::mat4 &transform);
    /** Number of distinct collision shapes built for the static colliders (each shared by all its objects) */
    int getNumSharedShapes() const { return (int)(sharedMeshShapes.size() + sharedConvexShapes.size()); }
    void addPlayerFromModel(const Model* modelRef, const glm::vec3 &spawn);
    /** Creates the player's capsule at the spawn point */
    void addCapsulePlayer(const glm::vec3 &spawn);

    // Utility
    void setGravity(const glm::vec3& gravity);
    void setPlayerPosition(const glm::vec3& position);

    // Debug
    int getNumRigidBodies() const;
};