#version 450
#extension GL_GOOGLE_include_directive : require

#include "../lib/common.glsl"

layout(location = 0) in vec3 fragDir;

layout(location = 0) out vec4 outColor;

// Material (set 1): equirectangular sky textures, one for each sun light: the old 8-bit ones and the HDR ones
layout(set = 1, binding = 0) uniform sampler2D skyMaps[N_SUNLIGHTS];
layout(set = 1, binding = 1) uniform sampler2D skyMapsHDR[N_SUNLIGHTS];

void main() {
    if (SUN_INDEX < 0 || SUN_INDEX >= N_SUNLIGHTS)
        discard;
    outColor = vec4(skyRadiance(skyMaps[SUN_INDEX], skyMapsHDR[SUN_INDEX], normalize(fragDir)), 1.0);
}
