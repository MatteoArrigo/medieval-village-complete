#version 450
#extension GL_EXT_samplerless_texture_functions : require

/*
 * Resolve pass (render/PostProcess): MSAA scene color and depth -> single-sample images.
 *  - color: the average of the samples, plain (box filter, as the hardware resolve) or weighted (Karis 2013,
 *    docs/improvements/01.hdr/02 section 2.3). The tone mapping comes after the resolve, and a plain average of
 *    a very bright and a dark sample is dominated by the bright one: an edge pixel half sky (50) and half roof
 *    (0.1) averages to 25, which the tone mapper shows almost as white as the sky, so the edge looks aliased.
 *    Weighting each sample by w = 1 / (1 + max(r, g, b)) of its EXPOSED value behaves like "tone map, average,
 *    inverse tone map" (with a Reinhard-like curve): bright samples count less, the edge pixel lands between its
 *    two sides as it will be displayed, and the result is still scene radiance for the passes after it.
 *  - depth: sample 0, written as the fragment's depth. The final pass tests the debug lines against it.
 * The inputs are images without a sampler (SAMPLED_IMAGE descriptors): multisampled images cannot be filtered,
 * they are only read sample by sample with texelFetch (GL_EXT_samplerless_texture_functions).
 */

layout(set = 0, binding = 0) uniform texture2DMS sceneColor;
layout(set = 0, binding = 1) uniform texture2DMS sceneDepth;

layout(push_constant) uniform PushConstants {
    int karis;          // 1 = weighted average (Karis), 0 = plain average
    float exposure;     // 2^EV of the final pass: the weights are computed on what will be displayed
} pc;

layout(location = 0) in vec2 fragUV;
layout(location = 0) out vec4 outColor;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int n = textureSamples(sceneColor);
    vec4 sum = vec4(0.0);
    float weights = 0.0;
    for (int i = 0; i < n; ++i) {
        vec4 c = texelFetch(sceneColor, p, i);
        float w = pc.karis != 0 ? 1.0 / (1.0 + max(c.r, max(c.g, c.b)) * pc.exposure) : 1.0;
        sum += c * w;
        weights += w;
    }
    outColor = sum / weights;
    gl_FragDepth = texelFetch(sceneDepth, p, 0).r;
}
