# `scene.json` reference: entities and components

This is the exact syntax accepted for the `entities` section of `assets/scene.json`. It covers what each key sets, its defaults, and the rules checked at load time. It describes the loaders in `src/scene/World.cpp` and `src/scene/Components.cpp` and the systems that use the components (`src/systems/`).

**`scene.local.json`.** If `assets/scene.local.json` exists, its sections are appended to `scene.json`'s at start-up. It holds the assets whose license does not allow publishing them (git-ignored, with `assets/models/local/`); a fresh clone runs without them. Both files are written by `script/assets/place.py` (the entries whose id starts with `sc_`).

The `environments` section is in section 2b. The other sections (`assetfiles`, `textures`, `materials`, `models`) are described in [the scene description walkthrough](code-walkthrough/02-scene-description.md), sections 2.2–2.5. How to add a new component type is in [extending.md](extending.md), section 4.

**Conventions used below**
- `vec3` is a JSON array of exactly 3 numbers, e.g. `[0.0, 1.5, 0.0]`.
- *Required* fields must be present. Every other field is optional and takes the default shown.
- **Errors** listed for a field stop loading: the application prints the message and exits at start-up.
- **Unknown keys are errors.** Every component must be a JSON object that uses only the keys listed in its table. A misspelled key (`"radus"` instead of `"radius"`) stops loading with `<component>: unknown key "radus" (allowed: …)`, instead of being silently ignored.
- Values of the wrong JSON type (for example a string where a number is expected, or a `vec3` with fewer than 3 elements) are **not** reported with a clear message. The JSON library throws an exception and the program stops.

---

## 1. Entity

```json
{"id": "prop_torch_01-00.00",
 "translate": [-13.47, 5.71, -10.46], "eulerAngles": [-26.4, 76.8, -3.0],
 "active": false,
 "render": {"model": "prop_torch_01-00"},
 "light": {"color": [3.5, 1.4, 0.35], "flicker": true, "nightAuto": true},
 "interactable": {"label": "torch"}}
```

An entity is a JSON object. Seven keys are **reserved** (below). **Every other key is a component** and must be one of the component keys in section 2.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `id` | string | *required* | Unique name of the entity. Other entities refer to it by this name (e.g. `interactable.targets`). **Error** if two entities have the same id. |
| `active` | bool | `true` | Generic on/off state, interpreted by the components: a `light` is lit only while active, a `rotator` spins only while active. The `toggle` interaction flips it. `render`, `collider`, `interactable` and `character` ignore it. |
| `transform` | 16 numbers | — | Full 4×4 world matrix, **row-major**. When present, the four keys below are ignored. |
| `translate` | vec3 | `[0,0,0]` | Position. |
| `eulerAngles` | vec3 | `[0,0,0]` | Rotation in **degrees**, `[x, y, z]`. The matrix is `R = Ry · Rx · Rz`, so a vector is rotated around Z first, then X, then Y. |
| `quaternion` | 4 numbers | — | Rotation as `[w, x, y, z]`. Used only if `eulerAngles` is absent. |
| `scale` | vec3 | `[1,1,1]` | Scale per axis (there is no single-number form). |

**World transform** = `T(translate) · R · S(scale)`, or `transform` if given.

**No transform keys at all:** if the entity has a `render` component, its transform is taken from the **GLTF node of its first render part's model**. This is useful when a mesh was exported already placed through its node (the water is an example). Otherwise it is the identity.

**Debug entities:** the entities whose id starts with `debug_material_` (the material test spheres) are kept 100 m underground unless the debug panel's *material test spheres* (capture setting `materialTest`) is on, so that they appear in no other image.

**Loading order:** all entities are created (ids, transforms, `active`) before any component is read. So a component may refer to entities that appear **later** in the file.

**Errors:** `Entity '…': unknown component '…'` for an unknown key. `Entity '…': invalid component '…'` when a component's loader rejects it (the reason is printed just before).

---

## 2. Components

| Key | Processed by | Purpose |
|---|---|---|
| [`render`](#21-render) | `RenderSystem`, `Renderer` | draw meshes |
| [`collider`](#22-collider) | `PhysicsSystem` | static collision geometry |
| [`light`](#23-light) | `LightSystem` | point light |
| [`interactable`](#24-interactable) | `InteractionSystem` | something the player can use with **Z** |
| [`rotator`](#25-rotator) | `RotatorSystem` | continuous rotation |
| [`animation`](#25b-animation) | `AnimationSystem` | plays a glTF animation clip of the entity's models |
| [`character`](#26-character) | `CharacterSystem` | animated character, states, dialogues |
| [`player`](#27-player) | `PlayerSystem` | the entity controlled by the user |

An entity can combine any of them, at most one of each.

### 2.1 `render`

Draws one or more meshes with the entity's transform.

```json
"render": {"model": "prop_torch_01-00"}
"render": {"model": "terrain_far_01-00", "material": "Terrain:terrain_01_m#2"}
"render": [{"model": "mesh_a"}, {"model": "mesh_b", "material": "some_material"}]
```

(The first two are from the current scene. The list form is illustrative: no entity uses it today.)

The value is either **one part** (an object) or **a list of parts**. Each part is:

| Field | Type | Default | Meaning |
|---|---|---|---|
| `model` | string | *required* | Id of a model in the `models` section. **Errors:** `render: missing "model"`, `render: unknown model …`. |
| `material` | string | the model's `material` | Id of a material in the `materials` section. **Errors:** `render: unknown material …`; `render: model … has no default material, and none is given` if neither the part nor the model specifies one. |
| `translate`, `eulerAngles`, `scale` | | identity | Placement of the part **inside the entity** (same syntax as the entity's keys): e.g. several flames around one light, so that they all share it. Parts of an `animation` entity follow their glTF node instead. |

- Every part becomes one render object. Objects that share the same mesh and material are drawn together with instancing.
- The material's **technique** decides how the mesh is drawn (shaders, shadow casting, transparency). The model's vertex format must match the technique's, otherwise the Renderer stops with an error naming both.
- If the entity also has a `light`, every part receives that light's index. This is how the torch flame shader reads the color of its own light.
- When the entity's transform changes (a `rotator`, the player), its meshes follow automatically.

### 2.2 `collider`

A **static** collider for the player's physics.

```json
"collider": {"shape": "parts"}
"collider": {"model": "collider_boardwalk_2"}
"collider": {}
```

| Field | Type | Default | Meaning |
|---|---|---|---|
| `shape` | string | `"mesh"` | How the collider is built from the entity's **first** render part (see the table below). **Error:** `collider: unknown shape …`. |
| `model` | string | none | A separate collision model, always used as a triangle mesh (a hand-made collider exported from Blender). **Errors:** `collider: unknown model …`. |

- `shape` and `model` are **exclusive** (**error:** `collider: "shape" and "model" are exclusive`): a separate model is always used as it is, so it never needs a shape. `{}` is the same as `{"shape": "mesh"}`.
- `Collider of '…' has no model` if there is no `model` and no `render`.
- With a `model` and no `render`, the collider is **invisible**: physics-only geometry such as an invisible wall. If such an entity has no transform keys, it is placed with the transform of the model's GLTF node, like a rendered entity (section 2.1). Objects exported from Blender without applying their transforms are therefore placed correctly, including negative (mirroring) scales.
- An entity without colliders simply has no `collider` key (swords, torches, vegetation, ...).
- Colliders are created once at start-up. Moving the entity afterwards does not move its collider.

| `shape` | Built from the model | Used for |
|---|---|---|
| `mesh` | The actual triangles, unchanged. | Walkable surfaces: terrain, plank walkways. |
| `box` | One box around the whole model, on its local axes. | Simple solid blocks (not used at the moment). |
| `hull` | One convex hull around the whole model, simplified to a few dozen vertices. | Single round or solid objects: boulders, menhirs, pillars, barrels, log piles, boats. |
| `parts` | One tight box around each separate **piece** of the model (each plank, log, pole), in one compound shape. | Buildings, palisade, fences, sheds, scaffolds, cranes: the collider follows walls, gaps and openings. |
| `hull_parts` | One simplified convex hull around each separate piece. | Groups of separate round objects: groups of barrels and buckets. |

A **piece** is a group of triangles connected by shared vertices. The models of this village are built from separate planks and poles, so they split naturally. In `parts` and `hull_parts`, pieces smaller than 10 cm are ignored, and boxes are at least 4 cm thick. All the instances of a model with the same shape and scale share one Bullet shape.

### 2.3 `light`

A point light, lit while the entity is `active`.

```json
"light": {"color": [1, 0.45, 0.13], "intensity": 60, "offset": [0.179, 0.393, -0.129], "flicker": true, "nightAuto": true}
```

| Field | Type | Default | Meaning |
|---|---|---|---|
| `color` | vec3 | `[1,1,1]` | Linear Rec. 709 chromaticity: normalized to luminance 1 at load (only the ratios matter). A flame is `[1, 0.45, 0.13]` (~1900 K), an oil lamp `[1, 0.53, 0.2]` (~2200 K). **Error:** a color with no luminance. |
| `intensity` | number | `1` | Luminous intensity in **candela**. The scene's values are flame luminance (~5000 nits) times the visible flame area: wall torch 60, yard torch 150, lantern 10, cooking fire and hearth 1000, bonfire 3000. |
| `offset` | vec3 | `[0,0,0]` | Light position = entity position + `offset`, in **world** axes: the offset is not rotated or scaled with the entity. |
| `flicker` | bool | `false` | Slow flicker, relative to the intensity: × `(1 + 0.06·sin(1.5t + i))`, and the green channel × `(1 + 0.05·cos(0.8t + i))`, where *i* is the light's index, so each light has a different phase. |
| `nightAuto` | bool | `false` | The entity is set **active** when night starts and **inactive** when day starts. In between, the player can still toggle it. |

- At most **64** lights in the whole scene (`MAX_POINT_LIGHTS` in `render/FrameData.hpp` and `shaders/lib/common.glsl`). Every lit fragment loops over all the active lights: at night, with ~40 lights on, the main pass costs about 1.8 ms more. **Error:** `too many point lights`.
- An inactive light is sent to the shaders as black, and they skip it.
- The light's position is updated every frame, so a light on a moving entity follows it.
- The meshes of the light's entity receive its index: a torch's flame (technique `Torches`) and a lantern's glass (`emissiveFollowsLight`) glow only while the light is on; off, the torch's head is drawn cold and charred (`coldAlbedo`).

### 2.4 `interactable`

Something the player can use. When the player is within `radius` of it, the screen shows *Press Z to interact with* `label`, and **Z** runs its `action`.

```json
"interactable": {"label": "torch"}
"interactable": {"label": "wheel", "action": "toggle", "targets": ["build_crane_01_wheel-00.00", "build_crane_01_wheel-01.00"]}
```

| Field | Type | Default | Meaning |
|---|---|---|---|
| `label` | string | the entity's `id` | Name shown in the on-screen prompt. |
| `action` | string | `"toggle"` | Name of an action registered in the `InteractionSystem`. Built in: **`toggle`**, which flips the `active` flag of every target. New actions are registered in C++ ([extending.md](extending.md), section 3). An unknown name is **not** checked at load time: pressing Z only prints `unknown action`. |
| `targets` | list of entity ids | `[` this entity `]` | Entities the action applies to. They may be defined anywhere in the file. **Error:** `interactable: unknown target …`. |
| `offset` | vec3 | `[0,0,0]` | Interaction point = entity position + `offset`, in world axes. |
| `radius` | number | `3.2` | Maximum distance between the player and the interaction point. |

- If several interactables are in range, the **nearest** one is used.
- The entity holding the `interactable` doesn't need anything else. The crane's lever is an entity `crane_wheel.NN` with only a transform and this component, placed at the wheel's hub; its targets are the two wheel entities.
- An interactable works whether or not its own entity is active.

### 2.5 `rotator`

Spins the entity while it is `active`.

```json
"rotator": {"axis": [0, 0, 1], "speed": 30.0}
```

| Field | Type | Default | Meaning |
|---|---|---|---|
| `axis` | vec3 | `[0,1,0]` | Rotation axis in the entity's **local** frame: the entity turns around its own axis wherever it is placed. |
| `speed` | number | `30` | Degrees per second. A negative value reverses the direction. |

The rotation accumulates in the entity's transform. A `collider` on the same entity does **not** rotate with it (2.2).

### 2.5b `animation`

Plays an animation clip of the glTF file the entity's models come from (a chest opening, a bellows pumping).

```json
"animation": {"mode": "toggle"}
"animation": {"clip": "Take 01", "mode": "loop", "speed": 1.0}
```

| Field | Type | Default | Meaning |
|---|---|---|---|
| `clip` | string | the file's first clip | Name of the glTF animation. **Error:** `animation of …: no clip …`. |
| `mode` | string | `"toggle"` | `"toggle"`: plays forward to the end while the entity is `active`, backward to the start while inactive (a chest opened and closed by an `interactable` with the default `toggle` action). `"loop"`: loops while active, pauses while inactive. **Error:** `animation: unknown mode …`. |
| `speed` | number | `1` | Playback speed factor. |

- Every render part must be a model with a `node` (the glTF mesh node it was exported from): the part follows that node, animated with all its ancestors. **Rigid** parts move as a whole; **skinned** parts (a `VDchar` model with a skinned material: `CharPBR`, or `CharPBRTwoSided` for cut-out cards seen from both sides, such as hair) follow their glTF skin. Parts whose model has no node stay at the entity.
- The entity's `collider` is built from its first render part at the clip's start pose; colliders never move.
- A part becomes a dynamic object for the Renderer (out of the cached static shadows) only when it first moves.
- Models of animated assets are produced by the import pipeline (`script/assets`, `"mode": "animated"`).

### 2.6 `character`

A skinned character with animation states and, for NPCs, dialogues.

```json
"character": {"name": "Happy Guard",
              "animations": ["guard", "guard_salute"],
              "segments": [[0, 61], [0, 86]],
              "states": ["Idle", "Salute"],
              "baseTrack": "Armature|mixamo.com|Layer0",
              "dialogues": ["Greetings Sir, welcome back to our village!", "All clear, sir!"]}
```

| Field | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | the entity's `id` | Name shown in the *Press E to talk with …* prompt and in messages. |
| `animations` | list of strings | `[]` | One **asset file id** per animation clip (the `assetfiles` section). **Error:** `animation asset … not found`. |
| `segments` | list of `[start, end]` | `[]` | For each clip, the keyframe range to play. Each entry must be exactly 2 integers (otherwise the component is invalid). |
| `states` | list of strings | `[]` | One state name per clip: state *i* plays clip *i*. |
| `baseTrack` | string | `""` | Name of the animation track inside the GLTF files (Mixamo exports use `"Armature\|mixamo.com\|Layer0"`). |
| `dialogues` | list of strings | placeholder lines | Lines shown one per press of **E**, wrapped at 25 characters. With none, generic placeholder lines are used. |

**Rule:** `animations`, `segments` and `states` must have the **same length**. **Error:** `character: animations, segments and states must have the same length`.

**Behaviour of an NPC:**
- It starts in the state named **`"Idle"`**. Only a character currently in `"Idle"` can be talked to, within 5 units of the player.
- Pressing **E** near it switches it to **`states[1]`** (its "reaction", e.g. waving) and shows the first dialogue line. Further presses show the next lines; the last one stays on screen.
- When the player walks more than 5 units away, it goes back to `"Idle"` and the dialogue closes.
- So an NPC that can be talked to needs a state called `"Idle"` **and at least two states**.
- The distance is measured from the entity's position at load time, since NPCs don't move.

**Rendering:** the entity normally also has a `render` component whose material uses a skinned technique (e.g. `CharPBR`). Without `render`, the character is animated but not drawn, and its skeleton isn't computed. The meshes are converted from the Mixamo convention (centimeters, Z up) to the scene's.

### 2.7 `player`

Marks the entity controlled by the user.

```json
"player": {}
```

It has **no fields**: write `{}`. Any key is an error (`player: unknown key …`).

**Rules**, checked at start-up by `PlayerSystem::init`:
- **Exactly one** entity in the scene has `player`. **Errors:** `no entity has the "player" component`; `entity … also has the "player" component (first: …)`.
- That entity must also have a `character` component. **Error:** `the player entity … has no "character" component`.

**Behaviour:**
- The entity's transform at load time is the **spawn point** of the physics capsule and of the camera.
- From then on, the entity's transform follows the physics capsule, facing the movement direction.
- The player's animations are chosen by **position in the list**, not by state name: clip 0 = walking, 1 = idle, 2 = jumping, 3 = running. The player's `character` must therefore list at least these four clips, in this order (the state names are free; the scene uses `Walking`, `BreathingIdle`, `Jumping`, `Running`).
- The player can't be talked to, because none of its states is called `"Idle"`.
- In first-person view its meshes are hidden.

---

## 2b. The `environments` section

The times of day (selected in the debug panel, key 0, and by the capture shots' `"sun"` index, in this order). Each one is an HDR sky map, a sun derived from it, the sky's diffuse light and a default exposure. At start-up every map is **measured** (`measureSky`, `src/render/SkyMeasure.cpp`): its sun disc's direction and illuminance, the sky's illuminance on the ground, and its projection on spherical harmonics. The lights are derived from these measurements (`src/scene/Environment.cpp`).

**Units.** The whole scene is in photometric units: illuminance in **lux**, luminance in **nits** (cd/m²), the point lights in **candela**, emission in nits (`emissiveStrength`, the torches' flame `luminance`). The exposure is a camera's **EV100**, applied as a pre-exposure: the shaders compute in these physical units and multiply their result by `1 / (1.2 · 2^EV100)` when they write it (`toTarget` in `shaders/lib/common.glsl`), so that the half-float render target holds values around 1 at any light level.

```json
"environments": [
  {"name": "Day", "sky": "hdr_day", "sun": {"fromSky": true, "azimuth": 10, "illuminance": 100000}, "ev100": 14.5},
  {"name": "Dark night", "sky": "hdr_night2", "skyIlluminance": 0.002, "ev100": 2.0, "night": true}
]
```

| Field | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | `environment N` | Shown in the debug panel. |
| `sky` | texture id | *required* | The HDR sky map (a texture of format `H`, an equirectangular radiance map). Drawn as the sky and reflected by the water. |
| `sun.azimuth` | degrees | `0` | Where the sun is around the vertical axis: the angle of the direction towards it, `atan2(x, z)` (0 = towards +z, 90 = towards +x). Always the entry's: the shots keep their composition. |
| `sun.fromSky` | bool | `false` | The sun's (or the moon's) **elevation and color** are the map's brightest disc's, and the sky is turned around the vertical axis to bring that disc to `azimuth`. |
| `sun.elevation` | degrees | `90` | Above the horizon (without `fromSky`). |
| `sun.color` | vec3 | `[1,1,1]` | Its chromaticity (without `fromSky`), normalized to luminance 1. |
| `sun.illuminance` | lux | `0` | Illuminance on a surface facing the sun. `0`: no sun light. |
| `skyIlluminance` | lux | — | The sky's illuminance on the ground: sets the scale from the map's pixels to nits. **Required**, unless the sun comes from the sky with an illuminance: then the scale makes the map's sun match it, and the sky keeps its measured ratio to it. |
| `ev100` | EV | `0` | The fixed exposure (used when the automatic exposure is off; the debug panel's starting value), as on a light meter: **higher = darker**. Sunny day ~15, sunset ~9, a fire-lit room ~5–7, moonlight ~−1 to −3. Best set to what the automatic exposure targets: the median of its targets over many views of the environment. |
| `autoExposure.range` | [EV, EV] | `ev100` ± 4 | The EV100 the automatic exposure may choose (the camera's, or the eye's, limits: they also keep a night darker than a fully adapted view). |
| `autoExposure.compensation` | EV | `0` | Stops added to the metered exposure, + = brighter (the standard meter calibration places the average at ~0.1, a little under middle grey: +0.5 by day; nights −1 to −1.5 stay darker). |
| `groundAlbedo` | number or vec3 | `0.18` | The albedo of the ground seen by the diffuse sky light: below the horizon the IBL replaces the map's own ground with a uniform radiance `groundAlbedo · (E_sun · sin(elevation) + E_sky) / π`, the light this ground reflects under this environment's sun and sky (debug panel: *synthetic ground* off shows the map's ground). |
| `night` | bool | `false` | The `nightAuto` lights (torches, lanterns) are on. |

The scene's values come from reference light levels: a clear day's sun ~100,000 lux; at sunset the sky ~1000 lux and a clear sky's sun 2° above the horizon ~3000 lux (the sunset map's own sun is hazier); a full moon 0.25 lux; a moonless sky (starlight and airglow) ~0.002 lux.

- The **sky light** of an environment (diffuse image-based lighting) is the map projected on spherical harmonics (SH9, in lux), with the sun's disc replaced by the sky around it when the sun light comes from the map (`fromSky`: the directional light already carries the disc, with its shadow) and the synthetic ground below the horizon: a material of normal `n` reflects `albedo · ao map · E(n) / π`. The load log prints `E(up)` next to the measured `E_sky` as a check. The debug panel's *constant* option uses `E_sky` for every normal instead.
- At most **8** environments (`Environment::MAX`, `MAX_ENVIRONMENTS` in `shaders/lib/common.glsl`): their maps are bound as arrays in the frame's descriptor set. **Errors:** an empty list, more than 8, an unknown or non-HDR `sky`, a missing `skyIlluminance`, unknown keys.

## 2c. The `probes` section

Local reflection probes (`src/render/ReflectionProbes.cpp`): cube maps of the scene itself, rendered at load from fixed points once per environment (the torches are lit at night) and prefiltered like the sky. A surface inside a probe's influence box reflects the probe instead of the sky (at most **4**; the section may be missing: no probes).

```json
"probes": [
  {"name": "yard_feast", "position": [7.0, 7.2, -59.5], "box": [[-23.4, 5.0, -70.0], [38.4, 30.0, -44.75]], "influence": [[-11.0, 5.0, -70.0], [24.0, 20.0, -44.75]], "fade": 2.0}
]
```

| Field | Type | Default | Meaning |
|---|---|---|---|
| `name` | string | `probe N` | For the log and the debug panel. |
| `position` | vec3 | *required* | The capture point: away from objects (it sees what is around it; what stands right next to it hides everything behind). |
| `box` | [min, max] | *required* | The box the surroundings are approximated by, for the **parallax correction**: the walls of the yard, its ground, a ceiling high enough to stand for the sky. The reflected ray is intersected with it, so the reflections of walls and ground sit where they are. |
| `influence` | [min, max], or {`center`, `size`, `rotation`} | `box` | Where surfaces use the probe. Inside `box`. The object form is an oriented box: its center, its size, and its rotation in degrees with the entities' `eulerAngles` convention (around Y, then X, then Z): it fits a rotated object (the shield leaning against the palisade). |
| `exclude` | [entity id] | `[]` | Entities hidden while this probe is captured: the object it stands in (a probe at the center of a bell or a cuirass would otherwise see only its inside). |
| `fade` | metres | `1` | The probe fades out over this distance inside the influence box: blended with the next probes (in list order: put the smaller ones first) and the sky. |

**Errors:** more than 4 probes, unknown keys, a missing `position` or `box`, a position or influence box outside the box, `fade <= 0`.

## 3. Quick checklist

| You want… | Components |
|---|---|
| A static prop | `render` (+ `collider` if the player should bump into it) |
| An invisible wall | `collider` with a `model`, no `render` |
| A lamp the player can switch on and off | `render` + `light` + `interactable` (default `toggle` on itself) |
| A torch that lights up at night | the above, with `"nightAuto": true` and `"active": false` (it is day at start-up) |
| A wheel turned on and off by a lever | wheel: `render` + `rotator` (+ `"active": false`); lever: `interactable` with `"targets": ["wheel"]` |
| A chest that opens with Z | `render` (all its animated parts) + `animation` (`toggle`) + `interactable` + `"active": false` |
| An NPC you can talk to | `render` (skinned material) + `character` with an `"Idle"` state, a second state and `dialogues` |
| The player | `render` + `character` (4 clips: walk, idle, jump, run) + `player`, exactly once |
