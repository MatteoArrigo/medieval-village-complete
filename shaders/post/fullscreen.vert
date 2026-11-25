#version 450

/*
 * Fullscreen triangle for the post-processing passes: three vertices from gl_VertexIndex, no vertex buffer.
 * The triangle (-1,-1), (3,-1), (-1,3) covers the whole viewport; uv is 0..1 over the screen.
 */

layout(location = 0) out vec2 fragUV;

void main() {
    vec2 uv = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    fragUV = uv;
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
