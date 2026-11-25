#include "scene/Components.hpp"

using nlohmann::json;

/* Checks that the JSON value of a component (or of a render part) is an object using only the allowed keys.
 * A misspelled key would otherwise be silently ignored, and the field would keep its default. */
static bool onlyKeys(const json &j, std::initializer_list<const char *> allowed, const char *what) {
	if(!j.is_object()) {
		std::cout << "  " << what << ": must be a JSON object\n";
		return false;
	}
	for(auto it = j.begin(); it != j.end(); ++it) {
		bool ok = false;
		for(const char *a : allowed) ok |= (it.key() == a);
		if(!ok) {
			std::cout << "  " << what << ": unknown key \"" << it.key() << "\" (allowed:";
			if(allowed.size() == 0) std::cout << " none";
			for(const char *a : allowed) std::cout << " " << a;
			std::cout << ")\n";
			return false;
		}
	}
	return true;
}

static bool loadRenderPart(const AssetLibrary &assets, const json &j, RenderPart &part) {
	if(!onlyKeys(j, {"model", "material", "translate", "eulerAngles", "scale"}, "render")) return false;
	// Optional placement of the part inside the entity (e.g. the flames of a fire around one light)
	if(j.contains("translate") || j.contains("eulerAngles") || j.contains("scale")) part.local = parseTransform(j);
	if(!j.contains("model")) {
		std::cout << "  render: missing \"model\"\n";
		return false;
	}
	std::string modelId = j["model"];
	part.model = assets.modelIndex(modelId);
	if(part.model < 0) {
		std::cout << "  render: unknown model " << modelId << "\n";
		return false;
	}
	if(j.contains("material")) {
		std::string matId = j["material"];
		part.material = assets.material(matId);
		if(part.material == nullptr) {
			std::cout << "  render: unknown material " << matId << "\n";
			return false;
		}
	} else {
		part.material = assets.modelMaterial(part.model);
		if(part.material == nullptr) {
			std::cout << "  render: model " << modelId << " has no default material, and none is given\n";
			return false;
		}
	}
	return true;
}

void registerStandardComponents(ComponentRegistry &registry, const AssetLibrary &assets) {
	const AssetLibrary *A = &assets;

	registry.add("render", [A](World &w, Entity e, const json &j) {
		RenderComponent rc;
		if(j.is_array()) {
			for(const auto &pj : j) {
				RenderPart part;
				if(!loadRenderPart(*A, pj, part)) return false;
				rc.parts.push_back(part);
			}
		} else {
			RenderPart part;
			if(!loadRenderPart(*A, j, part)) return false;
			rc.parts.push_back(part);
		}
		w.add(e, rc);
		return true;
	});

	registry.add("collider", [A](World &w, Entity e, const json &j) {
		// A static collider: a shape built from the entity's first render model, or the triangles of another model
		if(!onlyKeys(j, {"model", "shape"}, "collider")) return false;
		if(j.contains("model") && j.contains("shape")) {
			std::cout << "  collider: \"shape\" and \"model\" are exclusive (a separate model is always used as a mesh)\n";
			return false;
		}
		ColliderComponent cc;
		if(j.contains("shape")) {
			if(!j["shape"].is_string() || !parseColliderShape(j["shape"].get<std::string>(), cc.shape)) {
				std::cout << "  collider: unknown shape " << j["shape"] << " (allowed: mesh box hull parts hull_parts)\n";
				return false;
			}
		}
		if(j.contains("model")) {
			cc.model = A->modelIndex(j["model"]);
			if(cc.model < 0) {
				std::cout << "  collider: unknown model " << j["model"] << "\n";
				return false;
			}
		}
		w.add(e, cc);
		return true;
	});

	registry.add("light", [](World &w, Entity e, const json &j) {
		if(!onlyKeys(j, {"color", "intensity", "offset", "flicker", "nightAuto"}, "light")) return false;
		LightComponent lc;
		lc.color = jsonVec3(j, "color", lc.color);
		const float Y = 0.2126f * lc.color.r + 0.7152f * lc.color.g + 0.0722f * lc.color.b;
		if(Y <= 0.0f) {
			std::cout << "  light: the color must have a positive luminance\n";
			return false;
		}
		lc.color /= Y;
		lc.intensity = j.value("intensity", lc.intensity);
		lc.offset = jsonVec3(j, "offset", lc.offset);
		lc.flicker = j.value("flicker", false);
		lc.nightAuto = j.value("nightAuto", false);
		w.add(e, lc);
		return true;
	});

	registry.add("interactable", [](World &w, Entity e, const json &j) {
		if(!onlyKeys(j, {"label", "action", "targets", "offset", "radius"}, "interactable")) return false;
		InteractableComponent ic;
		ic.label = j.value("label", w.id(e));
		ic.action = j.value("action", "toggle");
		ic.offset = jsonVec3(j, "offset", ic.offset);
		ic.radius = j.value("radius", ic.radius);
		if(j.contains("targets")) {
			for(const auto &t : j["targets"]) {
				Entity te = w.find(t.get<std::string>());
				if(te == NO_ENTITY) {
					std::cout << "  interactable: unknown target " << t << "\n";
					return false;
				}
				ic.targets.push_back(te);
			}
		} else {
			ic.targets.push_back(e);
		}
		w.add(e, ic);
		return true;
	});

	registry.add("rotator", [](World &w, Entity e, const json &j) {
		if(!onlyKeys(j, {"axis", "speed"}, "rotator")) return false;
		RotatorComponent rc;
		rc.axis = jsonVec3(j, "axis", rc.axis);
		rc.speed = j.value("speed", rc.speed);
		w.add(e, rc);
		return true;
	});

	registry.add("animation", [](World &w, Entity e, const json &j) {
		if(!onlyKeys(j, {"clip", "mode", "speed"}, "animation")) return false;
		AnimationComponent ac;
		ac.clip = j.value("clip", "");
		std::string mode = j.value("mode", "toggle");
		if(mode == "toggle") ac.mode = AnimationComponent::Mode::Toggle;
		else if(mode == "loop") ac.mode = AnimationComponent::Mode::Loop;
		else {
			std::cout << "  animation: unknown mode \"" << mode << "\" (allowed: toggle loop)\n";
			return false;
		}
		ac.speed = j.value("speed", ac.speed);
		w.add(e, ac);
		return true;
	});

	registry.add("character", [](World &w, Entity e, const json &j) {
		if(!onlyKeys(j, {"name", "animations", "segments", "states", "baseTrack", "dialogues"}, "character")) return false;
		CharacterComponent cc;
		cc.name = j.value("name", w.id(e));
		cc.animations = j.value("animations", std::vector<std::string>{});
		for(const auto &s : j.value("segments", std::vector<std::vector<int>>{})) {
			if(s.size() != 2) return false;
			cc.segments.push_back(glm::ivec2(s[0], s[1]));
		}
		cc.states = j.value("states", std::vector<std::string>{});
		cc.baseTrack = j.value("baseTrack", "");
		cc.dialogues = j.value("dialogues", std::vector<std::string>{});
		if(cc.animations.size() != cc.segments.size() || cc.animations.size() != cc.states.size()) {
			std::cout << "  character: animations, segments and states must have the same length\n";
			return false;
		}
		w.add(e, cc);
		return true;
	});

	registry.add("player", [](World &w, Entity e, const json &j) {
		if(!onlyKeys(j, {}, "player")) return false;
		w.add(e, PlayerComponent{});
		return true;
	});
}
