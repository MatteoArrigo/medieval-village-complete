#include "systems/PlayerSystem.hpp"

#include <iostream>
#include <stdexcept>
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
    return true;
}

void PlayerSystem::moveModelInScene(glm::vec3 position, float rotation) {
    // The player's entity follows the physics capsule; the RenderSystem moves its meshes
    world->setTransform(entity,
                        glm::translate(glm::mat4(1.0f), position) *
                        glm::rotate(glm::mat4(1.0f), rotation, glm::vec3(0,1,0)) *
                        glm::scale(glm::mat4(1.0f), playerScale));
}

void PlayerSystem::movePlayerPhysics(glm::vec3 direction, float deltaT) {
		physicsWorld->movePlayer(direction, playerMovementState == PlayerMovementState::Running, deltaT);
}

void PlayerSystem::move(glm::vec3 direction, float rotation, float deltaT) {
    glm::vec3 playerPosition = physicsWorld->getPlayerPosition();

    moveModelInScene(playerPosition, rotation);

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
    time += deltaT;

    // Jump (modifier)
    handleKeyToggle(window, GLFW_KEY_SPACE, debounce, curDebounce, [&]() {
        lastJumpTime = time;
        jump();
    });

    // Walk
    handleKeyStateChange(window, GLFW_KEY_W, isKeyPressed_W, [&]() {
        isKeyPressed_W = true;
        isKeyPressed_SHIFT ? run() : walk();
    }, [&]() {
        isKeyPressed_W = false;
    });
    handleKeyStateChange(window, GLFW_KEY_A, isKeyPressed_A, [&]() {
        isKeyPressed_A = true;
        isKeyPressed_SHIFT ? run() : walk();
    }, [&]() {
        isKeyPressed_A = false;
    });
    handleKeyStateChange(window, GLFW_KEY_S, isKeyPressed_S, [&]() {
        isKeyPressed_S = true;
        isKeyPressed_SHIFT ? run() : walk();
    }, [&]() {
        isKeyPressed_S = false;
    });
    handleKeyStateChange(window, GLFW_KEY_D, isKeyPressed_D, [&]() {
        isKeyPressed_D = true;
        isKeyPressed_SHIFT ? run() : walk();
    }, [&]() {
        isKeyPressed_D = false;
    });

    // Run (modifier)
    handleKeyStateChange(window, GLFW_KEY_LEFT_SHIFT, isKeyPressed_SHIFT, [&]() {
        isKeyPressed_SHIFT = true;
        if (playerMovementState == PlayerMovementState::Walking || playerMovementState == PlayerMovementState::Running) {
            run();
        }
    }, [&]() {
        isKeyPressed_SHIFT = false;
        // Get back to walking if SHIFT is released and movement keys are pressed
        if (isKeyPressed_W || isKeyPressed_A || isKeyPressed_S || isKeyPressed_D) walk();
    });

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
    if (!(isKeyPressed_W || isKeyPressed_A || isKeyPressed_S || isKeyPressed_D)) {
        playerActionState = PlayerActionState::NoAction;
        idle();
    }

}
