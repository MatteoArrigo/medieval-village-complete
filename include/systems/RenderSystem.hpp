#pragma once

#include "scene/World.hpp"
#include "scene/Components.hpp"
#include "render/Renderer.hpp"

/**
 * Bridges the entities and the Renderer: one render object for each part of each RenderComponent.
 *  init()  at load time, after the LightSystem (so that meshes of entities with a light know its index),
 *          before Renderer::build()
 *  sync()  every frame: pushes the transforms of the entities that moved to their render objects
 */
namespace RenderSystem {
	void init(World &world, const AssetLibrary &assets, Renderer &renderer);
	void sync(World &world, Renderer &renderer);
}
