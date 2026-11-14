#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : require

/**
 * Shadow Map Vertex Shader, specific for Character.
 *
 * It has same structure and purpose of shadowMapShader.vert for VDtan vertex descriptor. See it for greater details
 * Besides the input variables, the greater difference is the source of the model matrices:
 * For characters with multiple joints, each of its joint has its own model matrix (Joints buffer,
 * see common.glsl), and the computation of gl_Position takes into account the weights of each
 * coordinate (see CharacterVertex.vert)
 */

#include "common.glsl"

// VDchar Vertex Descriptor
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNorm;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inTan;
layout(location = 4) in uvec4 inJointIndex;
layout(location = 5) in vec4 inJointWeight;

layout(location = 0) out vec2 fragUV;

void main() {
    int base = objects[OBJECT_INDEX].i0.x;
    vec4 p = vec4(inPosition, 1.0);
    // NOTE: as in the original version of this shader, only the first three joint weights are used
    gl_Position = inJointWeight.x * (frame.lightVP * (joints[base + int(inJointIndex.x)].model * p));
    gl_Position += inJointWeight.y * (frame.lightVP * (joints[base + int(inJointIndex.y)].model * p));
    gl_Position += inJointWeight.z * (frame.lightVP * (joints[base + int(inJointIndex.z)].model * p));
    // NOTE: the original version of this shader never wrote fragUV (undefined value, in practice 0):
    // it is set explicitly to keep exactly the same alpha-test result in the fragment shader
    fragUV = vec2(0.0);
}
