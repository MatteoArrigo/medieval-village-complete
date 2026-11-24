#include "systems/PhysicsSystem.hpp"

bool PhysicsSystem::init(World &world, const AssetLibrary &assets, PhysicsWorld &physics) {
	bool ok = true;
	int n = 0;
	world.each<ColliderComponent>([&](Entity e, ColliderComponent &cc) {
		int model = cc.model;
		RenderComponent *rc = world.get<RenderComponent>(e);
		if(model < 0 && rc != nullptr && !rc->parts.empty()) model = rc->parts[0].model;
		if(model < 0) {
			std::cout << "Collider of '" << world.id(e) << "' has no model\n";
			ok = false;
			return;
		}
		// A collision-only entity without transform keys is placed by its GLTF node, as the RenderSystem
		// does for rendered entities (meshes exported from Blender keep their object transform in the node)
		glm::mat4 transform = world.transform(e);
		if(rc == nullptr && !world.hasExplicitTransform(e)) transform = assets.model(model)->Wm;
		// No model given: built from every render part, each placed as that part (its local transform: an
		// animated asset's node, a part placed inside the entity). Objects made of many meshes (a market stall,
		// a stack of crates) are solid as a whole, not only their first mesh
		if(cc.model < 0) {
			for(const RenderPart &part : rc->parts) {
				const Model *m = assets.model(part.model);
				if(m == nullptr || m->indices.size() < 3) continue;
				if(!physics.addStaticCollider(m, cc.shape, transform * part.local)) {
					std::cout << "Collider of '" << world.id(e) << "' could not be built\n";
					ok = false;
					return;
				}
				n++;
			}
			return;
		}

		if(!physics.addStaticCollider(assets.model(model), cc.shape, transform)) {
			std::cout << "Collider of '" << world.id(e) << "' could not be built\n";
			ok = false;
			return;
		}
		n++;
	});
	std::cout << "Static colliders: " << n << " (" << physics.getNumSharedShapes() << " distinct shapes)\n";
	return ok;
}
