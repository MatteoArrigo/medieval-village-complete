#pragma once

#include <btBulletDynamicsCommon.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>
#include <memory>
#include <unordered_map>
#include "modules/Starter.hpp"
#include "ColliderShape.hpp"
#include "PlayerController.hpp"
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
    PlayerController controller;        // the player (kinematic capsule)
    bool hasPlayer = false;
    std::unique_ptr<PhysicsObject> terrain;
    std::vector<std::unique_ptr<PhysicsObject>> staticObjects;

    /* Triangle-mesh shapes shared by all the static objects using the same model: the bounding volume
     * hierarchy is built once per model, and each object only adds its scale (btScaledBvhTriangleMeshShape) */
    struct SharedMeshShape {
        btTriangleMesh *mesh;
        btBvhTriangleMeshShape *shape;
        btTriangleInfoMap *edgeInfo;    // internal-edge information (see addStaticCollider), or nullptr
    };
    std::unordered_map<const Model *, SharedMeshShape> sharedMeshShapes;
    /* Convex shapes (box, hull, parts...) shared by all the static objects with the same model, shape and scale
     * (the scale is built into them). ownedShapes holds every shape to delete, compound children included. */
    std::map<std::tuple<const Model *, int, int, int, int>, btCollisionShape *> sharedConvexShapes;
    std::vector<btCollisionShape *> ownedShapes;

    // Configuration
    BackgroundTerrainConfig terrainConfig;
    bool flyMode; // If true, player can fly and has no gravity nor inertia, for debug purposes
    bool edgeInfo = true;   // internal-edge information for the triangle meshes (CG_NOEDGEINFO=1 disables it)

    // Helper methods
    void initializePhysicsWorld();
    void createTerrain();
    /** Downward ray: hit point and normal of the closest hit */
    bool castDown(const btVector3 &from, float length, btVector3 &hitPoint, btVector3 &hitNormal) const;
    /** Builds a triangle mesh with all the triangles of a model (positions read from its CPU vertex data) */
    static btTriangleMesh * buildTriangleMesh(const Model* modelRef);

public:
    PhysicsWorld();
    ~PhysicsWorld();

    // Initialization
    bool initialize(bool flyMode_, const BackgroundTerrainConfig& terrainCfg = BackgroundTerrainConfig());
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
    bool isPlayerGrounded() const { return hasPlayer && controller.isGrounded(); }
    /** The player's controller (statistics, ground normal) */
    const PlayerController &getPlayerController() const { return controller; }
    /** Fly mode (debug), switchable at any time: see PlayerController::setFlyMode */
    void setFlyMode(bool fly) { flyMode = fly; controller.setFlyMode(fly); }
    bool isFlyMode() const { return flyMode; }

    // Object management
    PhysicsObject* addStaticBox(const glm::vec3& position, const glm::vec3& size);
    PhysicsObject* addStaticSphere(const glm::vec3& position, float radius);
    /** Adds a static (immovable) collider built from a model with the given shape, placed with a world matrix
     *  (translation, rotation and scale, also negative). Returns false if the model has no triangles. */
    bool addStaticCollider(const Model *model, ColliderShape shape, const glm::mat4 &transform);
    /** Number of distinct collision shapes built for the static colliders (each shared by all its objects) */
    int getNumSharedShapes() const { return (int)(sharedMeshShapes.size() + sharedConvexShapes.size()); }
    /** Creates the player's capsule at the spawn point */
    void addCapsulePlayer(const glm::vec3 &spawn);

    // Utility
    void setGravity(const glm::vec3& gravity);
    void setPlayerPosition(const glm::vec3& position);

    // Queries
    /** Casts a ray straight down from `from` for `length` units (the player's capsule is never hit).
     *  Returns false if nothing is hit; otherwise hitY is the height of the hit point. */
    bool rayDown(const glm::vec3 &from, float length, float &hitY) const;
    /** Distance from the capsule's center to its lowest point (half height + radius) */
    float getPlayerHalfExtent() const { return PlayerController::halfExtent(); }
    float getPlayerRadius() const { return PlayerConfig::capsuleRadius; }

    // Debug
    int getNumRigidBodies() const;
};