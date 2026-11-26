#version 450
#extension GL_GOOGLE_include_directive : require

#include "../lib/common.glsl"

layout(location = 0) in vec2 fragClip;

layout(location = 0) out vec4 outColor;

// The current environment's sky map (set 0: skyRadiance() in common.glsl); no material
void main() {
    // A point of the pixel's view ray, relative to the camera (the near plane: depth 0), then its direction
    vec4 p = frame.skyInvViewProj * vec4(fragClip, 0.0, 1.0);
    outColor = vec4(toTarget(skyRadiance(normalize(p.xyz / p.w))), 1.0);
}
