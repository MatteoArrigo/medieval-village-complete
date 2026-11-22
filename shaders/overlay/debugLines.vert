#version 450
// Debug lines (render/DebugLines): world-space segments with a color per vertex
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inColor;

layout(push_constant) uniform PushConstants {
    mat4 viewProj;      // the camera the image is rendered from
    vec4 tint;          // rgb: color factor (1 visible, dimmed hidden); a: opacity (1 for lines, low for faces)
} pc;

layout(location = 0) out vec4 fragColor;

void main() {
    gl_Position = pc.viewProj * vec4(inPos, 1.0);
    fragColor = vec4(inColor * pc.tint.rgb, pc.tint.a);
}
