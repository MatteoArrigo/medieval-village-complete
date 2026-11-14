#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : require

#include "common.glsl"

layout(location = 0) in vec3 inPosition;

layout(location = 0) out vec3 fragTexCoord;
layout(location = 1) out int texId;

void main()
{
    fragTexCoord = inPosition;
    vec4 pos = frame.skyMVP * vec4(inPosition, 1.0);
    // 3D normalized coordinates
    // Z = W = 1, so that the skybox is always at the farthest depth
    // This implies that the skybox is rendered only if no other object is in that direction
    gl_Position = pos.xyww;
    texId = frame.iparams.x;
}
