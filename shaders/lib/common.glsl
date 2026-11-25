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
 *   binding 5: skyMaps[]   - the environments' HDR sky maps (scene.json "environments"), binding 6 their
 *                            8-bit versions: read through skyRadiance()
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

#define MAX_POINT_LIGHTS 64
#define MAX_ENVIRONMENTS 8      // = Environment::MAX

layout(set = 0, binding = 0) uniform FrameUBO {
    mat4 viewProj;      // camera view-projection
    mat4 lightVP;       // sun view-projection (shadow map)
    mat4 skyInvViewProj; // clip space -> view direction (inverse of the camera's rotation and projection)
    vec4 lightDir;      // xyz: direction towards the sun
    vec4 lightColor;
    vec4 eyePos;        // xyz: camera position
    /** Debug vector for shadow map rendering.
     * If debug.x == 1.0, the terrain and buildings render only white if lit and black if in shadow
     * If debug.x == 2.0, the terrain and buildings show only the point lights illumination */
    vec4 debug;
    vec4 params;        // x: time, y: 1 = emissive materials on, 0 = off (comparisons), z: pre-exposure (EXPOSURE)
    vec4 shadowFocus;   // xyz: point the shadow map is centered on (the camera), w: shadow distance
    ivec4 iparams;      // x: index of the current environment (its sky map), y: number of point lights
    vec4 sky;           // x: 1 = HDR sky maps (radiance), 0 = the 8-bit ones; y: scale to nits (pre-exposed); z: yaw (radians);
                        // w: share of the sun light that the sky map does not contain (Environment::sunOutsideSky)
    vec4 ambient;       // rgb: the sky's illuminance on the ground, E_sky (Environment::ambient): the ambient light
    // For padding reasons, positions are in vec4 format, but the last coordinate is not used
    vec4 pointLightPositions[MAX_POINT_LIGHTS];
    vec4 pointLightColors[MAX_POINT_LIGHTS];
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

/* UNITS: the light values of the frame are photometric (sun and ambient: lux; point lights: candela per channel; sky
 * map: nits after frame.sky.y), already multiplied by the camera's pre-exposure. Emitted luminance (materials, in
 * nits) must be multiplied by EXPOSURE by the shader that adds it */
#define EXPOSURE (frame.params.z)

// Index of the current environment (selects its sky map)
#define ENV_INDEX (frame.iparams.x)

layout(set = 0, binding = 5) uniform sampler2D skyMaps[MAX_ENVIRONMENTS];
layout(set = 0, binding = 6) uniform sampler2D skyMaps8bit[MAX_ENVIRONMENTS];

const float PI = 3.14159265359;

// Texture coordinates of a direction in an equirectangular (latitude-longitude) map: u from the
// angle around the Y axis, v from the elevation above the XZ plane
vec2 dirToEquirectUV(vec3 dir) {
    float yaw = -(atan(dir.x, dir.z) / (2.0 * PI) + 0.5);
    float pitch = -(atan(dir.y, length(dir.xz)) / PI + 0.5);
    return vec2(yaw, pitch);
}

// Largest sky radiance written: the scene target is half float (max 65504), and a scaled sun disc exceeds it
const float SKY_MAX = 60000.0;

/* Radiance of the sky in direction dir (world space), from the current environment's map, turned by frame.sky.z
 * radians around Y (to put the map's sun where the sun light is):
 *  - HDR (frame.sky.x = 1): the radiance map, scaled by frame.sky.y (each map has its own exposure)
 *  - otherwise the 8-bit version of the same sky (a tone-mapped image: values in [0, 1]), for comparisons */
vec3 skyRadiance(vec3 dir) {
    float c = cos(frame.sky.z), s = sin(frame.sky.z);
    vec3 d = vec3(c * dir.x + s * dir.z, dir.y, -s * dir.x + c * dir.z);     // rotation by yaw around Y
    if (frame.sky.x == 0.0)
        return texture(skyMaps8bit[ENV_INDEX], dirToEquirectUV(d)).rgb;
    return min(texture(skyMaps[ENV_INDEX], dirToEquirectUV(d)).rgb * frame.sky.y, vec3(SKY_MAX));
}

#endif
