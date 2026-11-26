# Extending the demo

How to add new things to the village, from the cheapest change (JSON only) to the most involved (a new rendering technique). The architecture is described in [code-walkthrough/02](code-walkthrough/02-scene-description.md) (the data), [06](code-walkthrough/06-scene-renderer.md) (assets, world, renderer) and [07](code-walkthrough/07-application.md) (techniques, systems).

The rule behind every recipe: **`scene.json` says what exists, the code says how each kind of thing behaves.** The two meet through names looked up in registries:

| Name in `scene.json` | Registry | Where it is filled |
|---|---|---|
| `"technique"` of a material | `TechniqueLibrary` | `TechniqueLibrary::init` |
| A component key of an entity (`"light"`, `"rotator"`...) | `ComponentRegistry` | `registerStandardComponents` (`Components.cpp`) |
| `"action"` of an `interactable` | `InteractionSystem` actions | `InteractionSystem` constructor, or `registerAction` |
| `"VD"` of a model | `TechniqueLibrary::vertexFormat` | `TechniqueLibrary::init` |

A misspelled name is a load error naming the entity, material or model at fault.

**Build notes:**
- `scene.json` is re-copied to the build folder automatically on `make`.
- **New `.cpp` files and new shader files need `cmake ..` to be re-run**: the source and shader lists are globs, evaluated only when CMake configures.
- New textures or models need it too, since `assets/textures` and `assets/models` are copied at configure time.

---

## 1. Placing more of what already exists (JSON only)

Add a line to `entities`. Every entity needs a unique `id`.

**A barrel:**
```json
{"id": "my_barrel", "translate": [12.0, 4.1, -3.0], "eulerAngles": [0, 45, 0],
 "render": {"model": "pf_barrel_fish_01-00"}, "collider": {}}
```
The model's default material is used; add `"material": "..."` to the render part to override it. Without `collider` the player walks through it.

**A torch that can be switched on and off** (light + interaction on the same entity):
```json
{"id": "my_torch", "translate": [10.0, 5.0, 2.0], "active": false,
 "render": {"model": "prop_torch_01-00"},
 "light": {"color": [1, 0.45, 0.13], "intensity": 60, "offset": [0.0, 0.36, 0.0], "flicker": true, "nightAuto": true},
 "interactable": {"label": "torch", "action": "toggle"}}
```
- `intensity` is in candela and `color` a chromaticity (see [scene-reference.md](scene-reference.md), section 2.3, for the units and typical values).
- The flame (technique `Torches`) burns only while this light is on (off: the cold, charred head, `coldAlbedo`), and any emissive part with `emissiveFollowsLight` on the same entity glows only while it is on.
- There can be at most `MAX_POINT_LIGHTS` (64) lights in total. To raise the limit, change it in **both** `FrameData.hpp` and `lib/common.glsl`.

**A lever that controls something else:** an interactable with `targets`. Pressing Z toggles the `active` flag of the targets, so it starts/stops their rotators and switches their lights:
```json
{"id": "lever_01", "translate": [8.0, 4.0, 0.0],
 "render": {"model": "..."},
 "interactable": {"label": "lever", "action": "toggle", "targets": ["my_torch", "crane_wheel_a"], "radius": 2.5}}
```

**Something that spins:** add `"rotator": {"axis": [0, 1, 0], "speed": 45}` and `"active": true`. Moving objects are drawn as dynamic objects (section 6.4), so many of them cost more than static ones.

**An invisible wall:** an entity with only a `collider` and a `"model"` inside it.

**A new NPC:** copy an existing character entity and change `id`, `translate`, `name` and `dialogues`. Its `render` must use a skinned material (`CharPBR`), and the `animations` / `segments` / `states` lists must have the same length.

## 2. A new material (JSON only)

Add a line to `materials`, then reference it from a model (`"material"`, the default) or from an entity's render part:
```json
{"id": "Props:barrel_dark", "technique": "Props",
 "textures": {"albedo": "prop_barrel_01_a", "normal": "prop_barrel_01_n", "specGloss": "prop_barrel_01_sg", "ao": "prop_barrel_01_o"},
 "params": {"diffuseFactor": [0.5, 0.45, 0.4], "glossinessFactor": 0.3}}
```
- The slot and parameter names are defined by the technique: the table in [02 §2.4](code-walkthrough/02-scene-description.md) lists them, and `TechniqueLibrary::init` is the source of truth.
- Slots left empty use a built-in texture: `@flatNormal` for normal maps, `@white` for AO slots, `@black` otherwise (see the scene description, section 2.3). Parameters left out use the technique's defaults.
- New textures go into the `textures` section: format `C` for colors (sRGB), `D` for data (normal maps, masks), `H` for HDR images (Radiance `.hdr`, loaded as half floats: the skies).

Materials that differ only in parameters share descriptor sets and draw calls: they cost nothing extra.

## 3. A new interaction action (a few lines of C++)

The `toggle` action covers anything that is "on/off". For a different behaviour, register a new action. Example: a door that swings open by 90° around its vertical axis.

In `main.cpp`, `localInit()`, after the World is loaded:
```cpp
interactions.registerAction("swing", [](World &w, Entity source, InteractableComponent &ic) {
    for (Entity t : ic.targets) {
        float angle = w.active(t) ? -90.0f : 90.0f;          // the active flag remembers "open"
        w.setTransform(t, glm::rotate(w.transform(t), glm::radians(angle), glm::vec3(0, 1, 0)));
        w.setActive(t, !w.active(t));
    }
});
```
and in `scene.json`: `"interactable": {"label": "door", "action": "swing", "targets": ["door_01"]}`.

What happens automatically:
- `setTransform` marks the entity dirty, so `RenderSystem::sync` moves its meshes.
- The first move makes the objects dynamic, so the static shadow cache is rebuilt without them.

What does **not** happen: the **collider does not move**. Static colliders are created once (`PhysicsSystem::init`). A moving collider would need a kinematic Bullet body updated from the entity's transform: a new system, see 4.

The action receives the World, so it can read or change any component: start a character's dialogue, switch lights, spawn nothing (entities are created at load only), and so on.

## 4. A new component and its system

Example: a `bob` component that moves an entity up and down (a floating sign, a boat on the water).

**1. The struct**, in `include/scene/Components.hpp` (and add a row to the table in its header comment):
```cpp
struct BobComponent {
	float amplitude = 0.1f;		// units
	float frequency = 0.5f;		// Hz
	glm::mat4 base{1.0f};		// rest transform, captured at load
};
```

**2. The loader**, in `registerStandardComponents` (`src/scene/Components.cpp`). It validates the JSON, fills the struct and adds it to the entity; returning `false` makes loading fail with the entity's id:
```cpp
registry.add("bob", [](World &w, Entity e, const json &j) {
	if (!onlyKeys(j, {"amplitude", "frequency"}, "bob")) return false;	// rejects misspelled keys
	BobComponent bc;
	bc.amplitude = j.value("amplitude", bc.amplitude);
	bc.frequency = j.value("frequency", bc.frequency);
	if (bc.frequency <= 0.0f) { std::cout << "  bob: frequency must be positive\n"; return false; }
	bc.base = w.transform(e);		// all entities and transforms exist before components are loaded
	w.add(e, bc);
	return true;
});
```

**3. The system**, `include/systems/BobSystem.hpp` + `src/systems/BobSystem.cpp` (then re-run `cmake ..`):
```cpp
namespace BobSystem {
	void update(World &world, float time) {
		world.each<BobComponent>([&](Entity e, BobComponent &bc) {
			if (!world.active(e)) return;
			float dy = bc.amplitude * std::sin(2.0f * glm::pi<float>() * bc.frequency * time);
			world.setTransform(e, glm::translate(glm::mat4(1.0f), glm::vec3(0, dy, 0)) * bc.base);
		});
	}
}
```

**4. The call**, in `main.cpp`, in `GameLogic()` next to `RotatorSystem::update`. It must come **before** `RenderSystem::sync`, which pushes the moved transforms to the Renderer.

**5. The data**: `"bob": {"amplitude": 0.05, "frequency": 0.3}` on any entity.

Guidelines:
- Keep components **plain data**: behaviour belongs in systems.
- **Systems talk through the World**: the `active` flag, transforms (with their dirty flag), and reading other components with `world.get<T>(e)`. That is how the interaction, light and rotator systems cooperate without knowing each other.
- A system that needs **load-time setup** (like `LightSystem::init` assigning indices) gets an `init` called in `localInit`, at the right place in the creation order.
- Components that reference **other entities** store `Entity` values, resolved from ids in the loader (see `interactable`'s `targets`).

## 5. A new rendering technique

Example: a `Glass` technique for windows, blended, with an albedo and a normal map and a tint parameter.

**1. Shaders** in the `shaders/` folder of their role, named as in [shaders/README.md](../shaders/README.md) (here `surface/glass.frag`; picked up by the next build). Add the new pipeline to the table of that README:
- **Vertex shader:** reuse one if possible: `surface/rigid.vert` works for any `VDtan` mesh, `surface/skinned.vert` for any `VDchar` mesh, and both pass the surface interface of `lib/surface.glsl` (world position, normal, UV, tangent, light-space position, and `matF0`/`matF1` = the material's `p[0]`/`p[1]`). A new one that moves vertices differently should still compute world-space data and call `emitSurface()`, so it works with every surface fragment shader:
  ```glsl
  #define SURFACE_VERTEX
  #include "../lib/common.glsl"
  #include "../lib/surface.glsl"
  ObjectData obj = objects[OBJECT_INDEX];
  emitSurface(obj, worldPos, worldNormal, worldTangent, inTangent.w, inUV);
  ```
- **Fragment shader:** include `lib/common.glsl` (set 0) and `lib/surface.glsl` (the inputs); for lighting, `lib/lighting.glsl` gives the shadow lookup, normal mapping, the BRDF terms and `directLighting()`, which only needs a `brdfCos()` (section 8.5 of the walkthrough). Set 1 holds this technique's images, in the order of its pass's image list:
  ```glsl
  layout(set = 1, binding = 0) uniform sampler2D albedoMap;
  layout(set = 1, binding = 1) uniform sampler2D normalMap;
  ```

**2. In `TechniqueLibrary::init`** (nothing to add to the header):
```cpp
DescriptorSetLayout *DSLmatGlass = addLayout({
    {.binding = 0, .type = TEX, .flags = FS},        // albedo
    {.binding = 1, .type = TEX, .flags = FS}         // normal
});
Pipeline *Pglass = addPipeline(PASS_MAIN, VDtan, "shaders/surface/rigid.vert.spv", "shaders/surface/glass.frag.spv", {DSLglobal, DSLmatGlass});
Pglass->setTransparency(true);

TechniqueDef &T = add("Glass", RenderQueue::Transparent, VDtan);
T.textureSlots = {"albedo", "normal"};
T.params = {{"tint", 0, 3, {1.0f, 1.0f, 1.0f}}, {"opacity", 3, 1, {0.4f}}};   // p[0].rgb, p[0].a
T.passes[PASS_MAIN] = {Pglass, {"albedo", "normal"}};
// no PASS_SHADOW pipeline: glass casts no shadow. To cast one, reuse {PshadowMap, {"albedo"}}.
```
The helpers register the layout and the pipeline in the library's containers, so they are created for the right render pass and destroyed with the others automatically. Register the technique **before** the final loop that sets `slotDefaults`.

Choices to make:
- **Queue.** `Opaque` (drawn first, batched), `Sky` (after the opaque objects), or `Transparent` (drawn last, one draw per object, sorted back to front).
- **Parameters.** Pack them in the 16 floats of `MaterialData` (`offset` 0–15, `p[offset/4][offset%4]`). With the surface interface, only `p[0]` and `p[1]` reach the fragment shader.
- **Images per pass.** Slot names, plus `@shadowMap` to receive shadows (declare it `sampler2DShadow`) and `@blank` for the built-in `@black`.
- **Flags.** `skinned` for `VDchar` meshes animated by a `character` (they get a joints slice); `cullable = false` if the bounding sphere is unreliable; `cullMargin` if the vertex shader moves vertices (like the grass wind).

**3. Use it:** a material with `"technique": "Glass"`, and entities whose models use `VDtan`.

The Renderer needs no change: it batches by technique, builds texture sets from the pass's image list, and sizes the descriptor pool from them.

**A new vertex format** (only if no existing one fits):
1. Add a struct in `FrameData.hpp`.
2. Add a `VertexDescriptor` in `TechniqueLibrary`, initialized in `init` and cleaned up in `destroy`.
3. Add its name to `vertexFormat()`.

The Renderer creates one mesh pool per vertex format automatically.

## 6. Limits to know

| Limit | Where | To raise it |
|---|---|---|
| 20 point lights | `MAX_POINT_LIGHTS` | Both `FrameData.hpp` and `lib/common.glsl`; beyond ~100, a clustered or tiled light list (see the roadmap) |
| 100 joints per skinned object | `MAX_JOINTS` | `FrameData.hpp` |
| 16 floats of parameters per material | `GPUMaterial` / `MaterialData` | Both structs, keeping them byte-identical |
| Entities created only at load | `World::load` | A `World::create` at run time works for data; the Renderer would also need objects added after `build()` |
| Static colliders only | `PhysicsSystem` | A kinematic-body system for moving colliders |
| One shadow-casting light (the sun) | `ShadowRenderer` | Point-light shadows are on the roadmap |
