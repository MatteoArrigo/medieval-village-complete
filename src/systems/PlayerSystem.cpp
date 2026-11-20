#include "systems/PlayerSystem.hpp"

#include <iostream>
#include <stdexcept>
#include <cmath>
#include <GLFW/glfw3.h>

#include "PhysicsWorld.hpp"
#include "Character.hpp"
#include "Utils.hpp"

#define ANIM_BLEND_T 0.5f

#define ANIM_WALKING_IDX 0
#define ANIM_IDLE_IDX 1
#define ANIM_JUMP_IDX 2
#define ANIM_RUNNING_IDX 3

#define ANIM_JUMP_TIME 0.8f

// Time constant of the visual step smoothing (exponential decay: 95% after 3 x 0.035 s ~ 0.1 s)
#define STEP_SMOOTH_TAU 0.035f
// Height changes steeper than this slope (degrees) are smoothed: 95% of the terrain is below 22 degrees
#define STEP_SMOOTH_SLOPE 25.0f


bool PlayerSystem::init(World &w, PhysicsWorld &physics) {
    world = &w;
    physicsWorld = &physics;

    // Exactly one entity may be controlled by the user
    int count = 0;
    entity = NO_ENTITY;
    w.each<PlayerComponent>([&](Entity e, PlayerComponent &) {
        count++;
        if (count == 1) entity = e;
        else std::cout << "ERROR: entity " << w.id(e) << " also has the \"player\" component (first: " << w.id(entity) << ")\n";
    });
    if (count != 1) {
        if (count == 0) std::cout << "ERROR: no entity has the \"player\" component\n";
        return false;
    }

    // ... and it must be a character (its animations are driven by the movement)
    CharacterComponent *cc = w.get<CharacterComponent>(entity);
    if (cc == nullptr || !cc->character) {
        std::cout << "ERROR: the player entity " << w.id(entity) << " has no \"character\" component\n";
        return false;
    }
    playerCharacter = cc->character;
    // CG_NOSTEPSMOOTH=1 disables the visual step smoothing (to compare with and without)
    stepSmoothing = !(getenv("CG_NOSTEPSMOOTH") && getenv("CG_NOSTEPSMOOTH")[0] == '1');
    return true;
}

void PlayerSystem::moveModelInScene(glm::vec3 position, float rotation) {
    // The player's entity follows the physics capsule; the RenderSystem moves its meshes.
    // `position` is the capsule's CENTER, while the origin of the player's mesh is between its feet (its soles
    // are at y = 0): the model is placed at the capsule's BOTTOM, half height + radius below the center.
    // (It used to be placed at the center: the feet floated 0.8 units above the ground.)
    // The controller keeps the capsule skinWidth above the floor: the feet are lowered by the same amount.
    glm::vec3 feet = position - glm::vec3(0.0f, physicsWorld->getPlayerHalfExtent() + PlayerConfig::skinWidth, 0.0f);
    world->setTransform(entity,
                        glm::translate(glm::mat4(1.0f), feet) *
                        glm::rotate(glm::mat4(1.0f), rotation, glm::vec3(0,1,0)) *
                        glm::scale(glm::mat4(1.0f), playerScale));
}

void PlayerSystem::movePlayerPhysics(glm::vec3 direction, float deltaT) {
		physicsWorld->movePlayer(direction, playerMovementState == PlayerMovementState::Running, deltaT);
}

void PlayerSystem::move(glm::vec3 direction, float rotation, float deltaT) {
    glm::vec3 playerPosition = physicsWorld->getPlayerPosition();
    bool grounded = physicsWorld->isPlayerGrounded();

    // Step smoothing (visual only): when the controller steps up or snaps down, its height changes in one
    // frame. The part of the change that the terrain's slopes do not explain (more than tan(STEP_SMOOTH_SLOPE)
    // times the horizontal displacement) goes into visualOffset, which then decays to zero in about 0.1 s.
    // The physics position stays exact; ordinary slopes are not smoothed (the feet would lag into the ground).
    // (Also when landing after a short drop off an edge, a few frames in the air; not after jumps and falls)
    if (stepSmoothing && hasPrevPosition && grounded && airFrames <= 6) {
        float dy = playerPosition.y - prevPosition.y;
        float horizontal = glm::length(glm::vec2(playerPosition.x - prevPosition.x, playerPosition.z - prevPosition.z));
        float allowed = horizontal * std::tan(glm::radians(STEP_SMOOTH_SLOPE)) + 0.005f;
        if (std::fabs(dy) > allowed) visualOffset -= dy - std::copysign(allowed, dy);
    }
    visualOffset *= std::exp(-deltaT / STEP_SMOOTH_TAU);
    visualOffset = glm::clamp(visualOffset, -0.5f, 0.5f);
    airFrames = grounded ? 0 : airFrames + 1;
    prevPosition = playerPosition;
    hasPrevPosition = true;

    moveModelInScene(playerPosition + glm::vec3(0.0f, visualOffset, 0.0f), rotation);

    movePlayerPhysics(direction, deltaT);
}

void PlayerSystem::jump() {
//    std::cout << "jump()\n";
    playerActionState = PlayerActionState::Jumping;
    playerCharacter->getAnimBlender()->Start(ANIM_JUMP_IDX, ANIM_BLEND_T);
    physicsWorld->jumpPlayer();
}

void PlayerSystem::walk() {
//    std::cout << "walk()\n";
    playerMovementState = PlayerMovementState::Walking;
    playerCharacter->getAnimBlender()->Start(ANIM_WALKING_IDX, ANIM_BLEND_T);
}

void PlayerSystem::run() {
//    std::cout << "run()\n";
    playerMovementState = PlayerMovementState::Running;
    playerCharacter->getAnimBlender()->Start(ANIM_RUNNING_IDX, ANIM_BLEND_T);
}

void PlayerSystem::idle() {
    playerMovementState = PlayerMovementState::Idle;
    playerCharacter->getAnimBlender()->Start(ANIM_IDLE_IDX, ANIM_BLEND_T);
}


void PlayerSystem::handleKeyActions(GLFWwindow * window, double deltaT) {
    PlayerInput in;
    // Jump: one action per press
    handleKeyToggle(window, GLFW_KEY_SPACE, debounce, curDebounce, [&]() { in.jump = true; });
    in.forward = glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS;
    in.left = glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS;
    in.back = glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS;
    in.right = glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS;
    in.run = glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS;
    handleInput(in, deltaT);
}

void PlayerSystem::handleInput(const PlayerInput &in, double deltaT) {
    time += deltaT;

    // Jump (modifier)
    if (in.jump) {
        lastJumpTime = time;
        jump();
    }

    // Walk: every movement key that gets pressed (re)starts walking, or running if SHIFT was already held
    bool pressed = (in.forward && !isKeyPressed_W) || (in.left && !isKeyPressed_A) ||
                   (in.back && !isKeyPressed_S) || (in.right && !isKeyPressed_D);
    isKeyPressed_W = in.forward;
    isKeyPressed_A = in.left;
    isKeyPressed_S = in.back;
    isKeyPressed_D = in.right;
    if (pressed) isKeyPressed_SHIFT ? run() : walk();
    bool moving = isKeyPressed_W || isKeyPressed_A || isKeyPressed_S || isKeyPressed_D;

    // Run (modifier)
    if (in.run && !isKeyPressed_SHIFT) {
        isKeyPressed_SHIFT = true;
        if (playerMovementState == PlayerMovementState::Walking || playerMovementState == PlayerMovementState::Running) {
            run();
        }
    } else if (!in.run && isKeyPressed_SHIFT) {
        isKeyPressed_SHIFT = false;
        // Get back to walking if SHIFT is released and movement keys are pressed
        if (moving) walk();
    }

    // Handle conclusion of jump animation with smooth transitioning
    if (playerActionState == PlayerActionState::Jumping && lastJumpTime + ANIM_JUMP_TIME < time) {
        playerActionState = PlayerActionState::NoAction;
        if (playerMovementState == PlayerMovementState::Walking) {
            walk();
        } else if (playerMovementState == PlayerMovementState::Running) {
            run();
        } else {
            idle();
        }
    }

    // Fallback to idle state if no movement keys are pressed
    if (!moving) {
        playerActionState = PlayerActionState::NoAction;
        idle();
    }
}
