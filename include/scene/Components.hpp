#pragma once

#include <string>
#include <vector>
#include <memory>
#include "scene/World.hpp"
#include "scene/Assets.hpp"
#include "ColliderShape.hpp"

class Character;
struct AnimationRig;

/*
 * COMPONENTS: the data attached to the entities, one struct per component key of scene.json.
 * Each one is processed by a system (src/systems):
 *
 *   key            struct                  system
 *   "render"       RenderComponent         RenderSystem      draws the entity's meshes
 *   "collider"     ColliderComponent       PhysicsSystem     static triangle-mesh collider
 *   "light"        LightComponent          LightSystem       point light (on when the entity is active)
 *   "interactable" InteractableComponent   InteractionSystem the player can use it (key Z)
 *   "rotator"      RotatorComponent        RotatorSystem     spins while the entity is active
 *   "animation"    AnimationComponent      AnimationSystem   plays a glTF animation clip of its models
 *   "character"    CharacterComponent      CharacterSystem   animated character, states and dialogues
 *   "player"       PlayerComponent         PlayerSystem      the entity controlled by the user (exactly one)
 *
 * Every loader rejects keys it does not know (onlyKeys in Components.cpp), so typos are reported.
 *
 * To add a new kind of component: define its struct here, register its loader in
 * registerStandardComponents (Components.cpp), and write the system that uses it.
 */

/* One mesh of an entity, with its material */
struct RenderPart {
	int model = -1;
	const Material *material = nullptr;
	int object = -1;		// render object created by the RenderSystem
	/* Placement of the part inside the entity: world matrix of the part = entity transform * local.
	 * From the part's own "translate" / "eulerAngles" / "scale" keys in scene.json (identity without them);
	 * the parts of an animated entity follow their glTF node instead (AnimationSystem) */
	glm::mat4 local = glm::mat4(1.0f);
};

/* "render": {"model": id, "material": id}  or  [{"model": ...}, ...]  ("material" defaults to the model's) */
struct RenderComponent {
	std::vector<RenderPart> parts;
};

/* "collider": {}  or  {"shape": "mesh"|"box"|"hull"|"parts"|"hull_parts"}  or  {"model": id}
 * A static collider.
 *  - "shape": built from the entity's first render model (see ColliderShape.hpp); {} is the same as "mesh".
 *  - "model": the triangles of another model, unchanged (a hand-made collision mesh, also without "render").
 *    An entity without "render" and without transform keys is placed with the model's GLTF node transform.
 * "shape" and "model" are exclusive: a separate collision model is always used as a triangle mesh. */
struct ColliderComponent {
	int model = -1;
	ColliderShape shape = ColliderShape::Mesh;
};

/* "light": {"color": [r,g,b], "intensity": cd, "offset": [x,y,z], "flicker": bool, "nightAuto": bool}
 * A point light at the entity position + offset, lit while the entity is active: luminous intensity in candela,
 * color as a linear chromaticity (normalized to luminance 1 at load).
 * nightAuto: switched on/off automatically when the night starts/ends. */
struct LightComponent {
	glm::vec3 color = glm::vec3(1.0f);		// luminance 1
	float intensity = 1.0f;					// candela
	glm::vec3 offset = glm::vec3(0.0f);
	bool flicker = false;
	bool nightAuto = false;
	int index = -1;			// index in the point light arrays of the shaders (assigned by the LightSystem)
};

/* "interactable": {"label": text, "action": name, "targets": [ids], "offset": [x,y,z], "radius": r}
 * The player can use it when closer than radius to the entity position + offset; the action
 * (see InteractionSystem) is applied to the targets (default: the entity itself). */
struct InteractableComponent {
	std::string label;
	std::string action = "toggle";
	glm::vec3 offset = glm::vec3(0.0f);
	float radius = 3.2f;
	std::vector<Entity> targets;
};

/* "rotator": {"axis": [x,y,z], "speed": degrees per second}  -- spins around its local axis while active */
struct RotatorComponent {
	glm::vec3 axis = glm::vec3(0.0f, 1.0f, 0.0f);
	float speed = 30.0f;
};

/* "animation": {"clip": name, "mode": "toggle" | "loop", "speed": factor}
 * Plays an animation clip of the glTF file the entity's models come from (see AnimationSystem): the
 * render parts follow their glTF nodes; skinned parts (VDchar models) follow their skeleton.
 *  "toggle"  plays forward to the end while the entity is active, backward to the start while inactive
 *            (a chest opened and closed with an interactable's toggle action)
 *  "loop"    loops while the entity is active, pauses while inactive (a bellows pumping)
 * "clip" defaults to the first clip of the file. */
struct AnimationComponent {
	enum class Mode { Toggle, Loop };
	std::string clip;
	Mode mode = Mode::Toggle;
	float speed = 1.0f;
	float time = 0.0f;					// current time in the clip (s)
	std::shared_ptr<AnimationRig> rig;	// built by the AnimationSystem
};

/* "character": {"name", "animations": [asset ids], "segments": [[start, end], ...], "states": [names],
 *               "baseTrack": GLTF animation name, "dialogues": [text]}
 * Segment i plays animation i between the two keyframes; state i is its name. */
struct CharacterComponent {
	std::string name;
	std::vector<std::string> animations;
	std::vector<glm::ivec2> segments;
	std::vector<std::string> states;
	std::string baseTrack;
	std::vector<std::string> dialogues;
	std::shared_ptr<Character> character;	// created by the CharacterSystem
};

/* "player": {}  -- the entity controlled by the user (its transform is the spawn point) */
struct PlayerComponent {
};

/** Registers the loaders of all the components above */
void registerStandardComponents(ComponentRegistry &registry, const AssetLibrary &assets);
