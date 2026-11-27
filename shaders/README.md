# Shaders

```
shaders/
├─ lib/            shared includes (.glsl), never compiled on their own
│   math.glsl        PI, directions on the sphere (equirect, cube faces), Hammersley, GGX sampling   no bindings
│   microfacet.glsl  the BRDF's terms: Fresnel, GGX/Blinn-Phong distributions, Smith visibility        no bindings
│   common.glsl      set 0 (frame, objects, joints, materials, sky maps, IBL), sky lookup     every scene shader
│   surface.glsl     vertex → fragment interface of the lit surfaces, emitSurface()
│   skinning.glsl    linear blend skinning
│   brdf.glsl        the BRDF of every lit surface: the Surface it shades, brdfCos()
│   lighting.glsl    shadows, normal mapping, sky irradiance (SH9), light loop, debug views, shadeSurface()
├─ surface/        the lit scene surfaces: every stage here shares lib/surface.glsl
├─ shadow/         the shadow pass (depth from the sun)
├─ environment/    sky and water
├─ overlay/        drawn over the scene, outside the scene's descriptor sets: debug lines, text
├─ post/           fullscreen passes after the scene (render/PostProcess): HDR image -> display
└─ ibl/            compute passes at load (render/SkyIBL): sky -> cube map, GGX prefiltering, DFG lookup table
```

## Which files make each pipeline

A pipeline is one vertex shader + one fragment shader. Pipelines are created in `TechniqueLibrary::init`
(`src/render/TechniqueLibrary.cpp`), except the two overlays and the post-processing passes.

| Pipeline | Used by | Vertex shader | Fragment shader | Includes |
|---|---|---|---|---|
| `PspecGloss` | Buildings, Props | `surface/rigid.vert` | `surface/specGloss.frag` | common, surface, lighting |
| `PspecGlossSkinned` | CharPBR (characters) | `surface/skinned.vert` | `surface/specGloss.frag` | common, surface, skinning, lighting |
| `Pterrain` | Terrain | `surface/rigid.vert` | `surface/terrain.frag` | common, surface, lighting |
| `Ptorches` | Torches | `surface/rigid.vert` | `surface/torchFlame.frag` | common, surface |
| `Pgrass` | Grass | `surface/grass.vert` | `surface/grass.frag` | common, surface, lighting |
| `Pwater` | Water | `environment/water.vert` | `environment/water.frag` | common |
| `Psky` | the sky (drawn by the Renderer before the transparent objects; no mesh, no material) | `environment/sky.vert` | `environment/sky.frag` | common |
| `PshadowMap` | shadow pass of every rigid caster | `shadow/rigid.vert` | `shadow/alphaTest.frag` | common |
| `PshadowMapSkinned` | shadow pass of the characters | `shadow/skinned.vert` | `shadow/alphaTest.frag` | common, skinning |
| debug lines (`DebugLines.cpp`) | F2/F3 culling view | `overlay/debugLines.vert` | `overlay/debugLines.frag` | — |
| text (`TextMaker.hpp`) | HUD text | `overlay/text.vert` | `overlay/text.frag` | — |
| resolve (`PostProcess.cpp`) | resolve pass: MSAA color and depth to single sample | `post/fullscreen.vert` | `post/resolve.frag` | — |
| final (`PostProcess.cpp`) | final pass: HDR scene image to the swap chain | `post/fullscreen.vert` | `post/final.frag` | — |

## Naming convention

- **lowerCamelCase**, no `Shader` suffix: the extension already says the stage (`.vert`, `.frag`).
- **Vertex shaders are named by how they move the vertices**: `rigid` (one model matrix), `skinned`
  (joints), `grass` (wind). The same name in two folders means the same deformation for a different
  pass: `surface/skinned.vert` and `shadow/skinned.vert`.
- **Fragment shaders are named by what they shade**: the material model (`specGloss`, `terrain`) or the
  effect (`torchFlame`, `alphaTest`).
- **A vertex/fragment pair used only together has one base name**: `sky.*`, `water.*`, `grass.*`,
  `debugLines.*`, `text.*`.
- The compiled files mirror the tree: `shaders/surface/rigid.vert` → `build/shaders/surface/rigid.vert.spv`,
  the path given to the pipeline.

## Includes

Shaders include the files of `lib/` with a path relative to their own folder, all together after the
header comment:

```glsl
#define SURFACE_VERTEX              // only in vertex shaders that write the surface interface
#include "../lib/common.glsl"
#include "../lib/surface.glsl"
```

Every file in `lib/` has an include guard and includes what it depends on itself
(`lighting.glsl` → `common.glsl`, `surface.glsl`, `brdf.glsl`), so the order and repetitions do not matter. CMake
recompiles every shader when any `.glsl` file changes, and picks up added or removed shaders at the next
build. See `docs/code-walkthrough/08-shaders.md` for what each file computes.
