#pragma once

#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <typeindex>
#include <unordered_map>
#include <json.hpp>
#include "modules/Starter.hpp"

/*
 * WORLD: the entities of the scene and their components (a minimal entity-component system).
 *
 *   Entity      an index. Every entity has a unique string id, a world transform and an "active" flag
 *               (a generic on/off state that components interpret: a light is lit, a rotator spins...)
 *   Component   a plain struct with data (see Components.hpp), attached to an entity
 *   System      the code that processes all the entities having a given component (see src/systems)
 *
 * Entities are loaded from the "entities" section of scene.json. Every key of an entity other than the
 * reserved ones (id, active, transform keys) is a component, created by the loader registered for that
 * key in a ComponentRegistry. Adding a new kind of component = a struct + a loader + a system: World
 * itself does not change (components are stored by type).
 */

using Entity = int;
constexpr Entity NO_ENTITY = -1;

/* Storage of all the components of one type. Iteration order = creation order. */
class ComponentStoreBase {
public:
	virtual ~ComponentStoreBase() = default;
};

template<class T>
class ComponentStore : public ComponentStoreBase {
public:
	T &add(Entity e, T component) {
		index[e] = (int)items.size();
		items.push_back(std::move(component));
		owners.push_back(e);
		return items.back();
	}
	T *get(Entity e) {
		auto it = index.find(e);
		return it == index.end() ? nullptr : &items[it->second];
	}
	size_t size() const { return items.size(); }
	T &at(size_t i) { return items[i]; }
	Entity owner(size_t i) const { return owners[i]; }
private:
	std::vector<T> items;
	std::vector<Entity> owners;
	std::unordered_map<Entity, int> index;
};

class World;
class ComponentRegistry;

class World {
public:
	/** Loads the entities. Each component key is handed to the loader registered for it. Returns 0 on success. */
	int load(const nlohmann::json &entities, const ComponentRegistry &registry);

	// ---- entities
	Entity create(const std::string &id, const glm::mat4 &transform = glm::mat4(1.0f));
	Entity find(const std::string &id) const;		// NO_ENTITY if unknown
	int count() const { return (int)ids.size(); }
	const std::string &id(Entity e) const { return ids[e]; }

	const glm::mat4 &transform(Entity e) const { return transforms[e]; }
	glm::vec3 position(Entity e) const { return glm::vec3(transforms[e][3]); }
	/** Changes the world transform; systems that mirror it (rendering) see it as "dirty" */
	void setTransform(Entity e, const glm::mat4 &m) { transforms[e] = m; dirty[e] = 1; }
	bool isDirty(Entity e) const { return dirty[e] != 0; }
	/** Something else of the entity's placement changed (e.g. the local transforms of its render parts) */
	void markDirty(Entity e) { dirty[e] = 1; }
	void clearDirty(Entity e) { dirty[e] = 0; }

	/** False if the entity has no transform keys in scene.json: then the transform of its model's node is used
	 *  (see RenderSystem::init), as GLTF exports often place meshes through their node */
	bool hasExplicitTransform(Entity e) const { return explicitTransform[e] != 0; }

	bool active(Entity e) const { return activeFlags[e] != 0; }
	void setActive(Entity e, bool a) { activeFlags[e] = a ? 1 : 0; }

	// ---- components
	template<class T> ComponentStore<T> &store() {
		auto &s = stores[std::type_index(typeid(T))];
		if(!s) s = std::make_unique<ComponentStore<T>>();
		return *static_cast<ComponentStore<T> *>(s.get());
	}
	template<class T> T *get(Entity e) { return store<T>().get(e); }
	template<class T> T &add(Entity e, T c) { return store<T>().add(e, std::move(c)); }
	/** Calls f(entity, component) for every component of type T */
	template<class T> void each(const std::function<void(Entity, T &)> &f) {
		auto &s = store<T>();
		for(size_t i = 0; i < s.size(); i++) f(s.owner(i), s.at(i));
	}

private:
	std::vector<std::string> ids;
	std::unordered_map<std::string, Entity> idIndex;
	std::vector<glm::mat4> transforms;
	std::vector<char> dirty;
	std::vector<char> activeFlags;
	std::vector<char> explicitTransform;
	std::unordered_map<std::type_index, std::unique_ptr<ComponentStoreBase>> stores;
};

/**
 * Maps each component key of scene.json to the function that creates that component.
 * A loader returns false (after printing the reason) if the JSON of the component is invalid.
 */
class ComponentRegistry {
public:
	using Loader = std::function<bool(World &, Entity, const nlohmann::json &)>;
	void add(const std::string &key, Loader loader) { loaders[key] = std::move(loader); }
	const Loader *find(const std::string &key) const {
		auto it = loaders.find(key);
		return it == loaders.end() ? nullptr : &it->second;
	}
private:
	std::unordered_map<std::string, Loader> loaders;
};

/** Reads the transform of an entity: "transform" (16 numbers, row-major), or translate / eulerAngles
 *  (degrees, applied Y-X-Z) / quaternion (w, x, y, z) / scale. Identity if none is present. */
glm::mat4 parseTransform(const nlohmann::json &j);
/** Reads a vec3 from a JSON array, or returns def if the key is missing */
glm::vec3 jsonVec3(const nlohmann::json &j, const char *key, const glm::vec3 &def);
