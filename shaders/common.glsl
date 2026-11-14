/*
 * Declarations shared by all the scene shaders (included with GL_GOOGLE_include_directive).
 *
 * Set 0 is the same for every pipeline and is bound once per frame:
 *   binding 0: FrameUBO    - data equal for all the objects (camera, lights, time, debug)
 *   binding 1: Objects[]   - per-object data (world/normal matrices, material factors)
 *   binding 2: Visible[]   - indices of the visible objects: instance i of a draw call is the
 *                            object Visible[gl_InstanceIndex] (gl_InstanceIndex includes firstInstance)
 *   binding 3: Joints[]    - per-joint matrices of the skinned characters
 * Set 1 is the material: the textures of the technique (see each fragment shader).
 */

#define MAX_POINT_LIGHTS 20
#define N_SUNLIGHTS 4

layout(set = 0, binding = 0) uniform FrameUBO {
    mat4 viewProj;      // camera view-projection
    mat4 lightVP;       // sun view-projection (shadow map)
    mat4 skyMVP;        // full transform of the skybox
    vec4 lightDir;      // xyz: direction towards the sun
    vec4 lightColor;
    vec4 eyePos;        // xyz: camera position
    /** Debug vector for shadow map rendering.
     * If debug.x == 1.0, the terrain and buildings render only white if lit and black if in shadow
     * If debug.x == 2.0, the terrain and buildings show only the point lights illumination */
    vec4 debug;
    vec4 params;        // x: time
    ivec4 iparams;      // x: index of the current sun light (sky / environment textures), y: number of point lights
    // For padding reasons, positions are in vec4 format, but the last coordinate is not used
    vec4 pointLightPositions[MAX_POINT_LIGHTS];
    vec4 pointLightColors[MAX_POINT_LIGHTS];
} frame;

struct ObjectData {
    mat4 model;         // world matrix
    mat4 normal;        // inverse transpose of the world matrix
    vec4 f0;            // rgb: diffuse factor, a: factor1 (glossiness / metallic / mask blend)
    vec4 f1;            // rgb: specular factor, a: factor2 (ambient occlusion / roughness / tiling)
    ivec4 i0;           // x: first joint, y: joints count, z: user integer (e.g. torch index)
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

// Index of the object drawn by the current instance (vertex shader only)
#define OBJECT_INDEX (visible[gl_InstanceIndex])
