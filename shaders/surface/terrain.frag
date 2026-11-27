#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Terrain (vertex shader surface/rigid.vert): two texture sets blended by a mask, normal mapping, ambient
 * occlusion, the shared BRDF (brdfCos in lighting.glsl), the sun's shadow and the point lights.
 *
 * Textures (set 1):
 *   maskMap                                  alpha: where the detail set is blended over the main set
 *   mAlbedoMap, mNormalMap, mSGMap           main set (albedo, normal, specular-glossiness), UV as is; the
 *                                            specular-glossiness maps hold F0 sRGB-encoded (format C), glossiness linear
 *   tAlbedoMap, tNormalMap, tSGMap           detail set, tiled (UV * tilingFactor)
 *   aoMap, aoMapHighPassed                   ambient occlusion, base and high-passed
 *   shadowMap                                the sun's shadow map (comparison sampler)
 * Material parameters (TechniqueLibrary.cpp, "Terrain"):
 *   maskBlendFactor (matF0.a)  weight of the detail set where the mask alpha is 1 (0: main set only)
 *   tilingFactor (matF1.a)     repetitions of the detail textures
 *   aoMapWeight, aoHighPassWeight (matF0.xy)  the occlusion = aoMap * aoMapWeight + aoHighPass * aoHighPassWeight
 *   diffuseFactor, glossinessFactor (matF2), specularFactor, aoFactor (matF3): as the spec-gloss materials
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

#define AO_MAP_WEIGHT       (matF0.x)
#define AO_HIGH_PASS_WEIGHT (matF0.y)
#define DIFFUSE_FACTOR      (matF2.rgb)
#define GLOSSINESS_FACTOR   (matF2.a)
#define SPECULAR_FACTOR     (matF3.rgb)
#define AO_FACTOR           (matF3.a)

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
    s.V = normalize(frame.eyePos - fragPos);
    s.diffuse = albedo.rgb * DIFFUSE_FACTOR;
    s.specular = specGloss.rgb * SPECULAR_FACTOR;
    s.glossiness = specGloss.a * GLOSSINESS_FACTOR;

    float ao = clamp(texture(aoMap, fragUV).r * AO_MAP_WEIGHT +
                     texture(aoMapHighPassed, fragUV).r * AO_HIGH_PASS_WEIGHT, 0.0, 1.0);
    vec3 ambient = ambientLighting(s.diffuse, AO_FACTOR * ao);
    outColor = vec4(toTarget(ambient + directLighting(s, shadow)), 1.0);
}
