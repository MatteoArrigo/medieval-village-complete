#include "systems/PhysicsSystem.hpp"

bool PhysicsSystem::init(World &world, const AssetLibrary &assets, PhysicsManager &physics) {
	bool ok = true;
	int n = 0;
	world.each<ColliderComponent>([&](Entity e, ColliderComponent &cc) {
		int model = cc.model;
		if(model < 0) {
			RenderComponent *rc = world.get<RenderComponent>(e);
			if(rc != nullptr && !rc->parts.empty()) model = rc->parts[0].model;
		}
		if(model < 0) {
			std::cout << "Collider of '" << world.id(e) << "' has no model\n";
			ok = false;
			return;
		}
		physics.addStaticMesh(assets.model(model), world.transform(e));
		n++;
	});
	std::cout << "Static colliders: " << n << "\n";
	return ok;
}
