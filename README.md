# Medieval Village: a physically based Vulkan renderer

A real-time renderer and small game engine in **C++20 and Vulkan**: HDR lighting in physical units, image-based lighting with reflection probes, GPU particles, skinned characters with foot IK, and Bullet physics, in a medieval village you can walk through.

<sub>Started as a team project, [polimi-vulkan-medieval-village](https://github.com/MatteoArrigo/polimi-vulkan-medieval-village); this repository continues its development.</sub>

![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C) ![Vulkan](https://img.shields.io/badge/Vulkan-1.0-AC162C) ![GLSL](https://img.shields.io/badge/GLSL-compute%20%2B%20graphics-5586A4) ![Bullet](https://img.shields.io/badge/physics-Bullet-6A9F3A) ![Dear ImGui](https://img.shields.io/badge/tools-Dear%20ImGui-555)

![Flight over the village at sunset, down to the lake](docs/media/hero.webp)

<!-- Teaser video: upload captures/readme-media/teaser.mp4 (made by tools/showcase/readme_media.py) by dragging it into this file's editor on github.com, then paste the user-attachments URL on its own line here. -->

**[▶ Interactive before/after comparisons](https://matteoarrigo.github.io/medieval-village-complete/)** · **[Rendering write-up](docs/rendering.md)** · **[Architecture](docs/architecture.md)** · **[Documentation](docs/README.md)**

> [!NOTE]
> The GPU particles (fire, smoke, embers) are being implemented: the bonfires in the images below still show the previous flames.
<!-- PARTICLES: remove this note and replace the placeholder images (docs/media/particles-bonfire.jpg, gallery) when chapter 03 lands -->

## Highlights

- **9 → 160 fps engine rewrite** with the same image (verified pixel by pixel): mesh pools, instanced draws, CPU frustum culling, a cached static shadow map; 99th-percentile frame from 125 ms to 9 ms. [→ performance](docs/performance.md)
- **HDR pipeline in physical units**: sun in lux, lights in candela, emission in nits; automatic exposure from a GPU luminance histogram, energy-preserving bloom, a Karis-weighted MSAA resolve, AgX and 6 other tone mapping operators.
- **Image-based lighting**: SH9 diffuse irradiance and split-sum specular from HDR skies, with **box-projected reflection probes** for the local surroundings. The single biggest step in image quality.
- **One energy-conserving BRDF** for every surface: GGX, height-correlated Smith, Schlick, with multiple-scattering compensation and specular occlusion. Every texture holds physically valid values, checked by a validation view.
- **GPU particles**: fire, smoke and embers simulated in a compute shader, depth-sorted, soft, lit by the scene's lights, coupled to the fires' point lights.
- **Characters**: GPU skinning, animation cross-fades, a kinematic character controller on Bullet and **two-bone foot IK**, which cut the foot-to-floor gap from 3 cm to 1 cm. [→ characters](docs/characters.md)
- **Data-driven scene**: about 2,000 entities, 43 lights and 4 times of day described in one JSON file; components and systems; an in-engine placement editor.
- **Reproducible captures**: deterministic shots and camera paths with GPU timings and an in-build toggle for every feature, behind every comparison on this page.

## Gallery

| | |
|:---:|:---:|
| ![The village at night, lit by torches](docs/media/gallery-village-night.jpg) | ![Sunset over the lake](docs/media/gallery-shore-sunset.jpg) |
| *The village at night: 43 point lights, auto-exposure* | *Sunset over the lake: HDR sky, sun glints on the water* |
| ![The statue at night with emissive details and bloom](docs/media/gallery-statue-night.jpg) | ![Moonlight on the lake](docs/media/gallery-moon.jpg) |
| *Emissive materials and bloom* | *0.25 lux of moonlight* |
| ![The village from above at noon](docs/media/gallery-overview-day.jpg) | ![The night feast around the bonfires](docs/media/particles-bonfire.jpg) |
| *About 2,000 entities, one JSON scene file* | *The night feast around the bonfires* |

## From the first version to today

![The same view in the first version and today](docs/media/hdr-before-after.jpg)

*Same camera, same scene: the first version (left: 8-bit output, constant ambient, three different BRDFs) and today (right).*

## Features

### Lighting and materials

![Constant ambient against image-based lighting](docs/media/ibl-before-after.jpg)

*Image-based lighting, the big step: under a constant ambient (left) the steel armor has nothing to reflect and turns black; with diffuse + specular IBL (right) it reflects the sky.*

- **Image-based lighting**: the sky's irradiance in 9 spherical harmonics and a GGX-prefiltered cube map with a DFG lookup table; the sun's disc removed from the sky so the sun is not counted twice; a synthetic ground below the horizon.
- **Reflection probes**: cube maps of the scene captured at load per time of day, with parallax correction and blended influence boxes; object probes for the polished metals.
- **HDR**: half-float target, pre-exposure, histogram auto-exposure, bloom, tone mapping, dithering, HDR skies with the unclipped sun.
- **Shadows**: 4096² sun shadow map with hardware PCF and a cached static layer.
- **Water** shaded by the same BRDF as everything else, with the sun's glints and the torches' reflections.
- **GPU particles**: compute simulation, curl-noise turbulence, soft billboards, lit smoke.

![The polished shield: sky only against its reflection probe](docs/media/probes-shield.jpg)

*Reflection probes: a polished shield at sunset reflecting only the sky (left) and the yard around it through its probe (right).*

<p align="center"><img src="docs/media/probes-bell-orbit.webp" width="400" alt="Orbit around the bell"><br><em>The bell's reflection of the yard moves correctly as the camera turns.</em></p>

**[Deep dive: rendering →](docs/rendering.md)**

### Engine and performance

- **Data-driven**: [`assets/scene.json`](assets/scene.json) holds the textures, materials, models, times of day, probes and entities; the code holds the behavior (components and systems). [Scene reference](docs/scene-reference.md).
- **Renderer**: mesh pools in video memory, a per-object storage buffer, a shared material table, frustum culling, instanced draws batched by technique and material, command buffers re-recorded with only what is visible.
- **Frame**: shadow → HDR scene (4× MSAA) → weighted resolve → particles → histogram → bloom → tone mapping, plus the load-time IBL and probe bakes on the GPU.

**[Deep dive: architecture →](docs/architecture.md)** · **[performance →](docs/performance.md)**

### Characters and physics

![Villagers at the night feast](docs/media/character-villagers.jpg)

- **Skeletal animation** from glTF, GPU skinning (4 weights) in the scene and shadow passes, cross-fades between states.
- **Kinematic character controller** on Bullet: collide-and-slide, step-up, ground snapping, triangle-mesh colliders.
- **Foot IK**: ground rays, pelvis adjustment, two-bone leg solve; measured on scripted walks.
- **NPCs** with dialogues; interactive torches, lanterns and crane wheels.
- **Character pipeline**: downloaded models re-rigged (Mixamo) and the original clips retargeted onto them.

**[Deep dive: characters →](docs/characters.md)**

### Tools

![Debug views: roughness, mirror, sky light, bloom](docs/media/debug-views.jpg)

*A few of the debug views: decoded roughness, every surface as a mirror (what the reflection probes hold), the sky's light alone, the bloom alone.*

- **Dear ImGui debug panel**: CPU and GPU timings per pass, every rendering feature as a toggle, material and lighting debug views, a free camera with frozen culling and frustum volumes.
- **Placement tool**: right-click an object, move it with a live preview, save it back to `scene.json`.
- **Capture system**: deterministic shots and camera paths, frame and GPU timings, a browser explorer to compare two versions (flip, slider, difference), and the [showcase site](https://matteoarrigo.github.io/medieval-village-complete/). [tools/capture](tools/capture/README.md)
- **Asset pipeline**: glTF import with baking, simplification (meshoptimizer), MikkTSpace tangents, metallic-roughness → specular-glossiness conversion, physical material values.

## Next

Cascaded shadow maps, clustered lighting for hundreds of lights, a physically based sky with a continuous day-night cycle, and a water upgrade (Gerstner waves, refraction, shoreline foam).

## Build and run

Requirements: the [Vulkan SDK](https://vulkan.lunarg.com/sdk/home) (with `glslangValidator`), GLFW 3, GLM, CMake 3.10+, a C++20 compiler. Developed on Linux (WSL2); `CMakeLists.txt` also has a Windows (MinGW) configuration.

```
git clone --recursive https://github.com/MatteoArrigo/medieval-village-complete.git
cd medieval-village-complete
cmake -S . -B build
cmake --build build -j
cd build && ./CGProject
```

| Key | Action |
|---|---|
| **W A S D**, **Shift**, **Space** | Move, run, jump |
| **Mouse drag** / arrows | Rotate the camera |
| **E** / **Z** | Talk to a character / use an object |
| **0** | Next time of day (day, sunset, moonlit night, dark night) |
| **2** | Next camera mode (third person, first person, isometric, ...) |
| **F1** | Debug panel |

All the keys, the debug panel and the command-line options: [docs/usage.md](docs/usage.md).

## Credits

Built on [Bullet](https://github.com/bulletphysics/bullet3), [Dear ImGui](https://github.com/ocornut/imgui), [GLFW](https://www.glfw.org/), [GLM](https://github.com/g-truc/glm), [tinygltf](https://github.com/syoyo/tinygltf), [stb](https://github.com/nothings/stb) and [nlohmann/json](https://github.com/nlohmann/json). The HDR skies are from [Poly Haven](https://polyhaven.com/); the models, textures and their licenses are listed in [assets/README.md](assets/README.md).

## License

The code is under the [MIT License](LICENSE). The assets, the starting Vulkan framework (`include/modules/Starter.hpp`) and the third-party libraries keep their own licenses: see [LICENSE](LICENSE) and [assets/README.md](assets/README.md).
