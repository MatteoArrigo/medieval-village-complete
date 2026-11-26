#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Grass and bushes (vertex shader surface/grass.vert): alpha test, normal mapping, and the shared lighting of every
 * surface: the BRDF brdfCos (lighting.glsl), the sun with its shadow, the point lights, the sky's ambient light.
 * The blades are seen from both sides: a back face is lit with the normal turned towards it.
 *
 * Textures (set 1): albedoMap (rgb color, alpha < 0.5 discards the fragment), normalMap, shadowMap.
 * Material parameters (TechniqueLibrary.cpp, "Grass"): specular (F0, a dielectric's 0.04 by default), glossiness.
 */

#include "../lib/common.glsl"
#include "../lib/surface.glsl"
#include "../lib/lighting.glsl"

layout(location = 0) out vec4 outColor;

layout(set = 1, binding = 0) uniform sampler2D albedoMap;
layout(set = 1, binding = 1) uniform sampler2D normalMap;
layout(set = 1, binding = 2) uniform sampler2DShadow shadowMap;

#define SPECULAR   (matF0.x)
#define GLOSSINESS (matF0.y)

void main() {
    vec4 albedo = texture(albedoMap, fragUV);
    if (albedo.a < 0.5)
        discard;

    float shadow = shadowFactor(shadowMap, fragPosLightSpace, 1, 1);    // 3x3 PCF
    if (debugView(shadow, outColor))
        return;

    Surface s;
    s.N = normalize(tangentFrame() * decodeNormal(texture(normalMap, fragUV)));
    if (!gl_FrontFacing)
        s.N = -s.N;
    s.V = normalize(frame.eyePos - fragPos);
    s.diffuse = albedo.rgb;
    s.specular = vec3(SPECULAR);
    s.glossiness = GLOSSINESS;

    outColor = vec4(toTarget(ambientLighting(s.diffuse, 1.0) + directLighting(s, shadow)), 1.0);
}
