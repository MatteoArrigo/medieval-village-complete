#version 450
#extension GL_GOOGLE_include_directive : require

#include "../lib/common.glsl"

layout(location = 0) in vec3 fragDir;

layout(location = 0) out vec4 outColor;

// The current environment's sky map (set 0: skyRadiance() in common.glsl); no material textures
void main() {
    outColor = vec4(skyRadiance(normalize(fragDir)), 1.0);
}
