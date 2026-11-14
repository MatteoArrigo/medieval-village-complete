#include "systems/InteractionSystem.hpp"

InteractionSystem::InteractionSystem() {
	registerAction("toggle", [](World &w, Entity, InteractableComponent &ic) {
		for(Entity t : ic.targets) w.setActive(t, !w.active(t));
	});
}

void InteractionSystem::update(World &world, const glm::vec3 &playerPos) {
	nearest = NO_ENTITY;
	float best = 1e30f;
	world.each<InteractableComponent>([&](Entity e, InteractableComponent &ic) {
		float d = glm::length(playerPos - (world.position(e) + ic.offset));
		if(d <= ic.radius && d <= best) {
			best = d;
			nearest = e;
		}
	});
}

std::string InteractionSystem::nearLabel(World &world) const {
	if(nearest == NO_ENTITY) return "";
	return world.get<InteractableComponent>(nearest)->label;
}

void InteractionSystem::interact(World &world) {
	if(nearest == NO_ENTITY) return;
	InteractableComponent *ic = world.get<InteractableComponent>(nearest);
	auto it = actions.find(ic->action);
	if(it == actions.end()) {
		std::cout << "Interaction '" << world.id(nearest) << "': unknown action " << ic->action << "\n";
		return;
	}
	it->second(world, nearest, *ic);
}
