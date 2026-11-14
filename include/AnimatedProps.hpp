#pragma once

#include "InteractionsManager.hpp"

class AnimatedProps {

    Scene *scene;
    InteractionsManager *interactionsManager;
    InteractableState *interactableState;

    /** Instances of the crane wheels (two meshes for each wheel), looked up once at init */
    std::vector<std::pair<Instance*, Instance*>> craneWheels;

    public:
        explicit AnimatedProps(InteractionsManager* im, InteractableState* is, Scene* SC);
        void update(float deltaTime);

    private:
        void init();
};
