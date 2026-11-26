#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Head of a torch or flames of a fire (vertex shader surface/rigid.vert). While its point light (the light of its own
 * entity, userInt) is on it is the flame: an emitter only. When the light is off it is the cold, charred head: a
 * rough surface of albedo coldAlbedo, lit like every other one (sun with its shadow, sky, the other lights).
 * Emitted luminance = flame texture (rgb color, alpha = strength) * the material's luminance in nits (a real flame:
 * ~5000 nits, consistent with the torches' and fires' intensities in candela over their flame area), with a shimmer (animated UV distortion) and a flicker that follows the light's own flicker.
 * Textures (set 1): burningText, shadowMap (the sun's).
 * Material parameters: matF0.x = luminance (nits), matF0.yzw = coldAlbedo.
 */

#include "../lib/common.glsl"
#include "../lib/surface.glsl"
#include "../lib/lighting.glsl"

layout(location = 0) out vec4 outColor;

#define TIME        (frame.time)
#define TORCH_INDEX (userInt)
#define LUMINANCE   (matF0.x)
#define COLD_ALBEDO (matF0.yzw)

layout(set = 1, binding = 0) uniform sampler2D burningText;
layout(set = 1, binding = 1) uniform sampler2DShadow shadowMap;

void main() {
    if (TORCH_INDEX < 0 || frame.pointLightColors[TORCH_INDEX].rgb == vec3(0.0)) {
        // No light, or its light is off: the cold head
        float shadow = shadowFactor(shadowMap, fragPosLightSpace, 1, 1);
        if (debugView(shadow, outColor))
            return;
        Surface s;
        s.N = normalize(fragNorm);
        s.V = normalize(frame.eyePos - fragPos);
        s.diffuse = COLD_ALBEDO;
        s.specular = vec3(0.04);        // a dielectric
        s.glossiness = 0.1;             // rough
        outColor = vec4(toTarget(ambientLighting(s.diffuse, 1.0) + directLighting(s, shadow)), 1.0);
        return;
    }

    // Shimmer: the texture distorted with time and height
    vec2 offset = 0.0075 * (1.0 - fragUV.y) * vec2(sin(TIME * 0.5 + fragUV.y * 0.5), cos(TIME * 1.0 + fragUV.x * 1.0));
    vec4 tex = texture(burningText, fragUV + offset);

    // Flicker along the flame (position and time), around 1
    float flicker = 0.8 + 0.4 * sin(TIME * 1.0 + fragPos.x * 0.3 - fragPos.y * 5.0);
    outColor = vec4(toTarget(tex.rgb * tex.a * flicker * LUMINANCE), 1.0);
}
