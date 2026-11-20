#pragma once

#include <glm/glm.hpp>
#include "PhysicsWorld.hpp"
#include "SunLight.hpp"
#include "Utils.hpp"

/**
 * Enum to indicate the current view mode (how 3D world is projected to 2D screen)
 */
enum class ViewMode {
    THIRD_PERSON = 0,
    FIRST_PERSON,
	SHADOW_CLIP,
    ISOMETRIC,
	DIMETRIC,
	TRIMETRIC,
	CABINET,
	COUNT	// Helper to get the number of view modes. Must be the last one
};

/**
 * Controls the camera view and movement in the 3D world.
 *
 * Handles view mode switching, camera position, orientation, and movement logic.
 * Manages camera projection and world transformation matrices.
 * Integrates with physics for player movement and camera damping.
 */
class ViewControls{
public:
    /** @param spawn  initial position of the player (the camera starts there) */
    ViewControls(bool isFlying_, GLFWwindow* window_, const float& ar_,
				 const PhysicsWorld& physicsWorld_, const SunLightManager& sunLightManager_, const glm::vec3 &spawn):
        isFlying(isFlying_), window(window_), ar(ar_), physicsWorld(physicsWorld_), sunLightManager(sunLightManager_),
        dampedCamPos(spawn), moveDir(0.0f), playerPos(spawn), cameraPos(spawn) {
		if(getenv("CG_SIDECAM")) sideCamDist = (float)atof(getenv("CG_SIDECAM"));
	}

	/**
	 * Updates camera and player state for the current frame.
	 * Applies movement and rotation input, updates position, orientation,
	 * and handles running logic.
	 * It computes both the new world matrix and the view-projection matrix.
	 */
	void updateFrame(float deltaT, glm::vec3 moveInput, glm::vec3 rotInput, bool isRunning);
	/**
	 * Cycles to the next camera view mode.
	 */
	void nextViewMode();
	/** Turns the camera (and so the walking direction) by an angle in radians (the scripted walk uses it) */
	void addYaw(float radians) { yaw += radians; }

    float getYaw() const {return yaw;}
	float getPlayerYaw() const {return playerYaw;}
    float getPitch() const {return pitch;}
    const glm::vec3& getMoveDir() const {return moveDir;}
    const glm::mat4& getViewPrj() const {return ViewPrj;}
    const glm::vec3& getCameraPos() const {return cameraPos;}
	const std::string getViewModeStr();
	const ViewMode getViewMode() { return viewMode; }

private:
	/**
	 * Computes the camera's view-projection matrix based on
	 * current position, orientation, and view mode.
	 */
	void updateViewPrj();

    const bool isFlying;
    GLFWwindow* window;
    const float& ar;
    const PhysicsWorld& physicsWorld;
	const SunLightManager& sunLightManager;
    ViewMode viewMode = ViewMode::THIRD_PERSON;

    // Camera Pitch limits
    const float minPitch = glm::radians(-40.0f);
    const float maxPitch = glm::radians(80.0f);
    // Rotation and motion reference speed
    const float ROT_SPEED = glm::radians(120.0f);

    // Camera FOV-y, Near Plane and Far Plane
    const float FOVy = glm::radians(45.0f);
    const float prospNearPlane = 0.1f;
    const float prospFarPlane = 500.f;
    const float orthoNearPlane = -1000.0f;
    const float orthoFarPlane = 500.f;
	const float orthoSize = 20.0f; 		// in slide it's w --> the large it is, the more zoomed out

    // Camera rotation controls
    float yaw = glm::radians(0.0f);
    float pitch = glm::radians(0.0f);
    float roll = glm::radians(0.0f);
    float efCamera;		// Exponential smoothing factor for camera damping
	float efPlayerYaw;	// Exponential smoothing factor for player yaw

    /* First-person camera: height of the eyes above the player's feet (the eye joints of the player's mesh are at
     * 1.62 x scale 1.33 = 2.15). It used to be 2.1 above the capsule's CENTER, compensating for the model that
     * floated 0.8 units above the ground (see PlayerSystem::moveModelInScene) */
    const float eyeHeight = 2.1f;

    // Camera target height and distance
    const float camHeight = 2.0f;
    const float camDist = 4.5f;
    glm::vec3 dampedCamPos;
	/* Debug side camera (CG_SIDECAM=distance): in third-person view, the camera looks at the player from its
	 * left side at this distance, low and without damping, to see the feet against the ground. 0 = off */
	float sideCamDist = 0.0f;

    // Player position and movement
    glm::vec3 moveDir;
    glm::vec3 playerPos;
	float playerYaw = 0.0f;		// (was uninitialized: it happened to be 0)

    // Final results per frame
    glm::mat4 ViewPrj;
    glm::vec3 cameraPos;
};