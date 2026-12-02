# Documentation

| Document | What it is |
|---|---|
| [rendering.md](rendering.md) | The renderer: physical units, HDR pipeline, image-based lighting, reflection probes, BRDF and materials, shadows, GPU particles; with before/after images and references |
| [characters.md](characters.md) | Skeletal animation, the kinematic character controller, foot IK, the character import pipeline; with measurements |
| [architecture.md](architecture.md) | How the engine is organised: data-driven scene, modules, the GPU frame, who creates what |
| [performance.md](performance.md) | The 9 → 160 fps rewrite: measurements, what changed, how the image was kept identical |
| [usage.md](usage.md) | Controls, the debug panel, the placement tool, the `CG_...` command-line options |
| [scene-reference.md](scene-reference.md) | Exact syntax of the entities and components of `assets/scene.json` |
| [extending.md](extending.md) | Recipes: new materials, components, interactions, techniques |
| [media/](media/) | The images of the README and of these documents (generated from the captures) |

Other documentation lives next to what it describes: [shaders/README.md](../shaders/README.md), [assets/README.md](../assets/README.md) (asset sources and credits), [tools/capture/README.md](../tools/capture/README.md) (capture system and showcase site).

Working notes kept locally and not in the repository (git-ignored): `code-walkthrough/` (the code, section by section), `improvements/` (the theory and plan of each feature, written before implementing it: `01.hdr`, `02.ibl-pbr`, `03.gpu-particles`), `archive/` (plans that were carried out), `roadmap-portfolio.md` (the plan of the next features).
