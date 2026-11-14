#include "AnimatedProps.hpp"
#include <sstream>
#include <iomanip>

#define CRANE_WHEELS_COUNT 3
/* Rotation speed of the crane wheels, in degrees per second.
 * NOTE: it used to be 0.5 degrees per FRAME, so the speed depended on the frame rate (the faster the
 * rendering, the faster the wheels). 30 deg/s corresponds to the old value at 60 fps. */
#define CRANE_WHEELS_SPEED 30.0f

AnimatedProps::AnimatedProps(InteractionsManager *im, InteractableState* is, Scene *SC) {
    // NOTE: the Scene and the InteractionsManager were copied by value: now they are referenced
    this->interactionsManager = im;
    this->interactableState = is;
    this->scene = SC;

    init();
}


void AnimatedProps::init() {
    // Initialize crane wheel interaction states, and find (once) the instances of each wheel
    for (int craneWheelIdx = 0; craneWheelIdx < CRANE_WHEELS_COUNT; craneWheelIdx++) {
        interactableState->craneWheelsRotating.push_back(true);

        std::ostringstream oss;
        oss << std::setw(2) << std::setfill('0') << craneWheelIdx;
        std::string wheelIdStr = oss.str();
        int idA = scene->InstanceIds.at("build_crane_01_wheel-00." + wheelIdStr);
        int idB = scene->InstanceIds.at("build_crane_01_wheel-01." + wheelIdStr);
        craneWheels.push_back({scene->I[idA], scene->I[idB]});
    }
}

void AnimatedProps::update(float deltaTime) {
    float angle = glm::radians(CRANE_WHEELS_SPEED * deltaTime);
    for (int wheelId = 0; wheelId < CRANE_WHEELS_COUNT; wheelId++) {
        if (interactableState->craneWheelsRotating[wheelId]) {
            // Rotate the wheel
            Instance *A = craneWheels[wheelId].first;
            Instance *B = craneWheels[wheelId].second;
            A->Wm = glm::rotate(A->Wm, angle, glm::vec3(0,0,1));
            B->Wm = glm::rotate(B->Wm, angle, glm::vec3(0,0,1));
        }
    }
}
