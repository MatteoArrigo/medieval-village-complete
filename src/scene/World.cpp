#include "scene/World.hpp"

Entity World::create(const std::string &id, const glm::mat4 &transform) {
	Entity e = (Entity)ids.size();
	ids.push_back(id);
	idIndex[id] = e;
	transforms.push_back(transform);
	dirty.push_back(0);
	activeFlags.push_back(1);
	explicitTransform.push_back(1);
	return e;
}

Entity World::find(const std::string &id) const {
	auto it = idIndex.find(id);
	return it == idIndex.end() ? NO_ENTITY : it->second;
}

int World::load(const nlohmann::json &entities, const ComponentRegistry &registry) {
	static const char *reserved[] = {"id", "active", "transform", "translate", "eulerAngles", "quaternion", "scale"};
	// First create all the entities, so that components can reference entities defined later
	std::vector<Entity> created;
	for(const auto &ej : entities) {
		std::string id = ej["id"];
		if(find(id) != NO_ENTITY) {
			std::cout << "Entity id '" << id << "' is not unique\n";
			return 1;
		}
		Entity e = create(id, parseTransform(ej));
		bool hasTransform = false;
		for(int r = 2; r < 7; r++) hasTransform |= ej.contains(reserved[r]);
		explicitTransform[e] = hasTransform ? 1 : 0;
		if(ej.contains("active")) setActive(e, ej["active"].get<bool>());
		created.push_back(e);
	}
	// Then the components
	int i = 0;
	for(const auto &ej : entities) {
		Entity e = created[i++];
		for(auto it = ej.begin(); it != ej.end(); ++it) {
			bool isReserved = false;
			for(const char *r : reserved) isReserved |= (it.key() == r);
			if(isReserved) continue;
			const ComponentRegistry::Loader *loader = registry.find(it.key());
			if(loader == nullptr) {
				std::cout << "Entity '" << id(e) << "': unknown component '" << it.key() << "'\n";
				return 1;
			}
			if(!(*loader)(*this, e, it.value())) {
				std::cout << "Entity '" << id(e) << "': invalid component '" << it.key() << "'\n";
				return 1;
			}
		}
	}
	std::cout << "Entities: " << count() << "\n";
	return 0;
}

glm::mat4 parseTransform(const nlohmann::json &j) {
	if(j.contains("transform")) {
		float m[16];
		for(int h = 0; h < 16; h++) m[h] = j["transform"][h];
		// scene.json is row-major, GLM is column-major
		return glm::mat4(m[0], m[4], m[8], m[12], m[1], m[5], m[9], m[13],
						 m[2], m[6], m[10], m[14], m[3], m[7], m[11], m[15]);
	}
	glm::vec3 T(0.0f), S(1.0f);
	glm::mat4 R(1.0f);
	if(j.contains("translate")) {
		T = glm::vec3(j["translate"][0], j["translate"][1], j["translate"][2]);
	}
	if(j.contains("eulerAngles")) {
		const auto &E = j["eulerAngles"];
		R = glm::rotate(glm::mat4(1.0f), glm::radians((float)E[1]), glm::vec3(0.0f, 1.0f, 0.0f)) *
			glm::rotate(glm::mat4(1.0f), glm::radians((float)E[0]), glm::vec3(1.0f, 0.0f, 0.0f)) *
			glm::rotate(glm::mat4(1.0f), glm::radians((float)E[2]), glm::vec3(0.0f, 0.0f, 1.0f));
	} else if(j.contains("quaternion")) {
		const auto &Q = j["quaternion"];
		R = glm::mat4(glm::quat(Q[0], Q[1], Q[2], Q[3]));
	}
	if(j.contains("scale")) {
		S = glm::vec3(j["scale"][0], j["scale"][1], j["scale"][2]);
	}
	return glm::translate(glm::mat4(1.0f), T) * R * glm::scale(glm::mat4(1.0f), S);
}

glm::vec3 jsonVec3(const nlohmann::json &j, const char *key, const glm::vec3 &def) {
	if(!j.contains(key)) return def;
	const auto &a = j[key];
	return glm::vec3(a[0], a[1], a[2]);
}
