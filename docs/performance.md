# Performance: from 9 to 160 fps

The first version of the demo ran at about 9 fps, with freezes of up to 2.6 s. This document records the restructuring of the engine and renderer that took it to about 160 fps **with the same image**, checked pixel by pixel, and what the frame costs today, with HDR, image-based lighting and the reflection probes on top.

## Results

Measured on an NVIDIA RTX PRO 2000 Blackwell laptop GPU, running in WSL2 through Mesa's Dozen driver (Vulkan on D3D12), 1500×1000, 4× MSAA:

| | Before | After |
|---|---|---|
| Average frame | 106 ms (9.4 FPS) | **6.0 ms (~165 FPS)** |
| 99th-percentile frame | 125 ms | **9.2 ms** |
| Worst frame (typical run) | 2,600 ms | **~10 ms** |
| GPU time per frame | not measured | 4.0 ms |
| Startup to first frame | ~1–2 min | **~12 s** |

**How the visuals were checked.** Screenshots of the old and new builds were compared pixel by pixel, using a deterministic benchmark mode (fixed 1/60 s timestep). Six scenes were compared: day, night, dark night with torches lit, isometric sunset, first-person, and shadow-clip view. In every one, fewer than 0.05% of pixels differ by more than 2/255, mostly on text outlines and a few edge pixels. The Vulkan validation layer reports no errors.

**What the code cannot fix: the WSL display path.** Under WSL2, every frame goes through a Vulkan-on-D3D12 translation layer, and showing it in the window costs about 4.5 ms. Very rarely (about one run in three) a single frame still freezes for 2–3 s. Profiling shows the whole freeze happens inside `vkQueuePresentKHR`, while the application takes under 1 ms of that frame; the old build had the same freezes. A native Windows build (the CMakeLists already has a Windows branch) uses NVIDIA's real Vulkan driver and avoids all of this.

## Today

The numbers above are for the original scene and shading. Since then the scene has grown (the festival yard, about 2,000 entities, 43 point lights) and the shading has become physically based (HDR, image-based lighting, reflection probes, bloom). Measured by the capture system at 1920×1080 with 4× MSAA, same machine and driver as above (WSL2, Dozen; native numbers are lower):

| Shot | Frame (mean / p95) | GPU total | Shadow | Scene | Resolve | Post (histogram, bloom) | Final |
|---|---|---|---|---|---|---|---|
| Sunset over the lake (17) | 9.1 / 13.7 ms | 3.1 ms | 0.45 | 1.81 | 0.13 | 0.59 | 0.13 |
| Feast table, noon (22) | 9.9 / 11.7 ms | 4.9 ms | 0.54 | 3.64 | 0.14 | 0.49 | 0.13 |
| Shield and probes, noon (29) | 10.4 / 13.6 ms | 5.0 ms | 0.51 | 3.74 | 0.12 | 0.50 | 0.12 |
| Statue at night (13) | 16.2 / 18.8 ms | 11.7 ms | 0.54 | 10.34 | 0.15 | 0.49 | 0.14 |
| Village from above, noon (01) | 20.4 / 23.6 ms | 16.3 ms | 0.54 | 15.01 | 0.15 | 0.47 | 0.14 |
| Village from above, night (03) | 36.7 / 40.3 ms | 31.9 ms | 0.52 | 30.50 | 0.16 | 0.56 | 0.13 |

What the table says:
- **The fixed costs are small.** The cached shadow map (about 0.5 ms), the weighted resolve (0.15 ms), the histogram and bloom (0.5 ms) and the final pass (0.13 ms) together take about 1.3 ms, whatever the view.
- **Image-based lighting is cheap.** On the feast table it adds 0.5 ms of GPU time over a constant ambient (4.4 → 4.9 ms); the reflection probes add 0.4 ms on the shield (4.6 → 5.0 ms).
- **The scene pass dominates, and at night it is the lights.** Every fragment loops over all the point lights that are on; in the night overview that is most of the 30 ms. This is what **clustered lighting** (lights assigned to view-space cells by a compute shader) addresses, and it is [next](../README.md#next).
- **Rare stalls of 2–2.5 s** remain under WSL: 21 in the capture's more than 40,000 frames. Most fall in `vkQueuePresentKHR` (above), some in the CPU update, the command recording or the fence wait, always with about the same length. A pause of fixed length in whichever phase it lands points at the environment rather than at the application's work; a native build will confirm it.

## What changed, conceptually

### Engine (`include/modules/Starter.hpp`)

1. **Validation layer off by default** in Release builds. It was always on and cost about 20% of the frame. `CG_VALIDATION=1` turns it back on.
2. **GPU memory allocations.** Every small uniform buffer had its own allocation, for every object and swapchain image: about 30,000, seven times the driver's limit of 4,096. Each descriptor set now has one allocation, mapped once, so an update is a plain `memcpy`.
3. **Vertex and index buffers live in video memory.** They were in host-visible memory (system RAM on a discrete GPU), so about 80 MB of geometry crossed PCIe twice per frame. They are now uploaded once through a staging buffer.
4. **Command buffers are re-recorded every frame**, containing only what is visible. This replaces the old "named command buffer" system.
5. **The text overlay no longer rebuilds every frame.** `print()` is called every frame, and it used to rebuild the text mesh, allocate new GPU buffers and create a new command buffer each time. It now rebuilds only when the text actually changes, uses persistently-mapped per-frame buffers, and draws inside the main render pass.
6. **Mouse cursor read through a GLFW callback.** `glfwGetCursorPos` is a synchronous round-trip to the X server, costing about 4 ms per frame on WSL.
7. **Per-sample shading is now opt-in per pipeline.** It was on everywhere, running every fragment shader 4× under 4× MSAA. On the Dozen driver, turning it off produces exactly the same pixels.
8. **The 4× MSAA color/depth buffers are no longer written back to memory** after each frame (`STORE_OP_DONT_CARE`); only the resolved image is needed.
9. **Faster loading:**
   - PNGs are decoded in parallel on all CPU cores (about 2 s instead of most of the loading time).
   - Each texture is uploaded with one GPU submission instead of three blocking ones.
   - GLTF files are no longer parsed a second time just to print debug information.
10. **Smaller fixes:** device selection prefers a discrete GPU; the "render finished" semaphore is now one per swapchain image.

### Renderer (originally `include/modules/Scene.hpp`, rewritten)

> **Later restructure:** this renderer has since been split into `render/Renderer` (drawing), `render/TechniqueLibrary` (techniques), `scene/Assets` (models, textures, materials) and `scene/World` (entities and components), and `scene.json` moved to a data-driven format with materials and entities. All the techniques below are still there; the per-object material factors became a shared **material table**. See [architecture.md](architecture.md).

11. **Mesh pools.** All meshes with the same vertex format share one device-local vertex buffer and one index buffer; a draw call just selects `firstIndex` / `vertexOffset`.
12. **Per-frame vs per-object data.**
    - Data shared by everyone (camera, lights, time) is in a single uniform buffer, uploaded once per frame instead of 1,536 times.
    - Per-object data (model and normal matrix, material factors) lives in a storage buffer.
    - Normal matrices are recomputed only when an object moves.
13. **Materials are shared.** There is one descriptor set per unique texture combination (44–49 in total) instead of thousands.
14. **Instanced draws plus CPU frustum culling.** About 330 draws per pass instead of 1,536. The vertex shader finds its object through `gl_InstanceIndex` → visible list → object data.
15. **Cached shadow map.**
    - Objects are classified as static or dynamic (skinned, or whose transform ever changed).
    - Shadows of static objects are rendered into a cache only when the sun changes or an object starts moving.
    - Each frame copies that cache and draws only the characters and the rotating crane wheels on top.
    - Shadow pass GPU time went from 2.9 ms to 0.4 ms, with an identical result.
    - The sky and the water are no longer sent through the shadow pass; their shadow shaders never produced any output.
16. **Torches that are off are skipped** in the lighting loops. Their contribution was exactly zero, so the output is unchanged.
17. **Shaders.** All shaders share one `shaders/lib/common.glsl` include. Lighting math is unchanged; only the bindings changed. Three shadow shaders that are no longer used were deleted.

### Bugs fixed along the way

- **The crane wheels turned 0.5° per frame**, so their speed depended on the frame rate. They now turn 30°/s (the old speed at 60 FPS). At the old ~10 FPS they turned about 5°/s, so they now look 6× faster; to change it, edit the `rotator` speed of the wheel entities in `scene.json` (it was `CRANE_WHEELS_SPEED` in the old `AnimatedProps.cpp`).
- **Crash on exit:** the physics cleanup freed every rigid body twice.
- **`SunLightManager`** wrote into a vector that had only been reserved (undefined behavior).
- **Unneeded copies:** `AnimatedProps` and `CharacterSystem` (since replaced) copied the whole `Scene` by value.
- **The screenshot helper** cleared all the named command buffers after taking a screenshot.

### Things deliberately kept

- **The anisotropic filtering on the shadow-map sampler.** Removing it saves about 1 ms, but slightly changes distant shadow edges. *(Superseded: the later bug fixes replaced it with a comparison sampler for correct PCF, without anisotropy.)*
- **The grass draws all three LOD levels on top of each other**, which looks like an exporter artifact. Removing two would save work but changes how dense the grass looks.
- **Two old shader quirks, reproduced on purpose so shadows look identical:**
  - The character shadow pass reads its texture at coordinate (0,0).
  - It ignores the 4th joint weight.

  *(Both were fixed later, in the restructure.)*
- **`SAMPLE_SHADING_VEGETATION`** in `src/main.cpp` is off. Set it to `true` in a native build for smoother grass edges.

## Benchmark and profiling tools

The measurements use a deterministic benchmark mode (`CG_BENCH_FRAMES`, fixed 1/60 s time step), per-phase CPU and per-pass GPU timers (`CG_PROFILE`), and the capture system, which records frame and GPU times for every shot. All are described in [usage.md](usage.md#benchmarks-screenshots-profiling).
