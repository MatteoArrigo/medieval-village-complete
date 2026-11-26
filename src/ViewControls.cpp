#include "ViewControls.hpp"

/**
 * Updates camera and player state for the current frame.
 * Applies movement and rotation input, updates position, orientation,
 * and handles running logic.
 * It computes both the new world matrix and the view-projection matrix.
 */
void ViewControls::updateFrame(float deltaT, glm::vec3 moveInput, glm::vec3 rotInput, bool isRunning) {
    efCamera = exp(-10.0 * deltaT);		// Exponential smoothing factor for camera damping
	efPlayerYaw = exp(-8.0f * deltaT);	// Exponential smoothing factor for player yaw
    playerPos = physicsWorld.getPlayerPosition();

    if(freeCam) {
        // The input moves the free camera: the player stands still, its camera keeps its orientation
        updateFreeCamera(deltaT, moveInput, rotInput, isRunning);
        moveDir = glm::vec3(0.0f);
        updateViewPrj();
        updateCullViewPrj();
        return;
    }

    // Update camera rotation
    yaw = yaw - ROT_SPEED * deltaT * rotInput.y;
    pitch = pitch - ROT_SPEED * deltaT * rotInput.x;
    pitch = glm::clamp(pitch, minPitch, maxPitch);

    // Update player yaw
    // NOTE: we always keep playerYaw in [0, 2π] range
    float oldPlayerYaw = playerYaw;
    float newPlayerYaw = glm::length(moveInput) > 0.0f ? normalizeAngle(yaw) : oldPlayerYaw;
    // Modify player yaw accordingly if user moves player left, right or backwards
    if (glm::length(moveInput) > 0.0f) {
        float moveAngle = atan2(-moveInput.x, -moveInput.z); // Angle of movement input in the XZ plane
        newPlayerYaw = normalizeAngle(newPlayerYaw + moveAngle);
    }

    // Smooth player yaw transition using shortest path
    float yawDiff = shortestAngularDiff(oldPlayerYaw, newPlayerYaw);
    playerYaw = normalizeAngle(oldPlayerYaw + (1.0f - efPlayerYaw) * yawDiff);

    // Calculate movement direction based on camera orientation
    glm::vec3 ux = glm::rotate(glm::mat4(1.0f), yaw, glm::vec3(0,1,0)) * glm::vec4(1,0,0,1);
    glm::vec3 uz = glm::rotate(glm::mat4(1.0f), yaw, glm::vec3(0,1,0)) * glm::vec4(0,0,-1,1);
    glm::vec3 rawMoveDir = moveInput.x * ux - moveInput.z * uz;
    if (isFlying)
        rawMoveDir += moveInput.y * glm::vec3(0,1,0);
    if (glm::length(rawMoveDir) > 0.0f)
        rawMoveDir = glm::normalize(rawMoveDir);
    // Unit direction (or zero): the speed (walk/run) is applied by the physics (PhysicsWorld::movePlayer).
    // NOTE: it was multiplied by the speed here AND in movePlayer, squaring it.
    moveDir = rawMoveDir;

    // Final results computation
    updateViewPrj();
    renderViewPrj = ViewPrj;
    renderCameraPos = cameraPos;
    updateCullViewPrj();
}

/**
 * Free camera (debug): WASD move along the view direction and sideways, R/F up and down (world axis),
 * mouse / arrows look around, the run key moves 4 times faster.
 */
void ViewControls::updateFreeCamera(float deltaT, glm::vec3 moveInput, glm::vec3 rotInput, bool isRunning) {
    freeYaw -= ROT_SPEED * deltaT * rotInput.y;
    freePitch -= ROT_SPEED * deltaT * rotInput.x;
    freePitch = glm::clamp(freePitch, glm::radians(-89.0f), glm::radians(89.0f));

    glm::vec3 forward(-sin(freeYaw) * cos(freePitch), sin(freePitch), -cos(freeYaw) * cos(freePitch));
    glm::vec3 right(cos(freeYaw), 0.0f, -sin(freeYaw));
    glm::vec3 dir = -moveInput.z * forward + moveInput.x * right + moveInput.y * glm::vec3(0, 1, 0);
    if(glm::length(dir) > 0.0f) {
        freePos += glm::normalize(dir) * freeSpeed * (isRunning ? 4.0f : 1.0f) * deltaT;
    }

    glm::mat4 Prj = glm::perspectiveRH_ZO(FOVy, ar, prospNearPlane, freeFarPlane);
    Prj[1][1] *= -1;
    glm::mat4 View = glm::rotate(glm::mat4(1.0f), -freePitch, glm::vec3(1,0,0)) *
                     glm::rotate(glm::mat4(1.0f), -freeYaw, glm::vec3(0,1,0)) *
                     glm::translate(glm::mat4(1.0f), -freePos);
    renderViewPrj = Prj * View;
    renderCameraPos = freePos;
}

void ViewControls::setFreeCamera(bool on) {
    if(on && !freeCam) {
        // Start from the current camera: its position, and the direction through the center of the screen
        // (a point of the view ray, unprojected from the middle of the depth range)
        glm::vec4 p = glm::inverse(renderViewPrj) * glm::vec4(0.0f, 0.0f, 0.5f, 1.0f);
        glm::vec3 forward = glm::vec3(p) / p.w - renderCameraPos;
        freePos = renderCameraPos;
        if(glm::length(forward) > 1e-4f) {
            forward = glm::normalize(forward);
            freeYaw = atan2(-forward.x, -forward.z);
            freePitch = asin(glm::clamp(forward.y, -1.0f, 1.0f));
        }
    }
    freeCam = on;
}

/**
 * Computes the camera's view-projection matrix based on
 * current position, orientation, and view mode.
 */
void ViewControls::updateViewPrj() {
	glm::mat4 Prj, View;

    switch(viewMode) {
        case ViewMode::THIRD_PERSON: {
			// RH_ZO: right-handed, depth in [0,1] as Vulkan expects (the default GLM convention is [-1,1],
			// which made Vulkan clip everything closer than ~2 x near)
			Prj = glm::perspectiveRH_ZO(FOVy, ar, prospNearPlane, prospFarPlane);
			Prj[1][1] *= -1;

			if(sideCamDist > 0.0f) {
				// Debug side camera: looks at the capsule's lower half from the player's left, slightly from above
				glm::vec3 side = glm::vec3(glm::rotate(glm::mat4(1.0f), playerYaw, glm::vec3(0,1,0)) * glm::vec4(-1, 0, 0, 0));
				glm::vec3 target = playerPos - glm::vec3(0.0f, physicsWorld.getPlayerHalfExtent() - 0.3f, 0.0f);
				cameraPos = target + side * sideCamDist + glm::vec3(0.0f, 0.6f, 0.0f);
				ViewPrj = Prj * glm::lookAt(cameraPos, target, glm::vec3(0,1,0));
				break;
			}
            // Framed on the player's FEET (the capsule's bottom), as when the model was placed at the
            // capsule's center: the framing relative to the character does not depend on the capsule's size
            glm::vec3 feet = playerPos - glm::vec3(0.0f, physicsWorld.getPlayerHalfExtent(), 0.0f);
            glm::vec3 target = feet + glm::vec3(0.0f, camHeight, 0.0f);
            glm::mat4 camWorld = glm::translate(glm::mat4(1), feet) *
					glm::rotate(glm::mat4(1.0f), yaw, glm::vec3(0,1,0));
            cameraPos = camWorld * glm::vec4(0.0f, camHeight - camDist * sin(pitch), camDist * cos(pitch), 1.0);
            dampedCamPos = cutPending ? cameraPos : efCamera * dampedCamPos + (1.0f - efCamera) * cameraPos;
            cutPending = false;
            View = glm::lookAt(dampedCamPos, target, glm::vec3(0,1,0));
            // The camera is really at the damped position: use it also for the lighting (eyePos)
            cameraPos = dampedCamPos;

			ViewPrj = Prj * View;
			break;
        }

        case ViewMode::FIRST_PERSON: {
			// RH_ZO: right-handed, depth in [0,1] as Vulkan expects (the default GLM convention is [-1,1],
			// which made Vulkan clip everything closer than ~2 x near)
			Prj = glm::perspectiveRH_ZO(FOVy, ar, prospNearPlane, prospFarPlane);
			Prj[1][1] *= -1;

			// Eyes of the player: eyeHeight above the feet, i.e. above the capsule's bottom (playerPos is its center)
			cameraPos = playerPos + glm::vec3(0.0f, eyeHeight - physicsWorld.getPlayerHalfExtent(), 0.0f);
			View =	glm::rotate(glm::mat4(1.0f), -roll, glm::vec3(0,0,1)) *
					glm::rotate(glm::mat4(1.0f), -pitch, glm::vec3(1,0,0)) *
					glm::rotate(glm::mat4(1.0f), -yaw, glm::vec3(0,1,0)) *
					glm::translate(glm::mat4(1), -cameraPos);

			ViewPrj = Prj * View;
			break;
        }

		case ViewMode::SHADOW_CLIP: {
			ViewPrj = shadowBox.lightVP();
			// The view comes from the sun: put the eye far along the sun direction (it was never set in
			// this mode, so the shaders used an uninitialized eye position)
			cameraPos = playerPos + 200.0f * environment.sun().direction();
			break;
		}

        case ViewMode::ISOMETRIC: {
			Prj = glm::orthoRH_ZO(-orthoSize, orthoSize,
							 -orthoSize / ar,orthoSize / ar,
							 orthoNearPlane, orthoFarPlane );
			Prj[1][1] *= -1;

			// Camera rotation depends on axonometric view
			// By Vulkan convention, the camera looks forward -Z axis, so that camera itself is in axis +Z
			// Rotation matrix is then to be applied to versor for axis +Z to retrieve the camera direction
			// Camera is then positioned along this direction at a certain distance from the player
			// While its inverse (computed as transpose as it is orthogonal) is used to compute the View matrix
			glm::mat4 cameraRot = 	glm::rotate(glm::mat4(1), glm::radians(45.0f), glm::vec3(0,1,0)) *
									glm::rotate(glm::mat4(1), glm::radians(-35.26f), glm::vec3(1,0,0));
			View = glm::transpose(cameraRot) * glm::translate(glm::mat4(1), -playerPos);
			cameraPos = playerPos + 20.0f * glm::vec3(cameraRot*glm::vec4(0,0,1,1));

			ViewPrj = Prj * View;
			break;
        }

		case ViewMode::DIMETRIC: {
			Prj = glm::orthoRH_ZO(-orthoSize, orthoSize,
							 -orthoSize / ar,orthoSize / ar,
							 orthoNearPlane, orthoFarPlane );
			Prj[1][1] *= -1;

			glm::mat4 cameraRot = 	glm::rotate(glm::mat4(1), glm::radians(45.0f), glm::vec3(0,1,0)) *
									 glm::rotate(glm::mat4(1), glm::radians(-20.0f), glm::vec3(1,0,0));
			View = glm::transpose(cameraRot) * glm::translate(glm::mat4(1), -playerPos);
			cameraPos = playerPos + 20.0f * glm::vec3(cameraRot*glm::vec4(0,0,1,1));

			ViewPrj = Prj * View;
			break;
		}

		case ViewMode::TRIMETRIC: {
			Prj = glm::orthoRH_ZO(-orthoSize, orthoSize,
							 -orthoSize / ar,orthoSize / ar,
							 orthoNearPlane, orthoFarPlane );
			Prj[1][1] *= -1;

			glm::mat4 cameraRot = 	glm::rotate(glm::mat4(1), glm::radians(60.0f), glm::vec3(0,1,0)) *
									 glm::rotate(glm::mat4(1), glm::radians(-30.0f), glm::vec3(1,0,0));
			View = glm::transpose(cameraRot) * glm::translate(glm::mat4(1), -playerPos);
			cameraPos = playerPos + 20.0f * glm::vec3(cameraRot*glm::vec4(0,0,1,1));

			ViewPrj = Prj * View;
			break;
		}

		case ViewMode::CABINET: {
			Prj = glm::orthoRH_ZO(-orthoSize, orthoSize,
							 -orthoSize / ar, orthoSize / ar,
							 orthoNearPlane, orthoFarPlane );
			Prj[1][1] *= -1;

			// cabinet shear factors
			float alpha = glm::radians(45.0f); // angle of projection
			float l = 0.5f;                     // depth scale factor
			glm::mat4 shear(1.0f);
			shear[2][0] = -l * cos(alpha); // z affects x
			shear[2][1] = -l * sin(alpha); // z affects y

			// For view matrix, just translate the scene by -playerPos
			// For camera direction, we use the inverse of shear applied to versor +Z, where camera is
			View = shear * glm::translate(glm::mat4(1.0f), -playerPos);
			cameraPos = playerPos + 20.0f * glm::vec3(shear * glm::vec4(0,0,1,1));

			ViewPrj = Prj * View;
			break;
		}

		case ViewMode::COUNT:
			break;
	}
}

/**
 * Cycles to the next camera view mode.
 */
void ViewControls::nextViewMode() {
    int mode = static_cast<int>(viewMode);
    mode = (mode + 1) % static_cast<int>(ViewMode::COUNT);
    viewMode = static_cast<ViewMode>(mode);
}

void ViewControls::setViewMode(ViewMode mode) {
    if(mode != ViewMode::COUNT) viewMode = mode;
}

const char *ViewControls::viewModeName(ViewMode mode) {
	switch(mode) {
		case ViewMode::FIRST_PERSON: return "First Person";
		case ViewMode::THIRD_PERSON: return "Third Person";
		case ViewMode::ISOMETRIC: return "Isometric";
		case ViewMode::DIMETRIC: return "Dimetric";
		case ViewMode::TRIMETRIC: return "Trimetric";
		case ViewMode::CABINET: return "Cabinet";
		case ViewMode::SHADOW_CLIP: return "Shadow Clip";
		default: return "?";
	}
}

const std::string ViewControls::getViewModeStr() {
	std::string s = freeCam ? "Free Camera (player: " : "";
	s += viewModeName(viewMode);
	if(freeCam) s += ")";
	if(isFlying) s += " | Fly";
	if(cullFrozen) s += " | Culling frozen";
	return s;
}
