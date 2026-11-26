#pragma once

#include "scene/World.hpp"
#include "scene/Components.hpp"
#include "render/Renderer.hpp"

/**
 * Animated props: plays the glTF animation clips of the entities with an "animation" component (a chest opening,
 * a bellows pumping). Unlike the characters (CharacterSystem: Mixamo skeletons, blended clips, states), this is
 * the general glTF case: any node hierarchy, rigid meshes and/or skinned meshes, one clip at a time.
 *
 * Each render part of the entity is a primitive of a glTF mesh node (the model's "node" in scene.json):
 *  - a RIGID part follows its node: its local transform (RenderPart::local) is the node's global transform in
 *    the file, recomputed from the animated translations / rotations / scales of the node and its ancestors;
 *  - a SKINNED part (a VDchar model with a skinned material) follows its skin: for every joint the system writes
 *    entity transform * joint's global transform * inverse bind matrix into the Renderer's joint buffer, the same
 *    data the characters write (lib/skinning.glsl).
 * Parts whose model has no node stay where the entity is.
 *
 * The rigid parts move only while the clip plays: a closed chest is a static object for the Renderer (and stays
 * in the cached static shadow map) until it is opened for the first time.
 *
 *  init()    after the World is loaded, BEFORE RenderSystem::init: it places the parts at the clip's start pose
 *            (the end pose for a "toggle" entity that is active at start-up)
 *  update()  every frame, before RenderSystem::sync
 */
namespace AnimationSystem {
	bool init(World &world, const AssetLibrary &assets);
	void update(World &world, Renderer &renderer, float deltaT);

	/* The animation state, for the capture (a variant replays its shot from the same state): the clip time of every
	 * animated entity; setTimes() poses them at those times, advance() moves the times on as update() does, without
	 * posing (the next update() poses them) */
	std::vector<std::pair<Entity, float>> times(World &world);
	void setTimes(World &world, const std::vector<std::pair<Entity, float>> &times);
	void advance(World &world, float deltaT);
}

/** The data of one animated entity: the file's node hierarchy, the clip's channels, the parts' nodes and skins */
struct AnimationRig {
	struct Channel {
		int node;
		int path;							// 0 translation, 1 rotation, 2 scale
		bool step;							// STEP interpolation (else LINEAR; CUBICSPLINE uses its key values)
		std::vector<float> times;
		std::vector<glm::vec4> values;		// vec3 in xyz, or quaternion (x, y, z, w)
	};
	struct Skin {
		std::vector<int> joints;			// node of each joint
		std::vector<glm::mat4> inverseBind;
	};
	struct Part {
		int node = -1;						// glTF node of the part (-1: none, the part stays at the entity)
		int skin = -1;						// skin of a skinned part
	};

	std::vector<int> parent;				// per node, -1 for the roots
	std::vector<int> order;					// nodes sorted so that every parent comes before its children
	std::vector<bool> hasMatrix;
	std::vector<glm::mat4> restMatrix;		// nodes given as a matrix (never animated)
	std::vector<glm::vec3> restT, restS;
	std::vector<glm::quat> restR;
	std::vector<Channel> channels;
	std::vector<Skin> skins;
	std::vector<Part> parts;				// same order as the RenderComponent's parts
	float duration = 0.0f;

	std::vector<glm::mat4> global;			// global transform of every node at the current time
	bool jointsWritten = false;				// the skinned parts' joints are in the Renderer
	bool warned = false;

	/** Recomputes `global` at time t */
	void evaluate(float t);
};
