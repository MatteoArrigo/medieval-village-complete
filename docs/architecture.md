# Architecture

How the engine is organised: what the data looks like, which modules own what, and what the GPU does in a frame. About 17,000 lines of C++20 (excluding third-party libraries) and 2,200 lines of GLSL on Vulkan 1.0, with Bullet for physics and Dear ImGui for the tools.

## Data-driven scene

The code defines *how* things behave; [`assets/scene.json`](../assets/scene.json) defines *what* exists and where: textures, materials, models, the four environments (time of day), the reflection probes, and about 2,000 entities. Each entity is a list of components (`render`, `collider`, `light`, `interactable`, `rotator`, `character`, `emitter`, `player`). The syntax is in [scene-reference.md](scene-reference.md), and recipes for new components and techniques are in [extending.md](extending.md). <!-- PARTICLES: `emitter` component: check the name when chapter 03 lands -->

```mermaid
flowchart LR
    json["scene.json<br/>textures, materials, models,<br/>environments, probes, entities"]
    json --> assets["AssetLibrary<br/>meshes, textures, material table"]
    json --> world["World<br/>entities + components"]
    json --> env["Environment<br/>HDR skies, sun, exposure"]
    world --> systems
    subgraph systems["Systems (update the World every frame)"]
        direction TB
        player["PlayerSystem<br/>character controller, foot IK"]
        physics["PhysicsSystem<br/>Bullet colliders"]
        chars["CharacterSystem / AnimationSystem<br/>skinning, cross-fades, NPC dialogues"]
        misc["LightSystem, InteractionSystem,<br/>RotatorSystem, EmitterSystem"]
    end
    systems --> renderer["Renderer<br/>instanced draws, culling"]
    assets --> renderer
    techniques["TechniqueLibrary<br/>pipelines per technique and pass"] --> renderer
    env --> ibl["SkyIBL + ReflectionProbes<br/>SH9, prefiltered cube maps, DFG LUT"]
    ibl --> renderer
    renderer --> frame["Frame: shadow → scene → resolve →<br/>particles → exposure → bloom → tone mapping"]
```

| Module | Folder | Role |
|---|---|---|
| `AssetLibrary` | `scene/` | Loads models (glTF), textures and the **material table** (one entry per material, shared by every object that uses it) |
| `World`, components | `scene/` | Entities and their components, loaded from `scene.json`, with checks at start-up |
| `Environment` | `scene/` | The four times of day: HDR sky, sun direction and illuminance measured from the sky map, exposure limits |
| `Renderer` | `render/` | Mesh pools, per-object storage buffer, CPU frustum culling, **instanced draws** batched by technique and material, per pass |
| `TechniqueLibrary` | `render/` | Registry of rendering techniques: for each technique and pass, its pipeline and the textures it binds |
| `ShadowRenderer` | `render/` | The sun's 4096² shadow map: a cached static layer plus the moving objects |
| `SkyIBL`, `ReflectionProbes` | `render/` | Image-based lighting, built at load: SH9 irradiance, GGX-prefiltered cube maps, the DFG table, the probes' captures |
| `PostProcess`, `AutoExposure` | `render/` | HDR target, Karis-weighted MSAA resolve, luminance histogram, bloom chain, tone mapping |
| `ParticleSystem` | `render/` | GPU particles: compute simulation, sorting, soft billboards in the HDR frame <!-- PARTICLES: check the class name --> |
| Systems | `systems/` | Player, physics, characters, animation, lights, interactions, rotators: each updates the World every frame |
| `DebugPanel`, `PlacementTool` | `ui/` | The Dear ImGui tools (see [usage.md](usage.md)) |
| `Capture` | root | Reproducible shots and camera paths for comparisons and timings (see [tools/capture](../tools/capture/README.md)) |

## The frame

```mermaid
flowchart LR
    shadow["Shadow pass<br/>4096² depth<br/>static cache + dynamic"] --> scene["Scene pass<br/>RGBA16F, 4× MSAA<br/>physical units, pre-exposed"]
    scene --> resolve["Resolve<br/>Karis-weighted"]
    resolve --> particles["Particles<br/>compute sim + sort,<br/>soft billboards"]
    particles --> hist["Luminance histogram<br/>(compute) → auto-exposure"]
    hist --> bloom["Bloom chain<br/>13-tap down / tent up"]
    bloom --> final["Final pass<br/>tone mapping (AgX), dithering,<br/>debug lines, HUD, ImGui"]
```
<!-- PARTICLES: the particle pass sits after the resolve, single sample, depth read-only (plan 7.1); check when implemented -->

1. **Shadow pass.** The sun's shadow map. Static objects are rendered into a cache only when the sun changes; every frame copies the cache and draws only the moving objects (characters, crane wheels) on top. This cut the pass from 2.9 ms to 0.4 ms.
2. **Scene pass.** Every visible object, batched into instanced draws, into a half-float target with 4× MSAA. Shaders write radiance in physical units multiplied by the exposure (pre-exposure), so 16-bit floats keep their precision from moonlight to the sun.
3. **Resolve.** A fullscreen pass averages the MSAA samples with weights of 1 / (1 + luminance), so edges against a fire or the sun stay anti-aliased after tone mapping. It also resolves the depth.
4. **Particles.** A compute kernel simulates fire, smoke and embers; flames and smoke are sorted by depth and drawn as soft billboards (faded against the resolved depth) into the HDR image, so the bloom and the exposure see them.
5. **Exposure.** A compute shader builds the luminance histogram; the CPU reads it a few frames later and adapts the exposure.
6. **Bloom.** A chain of half-size levels, without a threshold (energy-preserving).
7. **Final pass.** Tone mapping, dithering, and the overlays (debug lines, HUD, ImGui) in display colors.

At load time, two more GPU jobs run once per environment: the **sky's prefiltered cube maps** (GGX importance sampling, one mip per roughness) and the **reflection probes' captures**, which render the scene into cube maps through a third render pass and prefilter them in the same way.

## Who creates what

Three questions, three owners:

| Question | Answer | Owner |
|---|---|---|
| **Where** to draw: images, formats, sample count, load/store, layouts | `RenderPass` + its images and framebuffers | `ShadowRenderer` (shadow passes), `PostProcess` (scene, resolve and final passes), `ReflectionProbes` (probe captures) |
| **How** to draw: shaders, vertex format, depth test, blending, set layouts | `Pipeline` | `TechniqueLibrary`, one per technique and pass |
| **What** to draw: objects, batches, buffers, descriptor sets | draw lists, texture sets | `Renderer` |

<details>
<summary>Creation order (start-up, swap-chain re-creation, every frame)</summary>

```
localInit()  ── once ─────────────────────────────────────────────────────────────────────
│
├─ shadows.init(this)        two shadow passes (cache + final), compatible, 4096² depth only
├─ post.init(this)           HDR scene pass (MSAA) + resolve + final pass on the swap chain
├─ techniques.init(...)      set layouts, vertex formats, pipelines per pass (shader modules only)
├─ assets.load(...)          models, textures, material table
├─ skyIBL.init(...)          SH9 (CPU), prefiltered sky cube maps + DFG LUT (GPU)
├─ probes.init(...)          the reflection probes' cube maps
├─ world.load(...)           entities and components
├─ AnimationSystem::init, renderer.init(...), RenderSystem::init, renderer.build()
└─ PhysicsSystem::init       Bullet colliders

pipelinesAndDescriptorSetsInit()  ── at start-up AND after every swap-chain re-creation ──
│
├─ shadows.create(), post.create(), probes ...           render passes, images, framebuffers
├─ techniques.createPipelines(post.scenePass(), shadows.renderPass(), probes.renderPass())
│      each pipeline is created against the render pass it draws in
├─ renderer.pipelinesAndDescriptorSetsInit()            set 0 per frame in flight, set 1 per texture set
└─ imgui.createPipelines(post.finalPass())

every frame: recordCommandBuffer()
├─ shadows.record(...)               cache (if dirty) → copy → dynamic objects
├─ post.beginScene → renderer.recordPass(PASS_MAIN) → post.endScene
├─ post.resolve
├─ particles: simulate, sort, draw   (compute + a single-sample pass on the resolved image)
├─ post.measureLuminance, post.recordBloom
└─ post.beginFinal → debug lines, HUD, ImGui → post.endFinal
```
<!-- PARTICLES: the frame line "particles: simulate, sort, draw": check the call names when implemented -->

**The links between them.**
1. **A pipeline is created *for* a render pass.** A `VkPipeline` must be compatible with the render pass it draws in (attachment formats, sample count, subpass). `TechniqueLibrary` knows only *which pass* each pipeline belongs to; the owners above hold the actual render passes; `main.cpp` connects them in `createPipelines(...)`.
2. **The shadow map and the IBL maps are textures of the scene pass.** The Renderer binds them wherever a technique lists them (`@shadowMap`, the prefiltered maps, the DFG table). That is why everything is rebuilt after a resize: the images are recreated.
3. **Recording.** Whoever owns a render pass begins and ends it; `Renderer::recordPass` fills it with the pipelines from link 1.

</details>

## Performance design

The renderer went from 9 to about 160 fps on the original scene with the same image. The full story, with measurements, is in [performance.md](performance.md). In short:

- **Mesh pools**: all meshes with the same vertex format share one vertex and one index buffer in video memory.
- **Instancing + culling**: the vertex shader finds its object through `gl_InstanceIndex` → visible list → per-object storage buffer; about 330 draws per pass instead of 1,536.
- **Shared materials**: one descriptor set per texture combination, one material table.
- **Re-recorded command buffers** with only what is visible; a single frame uniform buffer.
- **Cached static shadows** (above).
