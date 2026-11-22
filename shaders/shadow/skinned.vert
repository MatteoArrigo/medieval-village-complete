#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Shadow map vertex shader for the skinned meshes (VDchar): as shadow/rigid.vert, but the vertex is
 * moved by its joints (see lib/skinning.glsl) instead of the object's model matrix.
 */

#include "../lib/common.glsl"
#include "../lib/skinning.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNorm;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inTangent;
layout(location = 4) in uvec4 inJointIndex;
layout(location = 5) in vec4 inJointWeight;

layout(location = 0) out vec2 fragUV;     // for the alpha test of shadow/alphaTest.frag

void main() {
    SkinMatrices skin = skinMatrices(objects[OBJECT_INDEX], inJointIndex, inJointWeight);
    gl_Position = frame.lightVP * (skin.model * vec4(inPosition, 1.0));
    fragUV = inUV;
}
