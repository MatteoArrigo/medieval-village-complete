# Usage: controls, debug tools, command-line options

How to run the demo, the keys, the debug panel (F1), the placement tool, and the `CG_...` environment variables used for benchmarks, screenshots and the capture system.

Run the program from the `build/` directory (it loads `shaders/` and `assets/` with relative paths). After editing `assets/scene.json`, rebuild (`cmake --build build`): the game reads the copy in `build/assets/`, refreshed by the build.

## Player and camera

| Key | Action |
|---|---|
| **W / A / S / D** | Move the player (the camera's direction is "forward") |
| **Left Shift** (held) | Run |
| **Space** | Jump |
| **Mouse drag** (left button held) or **arrow keys** | Rotate the camera |
| **E** | Talk to the nearest character; press again to continue the dialogue |
| **Z** | Use the nearest interactive object (torches, crane wheels, ...) |
| **2** | Next camera mode: third person → first person → shadow clip (the scene seen from the sun) → isometric → dimetric → trimetric → cabinet |
| **0** | Next environment (time of day): day → sunset → night with moonlight → dark night (the torches switch on at night) |
| **F1** | Show / hide the debug panel |

## Debug panel (F1)

Every debug tool is in a Dear ImGui window, shown and hidden with **F1**. It is open at start-up, except in benchmark mode (`CG_BENCH_FRAMES`), where screenshots must be clean; `CG_UI=0/1` forces it. While the mouse is over the panel, dragging does not rotate the camera.

| Section | Contents |
|---|---|
| **Performance** | FPS, frame-time graph of the last 240 frames, CPU time of each phase of the frame (wait for the GPU, acquire, game update, command recording, submit, present), GPU time of the shadow and main passes, visible objects and draw calls per pass |
| **Lighting** | Environment (day, sunset, night with moonlight, dark night: scene.json's `environments`; the torches switch on at night), HDR sky on / off, emissive materials on / off, the measurements of the current sky. Sky light: constant or SH9 irradiance, synthetic or map ground. BRDF. Material views (diffuse, F0, roughness, occlusion, normal, validation, sky light only). Debug view: **sun shadow** (white lit, black in shadow) or **torch range** (white within 4 units of a point light), on buildings, props, characters and terrain |
| **Tone mapping** | Exposure (EV100) of the current environment, the tone mapping operator (Clamp, Reinhard, Reinhard extended, Hable, ACES Narkowicz / Hill, AgX with its Punchy look, Khronos PBR Neutral) and how it is applied (per channel, luminance, mix), Karis-weighted MSAA resolve, dithering |
| **Camera & culling** | View mode. **Free camera**, detached from the player (who stands still): **W/A/S/D** move, **R / F** up / down, mouse or arrows look, **Shift** 4× faster; the scene is drawn from it but still **culled** with the player's camera, so you can see what culling removes. Its pose is shown and **copied as a `CG_FREECAM=...` value** with one click, to take the same screenshot again; **cull with the free camera** to look at places far from the player. **Freeze culling**: the culling camera keeps the visible set of that moment. **Frustum volumes** (with the free camera or frozen culling): culling frustum (yellow, red when frozen), its footprint on the ground (magenta), shadow-map box (cyan), optionally filled |
| **Player** | Position. **Fly mode**: no gravity nor inertia, **R / F** move up and down; the player still collides. **Foot IK** and **step smoothing** on / off. Play any animation clip of the player |
| **Display** | HUD text on / off; the **placement tool** window (below) |
| **Controls** | The keys of the game |

## Placement tool

Open it from Display → Placement tool, or start with `CG_PLACEMENT=1`. **Right-click** an object in the scene to select it (or "Nearest to the player", or filter by id). Entities with exactly the same transform move together (the village's objects are one entity per mesh part). Edit position, rotation (scene.json's Y-X-Z `eulerAngles`) and scale with a live preview, snap to the ground, revert. **Save edits to scene** rewrites the edited entities' lines (`translate`, `eulerAngles`, `scale`) in `../assets/scene.json` (or `CG_SCENE_SOURCE`) and in the build's copy, and in `scene.local.json` for its entities. Colliders keep their old place until a restart.

## Environment variables (`CG_...`)

Set them on the command line, e.g. `CG_SUN=2 CG_VIEW=1 ./CGProject`. Flags are enabled with `=1`.

### Start-up state

| Variable | Effect |
|---|---|
| `CG_SUN=n` | Start with the n-th next environment: 1 sunset, 2 night with moonlight, 3 dark night |
| `CG_VIEW=n` | Start with the n-th next camera mode: 1 first person, 2 shadow clip, 3 isometric, 4 dimetric, 5 trimetric, 6 cabinet |
| `CG_FLY=1` | Start in fly mode |
| `CG_FREECAM=1` | Start with the free camera at the player's camera; `CG_FREECAM=x,y,z,yawDeg,pitchDeg` places it at that pose |
| `CG_FREEZE=1` | Start with the culling frozen |
| `CG_FREECAM_CULL=1` | With the free camera: cull (and center the shadows) with the free camera instead of the player's camera, to screenshot places far from the player |
| `CG_UI=0` / `CG_UI=1` | Start with the debug panel hidden / shown (default: shown, hidden in benchmark mode) |
| `CG_SIDECAM=d` | Third-person debug camera: looks at the player's feet from its left side, at distance `d`, without damping |

### Player and physics

| Variable | Effect |
|---|---|
| `CG_AUTOWALK="..."` | Scripted player instead of the keyboard: commands separated by `;`, `walk S`, `run S`, `wait S` (seconds), `turn D` (degrees, positive = left), `jump`. E.g. `CG_AUTOWALK="wait 2; turn 180; walk 8; jump; run 3"` |
| `CG_PLAYERLOG=1` | Log the player's state (`PLOG` lines), a summary per script command (`PSUM`) and events such as floor-height jumps (`PEVT`); on automatically with `CG_AUTOWALK` |
| `CG_NOIK=1` | Disable the foot inverse kinematics (feet placed on the ground) |
| `CG_NOSTEPSMOOTH=1` | Disable the visual smoothing of steps (to compare with and without) |
| `CG_NOEDGEINFO=1` | Disable Bullet's internal-edge information on triangle-mesh colliders (to compare bumps on mesh seams) |

### Benchmarks, screenshots, profiling

| Variable | Effect |
|---|---|
| `CG_BENCH_FRAMES=N` | Run N frames with a fixed time step of 1/60 s (deterministic, also with `CG_AUTOWALK`), print frame-time statistics, then quit |
| `CG_SHOT=file.png` + `CG_SHOT_FRAME=k` | Save a screenshot of frame k (usually with `CG_BENCH_FRAMES`, for reproducible images) |
| `CG_CAPTURE=shots.json` + `CG_CAPTURE_OUT=dir` | Capture mode: render a list of fixed shots (camera, time of day, feature toggles) and camera paths, with frame/GPU timings, then quit. Used by `tools/capture/capture.py` for the before/after comparisons (see [tools/capture/README.md](../tools/capture/README.md)); `CG_CAPTURE_FRAMES=dir` puts the paths' video frames elsewhere |
| `CG_WINDOW=WxH` | Window size (default 1500x1000), e.g. `1920x1080` for the captures |
| `CG_STATS=1` | Print frame-time statistics every 300 frames during normal runs |
| `CG_PROFILE=1` | Measure the CPU time of each phase of a frame and the GPU time of the passes; frames slower than 100 ms are reported with their breakdown |
| `CG_PRESENT_MODE=mode` | Swap-chain present mode: `mailbox` (default when available, otherwise `fifo`), `fifo` (v-sync), `relaxed`, `immediate` (no v-sync, to measure the real frame rate) |
| `CG_LUTDEBUG=1` | Print, at load, the DFG lookup table of the specular IBL at a few texels next to the same integral on the CPU, with as many samples and converged (65,536 samples) |
| `CG_VALIDATION=1` | Enable the Vulkan validation layers (off in Release builds, the default; `=0` disables them in Debug builds). Much slower: for debugging only |

Example, a reproducible night screenshot from a fixed point of view:
```
CG_SUN=2 CG_FREECAM=29,14,32,0,-25 CG_BENCH_FRAMES=40 CG_SHOT=night.png CG_SHOT_FRAME=30 ./CGProject
```
