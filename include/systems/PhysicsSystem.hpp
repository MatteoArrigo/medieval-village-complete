#pragma once

#include "scene/World.hpp"
#include "scene/Components.hpp"
#include "PhysicsManager.hpp"

/**
 * Creates the static colliders: one triangle-mesh body for every ColliderComponent, with the model given
 * in the component or, by default, the first model of the entity's RenderComponent.
 * Entities can have a collider without a render component (invisible walls, physics-only geometry).
 */
namespace PhysicsSystem {
	/** Returns false if a collider has no model */
	bool init(World &world, const AssetLibrary &assets, PhysicsManager &physics);
}
