#pragma once
#include <functional>
#include <memory>
#include <vector>
#include <glm/vec3.hpp>

#include "Character.hpp"
#include "scene/World.hpp"
#include "scene/Components.hpp"

class PhysicsWorld;
class Character;

enum class PlayerMovementState {
    Idle,
    Walking,
    Running
};

/** The commands driving the player in one frame: from the keyboard, or from a script (CG_AUTOWALK) */
struct PlayerInput {
    bool forward = false, back = false, left = false, right = false;   // movement keys held (W S A D)
    bool run = false;                                                   // SHIFT held
    bool jump = false;                                                  // jump pressed in this frame
};

enum class PlayerActionState {
    NoAction,
    Jumping
};

/**
 * Player system: the entity with the PlayerComponent, controlled by the user. It turns the keyboard input
 * into the movement of the physics capsule, the animation state of the player's Character and the
 * entity's transform (which the RenderSystem then mirrors on its meshes).
 * The world must contain exactly ONE entity with the "player" component, and that entity must also be a
 * character: init() fails otherwise.
 */
class PlayerSystem {
private:
    // Reference to the player Character instance
    std::shared_ptr<Character> playerCharacter;

    // Reference to the PhysicsWorld
    PhysicsWorld * physicsWorld = nullptr;
    // The world, and the entity of the player in it
    World * world = nullptr;
    Entity entity = NO_ENTITY;

    // Scaling factor for the player character model. Hardcoded and should be adjusted based on the imported model.
    const glm::vec3 playerScale = glm::vec3(1.33f);;

    // Visual step smoothing (see move()): offset of the model from the capsule, decaying to zero
    float visualOffset = 0.0f;
    glm::vec3 prevPosition = glm::vec3(0.0f);
    int airFrames = 0;                  // consecutive frames in the air
    bool hasPrevPosition = false;
    bool stepSmoothing = true;

    // Current player motion states.
    //      Movements:  motion related to movement of player in scene space
    //      Actions:    modifiers of the Movement state
    PlayerMovementState playerMovementState = PlayerMovementState::Idle;
    PlayerActionState playerActionState = PlayerActionState::NoAction;

    // Key interaction constants
    bool debounce = false;
    int curDebounce = 0;

    // Key press statuses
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
    /**
     * Finds the player's entity (the only one with a PlayerComponent) and its Character.
     * Must be called after CharacterSystem::init, which creates the characters.
     * @return false if there is not exactly one player entity, or if it has no character
     */
    bool init(World &world, PhysicsWorld &physicsWorld);

    // Player movement in scene
    /** Moves the player: direction = unit vector in world space (or zero), rotation = facing angle */
    void move(glm::vec3 direction, float rotation, float deltaT);
    // Player key press interactions
    void handleKeyActions(GLFWwindow * window, double deltaT);
    /** The same state machine (animations, jump) driven by an explicit input */
    void handleInput(const PlayerInput &input, double deltaT);

    // Utils
    std::shared_ptr<Character> getCharacter() const { return playerCharacter; }
    /** Visual smoothing of steps (on by default; CG_NOSTEPSMOOTH=1 starts with it off) */
    bool getStepSmoothing() const { return stepSmoothing; }
    void setStepSmoothing(bool on) { stepSmoothing = on; }
    Entity getEntity() const { return entity; }

};
