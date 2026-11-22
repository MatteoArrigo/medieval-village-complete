# 🏰 Vulkan 3D Medieval Village Simulator

A 3D **Medieval Village Simulator** developed in **C++ with Vulkan**.  
Step into a dynamic medieval world where you can explore, interact with NPCs, and experience advanced rendering and physics.

---

## 🚀 Getting Started

### Prerequisites
- [Vulkan SDK](https://vulkan.lunarg.com/sdk/home)
- CMake
- A C++20 compatible compiler

### Build Instructions

The following commands will clone the project repository and download all required submodules. You will then be able to build the project using CMake.
```
git clone https://github.com/MatteoArrigo/Polimi-CG-Project.git
git submodule update
mkdir build && cd build
cmake ..
make
```

## 📚 Documentation

The whole scene (models, textures, materials, and every object placed in the village) is described in [`assets/scene.json`](assets/scene.json): the code defines *how* things behave, the file defines *what* exists and where.

- **[Scene file reference](docs/scene-reference.md)**: the exact syntax of every entity and component (`render`, `collider`, `light`, `interactable`, `rotator`, `character`, `player`), with defaults and the rules checked at start-up.

### 🧱 How the two render passes are set up

Each frame is drawn in two passes: the **shadow pass** renders the scene from the sun into a 4096² depth map, and the **main pass** renders it from the camera (with MSAA) into the window, sampling that shadow map. Three classes share the work, each answering one question:

| Question | Answer | Owner |
|---|---|---|
| **Where** to draw: images, formats, sample count, load/store, layouts | `RenderPass` + its images and framebuffers | `ShadowRenderer` (the two shadow passes), `CGProject::RP` in `main.cpp` (the main pass) |
| **How** to draw: shaders, vertex format, depth test, blending, set layouts | `Pipeline` | `TechniqueLibrary`, one per technique and pass |
| **What** to draw: objects, batches, buffers, descriptor sets | draw lists, texture sets | `Renderer` |

<details>
<summary>Who creates what, and when</summary>

```
localInit()  ── once ─────────────────────────────────────────────────────────────────────
│
├─ shadows.init(this)                      ShadowRenderer
│    ├─ RPshadowStatic.init(4096², depth only; copied from, final TRANSFER_SRC_OPTIMAL)
│    ├─ RPshadow.init     (4096², depth only; LOAD, copied into, final READ_ONLY)
│    │      both with the SAME subpass dependencies (so they are "compatible")
│    └─ RPshadow.attachments[0].createShadowSampler()      comparison sampler (hardware PCF)
│    → descriptions only: no VkRenderPass, no images yet
│
├─ RP.init(this)                           main pass: MSAA color + depth, resolved on the swap chain
│    → description only
│
├─ techniques.init(...)                    TechniqueLibrary
│    ├─ addLayout(...)        set 0 (DSLglobal) + the set-1 layouts       → VkDescriptorSetLayout created
│    ├─ addVertexFormat(...)  VDchar, VDtan, VDpos, VDnormUV
│    ├─ addPipeline(PASS_SHADOW, ...)  PshadowMap, PshadowMapSkinned   → shader modules only,
│    ├─ addPipeline(PASS_MAIN,   ...)  PspecGloss, Pterrain, ...          no VkPipeline yet
│    └─ add("Buildings", ...)  T.passes[PASS_SHADOW] = {PshadowMap, {"albedo"}}
│                              T.passes[PASS_MAIN]   = {PspecGloss, {..., "@shadowMap"}}
│
├─ assets.load / world.load ...
└─ renderer.init(..., shadowMap = shadows.shadowMap())                ② remembered for later
   RenderSystem::init → renderer.addObject(...) for each render part
   renderer.build()   mesh pools, batches per pass (via T.passes[p].pipeline), per-frame buffers

createDescriptorPool()

pipelinesAndDescriptorSetsInit()  ── at start-up AND after every swap-chain re-creation ──
│
├─ shadows.create()        VkRenderPass + 4096² depth image + framebuffers, for both shadow passes
├─ RP.create()             main VkRenderPass + MSAA images + one framebuffer per swap-chain image
├─ techniques.createPipelines(&RP, shadows.renderPass())                  ①
│    each registered pipeline: P->create(pass == PASS_SHADOW ? &RPshadow : &RP)   → VkPipeline created
├─ renderer.pipelinesAndDescriptorSetsInit()                              ②
│    set 0 per frame in flight; set 1 per texture set ("@shadowMap" = RPshadow's depth view + sampler)
└─ hud.pipelinesAndDescriptorSetsInit()    text pipeline on RP

every frame: recordCommandBuffer()                                        ③
├─ shadows.record(cb, ..., renderer)
│    ├─ if the static cache is dirty:  RPshadowStatic.begin → renderer.recordPass(PASS_SHADOW, Static) → end
│    ├─ copy the static map into the final one (vkCmdCopyImage + barriers)
│    └─ RPshadow.begin → renderer.recordPass(PASS_SHADOW, Dynamic) → end
└─ RP.begin → renderer.recordPass(PASS_MAIN) → hud.draw → RP.end
```

**The three links**

1. **A pipeline is created *for* a render pass.** A `VkPipeline` must be compatible with the render pass it draws in (attachment formats, sample count, subpass), and it takes the viewport size from it. `TechniqueLibrary` knows only *which pass* each pipeline belongs to; `ShadowRenderer` and `RP` own the actual render passes; `main.cpp` connects them through `createPipelines(&RP, shadows.renderPass())`. The shadow pipelines are created against `RPshadow` and also used inside `RPshadowStatic`, which is legal because the two passes are compatible.
2. **The shadow map is a texture of the main pass.** The Renderer keeps `shadows.shadowMap()` from start-up and writes its view and sampler wherever a technique lists `@shadowMap`. That is why `shadows.create()` runs before the descriptor sets are written, and why everything is rebuilt after a resize: the shadow image is recreated.
3. **Recording.** Whoever owns a render pass begins and ends it (`ShadowRenderer::record` for the shadow passes, `main.cpp` for the main pass); `Renderer::recordPass` fills it with the pipelines from link 1.

</details>

## ⌨️ Controls and debug tools

Run the program from the `build/` directory (it loads `shaders/` and `assets/` with relative paths). After editing `assets/scene.json`, rebuild (`cmake --build build`): the game reads the copy in `build/assets/`, refreshed by the build.

### Player and camera

| Key | Action |
|---|---|
| **W / A / S / D** | Move the player (the camera's direction is "forward") |
| **Left Shift** (held) | Run |
| **Space** | Jump |
| **Mouse drag** (left button held) or **arrow keys** | Rotate the camera |
| **E** | Talk to the nearest character; press again to continue the dialogue |
| **Z** | Use the nearest interactive object (torches, crane wheels, ...) |
| **2** | Next camera mode: third person → first person → shadow clip (the scene seen from the sun) → isometric → dimetric → trimetric → cabinet |
| **0** | Next sun: day → sunset → night with moonlight → dark night (the torches switch on at night) |

### Debug keys

| Key | Action |
|---|---|
| **1** | Lighting debug view: off → **sun shadow only** (white lit, black in shadow) → **point-light range** (white within 4 units of a torch). Applies to buildings, props, characters and terrain |
| **9** | Play the player's next animation (walk, idle, jump, run, ...), to check the clips |
| **F1** | Fly mode: no gravity nor inertia, **R / F** move up and down; the player still collides |
| **F2** | Free camera, detached from the player (who stands still): **W/A/S/D** move, **R / F** up / down, mouse or arrows look, **Shift** 4× faster. The scene is drawn from it but still **culled** with the player's camera, so you can see what culling removes |
| **F3** | Freeze the frustum culling: the culling camera stops and keeps the visible set of that moment |
| **F4** | Show / hide the frustum lines: culling frustum (yellow, red when frozen), its footprint on the ground (magenta), the shadow-map box (cyan). Visible with the free camera or frozen culling; on by default |
| **F5** | Show / hide the translucent faces of the culling frustum and of the shadow-map box; on by default |

### Environment variables (`CG_...`)

Set them on the command line, e.g. `CG_SUN=2 CG_VIEW=1 ./CGProject`. Flags are enabled with `=1`.

**Start-up state**

| Variable | Effect |
|---|---|
| `CG_SUN=n` | Start with the n-th next sun: 1 sunset, 2 night with moonlight, 3 dark night |
| `CG_VIEW=n` | Start with the n-th next camera mode: 1 first person, 2 shadow clip, 3 isometric, 4 dimetric, 5 trimetric, 6 cabinet |
| `CG_FLY=1` | Start in fly mode (F1) |
| `CG_FREECAM=1` | Start with the free camera (F2) at the player's camera; `CG_FREECAM=x,y,z,yawDeg,pitchDeg` places it at that pose |
| `CG_FREEZE=1` | Start with the culling frozen (F3) |
| `CG_SIDECAM=d` | Third-person debug camera: looks at the player's feet from its left side, at distance `d`, without damping |

**Player and physics**

| Variable | Effect |
|---|---|
| `CG_AUTOWALK="..."` | Scripted player instead of the keyboard: commands separated by `;`, `walk S`, `run S`, `wait S` (seconds), `turn D` (degrees, positive = left), `jump`. E.g. `CG_AUTOWALK="wait 2; turn 180; walk 8; jump; run 3"` |
| `CG_PLAYERLOG=1` | Log the player's state (`PLOG` lines), a summary per script command (`PSUM`) and events such as floor-height jumps (`PEVT`); on automatically with `CG_AUTOWALK` |
| `CG_NOIK=1` | Disable the foot inverse kinematics (feet placed on the ground) |
| `CG_NOSTEPSMOOTH=1` | Disable the visual smoothing of steps (to compare with and without) |
| `CG_NOEDGEINFO=1` | Disable Bullet's internal-edge information on triangle-mesh colliders (to compare bumps on mesh seams) |

**Benchmarks, screenshots, profiling**

| Variable | Effect |
|---|---|
| `CG_BENCH_FRAMES=N` | Run N frames with a fixed time step of 1/60 s (deterministic, also with `CG_AUTOWALK`), print frame-time statistics, then quit |
| `CG_SHOT=file.png` + `CG_SHOT_FRAME=k` | Save a screenshot of frame k (usually with `CG_BENCH_FRAMES`, for reproducible images) |
| `CG_STATS=1` | Print frame-time statistics every 300 frames during normal runs |
| `CG_PROFILE=1` | Measure the CPU time of each phase of a frame and the GPU time of the passes; frames slower than 100 ms are reported with their breakdown |
| `CG_PRESENT_MODE=mode` | Swap-chain present mode: `mailbox` (default when available, otherwise `fifo`), `fifo` (v-sync), `relaxed`, `immediate` (no v-sync, to measure the real frame rate) |
| `CG_VALIDATION=1` | Enable the Vulkan validation layers (off in Release builds, the default; `=0` disables them in Debug builds). Much slower: for debugging only |

Example, a reproducible night screenshot from a fixed point of view:
```
CG_SUN=2 CG_FREECAM=29,14,32,0,-25 CG_BENCH_FRAMES=40 CG_SHOT=night.png CG_SHOT_FRAME=30 ./CGProject
```


## ✨ Features

### 🎥 Multiple Camera Modes
Switch between various camera perspectives:
- First-person
- Third-person
- Shadow clip
- Isometric
- Dimetric
- Trimetric
- Cabinet

---

### ☀️ Dynamic Lighting & Shadows
- 4 different light scenarios: morning, sunset, full moon night, dark night
- Shadow mapping for character and props
- Torch lights and point lights with flickering fire effects

<p align="center">
    <img src="https://media1.giphy.com/media/v1.Y2lkPTc5MGI3NjExMG5yd3F5cWNpbTJ5ZG5pMjBxc2Y1eWpkbDh3enBiazhoNDd6czBzaiZlcD12MV9pbnRlcm5hbF9naWZfYnlfaWQmY3Q9Zw/9bTn6mLvKeZO5iD19M/giphy.gif" style="display:block; margin: 0 auto; width:100%;" />
</p>

---

### 🌳 Environment Rendering
- Non-flat terrain with textures and blending
- Animated water with reflections and refractions
- Grass and vegetation movement over time
- Skybox rendering

[//]: # (The following GIF is not working :( skipping... )
[//]: # (<img src="https://media0.giphy.com/media/v1.Y2lkPTc5MGI3NjExZThvcnYzZTIwOGJhaTdxMXZ2bzZic2YxM29iNTg3aTlqZjVzYzlobCZlcD12MV9pbnRlcm5hbF9naWZfYnlfaWQmY3Q9Zw/5yYSBgeSQN2dFEykbX/giphy.gif" style="display:block; margin: 0 auto; width:50%;" />)

---

### 🏠 Village Assets
- Fully rendered buildings with PBR materials
- Props and decorative elements
- Interactive torches and environmental objects

<p align="center">
    <img src="assets/documentation/assets.png" style="display:block; margin: 0 auto; width:80%;" />
</p>

---

### 🤝 Interactions
- Interact with NPCs (dialogues, state changes)
- Interact with objects (torches, props, etc.)
- Prompts shown on-screen when near interactable entities

---

### ⚖️ Physics & Collision
- Real-time collision detection, powered by [bullet3](https://github.com/bulletphysics/bullet3)
- Gravity and inertia handling

⚠️ Current collision detection of the player is supposed to work correctly with terrain only. Collision detection with other props such as buildings is currently work in progress (not working very well at the moment).

<p align="center">
    <img src="https://media0.giphy.com/media/v1.Y2lkPTc5MGI3NjExZmpycHcxNW9lZDYwZXEzbWp4NDE2ZHM5MHB6b2o5ZHh2Y21ob2h2cyZlcD12MV9pbnRlcm5hbF9naWZfYnlfaWQmY3Q9Zw/6HDntedpytvL7E77ed/giphy.gif" style="display:block; margin: 0 auto; width:100%;" />
</p>
