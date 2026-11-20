#include <PhysicsWorld.hpp>
#include <iostream>
#include <algorithm>
#include <cmath>
#include <BulletCollision/CollisionDispatch/btInternalEdgeUtility.h>

struct VertexDescriptor;
// Utility functions for GLM <-> Bullet conversion
btVector3 glmToBt(const glm::vec3& v) {
    return btVector3(v.x, v.y, v.z);
}

glm::vec3 btToGlm(const btVector3& v) {
    return glm::vec3(v.getX(), v.getY(), v.getZ());
}

// PhysicsObject destructor
PhysicsObject::~PhysicsObject() {
    if (body && body->getMotionState()) {
        delete body->getMotionState();
    }
    delete body;
    if (ownsShape) delete shape;
}

// PhysicsWorld implementation
PhysicsWorld::PhysicsWorld()
    : broadphase(nullptr), collisionConfig(nullptr), dispatcher(nullptr),
      solver(nullptr), dynamicsWorld(nullptr), flyMode(false) {
}

PhysicsWorld::~PhysicsWorld() {
    cleanup();
}

bool PhysicsWorld::initialize(bool flyMode_, const BackgroundTerrainConfig& terrainCfg) {
    terrainConfig = terrainCfg;
    flyMode = flyMode_;
    edgeInfo = !(getenv("CG_NOEDGEINFO") && getenv("CG_NOEDGEINFO")[0] == '1');

    try {
        initializePhysicsWorld();
        createTerrain();

        std::cout << "PhysicsWorld initialized successfully" << std::endl;
        return true;
    } catch (const std::exception& e) {
        cleanup();

        std::cerr << "PhysicsWorld initialization failed: " << e.what() << std::endl;
        return false;
    }
}

void PhysicsWorld::initializePhysicsWorld() {
    // Initialize Bullet Physics
    broadphase = new btDbvtBroadphase();
    collisionConfig = new btDefaultCollisionConfiguration();
    dispatcher = new btCollisionDispatcher(collisionConfig);
    solver = new btSequentialImpulseConstraintSolver();

    dynamicsWorld = new btDiscreteDynamicsWorld(dispatcher, broadphase, solver, collisionConfig);
    // (Only static bodies: the player's gravity is applied by its controller)
    dynamicsWorld->setGravity(btVector3(0, -9.81f, 0));
}

void PhysicsWorld::createTerrain() {
    terrain = std::make_unique<PhysicsObject>();

    // Create a simple ground plane
    btTriangleMesh* terrainTriMesh = new btTriangleMesh();

    float size = terrainConfig.size;
    btVector3 A(-size, -1.8, -size);
    btVector3 B(+size, -1.8, -size);
    btVector3 C(+size, -1.8, +size);
    btVector3 D(-size, -1.8, +size);

    // Add triangles
    terrainTriMesh->addTriangle(A, B, C);
    terrainTriMesh->addTriangle(A, C, D);

    terrain->shape = new btBvhTriangleMeshShape(terrainTriMesh, true);

    btTransform terrainTransform;
    terrainTransform.setIdentity();
    terrainTransform.setOrigin(glmToBt(terrainConfig.position));

    terrain->motionState = new btDefaultMotionState(terrainTransform);

    btRigidBody::btRigidBodyConstructionInfo terrainInfo(0.0f, terrain->motionState, terrain->shape);
    terrain->body = new btRigidBody(terrainInfo);

    dynamicsWorld->addRigidBody(terrain->body);
}

/*
 * Creates the player: a kinematic capsule controller (see PlayerController) at the spawn point.
 * The capsule is moved with sweeps against the static colliders, it is not a rigid body of the simulation.
 */
void PhysicsWorld::addCapsulePlayer(const glm::vec3 &spawn) {
    controller.init(dynamicsWorld, spawn, flyMode);
    hasPlayer = true;
}

void PhysicsWorld::update(float deltaTime) {
    if (!dynamicsWorld) return;
    // The static colliders do not move: the simulation step only keeps the world's state up to date
    dynamicsWorld->stepSimulation(deltaTime, 10);
    if (hasPlayer) controller.update(deltaTime);
}

bool PhysicsWorld::castDown(const btVector3 &from, float length, btVector3 &hitPoint, btVector3 &hitNormal) const {
    // (The player's capsule is not in the collision world: rays never hit it)
    btVector3 to = from - btVector3(0, length, 0);
    btCollisionWorld::ClosestRayResultCallback cb(from, to);
    dynamicsWorld->rayTest(from, to, cb);
    if (!cb.hasHit()) return false;
    hitPoint = cb.m_hitPointWorld;
    hitNormal = cb.m_hitNormalWorld;
    return true;
}

void PhysicsWorld::movePlayer(const glm::vec3& moveDirection, bool isRunning, float deltaTime) {
    // Applied at the next update(): speeds, acceleration and collisions are handled by the controller
    if (hasPlayer) controller.setInput(moveDirection, isRunning);
}

void PhysicsWorld::jumpPlayer() {
    if (hasPlayer) controller.requestJump();
}

glm::vec3 PhysicsWorld::getPlayerPosition() const {
    return hasPlayer ? controller.getPosition() : glm::vec3(0.0f);
}

bool PhysicsWorld::rayDown(const glm::vec3 &from, float length, float &hitY) const {
    if (!dynamicsWorld) return false;
    btVector3 hit, normal;
    if (!castDown(glmToBt(from), length, hit, normal)) return false;
    hitY = hit.getY();
    return true;
}

glm::vec3 PhysicsWorld::getPlayerVelocity() const {
    return hasPlayer ? controller.getVelocity() : glm::vec3(0.0f);
}

PhysicsObject* PhysicsWorld::addStaticBox(const glm::vec3& position, const glm::vec3& size) {
    auto obj = std::make_unique<PhysicsObject>();

    obj->shape = new btBoxShape(glmToBt(size * 0.5f));

    btTransform transform;
    transform.setIdentity();
    transform.setOrigin(glmToBt(position));

    obj->motionState = new btDefaultMotionState(transform);
    obj->initialPosition = position;

    btRigidBody::btRigidBodyConstructionInfo info(0.0f, obj->motionState, obj->shape);
    obj->body = new btRigidBody(info);

    dynamicsWorld->addRigidBody(obj->body);

    PhysicsObject* result = obj.get();
    staticObjects.push_back(std::move(obj));
    return result;
}

PhysicsObject* PhysicsWorld::addStaticSphere(const glm::vec3& position, float radius) {
    auto obj = std::make_unique<PhysicsObject>();

    obj->shape = new btSphereShape(radius);

    btTransform transform;
    transform.setIdentity();
    transform.setOrigin(glmToBt(position));

    obj->motionState = new btDefaultMotionState(transform);
    obj->initialPosition = position;

    btRigidBody::btRigidBodyConstructionInfo info(0.0f, obj->motionState, obj->shape);
    obj->body = new btRigidBody(info);

    dynamicsWorld->addRigidBody(obj->body);

    PhysicsObject* result = obj.get();
    staticObjects.push_back(std::move(obj));
    return result;
}

btTriangleMesh * PhysicsWorld::buildTriangleMesh(const Model* modelRef) {
    const Model &model = *modelRef;
    const uint32_t stride = model.VD->Bindings[0].stride;
    const uint32_t posOffset = model.VD->Position.offset;
    auto position = [&](uint32_t idx) {
        glm::vec3 p;
        memcpy(&p, &model.vertices[(size_t)idx * stride + posOffset], sizeof(glm::vec3));
        return glmToBt(p);
    };
    // Every 3 indices are one triangle (the previous version read the indices in groups of 4 and could
    // drop the last triangle)
    btTriangleMesh* mesh = new btTriangleMesh();
    for (size_t i = 0; i + 2 < model.indices.size(); i += 3) {
        mesh->addTriangle(position(model.indices[i]), position(model.indices[i + 1]), position(model.indices[i + 2]));
    }
    return mesh;
}

bool PhysicsWorld::addStaticCollider(const Model *model, ColliderShape shapeType, const glm::mat4 &worldMatrix) {
    if (model->indices.size() < 3) return false;

    // Decompose the world matrix (translate * rotate * scale) into a rigid transform and a scale
    // Bullet transforms must be rotations + translations; the scale goes into the shape.
    // A mirroring matrix (negative determinant, e.g. a negative scale in Blender) keeps a proper rotation,
    // and the mirroring goes into the scale.
    glm::vec3 scale(glm::length(glm::vec3(worldMatrix[0])), glm::length(glm::vec3(worldMatrix[1])), glm::length(glm::vec3(worldMatrix[2])));
    if (glm::determinant(glm::mat3(worldMatrix)) < 0.0f) scale.x = -scale.x;
    glm::mat3 R(glm::vec3(worldMatrix[0]) / scale.x, glm::vec3(worldMatrix[1]) / scale.y, glm::vec3(worldMatrix[2]) / scale.z);
    btTransform transform;
    // btMatrix3x3 takes the elements ROW by row, GLM stores them column by column: R[c][r] is row r, column c.
    // (The previous conversion passed the columns as rows: the colliders were rotated the opposite way.)
    transform.setBasis(btMatrix3x3(R[0][0], R[1][0], R[2][0],
                                   R[0][1], R[1][1], R[2][1],
                                   R[0][2], R[1][2], R[2][2]));
    transform.setOrigin(btVector3(worldMatrix[3][0], worldMatrix[3][1], worldMatrix[3][2]));

    auto obj = std::make_unique<PhysicsObject>();
    if (shapeType == ColliderShape::Mesh) {
        // One BVH per model, shared by all its instances; each instance only adds its scale
        auto it = sharedMeshShapes.find(model);
        if (it == sharedMeshShapes.end()) {
            SharedMeshShape sms;
            sms.mesh = buildTriangleMesh(model);
            sms.shape = new btBvhTriangleMeshShape(sms.mesh, true);
            // Internal edges: for every edge shared by two triangles, the angle between them. Contacts on an
            // edge between two (nearly) coplanar triangles get the face normal instead of the edge's direction,
            // so the player's capsule does not catch on the triangle edges of terrain and decks
            // (btAdjustInternalEdgeContacts, in the PlayerController's overlap test)
            sms.edgeInfo = nullptr;
            if (edgeInfo) {
                sms.edgeInfo = new btTriangleInfoMap();
                btGenerateInternalEdgeInfo(sms.shape, sms.edgeInfo);
            }
            it = sharedMeshShapes.insert({model, sms}).first;
        }
        if (glm::all(glm::lessThan(glm::abs(scale - glm::vec3(1.0f)), glm::vec3(1e-6f)))) {
            obj->shape = it->second.shape;
            obj->ownsShape = false;
        } else {
            obj->shape = new btScaledBvhTriangleMeshShape(it->second.shape, glmToBt(scale));   // also negative
        }
    } else {
        // Convex shapes are built with the scale inside (boxes and hulls of a scaled model are not a scaled
        // box/hull when rotated pieces are involved): shared by the instances with the same model and scale
        auto q = [](float v) { return (int)std::lround(v * 10000.0f); };
        auto key = std::make_tuple(model, (int)shapeType, q(scale.x), q(scale.y), q(scale.z));
        auto it = sharedConvexShapes.find(key);
        if (it == sharedConvexShapes.end()) {
            btCollisionShape *s = buildConvexCollider(model, shapeType, scale, ownedShapes);
            if (s == nullptr) return false;
            it = sharedConvexShapes.insert({key, s}).first;
        }
        obj->shape = it->second;
        obj->ownsShape = false;
    }
    obj->motionState = new btDefaultMotionState(transform);
    btRigidBody::btRigidBodyConstructionInfo info(0.0f, obj->motionState, obj->shape);
    obj->body = new btRigidBody(info);

    obj->body->setFriction(0.5f);
    obj->body->setRollingFriction(0.1f);
    obj->body->setRestitution(0.0f);

    dynamicsWorld->addRigidBody(obj->body);
    staticObjects.push_back(std::move(obj));
    return true;
}

void PhysicsWorld::setGravity(const glm::vec3& gravity) {
    if (dynamicsWorld) {
        dynamicsWorld->setGravity(glmToBt(gravity));
    }
}

void PhysicsWorld::setPlayerPosition(const glm::vec3& position) {
    if (hasPlayer) controller.setPosition(position);
}

void PhysicsWorld::cleanup() {
    // Clean up Bullet Physics
    // NOTE: all the bodies in the world are owned by a PhysicsObject (terrain, static objects),
    // whose destructor deletes body, motion state and shape. They are only removed from the world here:
    // deleting them also here (as before) freed them twice, crashing the application on exit.
    if (dynamicsWorld) {
        int numRigidBodies = dynamicsWorld->getCollisionObjectArray().size();
        for (int i = numRigidBodies - 1; i >= 0; i--) {
            btRigidBody* body = btRigidBody::upcast(dynamicsWorld->getCollisionObjectArray()[i]);
            if (body) {
                dynamicsWorld->removeRigidBody(body);
            } else {
                dynamicsWorld->removeCollisionObject(dynamicsWorld->getCollisionObjectArray()[i]);
            }
        }
    }

    // Clean up physics objects
    staticObjects.clear();
    terrain.reset();
    if (hasPlayer) controller.cleanup();
    hasPlayer = false;
    // Shared shapes (after the objects that used them)
    for (auto &kv : sharedMeshShapes) {
        delete kv.second.edgeInfo;
        delete kv.second.shape;
        delete kv.second.mesh;
    }
    sharedMeshShapes.clear();
    // Compound shapes and their children (a compound does not delete nor use its children when destroyed)
    for (btCollisionShape *s : ownedShapes) delete s;
    ownedShapes.clear();
    sharedConvexShapes.clear();

    if (dynamicsWorld) {
        delete dynamicsWorld;
        dynamicsWorld = nullptr;
    }

    delete solver;
    delete dispatcher;
    delete collisionConfig;
    delete broadphase;

    solver = nullptr;
    dispatcher = nullptr;
    collisionConfig = nullptr;
    broadphase = nullptr;
}

int PhysicsWorld::getNumRigidBodies() const {
    int numRigidBodies = dynamicsWorld->getCollisionObjectArray().size();
    return dynamicsWorld ? numRigidBodies : 0;
}