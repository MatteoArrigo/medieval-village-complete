#pragma once

#include <glm/glm.hpp>
#include "PhysicsWorld.hpp"
#include "scene/Environment.hpp"
#include "render/SunShadowBox.hpp"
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
 *
 * Debug tools (see the toggles in main.cpp, and section 9 of the code walkthrough):
 *  - FLY: the player ignores gravity and moves also vertically (R/F); it still collides.
 *  - FREE CAMERA: a camera detached from the player, moved with the same controls. The player stands
 *    still; the scene is DRAWN from the free camera, but still CULLED with the player's camera.
 *  - FROZEN CULLING: the culling camera stops updating, so the visible set of that moment is kept.
 * Hence two matrices: getViewPrj() (the camera the image is rendered from) and getCullViewPrj()
 * (the player's camera, used for the frustum culling). Without the debug tools they are equal.
 */
class ViewControls{
public:
    /** @param spawn  initial position of the player (the camera starts there) */
    ViewControls(bool isFlying_, GLFWwindow* window_, const float& ar_,
				 const PhysicsWorld& physicsWorld_, const Environment &environment_, const SunShadowBox &shadowBox_,
				 const glm::vec3 &spawn):
        isFlying(isFlying_), window(window_), ar(ar_), physicsWorld(physicsWorld_), environment(environment_),
        shadowBox(shadowBox_),
        dampedCamPos(spawn), moveDir(0.0f), playerPos(spawn), cameraPos(spawn), renderCameraPos(spawn) {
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
	/** A cut (the player teleported): at the next update the third-person camera is at its place instead of being
	 *  damped towards it from the previous one */
	void cut() { cutPending = true; }

    float getYaw() const {return yaw;}
	float getPlayerYaw() const {return playerYaw;}
    float getPitch() const {return pitch;}
    const glm::vec3& getMoveDir() const {return moveDir;}
    /** View-projection of the camera the image is rendered from (the free camera, when it is on) */
    const glm::mat4& getViewPrj() const {return renderViewPrj;}
    /** Position of the camera the image is rendered from (lighting, sky, transparency sorting) */
    const glm::vec3& getCameraPos() const {return renderCameraPos;}
    /** View-projection used for the frustum culling: the player's camera (frozen while frozen culling is on) */
    const glm::mat4& getCullViewPrj() const {return cullViewPrj;}
    /** Point the sun's shadow map is centered on: the culling camera's position (the player's camera, frozen
     *  with the culling); the player's position in the Shadow Clip view, whose "camera" is the sun itself */
    const glm::vec3& getShadowFocus() const {return shadowFocus;}

    // ---- debug tools (toggled from main.cpp)
    bool isFlyingMode() const { return isFlying; }
    void setFlying(bool f) { isFlying = f; }
    bool isFreeCamera() const { return freeCam; }
    /** Turns the free camera on (starting where the current camera is, looking the same way) or off */
    void setFreeCamera(bool on);
    /** Turns the free camera on at a given pose (angles in degrees; yaw 0 = looking towards -Z) */
    void setFreeCameraPose(const glm::vec3 &pos, float yawDeg, float pitchDeg) {
        freePos = pos; freeYaw = glm::radians(yawDeg); freePitch = glm::radians(pitchDeg); freeCam = true;
    }
    bool isCullingFrozen() const { return cullFrozen; }
    void setCullingFrozen(bool frozen) { cullFrozen = frozen; }
    /** With the free camera: cull with the free camera itself instead of the player's camera (for screenshots
     *  of places far from the player; CG_FREECAM_CULL=1 at start-up). The shadows then follow it too */
    bool isCullingWithFreeCamera() const { return cullWithFreeCam; }
    void setCullingWithFreeCamera(bool on) { cullWithFreeCam = on; }
    /** The player's meshes must be hidden: first-person view, seen from the player's own eyes */
    bool hidesPlayer() const { return viewMode == ViewMode::FIRST_PERSON && !freeCam; }
	const std::string getViewModeStr();
	const ViewMode getViewMode() { return viewMode; }
	/** Selects a view mode directly (nextViewMode() cycles through them) */
	void setViewMode(ViewMode mode);
	/** Display name of a view mode */
	static const char *viewModeName(ViewMode mode);
	/** Pose of the free camera: position and angles in degrees, as setFreeCameraPose() takes them */
	glm::vec3 getFreeCameraPos() const { return freePos; }
	float getFreeCameraYawDeg() const { return glm::degrees(freeYaw); }
	float getFreeCameraPitchDeg() const { return glm::degrees(freePitch); }

private:
	/**
	 * Computes the camera's view-projection matrix based on
	 * current position, orientation, and view mode.
	 */
	void updateViewPrj();

    bool isFlying;
    GLFWwindow* window;
    const float& ar;
    const PhysicsWorld& physicsWorld;
	const Environment &environment;
	const SunShadowBox &shadowBox;
    ViewMode viewMode = ViewMode::THIRD_PERSON;

    // Camera Pitch limits
    const float minPitch = glm::radians(-40.0f);
    const float maxPitch = glm::radians(80.0f);
    // Rotation and motion reference speed
    const float ROT_SPEED = glm::radians(120.0f);

    // Camera FOV-y, Near Plane and Far Plane
    const float FOVy = glm::radians(45.0f);
    const float prospNearPlane = 0.1f;
    const float prospFarPlane = 600.f;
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
    const float camHeight = 1.7f;
    const float camDist = 4.5f;
    glm::vec3 dampedCamPos;
    bool cutPending = false;		// see cut()
	/* Debug side camera (CG_SIDECAM=distance): in third-person view, the camera looks at the player from its
	 * left side at this distance, low and without damping, to see the feet against the ground. 0 = off */
	float sideCamDist = 0.0f;

    // Player position and movement
    glm::vec3 moveDir;
    glm::vec3 playerPos;
	float playerYaw = 0.0f;		// (was uninitialized: it happened to be 0)

    // Final results per frame: the player's camera (the current view mode)...
    glm::mat4 ViewPrj;
    glm::vec3 cameraPos;
    // ... the camera the image is rendered from, and the one used for culling
    glm::mat4 renderViewPrj{1.0f};
    glm::vec3 renderCameraPos;
    glm::mat4 cullViewPrj{1.0f};
    glm::vec3 shadowFocus{0.0f};

    // Free camera (debug): position and orientation (yaw 0 = looking towards -Z, pitch > 0 = up)
    bool freeCam = false;
    glm::vec3 freePos{0.0f};
    float freeYaw = 0.0f, freePitch = 0.0f;
    const float freeSpeed = 10.0f;			// units per second (x4 with the run key)
    const float freeFarPlane = 2000.0f;		// far enough to see the whole culling frustum (far plane 500)
    bool cullFrozen = false;
    bool cullWithFreeCam = false;
    bool cullValid = false;		// cullViewPrj has been computed at least once (frozen before the first frame)
    void updateCullViewPrj() {
        if(!cullFrozen || !cullValid) {
            const bool fromFree = freeCam && cullWithFreeCam;
            cullViewPrj = fromFree ? renderViewPrj : ViewPrj;
            shadowFocus = fromFree ? renderCameraPos : (viewMode == ViewMode::SHADOW_CLIP ? playerPos : cameraPos);
            cullValid = true;
        }
    }
    void updateFreeCamera(float deltaT, glm::vec3 moveInput, glm::vec3 rotInput, bool isRunning);
};