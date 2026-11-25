#version 450

/*
 * Final pass (render/PostProcess): converts the scene's HDR radiance into display values.
 * The output is LINEAR: the swap chain is _SRGB, so the hardware applies the sRGB encoding when storing.
 * For now each channel is clamped to [0, 1], which reproduces the old pipeline (no exposure, no tone mapping).
 */

layout(set = 0, binding = 0) uniform sampler2D hdrImage;   // resolved scene color, same size as the screen

layout(location = 0) in vec2 fragUV;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 c = texelFetch(hdrImage, ivec2(gl_FragCoord.xy), 0).rgb;
    outColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}
