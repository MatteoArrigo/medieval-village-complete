#version 450
#extension GL_EXT_samplerless_texture_functions : require

/*
 * Resolve pass (render/PostProcess): MSAA scene color and depth -> single-sample images.
 *  - color: the average of the samples (box filter), as the hardware resolve. Done in a shader so that the
 *    samples can later be weighted before averaging (Karis 2013, docs/improvements/01.hdr/02 section 2.3).
 *  - depth: sample 0, written as the fragment's depth. The final pass tests the debug lines against it.
 * The inputs are images without a sampler (SAMPLED_IMAGE descriptors): multisampled images cannot be filtered,
 * they are only read sample by sample with texelFetch (GL_EXT_samplerless_texture_functions).
 */

layout(set = 0, binding = 0) uniform texture2DMS sceneColor;
layout(set = 0, binding = 1) uniform texture2DMS sceneDepth;

layout(location = 0) in vec2 fragUV;
layout(location = 0) out vec4 outColor;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int n = textureSamples(sceneColor);
    vec4 sum = vec4(0.0);
    for (int i = 0; i < n; ++i) sum += texelFetch(sceneColor, p, i);
    outColor = sum / float(n);
    gl_FragDepth = texelFetch(sceneDepth, p, 0).r;
}
