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
		// Built from the first render part: placed as that part (its local transform: an animated asset's node)
		if(cc.model < 0) transform = transform * rc->parts[0].local;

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
