#include "systems/LightSystem.hpp"

bool LightSystem::init(World &world) {
	nLights = 0;
	bool ok = true;
	world.each<LightComponent>([&](Entity e, LightComponent &lc) {
		if(nLights >= MAX_POINT_LIGHTS) {
			std::cout << "ERROR: too many point lights (max " << MAX_POINT_LIGHTS << "): " << world.id(e) << " ignored\n";
			ok = false;
			return;
		}
		lc.index = nLights++;
	});
	std::cout << "Point lights: " << nLights << "\n";
	return ok;
}

void LightSystem::fill(World &world, FrameUBO &ubo, float time, float exposure) {
	world.each<LightComponent>([&](Entity e, LightComponent &lc) {
		if(lc.index < 0) return;
		int i = lc.index;
		ubo.pointLightPositions[i] = glm::vec4(world.position(e) + lc.offset, 1.0f);
		if(!world.active(e)) {
			ubo.pointLightColors[i] = glm::vec4(0, 0, 0, 1);		// off: black (the shaders skip it)
		} else {
			glm::vec3 c = lc.color * lc.intensity * exposure;
			if(lc.flicker) {
				// slow flicker, relative to the light's intensity, with a different phase for every light: the
				// intensity varies by 6%, the green channel (the flame's temperature) by 5% more
				c *= 1.0f + 0.06f * std::sin(time * 1.5f + i);
				c.g *= 1.0f + 0.05f * std::cos(time * 0.8f + i);
			}
			ubo.pointLightColors[i] = glm::vec4(c, 1);
		}
	});
	ubo.pointLightCount = nLights;
}

void LightSystem::setNight(World &world, bool night) {
	world.each<LightComponent>([&](Entity e, LightComponent &lc) {
		if(lc.nightAuto) world.setActive(e, night);
	});
}
