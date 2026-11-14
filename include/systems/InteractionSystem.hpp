#pragma once

#include <string>
#include <functional>
#include <unordered_map>
#include "scene/World.hpp"
#include "scene/Components.hpp"

/**
 * Interaction points: entities with an InteractableComponent that the player can use (key Z).
 *
 * What "using" does is an ACTION, looked up by name in a registry: the component only stores the
 * action's name, its targets and a label. Built-in action:
 *   "toggle"   flips the active flag of every target (switches a torch, starts/stops a crane wheel...)
 * To add a new kind of interaction (open a door, pick up an item, start a dialogue...):
 *   interactions.registerAction("openDoor", [](World &w, Entity source, InteractableComponent &ic) { ... });
 * and use "action": "openDoor" in scene.json.
 */
class InteractionSystem {
public:
	using Action = std::function<void(World &, Entity source, InteractableComponent &)>;

	InteractionSystem();
	void registerAction(const std::string &name, Action action) { actions[name] = std::move(action); }

	/** Finds the nearest interactable within its radius from the player (call every frame) */
	void update(World &world, const glm::vec3 &playerPos);
	bool isNearInteractable() const { return nearest != NO_ENTITY; }
	/** Label of the nearest interactable (empty if none) */
	std::string nearLabel(World &world) const;
	/** Uses the nearest interactable, if any */
	void interact(World &world);

private:
	std::unordered_map<std::string, Action> actions;
	Entity nearest = NO_ENTITY;
};
