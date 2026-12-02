# Capture system

Reproducible images, videos and timings of the demo, to document every rendering feature with before/after comparisons on always the same shots.

```
python3 tools/capture/capture.py history                     # every version of history.json, rebuilt from git
python3 tools/capture/capture.py run --label 00-baseline     # all the shots and paths of shots.json
python3 tools/capture/capture.py run --only '^0[1-4]_'       # some of them (label: the git commit)
python3 tools/capture/capture.py compare 00-baseline 01-hdr  # side-by-side, slider page, timings table
python3 tools/capture/capture.py progression 00-baseline 01-hdr 02-pbr 03-csm   # explorer page of the versions
python3 tools/capture/capture.py view 11-current             # explorer page of one capture (run makes it)
python3 tools/capture/capture.py pages                       # (again) every page, for the captures already there
```

`compare` also reports, per shot, the **clipped pixels** of both images (any channel at 255): the highlights lost by the display mapping.

Everything goes to `captures/<label>/` (git-ignored): `index.html` (the explorer of the capture, below), one PNG per shot, `metrics.json` (frame and GPU times per shot), the videos of the paths (`.mp4`; `--gif 640` also makes small GIFs), `info.json` (commit, date) and the log. Build the game first (`cmake --build build`); the capture runs `build/CGProject`.

Time: the whole shot list (19 shots, 80 variants, 9 videos) takes ~10 minutes at 1080p under WSL (the frames are read back without stalling the GPU and written by a background thread). `--only REGEX` captures a subset.

## How it works

`run` starts the game with `CG_CAPTURE=<shot list>` and `CG_CAPTURE_OUT=<directory>` (and `CG_WINDOW=1920x1080`). In capture mode ([Capture.hpp](../../include/Capture.hpp)) the game:

- runs with a **fixed time step** of 1/60 s from the start: the same shot list gives the same images (animations, flames and characters are at the same point). A **variant replays the clock of its shot**: what depends on time (water waves, wind, flames, the lights' flicker) is identical, so the two images differ only by the setting (the animated characters and props, integrated frame by frame, can still move a little);
- hides the HUD text, the debug UI and the debug lines, and hides the player (unless a shot or path wants it);
- for every **shot**: sets the free camera (culling and the shadow box follow it) and the time of day, waits `settle` frames (shadows, animations), measures `measure` frames (frame time, GPU time of the shadow and main passes), saves the image;
- for every **path**: flies the camera along key poses (Catmull-Rom), or lets the player walk a script in third person, and saves one frame every 1/fps s (uncompressed TGA, turned into the videos and then deleted);
- writes `metrics.json` and quits.

## Shot list ([shots.json](shots.json))

```json
{"settle": 90, "measure": 120,
 "shots": [
  {"name": "09_feast_dusk", "camera": [7, 11, -46.5, 0, -30], "sun": 3,
   "variants": [{"suffix": "no_bloom", "settings": {"bloom": false}}]}
 ],
 "paths": [
  {"name": "flight_feast_dusk", "sun": 3, "fps": 30, "keys": [[0, -20, 14, -40, -35, -25], [6, 7, 12, -44, 0, -28]]},
  {"name": "walk_market", "sun": 1, "fps": 30, "duration": 12,
   "walk": {"player": [-17, 6.5, -50.5, 0], "script": "wait 1; walk 7; turn -60; wait 2"}}
 ]}
```

- `camera`: `[x, y, z, yawDeg, pitchDeg]`, as the free camera's pose in the debug panel (yaw 0 looks towards -z, 90 towards -x). Copy it from **Camera & culling → copy as CG_FREECAM**.
- `sun`: the environment (time of day), by its index in scene.json's `"environments"`: 0 day, 1 sunset, 2 night with moonlight, 3 dark night.
- `hidePlayer` (default true, false for walks), `settings` (below).
- `variants`: the same shot with other settings, saved as `<name>__<suffix>.png`: the before/after of a feature **in the same build**.
- `walk`: the player starts at `player` `[x, y, z, yawDeg]` (yaw as the camera's: 0 walks towards -z) and follows a `CG_AUTOWALK` script (`walk S`, `run S`, `wait S`, `turn D` with positive = left, `jump`); the game camera follows it.
- `shows` (free text): the roadmap features the shot is meant to compare.

**Append new shots at the end**: the animations run through the whole capture, so the frames of a shot depend on the shots before it. Renaming or moving a shot breaks the comparison with the older captures.

## Settings: toggles for before/after

A shot can change any setting registered in `initCapture()` ([main.cpp](../../src/main.cpp)). Today: `lightingView` (0 off, 1 sun shadow only, 2 point-light range; the decoded material: 3 diffuse albedo, 4 F0, 5 roughness, 6 occlusion, 7 world normal, 8 validation of the values), `brdf` (the specular distribution: 0 Blinn-Phong, 1 GGX at Blinn-Phong's highlight size, 2 GGX, the default), `materialTest` (true: the material test spheres by the archery field, hidden otherwise), `hdrSky` (true: the HDR sky, false: the same sky as an 8-bit image would hold it, clipped at white and quantized), `emissive` (true: the emissive materials glow), `displayView` (the final pass: 0 normal, 2 invalid HDR pixels in magenta, 3 false-color stops around mid-grey), the tone mapping (`tonemap`: 0 clamp, 1 Reinhard, 2 Reinhard extended, 3 Hable, 4 ACES Narkowicz, 5 ACES Hill, 6 AgX, 7 PBR Neutral; `tonemapMode`: 0 per channel, 1 luminance, 2 mix; `tonemapMix` 0..1; `maxRgbNorm`; `whitePoint`; `agxPunchy`; `dither` (default true); `karisResolve` (default true: weighted MSAA resolve, false: plain average); `bloom` (default true), `bloomIntensity` (default 0.04) and `bloomKaris` (default true: the first downsample weighted against single bright pixels); `displayView` 4 shows the bloom alone; the defaults are AgX with the Punchy look and each environment's own exposure (`ev100` in scene.json's `"environments"`, applied as a pre-exposure: see docs/scene-reference.md); `exposureEV`: an exposure compensation in stops on the shot's environment, +1 = twice as bright; `autoExposure` (default true: the EV100 adapted to the metered luminance; every item snaps to its converged value at its start, so the captures stay deterministic)) and `footIK` (true/false). **Every new feature registers its toggle there**, e.g.

```cpp
capture.addSetting("bloom", {
	[this]() { return Capture::json(post.bloomEnabled); },
	[this](const Capture::json &v) { post.bloomEnabled = v.get<bool>(); }});
```

so that a variant renders the shot without it. The settings changed by a shot go back to their previous values before the next one.

## The whole progression in one command: `history`

[history.json](history.json) lists the versions of the progression (label, commit, what changed). `capture.py history` captures all of them, in order, into `captures/<label>/`:

- every version is **built from its commit** in a git worktree under `--workdir` (default `~/.cache/cg-capture-history/<label>`, a Linux folder: building on `/mnt/c` is much slower); the worktrees and builds are kept, so a second run only rebuilds what changed. The submodules are linked from the current checkout (the same commits along this history). `"commit": "worktree"` is the current checkout itself (its `build/`);
- every version is captured with the **current shots.json**, and runs **all** of its items: the variants and paths that use settings the version does not have (read from its `initCapture()`) are rendered too, so that every version runs the same frames and the animations (characters, props) are at the same point in every shot, and then deleted (they would be copies of the shot with a misleading name). The glow variants also set `bloom`, so they exist only in the versions with bloom;
- `--assets current` (default): the same content in every version, so that only the code differs between two versions: the textures, models and fonts of the **current checkout** are laid over every version's build (those the version also has: its own `scene.json` and shaders stay), e.g. a retouched texture is in the baseline too; and so is the **local scene** (`assets/scene.local.json` and the files under `assets/models/local/` it uses: git-ignored, so in no commit), with its characters and props. `--assets commit`: each version exactly as committed (without the local scene);
- `"patches"`: later commits applied on top of a version (`git cherry-pick --no-commit`), for bugs of the capture itself that would distort the comparison (the automatic exposure's versions get the two fixes of the camera at a cut).

`--labels 00-baseline,11-current` captures only some versions; `--only REGEX`, `--size`, `--no-video` as for `run`. A version takes ~2 minutes to build the first time and ~8 minutes to capture (19 shots, 80 variants, 9 paths at 1080p under WSL): the whole history ~2 hours. At the end it writes the explorer of the whole progression, `captures/progression/index.html`.

## Exploring the captures: `index.html`

A self-contained page ([explorer.html](explorer.html), filled in by `capture.py`) that references the PNGs and MP4s where they are (nothing copied or recompressed: zooming shows the real pixels). Per shot it sees a matrix **versions × variants**, and compares along either axis:

- `captures/<label>/index.html` (written by `run`, or `view LABEL`): one capture, its shots **and their variants**;
- `captures/progression/index.html` (written by `history`, or `progression L1 L2 ...`): the versions in order, for the shot or any of its variants (a version without that variant is greyed out); it can switch to the variants of one version too;
- `pages`: rebuilds both kinds for the captures that already exist (every capture folder, and the progression of the history.json versions that have been captured). `--labels a,b` only these captures' own pages.

Views: **Flip** (one image at a time, ← → or Space to blink between A and B: the best way to see small differences), **Slider** (A left, B right), **Difference** (|A − B| per channel × a gain), **Side by side**, **Grid** (all of them). Wheel zooms at the cursor and dragging pans (left button, or right / middle; in Slider the left button only moves the split), in every pane together; above 150% the pixels are drawn unsmoothed. The timings of every image are in a table (with the GPU time relative to A), with the version's commit and the variant's settings. Paths are videos, played in sync (pause, scrub, step frames with `,` `.`). The state is in the URL (`#s=16_roofs_sun_day&m=diff...`): a link opens the same comparison. `?` lists the keys. `progression --strips` still writes the old JPEG strips (small images for a document).

## The showcase

The showcase site (`showcase/`, published with GitHub Pages by [.github/workflows/pages.yml](../../.github/workflows/pages.yml) when it changes on `main`) is built from the captures by `tools/showcase/build.py`, one page per chapter: for every feature of the chapter's spec a short text and one or two comparisons (before/after sliders, enlarged crops of where two images differ most, contrast-stretched crops for one-step differences such as dithering, grids, synchronized videos, single clips).

| Page | Command |
|---|---|
| `showcase/hdr/`: HDR rendering | `python3 tools/showcase/build.py` (spec [showcase.json](../showcase/showcase.json); run it after `history`) |
| `showcase/ibl-pbr/`: IBL and PBR | `python3 tools/showcase/build.py --spec tools/showcase/ibl-pbr.json --out showcase/ibl-pbr` |
| `showcase/index.html`: the landing page (reel and chapter cards) | `python3 tools/showcase/build.py --landing tools/showcase/site.json` |

`--html-only` rewrites a page's HTML and keeps its media: the site is in git, and re-encoded images and videos would be new files to store. Keep the videos short and re-encoded (the builder uses CRF 26): GitHub Pages serves files up to 100 MB and sites up to 1 GB.

## Two ways to compare

1. **Variants (preferred)**: the feature can be switched off, so before and after come from the same build and differ only by that feature. Also good for debug-view montages (cascades, clusters, normals).
2. **Versions**: a capture per step of the roadmap (`--label 01-hdr` after the HDR work, ...), compared with `compare` / `progression`. Good for the overall progression; but every change between the two versions shows.

Keep the window size (`--size`) and the shot list the same across the captures you compare. Timings measured under WSL (Dozen) are noisy; for the final numbers, capture on the native Windows build.
