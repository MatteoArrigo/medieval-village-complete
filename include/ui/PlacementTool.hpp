#pragma once

#include <map>
#include <string>
#include <vector>
#include "scene/World.hpp"
#include "scene/Components.hpp"

class Renderer;
class PhysicsWorld;
class ViewControls;
class DebugLines;
class AssetLibrary;

/**
 * Placement tool (Dear ImGui window): moves the entities of the scene live and writes the result back into the
 * scene file, instead of editing coordinates in scene.json and restarting.
 *
 *  Select   right-click on an object in the scene (the nearest triangle under the mouse: small objects too, also
 *           in front of or inside bigger ones), "Nearest to the player", or the id filter + list.
 *           The selection is a GROUP: the entities of the same object (same id without the "-NN" mesh-part number,
 *           e.g. build_bighouse_01-00.00#1 and build_bighouse_01-01.00#1) with exactly the same transform.
 *           Entities placed by their glTF node (no transform keys in scene.json: many village meshes were exported
 *           already in world coordinates, with an identity transform) are edited around their own center:
 *           the position is that center, rotation and scale are relative to the selection (0 degrees, 1).
 *  Edit     position, rotation (degrees, the Y-X-Z Euler angles of scene.json's "eulerAngles") and scale, with a
 *           live preview; "Snap to ground" drops it on whatever is below (terrain or another collider); "Revert".
 *  Save     "Copy as JSON" puts the transform keys on the clipboard; "Save edits to scene" rewrites, in the scene
 *           files, the line of every entity edited in this session (translate / eulerAngles / scale; the other keys
 *           of the line are kept). It writes both the source scene (../assets/scene.json from the build folder, or
 *           CG_SCENE_SOURCE) and the build's copy, and scene.local.json for the entities that are there.
 *
 *  Material factors of the selection (every parameter of its materials' technique): edited in the window, loaded on
 *           the GPU with "Show" (all the entities sharing the material change), restored with "Reset". "Save edits
 *           to scene" also writes the "params" of the edited materials in the "materials" section of the scene files.
 *
 * Limits: colliders are built at start-up (the physics keeps the old position until a restart); entities whose
 * transform comes from their GLTF node (no transform keys) get explicit keys when saved.
 */
class PlacementTool {
public:
	struct Context {
		World *world;
		Renderer *renderer;
		PhysicsWorld *physics;
		ViewControls *view;
		const AssetLibrary *assets;		// meshes for the exact (triangle) picking
	};
	void init(const Context &context) { ctx = context; }

	/** Builds the window of this frame (between ImGuiLayer::beginFrame and endFrame); handles right-click picking */
	void draw();
	/** Marks the selection in the debug lines (between DebugLines::clear and upload) */
	void drawMarker(DebugLines &lines) const;

	bool visible = false;

private:
	struct Edit {
		glm::mat4 original;		// transform at start-up (for "Revert")
	};
	struct MaterialEdit {
		glm::vec4 original[4];	// parameters at start-up (for "Reset")
		bool shown = true;		// the GPU table holds the current values
	};
	Context ctx{};
	std::vector<Entity> group;					// current selection
	glm::vec3 position{0.0f}, euler{0.0f}, scale{1.0f};	// edited values of the group (degrees for euler)
	bool relative = false;						// node-placed selection: values relative to its state at selection
	glm::vec3 pivot0{0.0f};						//   its center at selection
	glm::mat4 select0{1.0f};					//   its transform at selection
	std::map<Entity, Edit> edited;				// every entity changed in this session
	std::vector<int> groupMaterials;			// materials (indices) of the selection's render parts
	std::map<int, int> materialUsers;			// render parts using each material (an edit changes all of them)
	std::map<int, MaterialEdit> materialEdits;	// every material changed in this session
	char filter[64] = "";
	std::string status;

	void select(Entity e);
	glm::vec3 center() const;					// center of the group's bounding spheres
	void drawMaterials();						// the factors of the selection's materials: edit, "Show" (GPU), "Reset"
	void apply();								// writes position / euler / scale into the group's transforms
	Entity pick(float mouseX, float mouseY) const;
	/** Distance along the ray (origin, unit dir) of the nearest triangle of a render part; < 0 if missed */
	float rayMesh(const RenderPart &part, const glm::vec3 &origin, const glm::vec3 &dir) const;
	Entity nearestToPlayer() const;
	void snapToGround();
	std::string transformJson() const;
	/** Writes the edited entities into the scene files; returns false on write errors.
	 *  entities / materials: how many edited ones were found, files: how many files were changed */
	bool saveToScene(int &entities, int &materials, int &files);
};
