#version 450
#extension GL_GOOGLE_include_directive : require

#include "../lib/common.glsl"

layout(location = 0) in vec3 inPosition;

layout(location = 0) out vec3 fragDir;     // direction of the sky seen through this point of the cube

void main() {
    fragDir = inPosition;
    vec4 pos = frame.skyMVP * vec4(inPosition, 1.0);
    // z = w gives depth 1 after the perspective divide: the sky is at the farthest depth, so it shows
    // only where no other object was drawn (compare op LESS_OR_EQUAL)
    gl_Position = pos.xyww;
}
