#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * The sky (drawn by the Renderer before the transparent objects, no mesh): a fullscreen triangle at depth 1, the
 * farthest depth, so it shows only where no object was drawn (compare op LESS_OR_EQUAL). The fragment shader turns
 * each pixel's clip-space position into a view direction.
 */

layout(location = 0) out vec2 fragClip;    // clip-space x, y of the pixel

void main() {
    vec2 uv = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    fragClip = uv * 2.0 - 1.0;
    gl_Position = vec4(fragClip, 1.0, 1.0);
}
