#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Flame of a torch or a fire (vertex shader surface/rigid.vert): an emitter only, shown while its point light (the
 * light of its own entity, userInt) is on; when the light is off there is no flame, and the mesh is not drawn.
 * Emitted luminance = flame texture (rgb color, alpha = strength) * the material's luminance in nits (a real flame:
 * ~5000 nits, consistent with the torches' and fires' intensities in candela over their flame area) * the frame's
 * pre-exposure, with a shimmer (animated UV distortion) and a flicker that follows the light's own flicker.
 * Textures (set 1): burningText.
 */

#include "../lib/common.glsl"
#include "../lib/surface.glsl"

layout(location = 0) out vec4 outColor;

#define TIME        (frame.time)
#define TORCH_INDEX (userInt)
#define LUMINANCE   (matF0.x)

layout(set = 1, binding = 0) uniform sampler2D burningText;

void main() {
    if (TORCH_INDEX < 0 || frame.pointLightColors[TORCH_INDEX].rgb == vec3(0.0))
        discard;        // no light, or its light is off: no flame

    // Shimmer: the texture distorted with time and height
    vec2 offset = 0.0075 * (1.0 - fragUV.y) * vec2(sin(TIME * 0.5 + fragUV.y * 0.5), cos(TIME * 1.0 + fragUV.x * 1.0));
    vec4 tex = texture(burningText, fragUV + offset);

    // Flicker along the flame (position and time), around 1
    float flicker = 0.8 + 0.4 * sin(TIME * 1.0 + fragPos.x * 0.3 - fragPos.y * 5.0);
    outColor = vec4(tex.rgb * tex.a * flicker * LUMINANCE * frame.exposure, 1.0);
}
