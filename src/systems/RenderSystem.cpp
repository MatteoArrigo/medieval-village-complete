#include "systems/RenderSystem.hpp"

void RenderSystem::init(World &world, const AssetLibrary &assets, Renderer &renderer) {
	world.each<RenderComponent>([&](Entity e, RenderComponent &rc) {
		// No transform in the scene file: use the transform of the model's GLTF node
		if(!world.hasExplicitTransform(e) && !rc.parts.empty()) {
			world.setTransform(e, assets.model(rc.parts[0].model)->Wm);
			world.clearDirty(e);
		}
		LightComponent *light = world.get<LightComponent>(e);
		for(RenderPart &part : rc.parts) {
			part.object = renderer.addObject(part.model, part.material, world.transform(e) * part.local);
			// Meshes of an entity with a light receive the light's index (e.g. the torch flame shader
			// reads the color of its own light)
			if(light != nullptr) renderer.setUserInt(part.object, light->index);
		}
	});
	// A light's "glow" entity (a lantern lit by a separate light entity): its meshes receive the light's index, so
	// that their emissive surfaces follow it (emissiveFollowsLight in specGloss.frag)
	world.each<LightComponent>([&](Entity e, LightComponent &lc) {
		if(lc.glow.empty() || lc.index < 0) return;
		Entity target = world.find(lc.glow);
		RenderComponent *rc = target != NO_ENTITY ? world.get<RenderComponent>(target) : nullptr;
		if(rc == nullptr) {
			std::cout << "light " << world.id(e) << ": glow entity " << lc.glow << " not found or not rendered\n";
			return;
		}
		for(const RenderPart &part : rc->parts) renderer.setUserInt(part.object, lc.index);
	});
}

void RenderSystem::sync(World &world, Renderer &renderer) {
	world.each<RenderComponent>([&](Entity e, RenderComponent &rc) {
		if(!world.isDirty(e)) return;
		for(const RenderPart &part : rc.parts) renderer.setTransform(part.object, world.transform(e) * part.local);
		world.clearDirty(e);
	});
}
