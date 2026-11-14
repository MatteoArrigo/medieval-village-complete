#pragma once
#include <functional>
#include <memory>
#include <vector>
#include <glm/vec3.hpp>

#include "character/character.hpp"
#include "scene/World.hpp"

class PhysicsManager;
class Character;

enum class PlayerMovementState {
    Idle,
    Walking,
    Running
};

enum class PlayerActionState {
    NoAction,
    Jumping
};

class Player {
private:
    // Reference to the player Character instance
    std::shared_ptr<Character> playerCharacter;

    // Reference to the PhysicsManager
    PhysicsManager * physicsManager;
    // The world, and the entity of the player in it
    World * world;
    Entity entity;

    // Scaling factor for the player character model. Hardcoded and should be adjusted based on the imported model.
    const glm::vec3 playerScale = glm::vec3(1.33f);;

    // Current player motion states.
    //      Movements:  motion related to movement of player in scene space
    //      Actions:    modifiers of the Movement state
    PlayerMovementState playerMovementState = PlayerMovementState::Idle;
    PlayerActionState playerActionState = PlayerActionState::NoAction;

    // Key interaction constants
    bool debounce = false;
    int curDebounce = 0;

    // Key press statuses
    bool isKeyPressed_SPACE = false;
    bool isKeyPressed_W = false;
    bool isKeyPressed_A = false;
    bool isKeyPressed_S = false;
    bool isKeyPressed_D = false;
    bool isKeyPressed_SHIFT = false;

    // Time counter
    double time = 0.0;
    double lastJumpTime = 0.0;

    // Actions for animation blending
    void jump();
    void walk();
    void run();
    void idle();

    void moveModelInScene(glm::vec3 position, float rotation);
    void movePlayerPhysics(glm::vec3 direction, float deltaT);

public:
    explicit Player(const std::shared_ptr<Character>& playerCharacter, PhysicsManager * physicsManager, World * world);
    ~Player();

    // Player movement in scene
    /** Moves the player: direction = unit vector in world space (or zero), rotation = facing angle */
    void move(glm::vec3 direction, float rotation, float deltaT);
    // Player key press interactions
    void handleKeyActions(GLFWwindow * window, double deltaT);

    // Utils
    std::shared_ptr<Character> getCharacter();

};
