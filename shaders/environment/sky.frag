#version 450
#extension GL_GOOGLE_include_directive : require

#include "../lib/common.glsl"

layout(location = 0) in vec3 fragDir;

layout(location = 0) out vec4 outColor;

// Material (set 1): one equirectangular sky texture for each sun light
layout(set = 1, binding = 0) uniform sampler2D skyMaps[N_SUNLIGHTS];

void main() {
    if (SUN_INDEX < 0 || SUN_INDEX >= N_SUNLIGHTS)
        discard;
    outColor = texture(skyMaps[SUN_INDEX], dirToEquirectUV(fragDir));
}
