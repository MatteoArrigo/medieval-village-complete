#version 450
#extension GL_GOOGLE_include_directive : require

#include "../lib/common.glsl"

layout(location = 0) in vec2 fragClip;

layout(location = 0) out vec4 outColor;

// The current environment's sky map (set 0: skyRadiance() in common.glsl); no material. frame.skyLod >= 0: the
// prefiltered cube map's level instead (the specular IBL's input, for checking it)
void main() {
    // A point of the pixel's view ray, relative to the camera (the near plane: depth 0), then its direction
    vec4 p = frame.skyInvViewProj * vec4(fragClip, 0.0, 1.0);
    vec3 dir = normalize(p.xyz / p.w);
    // Debug: the sky as the specular IBL sees it, one level of the prefiltered cube map (no disc, synthetic ground)
    if (frame.skyLod >= 0.0) {
        outColor = vec4(toTarget(textureLod(prefilteredMaps[frame.environment], dir, frame.skyLod).rgb * frame.skyScale), 1.0);
        return;
    }
    outColor = vec4(toTarget(skyRadiance(dir)), 1.0);
}
