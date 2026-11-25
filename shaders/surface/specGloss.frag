#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Physically based shading with the specular-glossiness workflow, used by the Buildings and Props
 * techniques (vertex shader surface/rigid.vert) and by the characters (CharPBR, vertex shader surface/skinned.vert).
 * Lights: the sun with its shadow, the point lights (torches) and a constant ambient term.
 *
 * Textures (set 1):
 *   albedoMap     diffuse color (rgb); alpha < 0.5 discards the fragment (alpha test, MASK mode)
 *   normalMap     tangent-space normal map
 *   specGlossMap  specular color = F0 (rgb) and glossiness (a)
 *   aoMap         ambient occlusion (r), scales the ambient term
 *   shadowMap     the sun's shadow map (comparison sampler)
 *   emissiveMap   emitted color (sRGB texture: linear here); white when the material has none
 * Material parameters (see specGlossParams in TechniqueLibrary.cpp), multiplied by the textures:
 *   matF0 = (diffuseFactor.rgb, glossinessFactor), matF1 = (specularFactor.rgb, aoFactor)
 *   aoFactor: occlusion of the ambient light (1 = none), times the aoMap: the ambient light reflected is
 *   albedo * occlusion * E_sky / pi.
 *   matF2 = (emissiveFactor.rgb, emissiveStrength), matF3.x = emissiveFollowsLight
 *   Emission L_e = factor * strength * emissiveMap is added to the reflected light: a luminance in nits (strength;
 *   the factor is its color), times the frame's pre-exposure. It lights nothing: a glowing
 *   lantern needs its point light too. With emissiveFollowsLight, it is on only while the point light of the
 *   object's own entity (userInt) is on: a lantern's glass goes dark when its light is switched off.
 */

#include "../lib/common.glsl"
#include "../lib/surface.glsl"
#include "../lib/lighting.glsl"

layout(location = 0) out vec4 outColor;

layout(set = 1, binding = 0) uniform sampler2D albedoMap;
layout(set = 1, binding = 1) uniform sampler2D normalMap;
layout(set = 1, binding = 2) uniform sampler2D specGlossMap;
layout(set = 1, binding = 3) uniform sampler2D aoMap;
layout(set = 1, binding = 4) uniform sampler2DShadow shadowMap;
layout(set = 1, binding = 5) uniform sampler2D emissiveMap;

#define DIFFUSE_FACTOR    (matF0.rgb)
#define GLOSSINESS_FACTOR (matF0.a)
#define SPECULAR_FACTOR   (matF1.rgb)
#define AO_FACTOR         (matF1.a)
#define EMISSIVE_FACTOR   (matF2.rgb)
#define EMISSIVE_STRENGTH (matF2.a)
#define EMISSIVE_FOLLOWS_LIGHT (matF3.x != 0.0)

/* Cook-Torrance microfacet BRDF: specular D * G * F / (4 NdotV NdotL) with a normalized Blinn-Phong
 * distribution (exponent = 256 * glossiness), plus a Lambertian diffuse scaled by the light not
 * reflected specularly (1 - F). */
vec3 brdfCos(Surface s, vec3 L) {
    vec3 H = normalize(s.V + L);
    float NdotL = max(dot(s.N, L), 0.0);
    float NdotV = max(dot(s.N, s.V), 0.0001);
    float roughness = 1.0 - s.glossiness;

    float D = distributionBlinnPhong(max(dot(s.N, H), 0.0001), s.glossiness * 256.0);
    float G = geometrySmith(NdotV, max(NdotL, 0.0001), roughness);
    vec3 F = fresnelSchlick(max(dot(H, s.V), 0.0), s.specular);
    vec3 specular = (D * G * F) / max(4.0 * NdotV * NdotL, 0.0001);

    vec3 kD = vec3(1.0) - F;
    return (kD * s.diffuse / PI + specular) * NdotL;
}

void main() {
    vec4 albedo = texture(albedoMap, fragUV);
    if (albedo.a < 0.5)
        discard;

    float shadow = shadowFactor(shadowMap, fragPosLightSpace, 1, 1);    // 3x3 PCF
    if (debugView(shadow, outColor))
        return;

    vec4 specGloss = texture(specGlossMap, fragUV);
    Surface s;
    s.N = normalize(tangentFrame() * decodeNormal(texture(normalMap, fragUV)));
    // Two-sided materials (PropsTwoSided: leaves, cloth): the back face is lit with the normal facing it.
    // (With back-face culling the back faces are never drawn, so this changes nothing for the other techniques)
    if (!gl_FrontFacing)
        s.N = -s.N;
    s.V = normalize(frame.eyePos.xyz - fragPos);
    s.diffuse = albedo.rgb * DIFFUSE_FACTOR;
    s.specular = specGloss.rgb * SPECULAR_FACTOR;
    s.glossiness = specGloss.a * GLOSSINESS_FACTOR;

    vec3 ambient = AO_FACTOR * texture(aoMap, fragUV).r * s.diffuse * frame.ambient.rgb / PI;
    vec3 emission = vec3(0.0);
    if (EMISSIVE_FACTOR != vec3(0.0) && !(EMISSIVE_FOLLOWS_LIGHT && frame.pointLightColors[userInt].rgb == vec3(0.0))) {
        // Add emission only if the material has an emissive factor and either it does not follow the point light or the point light is on.
        emission = EMISSIVE_FACTOR * EMISSIVE_STRENGTH * texture(emissiveMap, fragUV).rgb * EXPOSURE * frame.params.y;
    }
    outColor = vec4(emission + ambient + directLighting(s, shadow), 1.0);
}
