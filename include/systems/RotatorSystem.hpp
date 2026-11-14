#pragma once

#include "scene/World.hpp"
#include "scene/Components.hpp"

/**
 * Rotators: entities that spin around one of their local axes while active (the crane wheels).
 * Multiplying the rotation on the right of the world matrix rotates around the object's own axis,
 * wherever the object is placed.
 */
namespace RotatorSystem {
	void update(World &world, float deltaT);
}
