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
			// Meshes of an entity with a light receive the light's index (the torch flame shader reads the color of
			// its own light; a lantern's emissive glass, emissiveFollowsLight, is lit only while its light is on)
			if(light != nullptr) renderer.setUserInt(part.object, light->index);
		}
	});
}

void RenderSystem::sync(World &world, Renderer &renderer) {
	world.each<RenderComponent>([&](Entity e, RenderComponent &rc) {
		if(!world.isDirty(e)) return;
		for(const RenderPart &part : rc.parts) renderer.setTransform(part.object, world.transform(e) * part.local);
		world.clearDirty(e);
	});
}
