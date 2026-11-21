#version 450
layout(location = 0) in vec4 fragColor;
layout(location = 0) out vec4 outColor;

void main() {
    outColor = fragColor;   // alpha < 1 for the translucent faces (blended), 1 for the lines
}
