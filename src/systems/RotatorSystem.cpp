#include "systems/RotatorSystem.hpp"

void RotatorSystem::update(World &world, float deltaT) {
	world.each<RotatorComponent>([&](Entity e, RotatorComponent &rc) {
		if(!world.active(e)) return;
		world.setTransform(e, glm::rotate(world.transform(e), glm::radians(rc.speed * deltaT), rc.axis));
	});
}
