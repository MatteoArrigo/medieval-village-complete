# Capture system

Reproducible images, videos and timings of the demo, to document every rendering feature with before/after comparisons on always the same shots.

```
python3 tools/capture/capture.py run --label 00-baseline     # all the shots and paths of shots.json
python3 tools/capture/capture.py run --only '^0[1-4]_'       # some of them (label: the git commit)
python3 tools/capture/capture.py compare 00-baseline 01-hdr  # side-by-side, slider page, timings table
python3 tools/capture/capture.py progression 00-baseline 01-hdr 02-pbr 03-csm   # one strip per shot
```

`compare` also reports, per shot, the **clipped pixels** of both images (any channel at 255): the highlights lost by the display mapping.

Everything goes to `captures/<label>/` (git-ignored): one PNG per shot, `metrics.json` (frame and GPU times per shot), the videos of the paths (`.mp4`; `--gif 640` also makes small GIFs), `info.json` (commit, date) and the log. Build the game first (`cmake --build build`); the capture runs `build/CGProject`.

Time: the whole shot list and its three videos take under 3 minutes (the frames are read back without stalling the GPU and written by a background thread). `--only REGEX` captures a subset.

## How it works

`run` starts the game with `CG_CAPTURE=<shot list>` and `CG_CAPTURE_OUT=<directory>` (and `CG_WINDOW=1920x1080`). In capture mode ([Capture.hpp](../../include/Capture.hpp)) the game:

- runs with a **fixed time step** of 1/60 s from the start: the same shot list gives the same images (animations, flames and characters are at the same point);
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

A shot can change any setting registered in `initCapture()` ([main.cpp](../../src/main.cpp)). Today: `lightingView` (0 off, 1 sun shadow only, 2 point-light range), `hdrSky` (true: the HDR sky maps, false: their 8-bit versions), `emissive` (true: the emissive materials glow), `displayView` (the final pass: 0 normal, 2 invalid HDR pixels in magenta, 3 false-color stops around mid-grey), the tone mapping (`tonemap`: 0 clamp, 1 Reinhard, 2 Reinhard extended, 3 Hable, 4 ACES Narkowicz, 5 ACES Hill, 6 AgX, 7 PBR Neutral; `tonemapMode`: 0 per channel, 1 luminance, 2 mix; `tonemapMix` 0..1; `maxRgbNorm`; `whitePoint`; `agxPunchy`; `dither` (default true); `karisResolve` (default true: weighted MSAA resolve, false: plain average); `bloom` (default true) and `bloomIntensity` (default 0.04); `displayView` 4 shows the bloom alone; the defaults are AgX with the Punchy look and each environment's own exposure (`ev100` in scene.json's `"environments"`, applied as a pre-exposure: see docs/scene-reference.md); `exposureEV`: an exposure compensation in stops on the shot's environment, +1 = twice as bright; `autoExposure` (default true: the EV100 adapted to the metered luminance; every item snaps to its converged value at its start, so the captures stay deterministic)) and `footIK` (true/false). **Every new feature registers its toggle there**, e.g.

```cpp
capture.addSetting("bloom", {
	[this]() { return Capture::json(post.bloomEnabled); },
	[this](const Capture::json &v) { post.bloomEnabled = v.get<bool>(); }});
```

so that a variant renders the shot without it. The settings changed by a shot go back to their previous values before the next one.

## Two ways to compare

1. **Variants (preferred)**: the feature can be switched off, so before and after come from the same build and differ only by that feature. Also good for debug-view montages (cascades, clusters, normals).
2. **Versions**: a capture per step of the roadmap (`--label 01-hdr` after the HDR work, ...), compared with `compare` / `progression`. Good for the overall progression; but every change between the two versions shows.

Keep the window size (`--size`) and the shot list the same across the captures you compare. Timings measured under WSL (Dozen) are noisy; for the final numbers, capture on the native Windows build.
