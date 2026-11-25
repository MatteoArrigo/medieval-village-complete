#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Grass and bushes (vertex shader surface/grass.vert): alpha test, normal mapping, Lambertian diffuse and
 * a weak Blinn-Phong highlight. Lit by the sun, without shadows, and (with the sky lighting) by the sky's ambient
 * light, with the reference ambient factor 0.5 of the other materials.
 *
 * Textures (set 1): albedoMap (rgb color, alpha < 0.5 discards the fragment), normalMap.
 */

#include "../lib/common.glsl"
#include "../lib/surface.glsl"
#include "../lib/lighting.glsl"

layout(location = 0) out vec4 outColor;

layout(set = 1, binding = 0) uniform sampler2D albedoMap;
layout(set = 1, binding = 1) uniform sampler2D normalMap;

const float SHININESS = 32.0;
const float SPECULAR_STRENGTH = 0.2;

void main() {
    vec4 albedo = texture(albedoMap, fragUV);
    if (albedo.a < 0.5)
        discard;

    vec3 N = normalize(tangentFrame() * decodeNormal(texture(normalMap, fragUV)));
    vec3 V = normalize(frame.eyePos.xyz - fragPos);
    vec3 L = normalize(frame.lightDir.xyz);
    vec3 H = normalize(L + V);
    vec3 sunColor = frame.lightColor.rgb;

    vec3 diffuse = albedo.rgb * max(dot(N, L), 0.0);
    vec3 specular = sunColor * SPECULAR_STRENGTH * pow(max(dot(N, H), 0.0), SHININESS);
    vec3 ambient = 0.5 * albedo.rgb * frame.ambient.rgb * frame.ambient.w;
    outColor = vec4((diffuse + specular) * sunColor + ambient, 1.0);
}
