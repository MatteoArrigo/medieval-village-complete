#pragma once

#include "scene/World.hpp"
#include "scene/Components.hpp"
#include "PhysicsWorld.hpp"

/**
 * Creates the static colliders: one body for every ColliderComponent, with the shape built from the first model
 * of the entity's RenderComponent, or the triangles of the model given in the component.
 * Entities can have a collider without a render component (invisible walls, physics-only geometry).
 */
namespace PhysicsSystem {
	/** Returns false if a collider has no model */
	bool init(World &world, const AssetLibrary &assets, PhysicsWorld &physics);
}
