/*
 * Lighting code shared by the fragment shaders of the lit surfaces (surface/*.frag and the water). Includes common.glsl
 * and brdf.glsl, not surface.glsl: everything about the fragment comes in the Surface (its position, its normals), so
 * shaders with another vertex interface (environment/water.frag) shade through it too.
 *
 *   shadowFactor()      sun shadow from the shadow map, with percentage-closer filtering
 *   decodeNormal()      a normal map's texel -> tangent space (tangentFrame(): surface.glsl)
 *   directLighting()    sun + point lights, through the BRDF (brdfCos in brdf.glsl)
 *   skyIrradiance()     the sky's irradiance on a normal: SH9 (diffuse image-based lighting) or the constant E_sky
 *   ambientLighting()   the sky's light reflected by the diffuse albedo
 *   skyLighting()       the sky's light reflected by the whole BRDF: diffuse IBL + specular IBL (split sum)
 *   shadeSurface()      what every lit surface writes: debug views, or emission + ambient + direct, exposed
 */

#ifndef LIGHTING_GLSL
#define LIGHTING_GLSL

#include "common.glsl"
#include "brdf.glsl"

// ---------------------------------------------------------------------------------------------------
// Shadows
// ---------------------------------------------------------------------------------------------------

const float SHADOW_BIAS = 0.001;    // depth offset against shadow acne

/* Fraction of sun light reaching the fragment at P (world space): 1 fully lit, 0 fully in shadow.
 *   0. the shadow map covers only the points closer than SunShadowBox::DISTANCE (frame.shadowDistance) to the
 *      camera: the shadows fade out over the last 20% of that distance, so their end is not a hard edge
 *   1. light clip space -> NDC (divide by w; the sun projection is orthographic, so w = 1 anyway)
 *   2. NDC xy [-1,1] -> shadow map UV [0,1]; outside the shadow map the fragment is lit
 *   3. percentage-closer filtering on a (2 * pcfRadius / pcfStride + 1)^2 grid of texels: each lookup on
 *      the comparison sampler COMPARES the fragment depth (minus the bias) with the stored depth and
 *      returns 1 if lit, 0 if in shadow (with LINEAR filtering, averaged over the 4 nearest texels).
 *      The average of the lookups is the lit fraction, which gives soft shadow edges. */
float shadowFactor(sampler2DShadow shadowMap, vec4 posLightSpace, vec3 P, int pcfRadius, int pcfStride) {
    float fade = smoothstep(0.8, 1.0, distance(P, frame.shadowFocus) / frame.shadowDistance);
    if (fade >= 1.0)
        return 1.0;

    vec3 p = posLightSpace.xyz / posLightSpace.w;
    p.xy = p.xy * 0.5 + 0.5;
    if (any(lessThan(p.xy, vec2(0.0))) || any(greaterThan(p.xy, vec2(1.0))))
        return 1.0;

    vec2 texelSize = 1.0 / vec2(textureSize(shadowMap, 0));
    float lit = 0.0;
    int samples = 0;
    for (int x = -pcfRadius; x <= pcfRadius; x += pcfStride) {
        for (int y = -pcfRadius; y <= pcfRadius; y += pcfStride) {
            lit += texture(shadowMap, vec3(p.xy + vec2(x, y) * texelSize, p.z - SHADOW_BIAS));
            samples++;
        }
    }
    return mix(lit / float(samples), 1.0, fade);
}

// ---------------------------------------------------------------------------------------------------
// Normal mapping
// ---------------------------------------------------------------------------------------------------

// Tangent-space normal stored in a texel: each component remapped from [0,1] to [-1,1]
vec3 decodeNormal(vec4 texel) {
    return texel.xyz * 2.0 - 1.0;
}

// ---------------------------------------------------------------------------------------------------
// Light loop
// ---------------------------------------------------------------------------------------------------

/* The sky's irradiance (lux) on a surface of normal N (unit, world space). frame.ibl = 1: the SH9 projection of the
 * environment (docs/improvements/02.ibl-pbr/03-diffuse-ibl.md): the sky without the sun's disc (the sun light carries
 * it, with its shadow), and the ground below the horizon; E(n) = sum c_i Y_i(n), the basis of SphericalHarmonics.hpp,
 * clamped at 0 against ringing. frame.ibl = 0: the constant E_sky of the horizontal ground, for every normal */
vec3 skyIrradiance(vec3 N) {
    if (frame.ibl == 0)
        return frame.ambient;
    vec3 E = frame.irradianceSH[0].rgb * 0.282095
           + frame.irradianceSH[1].rgb * (0.488603 * N.x)
           + frame.irradianceSH[2].rgb * (0.488603 * N.y)
           + frame.irradianceSH[3].rgb * (0.488603 * N.z)
           + frame.irradianceSH[4].rgb * (1.092548 * N.x * N.z)
           + frame.irradianceSH[5].rgb * (1.092548 * N.x * N.y)
           + frame.irradianceSH[6].rgb * (1.092548 * N.y * N.z)
           + frame.irradianceSH[7].rgb * (0.315392 * (3.0 * N.y * N.y - 1.0))
           + frame.irradianceSH[8].rgb * (0.546274 * (N.x * N.x - N.z * N.z));
    return max(E, vec3(0.0));
}

/* The sky's light reflected by a Lambertian surface: albedo * occlusion * E(N) / pi */
vec3 ambientLighting(vec3 albedo, vec3 N, float occlusion) {
    return albedo * occlusion * skyIrradiance(N) / PI;
}

/* The sky's radiance seen in direction R by a lobe of perceptual roughness r (nits): the level r * specularLevels of
 * the current environment's prefiltered cube map (render/SkyIBL), times the map's scale */
vec3 prefilteredRadiance(vec3 R, float roughness) {
    return textureLod(prefilteredMaps[frame.environment], R, roughness * frame.specularLevels).rgb * frame.skyScale;
}

/* The weight of reflection probe i at P: 1 inside its influence box (oriented: P is taken to the box's own axes),
 * falling to 0 over its fade margin (the w of probePosition) towards the box's sides. Only along its local x and z: its
 * floor and ceiling (local y) are hard limits (the floor is just under the ground, which must keep the whole weight) */
float probeWeight(int i, vec3 P) {
    vec3 d = P - frame.probeInfluenceCenter[i].xyz;
    vec3 l = vec3(dot(frame.probeInfluenceAxes[3 * i].xyz, d), dot(frame.probeInfluenceAxes[3 * i + 1].xyz, d),
                  dot(frame.probeInfluenceAxes[3 * i + 2].xyz, d));
    vec3 h = frame.probeInfluenceHalf[i].xyz;
    if (abs(l.y) > h.y)
        return 0.0;
    float inside = min(h.x - abs(l.x), h.z - abs(l.z));
    return clamp(inside / frame.probePosition[i].w, 0.0, 1.0);
}

/* Parallax correction (Lagarde and Zanuttini 2012): the probe's cube map is the scene seen from its capture point, so
 * the direction to look it up is from there to where the reflected ray R from P meets the surroundings, approximated
 * by the probe's box: the farthest of the two slabs' crossings along each axis, the nearest of the three */
vec3 probeDirection(int i, vec3 P, vec3 R) {
    vec3 lo = frame.probeBoxMin[i].xyz, hi = frame.probeBoxMax[i].xyz;
    vec3 invR = 1.0 / (R + vec3(1e-6) * sign(R) + vec3(1e-9));
    vec3 tFar = max((hi - P) * invR, (lo - P) * invR);
    float t = max(min(min(tFar.x, tFar.y), tFar.z), 0.0);
    return P + t * R - frame.probePosition[i].xyz;
}

/* The radiance reflected in direction R by a lobe of roughness r at P (nits): the reflection probes whose influence
 * contains P, in their list order, each taking its weight of what the previous ones left, then the sky for the rest.
 * The probes' values were pre-exposed at the capture: divided by its exposure */
vec3 reflectedRadiance(vec3 P, vec3 R, float roughness) {
    vec3 L = vec3(0.0);
    float covered = 0.0;
    if (frame.probesOn != 0) {
        for (int i = 0; i < frame.probeCount && covered < 1.0; i++) {
            float w = probeWeight(i, P) * (1.0 - covered);
            if (w <= 0.0) continue;
            vec3 d = probeDirection(i, P, R);
            L += w * textureLod(probeMaps[frame.probeBase + i], d, roughness * frame.specularLevels).rgb / frame.probeExposure;
            covered += w;
        }
    }
    return L + (1.0 - covered) * prefilteredRadiance(R, roughness);
}

/* The GGX lobe's directional albedo split by Schlick's Fresnel, (A, B): E_s = F0 A + B (dfgLut, render/SkyIBL) */
vec2 dfgTerms(float NdotV, float roughness) {
    return texture(dfgLut, vec2(NdotV, roughness)).rg;
}

/* How much of the sky the specular lobe sees (docs/improvements/02.ibl-pbr/06-occlusion-and-local-probes.md 6.3, 4.8):
 *  - specular occlusion (Lagarde and de Rousiers 2014): the AO is the visible share of the cosine-weighted hemisphere;
 *    a lobe narrower than that, looking out of the crevice (N.V large), sees more of the sky, a wide one about the AO:
 *    s = saturate((N.V + ao)^(2^(-16 alpha - 1)) - 1 + ao), alpha = roughness^2
 *  - horizon occlusion (Russell 2015, as in Filament): a normal map can bend the reflected direction R below the
 *    geometric surface, into the object, where the cube map would still return the sky (bright rims on the lower
 *    side of bumps): h = saturate(1 + 1.1 R.Ng)^2
 * Both are 1 with frame.specOcclusion = 0 */
float specularOcclusion(Surface s, float ao) {
    if (frame.specOcclusion == 0)
        return 1.0;
    float NdotV = max(dot(s.N, s.V), 0.0);
    float r = max(s.roughness, MIN_ROUGHNESS);
    float so = clamp(pow(NdotV + ao, exp2(-16.0 * r * r - 1.0)) - 1.0 + ao, 0.0, 1.0);
    float h = clamp(1.0 + 1.1 * dot(reflect(-s.V, s.N), s.Ng), 0.0, 1.0);
    return so * h * h;
}

/* The light of the sky reflected towards the eye, through the whole BRDF (docs/improvements/02.ibl-pbr/04-specular-ibl.md):
 *   specular: the split sum (Karis 2013), E_s * L_prefiltered(R, r) with E_s = F0 A + B, R the reflected view,
 *             times the specular occlusion; L_prefiltered from the reflection probes around P, or the sky
 *   diffuse:  albedo * (1 - E_s) * occlusion * E(N) / pi: the light the specular lobe did not reflect
 * frame.ibl < 2: the diffuse term alone, as before the specular IBL (comparisons) */
vec3 skyLighting(Surface s, float occlusion, bool furnace) {
    if (frame.ibl < 2 && !furnace)
        return ambientLighting(s.diffuse, s.N, occlusion);
    float NdotV = max(dot(s.N, s.V), 1e-4);
    float r = max(s.roughness, MIN_ROUGHNESS);
    vec2 AB = dfgTerms(NdotV, r);
    vec3 Es = s.F0 * AB.x + AB.y;
    // The white furnace (debug view 11): a uniform environment of radiance 1, whose irradiance is pi
    vec3 Lpref = furnace ? vec3(1.0) : reflectedRadiance(s.P, reflect(-s.V, s.N), r);
    vec3 E = furnace ? vec3(PI) : skyIrradiance(s.N);
    vec3 specular = Es * Lpref * (furnace ? 1.0 : specularOcclusion(s, occlusion));
    if (frame.multiScatter == 0)
        return s.diffuse * (1.0 - Es) * occlusion * E / PI + specular;
    /* Multiple scattering (Fdez-Aguera 2019, file 4.6): the white lobe reflects E_ss = A + B once, and the light it
     * loses, E_ms = 1 - E_ss, bounces between the microfacets and leaves after more reflections, each one tinted by the
     * average Fresnel F_avg: F_ms = E_s F_avg / (1 - E_ms F_avg). Having bounced several times it is spread like a
     * diffuse reflection, so it is lit by the irradiance; the diffuse albedo gets exactly what the specular did not
     * take, 1 - E_s - F_ms E_ms */
    float Ess = AB.x + AB.y, Ems = 1.0 - Ess;
    vec3 Favg = s.F0 + (1.0 - s.F0) / 21.0;
    vec3 Fms = Es * Favg / (1.0 - Ems * Favg);
    vec3 kD = s.diffuse * (1.0 - Es - Fms * Ems);
    return (Fms * Ems + kD) * occlusion * E / PI + specular;
}

/* The multiple-scattering compensation of the lights' specular lobe (Turquin 2019): single-scattering GGX reflects only
 * E_ss = A + B of a white lobe's light, the rest is lost between the microfacets (rough metals look too dark); scaling
 * the lobe by 1 + F0 (1 / E_ss - 1) gives back that energy, tinted by F0. Only for GGX (frame.brdf = 2): the table is
 * GGX's */
vec3 energyCompensation(Surface s) {
    if (frame.multiScatter == 0 || frame.brdf != 2)
        return vec3(1.0);
    vec2 AB = dfgTerms(max(dot(s.N, s.V), 1e-4), max(s.roughness, MIN_ROUGHNESS));
    return 1.0 + s.F0 * (1.0 / max(AB.x + AB.y, 1e-3) - 1.0);
}

/* Light reflected towards the eye from the sun (attenuated by its shadow) and from the point lights
 * (inverse-square distance attenuation). */
vec3 directLighting(Surface s, float sunShadow) {
    vec3 comp = energyCompensation(s);
    vec3 Lo = brdfCos(s, normalize(frame.sunDirection), comp) * frame.sunIlluminance * sunShadow;
    for (int i = 0; i < frame.pointLightCount; ++i) {
        vec3 color = frame.pointLightColors[i].rgb;
        // PERFORMANCE: a switched-off torch (black color) gives exactly zero contribution: skip it
        // (all the torches are off during the day). The branch is uniform, hence cheap.
        if (color == vec3(0.0)) continue;
        vec3 toLight = frame.pointLightPositions[i].xyz - s.P;
        float dist2 = dot(toLight, toLight);
        Lo += brdfCos(s, toLight * inversesqrt(dist2), comp) * color / dist2;
    }
    return Lo;
}

// ---------------------------------------------------------------------------------------------------
// Debug views
// ---------------------------------------------------------------------------------------------------

/* The value v as the display shows it: the swapchain encodes what the final pass writes with the sRGB curve, so a
 * debug view of a number (F0, roughness, occlusion, a normal's components) writes its decoded value, and the pixel's
 * 8-bit code is round(255 v) */
vec3 displayValue(vec3 v) {
    v = clamp(v, 0.0, 1.0);
    return mix(v / 12.92, pow((v + 0.055) / 1.055, vec3(2.4)), step(0.04045, v));
}

/* Debug views selected by frame.lightingView (returns false if none is active). They are written as they are: the
 * final pass passes them through, without exposure or tone mapping.
 *   1: sun shadow only: white where lit, black in shadow
 *   2: white within 4 units of a point light, black elsewhere
 *   3: diffuse albedo (linear, so it looks like the texture)    4: F0 (the value)
 *   5: perceptual roughness (the value)                          6: occlusion of the ambient light (the value)
 *   7: shading normal in world space (n * 0.5 + 0.5)
 *   9: the sky's light only, on a white Lambertian surface: occlusion * E(N) / pi (in shadeSurface: unlike the
 *      others it is exposed and tone mapped like the image)
 *  10: the sky's reflections only: the specular IBL of the surface (in shadeSurface, exposed and tone mapped)
 *  11: the white furnace test (in shadeSurface): a white metal of the surface's roughness in a uniform environment
 *  12: the specular occlusion (in shadeSurface): the share of the reflection the specular and horizon occlusion keep
 *  13: a reflection probe's capture projected on the scene (in shadeSurface, exposed): the check of the capture
 *  14: mirror: every surface a smooth white metal reflecting the probes and the sky (in shadeSurface, exposed)
 *  15: the reflection probes' influence (in shadeSurface, a value): red, green, blue, yellow for probes 0-3
 *   8: validation (docs/improvements/02.ibl-pbr/02-materials.md, 2.6): what no real material has. Magenta: F0 between
 *      0.08 and 0.5 (neither a dielectric nor a metal); yellow: a metal (F0 >= 0.5) with a diffuse color; red:
 *      diffuse albedo above 0.9; blue: below 0.03 (the dielectrics); grey: plausible (the albedo's luminance) */
bool debugView(Surface s, float occlusion, float sunShadow, out vec4 color) {
    switch (frame.lightingView) {
    case 1:
        color = vec4(vec3(sunShadow), 1.0);
        return true;
    case 2:
        color = vec4(0.0, 0.0, 0.0, 1.0);
        for (int i = 0; i < frame.pointLightCount; ++i) {
            if (distance(frame.pointLightPositions[i].xyz, s.P) < 4.0) {
                color = vec4(1.0);
                break;
            }
        }
        return true;
    case 3: color = vec4(s.diffuse, 1.0); return true;
    case 4: color = vec4(displayValue(s.F0), 1.0); return true;
    case 5: color = vec4(displayValue(vec3(s.roughness)), 1.0); return true;
    case 6: color = vec4(displayValue(vec3(occlusion)), 1.0); return true;
    case 7: color = vec4(displayValue(s.N * 0.5 + 0.5), 1.0); return true;
    case 8: {
        const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);
        float f0 = dot(s.F0, LUMA), albedo = dot(s.diffuse, LUMA);
        if (f0 > 0.08 && f0 < 0.5)       color = vec4(1.0, 0.0, 1.0, 1.0);
        else if (f0 >= 0.5)              color = albedo > 0.04 ? vec4(1.0, 1.0, 0.0, 1.0) : vec4(displayValue(vec3(f0 * 0.5)), 1.0);
        else if (albedo > 0.9)           color = vec4(1.0, 0.0, 0.0, 1.0);
        else if (albedo < 0.03)          color = vec4(0.0, 0.2, 1.0, 1.0);
        else                             color = vec4(displayValue(vec3(albedo)), 1.0);
        return true;
    }
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------
// The color of a lit surface
// ---------------------------------------------------------------------------------------------------

/* What every lit surface writes: the active debug view, or its emission plus the light it reflects (the sky's
 * light through the BRDF, its diffuse part attenuated by the occlusion; the sun, attenuated by its shadow; the point lights), exposed for the
 * render target (toTarget). */
vec4 shadeSurface(Surface s, float occlusion, float sunShadow, vec3 emission) {
    vec4 color;
    if (debugView(s, occlusion, sunShadow, color))
        return color;
    if (frame.lightingView == 9)
        return vec4(toTarget(ambientLighting(vec3(1.0), s.N, occlusion)), 1.0);
    if (frame.lightingView == 10) {
        Surface m = s;
        m.diffuse = vec3(0.0);
        return vec4(toTarget(skyLighting(m, occlusion, false)), 1.0);
    }
    if (frame.lightingView == 11) {
        // The white furnace test: a white metal (F0 = 1, no diffuse) with the surface's roughness, in a uniform
        // environment of radiance 1, without occlusion. An energy-conserving BRDF that loses nothing reflects exactly
        // 1 (white): single scattering is darker at high roughness, multiple scattering brings it back to 1. Written as
        // a value (the 8-bit code is 255 * the reflected radiance)
        Surface m = s;
        m.diffuse = vec3(0.0);
        m.F0 = vec3(1.0);
        return vec4(displayValue(skyLighting(m, 1.0, true)), 1.0);
    }
    if (frame.lightingView == 13) {
        // A probe's capture projected back on the scene: each surface shows what the probe saw in its direction. Near
        // the probe the image matches the normal one (the faces' orientation, the exposure); farther, its occluded
        // parts show what stands in front of them
        int i = clamp(frame.probeDebug, 0, max(frame.probeCount - 1, 0));
        if (frame.probeCount == 0)
            return vec4(0.0, 0.0, 0.0, 1.0);
        vec3 d = s.P - frame.probePosition[i].xyz;
        return vec4(toTarget(textureLod(probeMaps[frame.probeBase + i], d, 0.0).rgb / frame.probeExposure), 1.0);
    }
    if (frame.lightingView == 14) {
        // Mirror: every surface a smooth white metal, lit by its reflections only (probes and sky), exposed: where the
        // probes are used, how their parallax correction places the yard in the reflections
        Surface m = s;
        m.diffuse = vec3(0.0);
        m.F0 = vec3(1.0);
        m.roughness = MIN_ROUGHNESS;
        return vec4(toTarget(skyLighting(m, 1.0, false)), 1.0);
    }
    if (frame.lightingView == 15) {
        // The probes' influence (a value): red, green, blue, yellow for the weights of probes 0, 1, 2, 3 (in the list
        // order of scene.json), grey where the sky is reflected
        const vec3 PROBE_COLORS[4] = vec3[4](vec3(1, 0, 0), vec3(0, 1, 0), vec3(0, 0, 1), vec3(1, 1, 0));
        vec3 c = vec3(0.0);
        float covered = 0.0;
        for (int i = 0; i < min(frame.probeCount, 4); i++) {
            float w = probeWeight(i, s.P) * (1.0 - covered);
            c += w * PROBE_COLORS[i];
            covered += w;
        }
        return vec4(displayValue(c + (1.0 - covered) * 0.25), 1.0);
    }
    if (frame.lightingView == 12) {
        // The specular occlusion (the value: white = the reflection sees the whole sky)
        Surface m = s;
        return vec4(displayValue(vec3(frame.specOcclusion == 0 ? 1.0 : specularOcclusion(m, occlusion))), 1.0);
    }
    return vec4(toTarget(emission + skyLighting(s, occlusion, false) + directLighting(s, sunShadow)), 1.0);
}

#endif
