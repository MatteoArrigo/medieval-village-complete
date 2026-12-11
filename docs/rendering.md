# Rendering

What the renderer does, why, and what each step changed on screen. Everything here is in the engine today and can be switched off at run time, from the debug panel (F1) or in a capture variant. That is how every comparison below was made: the same camera, frame and animation state, rendered with and without the feature. Interactive before/after sliders for all of them are on the [showcase site](../showcase/index.html).

**Contents:** [Physical units](#physical-units) · [HDR pipeline](#hdr-pipeline) · [Image-based lighting](#image-based-lighting-the-big-step) · [Reflection probes](#reflection-probes) · [BRDF and materials](#brdf-and-materials) · [Shadows](#shadows) · [Water, terrain, vegetation](#water-terrain-vegetation) · [GPU particles](#gpu-particles) · [How it is validated](#how-it-is-validated) · [References](#references)

## Physical units

Every light is in the unit a physicist would use:

| Light | Unit | Values |
|---|---|---|
| Sun / moon | illuminance (lux) | 100,000 lux by day, 0.25 lux for the full moon; direction and color measured from the HDR sky's disc |
| Torches, fires, lanterns | intensity (candela) | 60–150 cd for a torch, 3,000 cd for a bonfire; inverse-square falloff, flicker |
| Emissive materials, flames | luminance (nits) | the statue's glow, the lanterns' glass, the flames at about 5,000 nits |
| Sky | radiance (nits) | Poly Haven HDR maps with the unclipped sun (17 stops above the sky) |

A camera exposure (EV100) brings the scene to the display. The point of physical units is that **one set of values works at every time of day**: the same torch is invisible at noon and lights the yard at night, without retuning anything.

## HDR pipeline

![The village at night: the first 8-bit version against today](media/hdr-before-after.jpg)

*The same view in the first version (8-bit, left) and today (right).*

- **HDR target**: the scene renders into `R16G16B16A16_SFLOAT`, pre-exposed (the shaders multiply by the exposure before writing), so half floats keep their precision from moonlight to the sun.
- **Automatic exposure**: a compute shader builds the luminance histogram of every frame; the exposure meters the average log luminance between two percentiles (ignoring the darkest half and the brightest 5%) and adapts over time, faster towards brighter scenes, within each environment's limits.
- **Tone mapping**: AgX with its Punchy look by default; Reinhard, extended Reinhard, Hable, ACES (Narkowicz and Hill fits) and Khronos PBR Neutral are selectable at run time, applied per channel, on luminance, or a mix.
- **Bloom**: a chain of half-size levels (13-tap downsample, tent upsample; Jimenez 2014), without a threshold, so it preserves energy. The first downsample is weighted against single very bright pixels, which would otherwise become flickering blocks.
- **MSAA resolve weighted against bright samples** (Karis 2013): a plain average of the samples lets the bright side of an edge dominate, so edges against the sun or a fire alias again after tone mapping. Weighting by 1 / (1 + luminance) fixes it.
- **Dithering**: triangular noise of one 8-bit step before quantization turns banding in the sky gradients into invisible grain.
- **HDR skies**: the sun's and the ambient light's values are measured from the same maps the sky is drawn with, so the lighting matches the sky.

![Tone mapping operators on the same frame](media/tonemap-operators.jpg)

*The same night frame through each operator.*

## Image-based lighting: the big step

Before image-based lighting (IBL), everything in shadow received a constant grey ambient: shadowed sides were flat, and metals had nothing to reflect, so they looked like dark plastic. IBL lights every surface with the actual sky around it, diffuse and specular, and it is the single change that made the scene look real.

![The knight: constant ambient against diffuse + specular IBL](media/ibl-before-after.jpg)

*Left: constant ambient, the lighting of the first version: the steel armor has nothing to reflect and turns black. Right: SH9 diffuse + split-sum specular IBL. Same frame, same sun.*

The sky's light is split in two, so the sun is never counted twice: its disc reaches surfaces only through the directional light (which has a shadow), and the IBL sees the sky with the disc removed.

- **Diffuse: SH9 irradiance.** The sky is projected on the CPU at load onto 9 spherical-harmonic coefficients (Ramamoorthi and Hanrahan 2001), per environment. Below the horizon, a **synthetic ground** of albedo 0.18, lit by the same sun and sky, replaces the map's ground, which is often a blurry photo of a parking lot. The result is multiplied by the ambient occlusion map.
- **Specular: split sum** (Karis 2013). A GGX-prefiltered cube map (256² per face, filtered importance sampling, one mip per roughness level) is built on the GPU at load, times the directional albedo $F_0A+B$ from a DFG lookup table. The diffuse term receives $1-(F_0A+B)$, so the two together never exceed the incoming light.
- **Specular occlusion**: the sky's reflection is attenuated using the AO map, the view angle and the roughness (Lagarde and de Rousiers 2014), and where the normal map bends the reflection below the geometric surface (horizon occlusion, Russell 2015).

![Constant ambient, + SH9 diffuse, + specular](media/ibl-steps.jpg)

*The smithy, step by step: constant ambient → SH9 diffuse IBL → + specular IBL.*

## Reflection probes

The sky alone is the wrong thing for a metal object in the middle of a yard to reflect: it should show the palisade, the stalls, the fires at night. **Box-projected reflection probes** are cube maps of the scene, captured at load for each environment through a third render pass (256² per face) and prefiltered like the sky.

![The polished shield: sky only against its reflection probe](media/probes-shield.jpg)

*A polished steel shield at sunset, reflecting only the sky (left) and the yard through its probe (right).*

<p align="center"><img src="media/probes-bell-orbit.webp" width="400" alt="Orbit around the bell"></p>

*The bronze bell: its reflection of the yard moves correctly as the camera turns.*

- **Parallax correction** (Lagarde and Zanuttini 2012): the reflected ray is intersected with the probe's box (the yard), so reflections stay attached to the walls instead of sliding with the camera.
- **Object probes**: the shield, the bell and the cuirass have their own probe at their center, each **hidden from its own capture**, with a small oriented influence box. A yard-wide probe covers everything else; outside the probes, the sky.
- **Blending** over the influence boxes' fade margins, so there are no seams when an object crosses from one probe to another.
- At night the probes hold the fires, so the metals in the yard reflect the bonfires.

## BRDF and materials

One function, `shadeSurface()` in [lighting.glsl](../shaders/lib/lighting.glsl), lights every surface: buildings, props, characters, terrain, grass, flames, water. Before, there were three different BRDFs.

**BRDF** ([brdf.glsl](../shaders/lib/brdf.glsl)), per light: $f = (1-F)\,\rho/\pi + D\,V\,F$.
- $D$: GGX with $\alpha = r^2$, perceptual roughness $r \ge 0.045$ (Walter et al. 2007).
- $V$: height-correlated Smith visibility (Heitz 2014).
- $F$: Schlick, from $F_0$ to 1.
- **Multiple scattering**: single-scattering GGX loses the energy that bounces more than once between microfacets, up to ~70% for a rough metal. The lights' lobe is scaled by $1 + F_0(1/E_{ss} - 1)$ (Turquin 2019) and the sky's gets the multiple-scattering term of Fdez-Agüera (2019), both from the same DFG table. The *white furnace* debug view checks it: every surface becomes a white metal of its own roughness in a uniform white environment, so the correct image is uniformly white.

![White furnace test: single scattering against multiple scattering](media/furnace.jpg)

*White furnace test on the material grid: without the compensation (left), the rough spheres lose energy and darken; with it (right), they disappear into the uniform white, as energy conservation requires.*

**Materials.** Each shader decodes its textures into one `Surface` (diffuse albedo, $F_0$, roughness, AO, emission). The textures hold **physically valid values**: dielectrics have $F_0 \approx 0.04$, metals have no diffuse color, albedos lie between 0.03 and 0.9. When an asset's texture was wrong, the data was fixed, never the shader. The debug panel's *validation* view highlights any value no real material has.

## Shadows

- A 4096² sun shadow map with hardware PCF (comparison sampler), fitted to the culling camera's view.
- **Cached static layer**: static objects are rendered into a cache only when the sun changes; every frame copies it and draws only the moving objects (characters, crane wheels) on top. The pass went from 2.9 ms to 0.4 ms.
- Characters cast shadows through their own skinned shadow pipeline (4 joint weights, alpha-tested).

## Water, terrain, vegetation

- **Water** goes through the same `shadeSurface()`: a dielectric ($F_0$ 0.02) with the ripples' roughness, reflecting the prefiltered sky, the sun's glints (shadowed by the shore) and the torches through the GGX lobe. A sine wave displaces the surface, and two scrolling normal maps make the ripples.
- **Terrain**: mask-based blending of two texture sets with detail tiling and AO. Rotated copies of the terrain tiles ring the lake with hills, so no edge of the world shows from the ground or from a flight over the village.
- **Grass and foliage**: alpha-tested, animated by the wind in the vertex shader, lit by the same BRDF.

## GPU particles

<!-- PARTICLES: written ahead of the implementation (docs/improvements/03.gpu-particles); check every claim and replace the placeholder image when chapter 03 lands -->

![The night feast: bonfires with flames, smoke and embers](media/particles-bonfire.jpg)

*The bonfires at the night feast.*

The fires are simulated on the GPU and drawn into the HDR frame, so the bloom, the exposure and the tone mapping treat them like any other light.

- **Simulation in a compute shader**: one pool of particles in a storage buffer, with per-emitter rings (no atomics). Forces: buoyancy, drag towards the wind, curl noise for turbulence (Bridson 2007). It is deterministic: a counter-based hash and a fixed time step, so captures are reproducible.
- **Three classes**: flames (emissive, in nits), smoke (lit), embers (very bright, streaked by their motion).
- **Rendering**: camera-facing billboards from a sprite atlas, premultiplied alpha with one blend state for fire and smoke; flames and smoke **sorted by depth** with a bitonic sort in shared memory.
- **Soft particles**: each billboard fades where it meets the scene's depth, so the flames sink into the logs instead of cutting them with a hard line.
- **Lit smoke**: smoke is lit per particle in the simulation kernel by the sun (with its shadow), the SH9 sky and the point lights: orange underneath from the fire, blue-grey against the sky.
- **Coupled to the lights**: the flame's luminance is calibrated against its point light's candela, and the flame and the light flicker with the same noise.
- **Data-driven**: presets in `scene.json`; an `emitter` component on any entity; emitters follow their entity's state (the torches light up at night or when used).

## How it is validated

- **Capture system** ([tools/capture](../tools/capture/README.md)): fixed shots and camera paths, rendered deterministically (fixed time step, same animation state), with frame and GPU timings. Every feature registers a toggle, so before/after comparisons are made **in the same build**. A browser explorer compares two captures (flip, slider, difference).
- **Debug views** in the panel: the decoded material (albedo, $F_0$, roughness, AO, normals), the *validation* view, the sky light alone, the specular occlusion, the probes' captures and influence boxes, the white furnace, false-color exposure stops, the bloom alone, invalid HDR pixels.
- **Numerical checks**: the GPU's DFG table is compared at load with the same integral on the CPU (`CG_LUTDEBUG`).

## References

- Ramamoorthi and Hanrahan 2001, *An Efficient Representation for Irradiance Environment Maps*.
- Walter et al. 2007, *Microfacet Models for Refraction through Rough Surfaces* (GGX).
- Bridson et al. 2007, *Curl-Noise for Procedural Fluid Flow*.
- Lagarde and Zanuttini 2012, *Local Image-based Lighting with Parallax-corrected Cubemaps*.
- Karis 2013, *Real Shading in Unreal Engine 4* (split sum, weighted resolve).
- Heitz 2014, *Understanding the Masking-Shadowing Function in Microfacet-Based BRDFs*.
- Lagarde and de Rousiers 2014, *Moving Frostbite to Physically Based Rendering*.
- Jimenez 2014, *Next Generation Post Processing in Call of Duty: Advanced Warfare* (bloom).
- Russell 2015, *Horizon Occlusion for Normal Mapped Reflections*.
- Narkowicz 2016 and Hill 2016, ACES fits; Sobotka, AgX.
- Fdez-Agüera 2019, *A Multiple-Scattering Microfacet Model for Real-Time Image-based Lighting*.
- Turquin 2019, *Practical Multiple Scattering Compensation for Microfacet Models*.
