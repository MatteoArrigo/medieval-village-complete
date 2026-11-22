#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Flame of a torch (vertex shader surface/rigid.vert): animated texture with an emission (glow and shimmer)
 * that follows the color of the torch's point light, so a switched-off torch shows only the texture.
 * Textures (set 1): burningText (rgb color, alpha = emission strength).
 */

#include "../lib/common.glsl"
#include "../lib/surface.glsl"

layout(location = 0) out vec4 outColor;

#define TIME        (frame.params.x)
#define TORCH_INDEX (userInt)

layout(set = 1, binding = 0) uniform sampler2D burningText;

const float glowStrength = 35.0;
void main() {
    vec3 torchColor = frame.pointLightColors[TORCH_INDEX].rgb;

    // Distortion effect based on time and UV coordinates, to simulate shimmering flames
    vec2 offset = 0.0075 * (1-fragUV.y) * vec2(sin(TIME*0.5 + fragUV.y*0.5), cos(TIME*1.0 + fragUV.x*1.0));
    offset *= 0.2*length(torchColor);
    vec4 texColor = texture(burningText, fragUV + offset);

    vec3 finalColor = texColor.rgb;

    // Flickering effect based on time and position
    float flicker = 0.8 + 0.4 * sin(TIME * 1.0 + fragPos.x * 0.3 - fragPos.y * 5.0);
    vec3 emissive = texColor.rgb * texColor.a * flicker * glowStrength;
    emissive *= 0.2*length(torchColor);
    finalColor += emissive;

    outColor = vec4(finalColor, 1.0);
}
