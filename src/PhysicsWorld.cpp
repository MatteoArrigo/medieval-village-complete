#include <PhysicsWorld.hpp>
#include <iostream>
#include <algorithm>
#include <cmath>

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
      solver(nullptr), dynamicsWorld(nullptr), isGrounded(false),
      groundCheckDistance(0.1f), slopeAngle(0.0f), canClimbStep(false),
      groundNormal(0, 1, 0), lastGroundedTime(0.0f), coyoteTime(0.1f),
      velocitySmoothing(0.0f), lastVelocity(0, 0, 0) {
}

PhysicsWorld::~PhysicsWorld() {
    cleanup();
}

bool PhysicsWorld::initialize(bool flyMode_, const PlayerConfig& playerCfg, const BackgroundTerrainConfig& terrainCfg) {
    playerConfig = playerCfg;
    terrainConfig = terrainCfg;
    flyMode = flyMode_;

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
    if(!flyMode)
        dynamicsWorld->setGravity(btVector3(0, -9.81f, 0));
    else
        dynamicsWorld->setGravity(btVector3(0, 0, 0));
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
 * This function creates a dummy player object with a capsule shape inside the physics world.
 * The shape is not based on any character model. Will be used configuration settings from `playerConfig`.
 */
void PhysicsWorld::addCapsulePlayer(const glm::vec3 &spawn) {
    player = std::make_unique<PhysicsObject>();

    // Create capsule shape
    player->shape = new btCapsuleShape(playerConfig.capsuleRadius, playerConfig.capsuleHeight);

    btTransform startTransform;
    startTransform.setIdentity();
    startTransform.setOrigin(glmToBt(spawn));

    player->motionState = new btDefaultMotionState(startTransform);
    player->initialPosition = spawn;

    btVector3 inertia(0, 0, 0);
    player->shape->calculateLocalInertia(playerConfig.mass, inertia);

    btRigidBody::btRigidBodyConstructionInfo playerInfo(playerConfig.mass, player->motionState, player->shape, inertia);
    player->body = new btRigidBody(playerInfo);

    // Prevent deactivation
    player->body->setActivationState(DISABLE_DEACTIVATION);
    // A character capsule must not rotate (it would slowly tip over and roll): lock its rotation
    player->body->setAngularFactor(btVector3(0, 0, 0));

    // Set some physics properties
    player->body->setFriction(playerConfig.friction);
    player->body->setRollingFriction(playerConfig.rollingFriction);
    player->body->setRestitution(0.0f);

    dynamicsWorld->addRigidBody(player->body);
}

void PhysicsWorld::addPlayerFromModel(const Model* modelRef, const glm::vec3 &spawn) {
    player = std::make_unique<PhysicsObject>();

    // Create shape from model
    player->shape = getShapeFromModel(modelRef);
    if (!player->shape) {
        std::cerr << "Failed to create collision shape from model." << std::endl;
        return;
    }

    btTransform startTransform;
    startTransform.setIdentity();
    startTransform.setOrigin(glmToBt(spawn));

    player->motionState = new btDefaultMotionState(startTransform);
    player->initialPosition = spawn;

    btVector3 inertia(0, 0, 0);
    player->shape->calculateLocalInertia(playerConfig.mass, inertia);

    btRigidBody::btRigidBodyConstructionInfo playerInfo(playerConfig.mass, player->motionState, player->shape, inertia);
    player->body = new btRigidBody(playerInfo);

    // Prevent deactivation
    player->body->setActivationState(DISABLE_DEACTIVATION);

    // Set some physics properties
    player->body->setFriction(playerConfig.friction);
    player->body->setRollingFriction(playerConfig.rollingFriction);

    dynamicsWorld->addRigidBody(player->body);
}

void PhysicsWorld::update(float deltaTime) {
    if (!dynamicsWorld) return;

    // Step the simulation
    dynamicsWorld->stepSimulation(deltaTime, 10);

    // Update grounded state and terrain analysis
    isGrounded = flyMode || checkGrounded();

    // Update coyote time for better jump feel
    if (isGrounded) {
        lastGroundedTime = 0.0f;
    } else {
        lastGroundedTime += deltaTime;
    }

    // Apply additional forces for better movement feel
    if (!flyMode) {
        applyMovementCorrections(deltaTime);
        handleSlopeMovement(deltaTime);
        handleStepClimbing(deltaTime);
    }
}

bool PhysicsWorld::checkGrounded() {
    if (!player || !player->body) return false;

    btTransform playerTransform;
    player->body->getMotionState()->getWorldTransform(playerTransform);
    btVector3 playerPos = playerTransform.getOrigin();

    // Multiple ray casts for better ground detection
    std::vector<btVector3> rayOffsets = {
        btVector3(0, 0, 0),                                    // Center
        btVector3(playerConfig.capsuleRadius * 0.7f, 0, 0),   // Right
        btVector3(-playerConfig.capsuleRadius * 0.7f, 0, 0),  // Left
        btVector3(0, 0, playerConfig.capsuleRadius * 0.7f),   // Forward
        btVector3(0, 0, -playerConfig.capsuleRadius * 0.7f)   // Backward
    };

    // NOTE: the capsule extends capsuleHeight/2 + capsuleRadius below its center (in Bullet, the height of a
    // capsule does not include its two hemispheres). Without the radius the rays stopped 5 cm above the
    // ground, so the player was never detected as grounded (no jumping, no slope and step handling).
    float rayLength = playerConfig.capsuleHeight * 0.5f + playerConfig.capsuleRadius + groundCheckDistance;
    bool groundFound = false;
    float closestHitDistance = rayLength;
    btVector3 avgNormal(0, 0, 0);
    int hitCount = 0;

    for (const btVector3& offset : rayOffsets) {
        btVector3 rayStart = playerPos + offset;
        btVector3 rayEnd = rayStart + btVector3(0, -rayLength, 0);

        btCollisionWorld::ClosestRayResultCallback rayCallback(rayStart, rayEnd);
        dynamicsWorld->rayTest(rayStart, rayEnd, rayCallback);

        if (rayCallback.hasHit()) {
            groundFound = true;
            float hitDistance = rayStart.distance(rayCallback.m_hitPointWorld);
            if (hitDistance < closestHitDistance) {
                closestHitDistance = hitDistance;
            }
            avgNormal += rayCallback.m_hitNormalWorld;
            hitCount++;
        }
    }

    if (groundFound && hitCount > 0) {
        avgNormal /= static_cast<float>(hitCount);
        avgNormal.normalize();
        groundNormal = btToGlm(avgNormal);

        // Calculate slope angle
        slopeAngle = acos(std::clamp(avgNormal.dot(btVector3(0, 1, 0)), -1.0f, 1.0f));

        // Check if slope is too steep (configurable max slope angle)
        float maxSlopeAngle = 45.0f * (M_PI / 180.0f); // 45 degrees in radians
        return slopeAngle <= maxSlopeAngle;
    }

    groundNormal = glm::vec3(0, 1, 0);
    slopeAngle = 0.0f;
    return false;
}

bool PhysicsWorld::canJump() const {
    return isGrounded || lastGroundedTime <= coyoteTime;
}

void PhysicsWorld::movePlayer(const glm::vec3& moveDirection, bool isRunning, float deltaTime) {
    if (!player || !player->body) return;

    float speed = isRunning ? playerConfig.runSpeed : playerConfig.moveSpeed;
    if (flyMode)
        speed += 5;

    // moveDirection is already in world space from camera transformation
    glm::vec3 moveDir = moveDirection * speed;

    if (flyMode) {
        // --- flyMode version ---
        if (glm::length(moveDir) > 0.001f) {
            btVector3 desiredVel(moveDir.x, moveDir.y, moveDir.z);
            player->body->setLinearVelocity(desiredVel);
            player->body->activate(true);
        } else {
            player->body->setLinearVelocity(btVector3(0, 0, 0));
        }
    } else {
        // --- Enhanced ground mode version ---
        btVector3 currentVel = player->body->getLinearVelocity();

        if (glm::length(moveDir) > 0.001f) {
            // Apply slope projection only if we're on a significant slope
            glm::vec3 finalMoveDir = moveDir;
            if (isGrounded && slopeAngle > 0.1f) {
                finalMoveDir = projectMovementOntoSlope(moveDir);
            }

            btVector3 desiredVel;
            if (isGrounded) {
                // Full control on ground
                desiredVel = btVector3(finalMoveDir.x, currentVel.getY(), finalMoveDir.z);

                // Add slight upward force on slopes to prevent sliding
                if (slopeAngle > 0.2f) {
                    float slopeFactor = sin(slopeAngle) * 1.5f;
                    desiredVel.setY(currentVel.getY() + slopeFactor);
                }
            } else {
                // Enhanced air control with momentum preservation
                btVector3 airMove = btVector3(finalMoveDir.x, 0, finalMoveDir.z) * playerConfig.airControl;
                float maxAirSpeed = speed * 1.2f;

                btVector3 newHorizontalVel = btVector3(currentVel.getX(), 0, currentVel.getZ()) + airMove;
                if (newHorizontalVel.length() > maxAirSpeed) {
                    newHorizontalVel = newHorizontalVel.normalized() * maxAirSpeed;
                }

                desiredVel = btVector3(newHorizontalVel.getX(), currentVel.getY(), newHorizontalVel.getZ());
            }

            // Enhanced smooth interpolation with adaptive lerp factor
            float lerpFactor = isGrounded ? 10.0f : 2.0f;
            if (isRunning && isGrounded) lerpFactor *= 1.3f;

            // Frame-rate independent smoothing: the original tuning applied lerpFactor/60 per frame at 60 FPS;
            // the equivalent fraction for a frame of any duration is 1 - (1 - lerpFactor/60)^(deltaTime*60)
            float alpha = 1.0f - std::pow(std::max(0.0f, 1.0f - lerpFactor / 60.0f), deltaTime * 60.0f);
            btVector3 newVel = currentVel.lerp(desiredVel, alpha);
            player->body->setLinearVelocity(newVel);
            player->body->activate(true);

        } else if (isGrounded) {
            // Enhanced damping
            float dampingFactor = playerConfig.groundDamping;	// per 1/60 s (made frame-rate independent below)

            // Stronger damping on steep slopes to prevent sliding
            if (slopeAngle > 0.3f) {
                dampingFactor *= 0.6f;
            }

            dampingFactor = std::pow(dampingFactor, deltaTime * 60.0f);
            btVector3 dampedVel(
                currentVel.getX() * dampingFactor,
                currentVel.getY(),
                currentVel.getZ() * dampingFactor
            );
            player->body->setLinearVelocity(dampedVel);
        }

        // Store velocity for smoothing calculations
        lastVelocity = btToGlm(player->body->getLinearVelocity());
    }
}

glm::vec3 PhysicsWorld::projectMovementOntoSlope(const glm::vec3& movement) {
    if (slopeAngle < 0.1f || glm::length(movement) < 0.001f) {
        return movement; // Flat ground or no movement, no projection needed
    }

    // Project the movement vector onto the slope plane
    // Remove the component of movement that's perpendicular to the slope
    glm::vec3 projectedMovement = movement - glm::dot(movement, groundNormal) * groundNormal;

    // Maintain the original movement magnitude for consistent speed
    if (glm::length(projectedMovement) > 0.001f) {
        float originalLength = glm::length(movement);
        projectedMovement = glm::normalize(projectedMovement) * originalLength;
    }

    return projectedMovement;
}

void PhysicsWorld::handleSlopeMovement(float deltaTime) {
    // Prevent sliding down slopes when standing still: remove the component of gravity parallel to the
    // ground. It is done with the body's own gravity, which Bullet applies at every internal simulation
    // step (a force applied here would only act in the next step, and be lost in frames without steps).
    btVector3 gravity = dynamicsWorld->getGravity();
    btVector3 currentVel = player->body->getLinearVelocity();
    bool standing = std::abs(currentVel.getX()) < 0.1f && std::abs(currentVel.getZ()) < 0.1f;
    if (isGrounded && slopeAngle >= 0.1f && standing) {
        btVector3 n = glmToBt(groundNormal);
        gravity = n * gravity.dot(n);   // only the component pushing into the ground
    }
    player->body->setGravity(gravity);
}

void PhysicsWorld::handleStepClimbing(float deltaTime) {
    if (!isGrounded) return;

    btTransform playerTransform;
    player->body->getMotionState()->getWorldTransform(playerTransform);
    btVector3 playerPos = playerTransform.getOrigin();
    btVector3 currentVel = player->body->getLinearVelocity();

    // Only check for steps if moving horizontally
    if (abs(currentVel.getX()) < 0.1f && abs(currentVel.getZ()) < 0.1f) return;

    // Cast forward to detect steps
    glm::vec3 horizontalVel = glm::normalize(glm::vec3(currentVel.getX(), 0, currentVel.getZ()));
    btVector3 forwardDir = glmToBt(horizontalVel);

    float maxStepHeight = 0.3f; // Configurable step height
    float stepCheckDistance = playerConfig.capsuleRadius + 0.1f;

    // Check for obstacle ahead
    btVector3 rayStart = playerPos + btVector3(0, maxStepHeight * 0.5f, 0);
    btVector3 rayEnd = rayStart + forwardDir * stepCheckDistance;

    btCollisionWorld::ClosestRayResultCallback forwardRay(rayStart, rayEnd);
    dynamicsWorld->rayTest(rayStart, rayEnd, forwardRay);

    if (forwardRay.hasHit()) {
        // Check if there's a valid step surface above
        btVector3 stepCheckStart = forwardRay.m_hitPointWorld + btVector3(0, maxStepHeight, 0);
        btVector3 stepCheckEnd = stepCheckStart + btVector3(0, -maxStepHeight * 1.5f, 0);

        btCollisionWorld::ClosestRayResultCallback stepRay(stepCheckStart, stepCheckEnd);
        dynamicsWorld->rayTest(stepCheckStart, stepCheckEnd, stepRay);

        if (stepRay.hasHit()) {
            float stepHeight = stepRay.m_hitPointWorld.getY() - (playerPos.getY() - playerConfig.capsuleHeight * 0.5f);

            if (stepHeight > 0.05f && stepHeight <= maxStepHeight) {
                // Apply upward impulse to climb the step
                // (scaled with the frame duration: the impulse is applied at every frame while climbing)
                float stepForce = stepHeight * playerConfig.mass * 15.0f * (deltaTime * 60.0f);
                player->body->applyCentralImpulse(btVector3(0, stepForce, 0));
                canClimbStep = true;
            }
        }
    }
}

void PhysicsWorld::applyMovementCorrections(float deltaTime) {
    if (!player || !player->body) return;

    btVector3 currentVel = player->body->getLinearVelocity();

    // Limit maximum falling speed
    float maxFallSpeed = -20.0f;
    if (currentVel.getY() < maxFallSpeed) {
        player->body->setLinearVelocity(btVector3(currentVel.getX(), maxFallSpeed, currentVel.getZ()));
    }

    // Apply additional drag in air for more realistic movement
    if (!isGrounded) {
        float airDrag = std::pow(0.98f, deltaTime * 60.0f);	// 0.98 per 1/60 s, frame-rate independent
        btVector3 draggedVel = currentVel * airDrag;
        player->body->setLinearVelocity(draggedVel);
    }
}

void PhysicsWorld::jumpPlayer() {
    if (!player || !player->body || !canJump()) return;

    // Enhanced jump with slope consideration
    btVector3 jumpDirection(0, 1, 0);

    if (isGrounded && slopeAngle > 0.1f) {
        // Jump slightly away from steep slopes
        btVector3 slopeNormal = glmToBt(groundNormal);
        jumpDirection = (jumpDirection + slopeNormal * 0.3f).normalized();
    }

    btVector3 jumpImpulse = jumpDirection * playerConfig.jumpForce;

    // Reduce jump force slightly if in coyote time (not actually grounded)
    if (!isGrounded && lastGroundedTime <= coyoteTime) {
        jumpImpulse *= 0.8f;
    }

    player->body->applyCentralImpulse(jumpImpulse);
    player->body->activate(true);

    // Reset coyote time after jumping
    lastGroundedTime = coyoteTime + 1.0f;
}

glm::vec3 PhysicsWorld::getPlayerPosition() const {
    if (!player || !player->body) return glm::vec3(0);

    btTransform transform;
    player->body->getMotionState()->getWorldTransform(transform);
    return btToGlm(transform.getOrigin());
}

glm::vec3 PhysicsWorld::getPlayerVelocity() const {
    if (!player || !player->body) return glm::vec3(0);

    return btToGlm(player->body->getLinearVelocity());
}

float PhysicsWorld::getGroundSlopeAngle() const {
    return slopeAngle * (180.0f / M_PI); // Convert to degrees
}

glm::vec3 PhysicsWorld::getGroundNormal() const {
    return groundNormal;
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

btCollisionShape * PhysicsWorld::getShapeFromModel(const Model* modelRef) {
    if (modelRef->indices.size() < 3) return nullptr;
    return new btBvhTriangleMeshShape(buildTriangleMesh(modelRef), true);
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
    if (!player || !player->body) return;

    btTransform transform;
    transform.setIdentity();
    transform.setOrigin(glmToBt(position));

    player->body->setWorldTransform(transform);
    player->body->getMotionState()->setWorldTransform(transform);
    player->body->setLinearVelocity(btVector3(0, 0, 0));
    player->body->setAngularVelocity(btVector3(0, 0, 0));
    player->body->activate(true);

    // Reset movement state
    lastGroundedTime = 0.0f;
    isGrounded = false;
}

void PhysicsWorld::cleanup() {
    // Clean up Bullet Physics
    // NOTE: all the bodies in the world are owned by a PhysicsObject (player, terrain, static objects),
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
    player.reset();
    terrain.reset();
    // Shared shapes (after the objects that used them)
    for (auto &kv : sharedMeshShapes) {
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