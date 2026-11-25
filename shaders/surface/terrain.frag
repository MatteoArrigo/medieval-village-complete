#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Terrain (vertex shader surface/rigid.vert): two texture sets blended by a mask, normal mapping, ambient
 * occlusion, a simple Blinn-Phong based PBR model, the sun's shadow and the point lights.
 *
 * Textures (set 1):
 *   maskMap                                  alpha: where the detail set is blended over the main set
 *   mAlbedoMap, mNormalMap, mSGMap           main set (albedo, normal, specular-glossiness), UV as is
 *   tAlbedoMap, tNormalMap, tSGMap           detail set, tiled (UV * tilingFactor)
 *   aoMap, aoMapHighPassed                   ambient occlusion, base and high-passed
 *   shadowMap                                the sun's shadow map (comparison sampler)
 * Material parameters:
 *   maskBlendFactor (matF0.a)  weight of the detail set where the mask alpha is 1 (0: main set only)
 *   tilingFactor (matF1.a)     repetitions of the detail textures
 */

#include "../lib/common.glsl"
#include "../lib/surface.glsl"
#include "../lib/lighting.glsl"

layout(location = 0) out vec4 outColor;

layout(set = 1, binding = 0) uniform sampler2D maskMap;
layout(set = 1, binding = 1) uniform sampler2D mAlbedoMap;
layout(set = 1, binding = 2) uniform sampler2D mNormalMap;
layout(set = 1, binding = 3) uniform sampler2D mSGMap;
layout(set = 1, binding = 4) uniform sampler2D tAlbedoMap;
layout(set = 1, binding = 5) uniform sampler2D tNormalMap;
layout(set = 1, binding = 6) uniform sampler2D tSGMap;
layout(set = 1, binding = 7) uniform sampler2D aoMap;
layout(set = 1, binding = 8) uniform sampler2D aoMapHighPassed;
layout(set = 1, binding = 9) uniform sampler2DShadow shadowMap;

#define MASK_BLEND_FACTOR (matF0.a)
#define TILING_FACTOR     (matF1.a)

// Constant factors of the terrain material
const vec3  DIFFUSE_FACTOR      = vec3(0.5);
const vec3  SPECULAR_FACTOR     = vec3(0.05);   // very low specular (non-metal)
const float GLOSSINESS_FACTOR   = 0.25;         // rough surface
const float AMBIENT_FACTOR      = 0.4;          // response to the ambient light (times the sky's ambient color)
const float AO_BASE_FACTOR      = 0.8;
const float AO_HIGH_PASS_FACTOR = 0.8;

/* Blinn-Phong based model: specular F * (N.H)^exponent (not normalized, no geometry term) and a
 * Lambertian diffuse scaled by the light not reflected specularly. */
vec3 brdfCos(Surface s, vec3 L) {
    vec3 H = normalize(s.V + L);
    float NdotL = max(dot(s.N, L), 0.0);
    float exponent = max(s.glossiness * 256.0, 1.0);

    vec3 F = fresnelSchlick(max(dot(s.V, H), 0.0), s.specular);
    vec3 specular = F * pow(max(dot(s.N, H), 0.0), exponent);
    float maxSpecular = max(max(s.specular.r, s.specular.g), s.specular.b);
    vec3 diffuse = s.diffuse * (1.0 - maxSpecular) / PI;
    return (diffuse + specular) * NdotL;
}

void main() {
    float shadow = shadowFactor(shadowMap, fragPosLightSpace, 4, 2);    // 5x5 PCF over a 9x9 texel area
    if (debugView(shadow, outColor))
        return;

    // Weight of the detail set: 0 where the mask alpha is 0, maskBlendFactor where it is 1
    float blend = texture(maskMap, fragUV).a * MASK_BLEND_FACTOR;
    vec2 detailUV = fragUV * TILING_FACTOR;

    vec4 albedo = mix(texture(mAlbedoMap, fragUV), texture(tAlbedoMap, detailUV), blend);
    vec4 specGloss = mix(texture(mSGMap, fragUV), texture(tSGMap, detailUV), blend);
    vec3 normalTS = normalize(mix(decodeNormal(texture(mNormalMap, fragUV)),
                                  decodeNormal(texture(tNormalMap, detailUV)), blend));

    Surface s;
    s.N = normalize(tangentFrame() * normalTS);
    s.V = normalize(frame.eyePos.xyz - fragPos);
    s.diffuse = albedo.rgb * DIFFUSE_FACTOR;
    s.specular = specGloss.rgb * SPECULAR_FACTOR;
    s.glossiness = specGloss.a * GLOSSINESS_FACTOR;

    float ao = clamp(texture(aoMap, fragUV).r * AO_BASE_FACTOR +
                     texture(aoMapHighPassed, fragUV).r * AO_HIGH_PASS_FACTOR, 0.0, 1.0);
    vec3 ambient = AMBIENT_FACTOR * ao * s.diffuse * frame.ambient.rgb;
    outColor = vec4(ambient + directLighting(s, shadow), 1.0);
}
