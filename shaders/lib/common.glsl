/*
 * Declarations shared by all the scene shaders (included with GL_GOOGLE_include_directive).
 *
 * Set 0 is the same for every pipeline and is bound once per frame:
 *   binding 0: FrameUBO    - data equal for all the objects (camera, lights, time, debug)
 *   binding 1: Objects[]   - per-object data (world/normal matrices, joints, user and material indices)
 *   binding 2: Visible[]   - indices of the visible objects: instance i of a draw call is the
 *                            object Visible[gl_InstanceIndex] (gl_InstanceIndex includes firstInstance)
 *   binding 3: Joints[]    - per-joint matrices of the skinned characters
 *   binding 4: Materials[] - packed parameters of every material (see TechniqueLibrary.cpp for the
 *                            meaning of p[0], p[1] in each technique)
 *   binding 5: skyMaps[]   - the environments' HDR sky maps (scene.json "environments"): read through
 *                            skyRadiance()
 *   binding 6: prefilteredMaps[] - their prefiltered cube maps (specular IBL, render/SkyIBL)
 *   binding 7: dfgLut      - the DFG lookup table of the specular IBL
 *   binding 8: probeMaps[] - the reflection probes' prefiltered cube maps (render/ReflectionProbes)
 * Set 1 is the material: the textures of the technique (see each fragment shader).
 *
 * Other shared files: lib/surface.glsl (vertex -> fragment interface of the lit surfaces), lib/skinning.glsl
 * (skinned meshes), lib/lighting.glsl (shadows, normal mapping, BRDF terms, light loop).
 * Every file in lib/ has an include guard and includes the files it depends on, so a shader can
 * include any of them, in any order. Shaders include them with paths relative to their own folder
 * ("../lib/common.glsl").
 */

#ifndef COMMON_GLSL
#define COMMON_GLSL

#include "math.glsl"

#define MAX_POINT_LIGHTS 64
#define MAX_ENVIRONMENTS 8      // = Environment::MAX
#define MAX_PROBES 4            // = ReflectionProbes::MAX
#define MAX_PROBE_MAPS 32       // = ReflectionProbes::MAPS: MAX_PROBES per environment

layout(set = 0, binding = 0) uniform FrameUBO {
    mat4 viewProj;          // camera view-projection
    mat4 lightVP;           // sun view-projection (shadow map)
    mat4 skyInvViewProj;    // clip space -> view direction (inverse of the camera's rotation and projection)
    // std140: each vec3 is followed by a float that fills its 16 bytes. The light values are physical (lux, nits,
    // candela per channel); the exposure is applied when the shaders write their result (toTarget)
    vec3 sunDirection;      // towards the sun (unit)
    float time;             // seconds
    vec3 sunIlluminance;    // rgb illuminance on a surface facing the sun
    float exposure;         // the camera's exposure multiplier, 1 / (1.2 * 2^EV100): applied by toTarget()
    vec3 ambient;           // the sky's illuminance on the ground, E_sky (Environment::ambient)
    float skyScale;         // from the HDR sky map's pixels to nits
    vec3 eyePos;            // camera position
    float skyYaw;           // rotation of the sky map around Y (radians): puts its sun where the sun light is
    vec3 shadowFocus;       // point the shadow map is centered on (the camera)
    float shadowDistance;   // radius around it where the shadows are guaranteed
    int environment;        // index of the current environment (its sky maps)
    int pointLightCount;
    int lightingView;       // lighting debug view: 0 off, 1 sun shadow, 2 point-light range, 3-8 material, 9-15 sky light / furnace / spec. occlusion / probes only (lighting.glsl)
    int hdrSky;             // 1: the HDR sky; 0: the same sky clipped and quantized as an 8-bit image (comparisons)
    float emission;         // 1: emissive materials on, 0: off (comparisons)
    float pad1;
    int brdf;               // the specular distribution (brdfCos in brdf.glsl): 0 Blinn-Phong, 1 GGX at Blinn-Phong's highlight size, 2 GGX (alpha = roughness^2)
    int ibl;                // the sky's diffuse light: 0 constant ambient (frame.ambient), 1 SH9 irradiance (irradianceSH), 2 + specular IBL (skyLighting)
    vec4 pointLightPositions[MAX_POINT_LIGHTS];     // xyz (w unused)
    vec4 pointLightColors[MAX_POINT_LIGHTS];        // rgb: intensity in candela per channel; black = off
    vec4 irradianceSH[9];   // rgb: the sky's irradiance coefficients in lux (SH9, include/render/SphericalHarmonics.hpp)
    float specularLevels;   // the prefiltered cube maps' last level: lod = roughness * specularLevels
    float skyLod;           // debug: >= 0 draws the sky from that level of the prefiltered cube map (sky.frag)
    int multiScatter;       // 1: the GGX lobe's multiple scattering compensated (energyCompensation in lighting.glsl)
    int specOcclusion;      // 1: the specular IBL attenuated by the specular and horizon occlusion (specularOcclusion)
    // The reflection probes (render/ReflectionProbes): their maps are probeMaps[probeBase + i]
    vec4 probePosition[MAX_PROBES];     // xyz: the capture point; w: the influence's fade margin (m)
    vec4 probeBoxMin[MAX_PROBES];       // xyz: the parallax box
    vec4 probeBoxMax[MAX_PROBES];
    vec4 probeInfluenceCenter[MAX_PROBES];      // xyz: the influence box (oriented): its center,
    vec4 probeInfluenceHalf[MAX_PROBES];        // its half size,
    vec4 probeInfluenceAxes[3 * MAX_PROBES];    // and its local x, y, z axes (unit, world space)
    int probeCount;
    int probeBase;          // the current environment's first map
    int probesOn;           // 1: the reflections read the probes; 0: the sky only (and while capturing them)
    float probeExposure;    // the exposure multiplier the current environment's probes were captured with
    int probeDebug;         // debug view 13: the probe whose capture is projected on the scene
    int pad4, pad5, pad6;
} frame;

struct ObjectData {
    mat4 model;         // world matrix
    mat4 normal;        // inverse transpose of the world matrix
    ivec4 i0;           // x: first joint, y: joints count, z: user integer (e.g. light index), w: material index
};

layout(std430, set = 0, binding = 1) readonly buffer ObjectsBuffer {
    ObjectData objects[];
};

layout(std430, set = 0, binding = 2) readonly buffer VisibleBuffer {
    uint visible[];
};

struct JointData {
    mat4 model;
    mat4 normal;
};

layout(std430, set = 0, binding = 3) readonly buffer JointsBuffer {
    JointData joints[];
};

struct MaterialData {
    vec4 p[4];          // packed parameters: their meaning depends on the technique
};

layout(std430, set = 0, binding = 4) readonly buffer MaterialsBuffer {
    MaterialData materials[];
};

// Index of the object drawn by the current instance (vertex shader only)
#define OBJECT_INDEX (visible[gl_InstanceIndex])

/* UNITS: everything the shaders compute is physical and photometric: the frame's light values (sun and ambient: lux;
 * point lights: candela per channel; the sky map times frame.skyScale: nits) and the materials' emission (nits). The
 * resulting luminance in nits goes through toTarget() when written: the camera's exposure is applied there, once */

layout(set = 0, binding = 5) uniform sampler2D skyMaps[MAX_ENVIRONMENTS];
/* The specular image-based lighting (render/SkyIBL, docs/improvements/02.ibl-pbr/04-specular-ibl.md): per environment,
 * the sky convolved with the GGX lobe, level m for perceptual roughness m / specularLevels, in the world's axes, without
 * the sun's disc, in the map's units (times frame.skyScale: nits); and the GGX lobe's directional albedo (A, B) over
 * (N.V, roughness) */
layout(set = 0, binding = 6) uniform samplerCube prefilteredMaps[MAX_ENVIRONMENTS];
layout(set = 0, binding = 7) uniform sampler2D dfgLut;
/* The reflection probes' prefiltered cube maps (render/ReflectionProbes): the scene seen from fixed points, prefiltered
 * like the sky, pre-exposed (divide by frame.probeExposure) */
layout(set = 0, binding = 8) uniform samplerCube probeMaps[MAX_PROBE_MAPS];


/* PRE-EXPOSURE: the scene's luminance spans from ~10^9 nits (the sun's disc) to ~10^-4 (a wall under a moonless
 * sky), far beyond the half-float render target (max 65504, ~3 significant digits). So the camera's exposure is
 * applied BEFORE the write, here, instead of in the final pass: every scene shader writes toTarget(luminance), which
 * lands around 1. The shaders' own math is 32-bit float and works in physical units. The clamp keeps the brightest
 * pixels (the sun's disc, its glints) finite in the target */
const float TARGET_MAX = 60000.0;
vec3 toTarget(vec3 luminance) {
    return min(luminance * frame.exposure, vec3(TARGET_MAX));
}

/* The sky as an 8-bit sRGB image would hold it, at the current exposure: clipped at white, quantized to 256 levels
 * of the sRGB curve (the comparison of frame.hdrSky = 0: the same sky, without its dynamic range) */
vec3 eightBitSky(vec3 luminance) {
    vec3 c = clamp(luminance * frame.exposure, 0.0, 1.0);
    vec3 srgb = mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
    srgb = round(srgb * 255.0) / 255.0;
    c = mix(srgb / 12.92, pow((srgb + 0.055) / 1.055, vec3(2.4)), step(0.04045, srgb));
    return c / frame.exposure;
}

/* Radiance of the sky in direction dir (world space), in nits: the current environment's map times frame.skyScale,
 * turned by frame.skyYaw radians around Y (to put the map's sun where the sun light is). With frame.hdrSky = 0, as
 * an 8-bit image would hold it (eightBitSky) */
vec3 skyRadiance(vec3 dir) {
    float c = cos(frame.skyYaw), s = sin(frame.skyYaw);
    vec3 d = vec3(c * dir.x + s * dir.z, dir.y, -s * dir.x + c * dir.z);     // rotation by yaw around Y
    vec3 L = texture(skyMaps[frame.environment], dirToEquirectUV(d)).rgb * frame.skyScale;
    return frame.hdrSky == 0 ? eightBitSky(L) : L;
}

#endif
