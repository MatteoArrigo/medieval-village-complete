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

## ⌨️ Keyboard Controls

- **W / A / S / D** – Move the player
- **Mouse + Click** – Look around
- **Space** – Jump
- **0** – Cycle light scenarios (morning, sunset, full moon night, dark night)
- **1** - Cycle shadowmap debug modes
- **2** – Switch camera modes (first-person, third-person, isometric, etc.)
- **E** – Interact with nearest character (dialogue)
- **Z** – Interact with environment objects (e.g., torches)
- **F1** – Debug: fly mode (no gravity; **R / F** move up and down)
- **F2** – Debug: free camera, detached from the player (WASD, R/F, mouse; Shift = faster)
- **F3** – Debug: freeze the frustum culling
- **F4** – Debug: show/hide the culling frustum, its footprint on the ground and the shadow-map box (shown with the free camera or frozen culling)
- **F5** – Debug: show/hide the translucent faces of the culling frustum and of the shadow-map box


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
