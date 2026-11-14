#version 450
#extension GL_GOOGLE_include_directive : require

/**
 * Fragment shader for terrain rendering with texture blending, normal mapping,
 * ambient occlusion, and physically-based lighting. Supports mask-based blending between
 * main and terrain textures, configurable tiling, and advanced lighting calculations.
 *
 * Inputs:
 *   - fragPos: Fragment world position
 *   - fragNorm: Fragment normal
 *   - fragUV: Fragment UV coordinates
 *   - fragTan: Fragment tangent (xyz) and handedness (w)
 *   - fragPosLightSpace: Coordinate in light clip space, used to sample the shadow map.
 *
*  Texture samplers:
*    - mAlbedoMap, tAlbedoMap: Albedo (base color) maps for main and terrain
*    - mNormalMap, tNormalMap: Normal maps for main and terrain
*    - mSGMap, tSGMap: Specular-gloss maps for main and terrain
*    - maskMap: Alpha mask for blending main and terrain textures
*    - aoMap, aoMapHighPassed: Ambient occlusion maps (base and high-passed)
*  Uniform factors:
*   - maskBlendFactor: Controls the strength of blending between main and terrain textures.
        When alpha channel of maskMap is 0.0, only main terrain texture is used.
        When alpha channel of maskMap is 1.0, The maskBlendFactor is applied to mix the main and tiled textures.
*   - tilingFactor: controls the tiling factor to apply for secondary texture, mixed where alpha channle of maskMap is 1.0.
 * Uniform Global lighting and camera parameters
 *
 * Outputs:
 *   - outColor: Final fragment color (vec4)
 */


layout(location = 0) in vec3 fragPos;
layout(location = 1) in vec3 fragNorm;
layout(location = 2) in vec2 fragUV;
layout(location = 3) in vec4 fragTan;

layout(location = 4) in vec4 fragPosLightSpace;
// Per-object factors: matF0.a = mask blend factor, matF1.a = tiling factor
layout(location = 5) flat in vec4 matF0;
layout(location = 6) flat in vec4 matF1;

layout(location = 0) out vec4 outColor;

#include "common.glsl"

#define debug (frame.debug)
#define MASK_BLEND_FACTOR (matF0.a)
#define TILING_FACTOR     (matF1.a)

// Textures (material, set 1)
layout(set = 1, binding = 0) uniform sampler2D maskMap;

layout(set = 1, binding = 1) uniform sampler2D mAlbedoMap;
layout(set = 1, binding = 2) uniform sampler2D mNormalMap;
layout(set = 1, binding = 3) uniform sampler2D mSGMap;

layout(set = 1, binding = 4) uniform sampler2D tAlbedoMap;
layout(set = 1, binding = 5) uniform sampler2D tNormalMap;
layout(set = 1, binding = 6) uniform sampler2D tSGMap;

layout(set = 1, binding = 7) uniform sampler2D aoMap;
layout(set = 1, binding = 8) uniform sampler2D aoMapHighPassed;

layout(set = 1, binding = 9) uniform sampler2DShadow shadowMap;	// depth-comparison sampler (hardware PCF)

const float PI = 3.14159265359;
const float aoBaseFactor = 0.8;
const float aoHighPassFactor = 0.8;

const vec3  DIFFUSE_FACTOR     = vec3(0.5);   // full albedo color
const vec3  SPECULAR_FACTOR    = vec3(0.05);  // very low specular (non-metal)
const float GLOSSINESS_FACTOR  = 0.25;        // rough surface
const float AO_FACTOR          = 0.4;         // full ambient occlusion

/**
 * Calculates the shadow factor for the current fragment using the shadow map.
 * This function determines whether the fragment is in shadow by comparing its depth
 * from the light's perspective to the nearby closest depths stored in the shadow map.
 * It uses Percentage Closer Filtering (PCF) to smooth the shadow edges by sampling multiple'
 * points around the fragment's projected position in the shadow map.
 *
* Steps (with PCF):
*    1. Converts the fragment's position from light space clip coordinates to normalized device coordinates (NDC).
*    2. Maps NDC coordinates from [-1, 1] to UV coordinates in [0, 1] for texture sampling.
*    3. Checks if the projected coordinates are outside the shadow map bounds; if so, returns 1.0 (fully lit).
*    4. Uses Percentage Closer Filtering (PCF) by sampling multiple points around the projected UV in the shadow map.
*    5. For each sample, compares the current fragment's depth (with a small bias to prevent shadow acne) to the closest depth.
*       - If the fragment is further than the closest depth, it is in shadow for that sample.
*    6. Averages the results of all samples to smooth shadow edges and returns the final shadow factor.
 *
 * @param fragPosLightSpace vec4 - The fragment's position in light space (clip coordinates).
 * @return float - Shadow factor: 1.0 if lit, 0.0 if in shadow.
 */
const float shadowBias = 0.001; // Bias to avoid shadow acne
const int pcfRadius = 4; // Radius for PCF sampling
const int pcfStride = 2; // Radius for PCF sampling
const int pcfNSamples = 25; // number of samples considered in PCF sampling
float ShadowCalculation(vec4 fragPosLightSpace)
{
    // Convert from light space clip coordinates to normalized device coordinates (NDC)
    vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;
    // Convert NDC [-1,1] to UV coordinates [0,1]
    projCoords.xy = projCoords.xy * 0.5 + 0.5;
    // Discard fragments outside shadow map bounds
    if (projCoords.x < 0.0 || projCoords.x > 1.0 || projCoords.y < 0.0 || projCoords.y > 1.0)
        return 1.0;  // fully lit, outside shadow map

    float currentDepth = projCoords.z;                          // Current fragment depth from light's POV

    // Percentage-closer filtering: each lookup COMPARES the fragment depth (minus the bias) with the depth
    // stored in the shadow map and returns 1 if lit, 0 if in shadow; the LINEAR comparison sampler also
    // averages the results of the 4 nearest texels. The average of the lookups is the lit fraction.
    // (The previous version filtered the depth values and then compared them, which is not correct PCF.)
    float lit = 0.0;
    vec2 texelSize = 1.0 / vec2(textureSize(shadowMap, 0));  // Get texel size in UV space
    for (int x = -pcfRadius; x <= pcfRadius; x+=pcfStride) {
        for (int y = -pcfRadius; y <= pcfRadius; y+=pcfStride) {
            vec2 offset = vec2(x, y) * texelSize;
            lit += texture(shadowMap, vec3(projCoords.xy + offset, currentDepth - shadowBias));
        }
    }
    return lit / pcfNSamples;   // 1.0 if fully lit, 0.0 if fully in shadow
}

// Function to get the mask blend factor based on the mask texture
// The mask texture's alpha channel is used to blend between the main and terrain textures.
// When the alpha channel is 0.0, only the main texture is used.
// When the alpha channel is 1.0, the maskBlendFactor is applied to mix the main and tiled textures.
float getMaskBlend() {
    return (texture(maskMap, fragUV).a) * MASK_BLEND_FACTOR;
}

vec4 getBlendedTexture(sampler2D mTex, sampler2D tTex) {
    return mix(texture(mTex, fragUV), texture(tTex, fragUV * TILING_FACTOR), getMaskBlend());
}

vec3 getNormalFromMap(mat3 TBN, sampler2D mNormal, sampler2D tNormal) {
    vec3 mN = texture(mNormal, fragUV).xyz * 2.0 - 1.0;
    vec3 tN = texture(tNormal, fragUV * TILING_FACTOR).xyz * 2.0 - 1.0;
    vec3 normalTS = normalize(mix(mN, tN, getMaskBlend()));
    return normalize(TBN * normalTS);
}

float getCombinedAO() {
    float ao = texture(aoMap, fragUV).r;
    float high = texture(aoMapHighPassed, fragUV).r;
    return clamp(ao * aoBaseFactor + high * aoHighPassFactor, 0.0, 1.0);
}

mat3 computeTBN() {
    vec3 T = normalize(fragTan.xyz);
    vec3 N = normalize(fragNorm);
    vec3 B = normalize(cross(N, T) * fragTan.w);
    return mat3(T, B, N);
}

vec3 fresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(1.0 - cosTheta, 5.0);
}

float DistributionBlinnPhong(vec3 N, vec3 H, float glossiness) {
    float NdotH = max(dot(N, H), 0.0001);
    return ((glossiness + 2.0) / (2.0 * PI)) * pow(NdotH, glossiness);
}

void main() {
    if(debug.x == 1.0) {
        float shadow = ShadowCalculation(fragPosLightSpace);
        outColor = vec4(shadow, shadow, shadow, 1.0);
    } else if(debug.x == 2.0) {
        // Show only distance from one light
        // White is point near to at least one point light, black otherwise
        for (int i = 0; i < frame.iparams.y; ++i) {
            vec3 lightPos = frame.pointLightPositions[i].xyz;
            vec3 Lp = lightPos - fragPos;
            float distance = length(Lp);
            if( distance < 4.0) {
                outColor = vec4(1.0, 1.0, 1.0, 1.0); // Close to a point light
                return;
            }
        }
        outColor = vec4(0.0, 0.0, 0.0, 1.0); // Far from all point lights
    } else {

        mat3 TBN = computeTBN();
        vec3 N = getNormalFromMap(TBN, mNormalMap, tNormalMap);

        vec4 albedoTex = getBlendedTexture(mAlbedoMap, tAlbedoMap);
        vec4 sgTex = getBlendedTexture(mSGMap, tSGMap);

        vec3 albedo = albedoTex.rgb * DIFFUSE_FACTOR;
        vec3 specularColor = sgTex.rgb * SPECULAR_FACTOR;
        float glossiness = sgTex.a * GLOSSINESS_FACTOR;
        float roughness = 1.0 - glossiness;
        float shininess = max(glossiness * 256.0, 1.0);

        vec3 V = normalize(frame.eyePos.xyz - fragPos);
        vec3 L = normalize(frame.lightDir.xyz);
        vec3 H = normalize(V + L);

        float NdotL = max(dot(N, L), 0.0);
        float NdotV = max(dot(N, V), 0.0);
        float NdotH = max(dot(N, H), 0.0);
        float VdotH = max(dot(V, H), 0.0);

        // We use Blinn-Phong based PBR as a variant of PBR for terrain
        // Phong-Blinn approach to compute specular term
        vec3 F = fresnelSchlick(VdotH, specularColor);
        float specularTerm = pow(NdotH, shininess);
        vec3 specular = F * specularTerm;

        // Energy-conserving Lambertian approach to compute diffuse term
        float oneMinusSpec = 1.0 - max(max(specularColor.r, specularColor.g), specularColor.b);
        vec3 diffuse = albedo * oneMinusSpec / PI;

        float ao = getCombinedAO();
        vec3 lightColor = frame.lightColor.rgb;

        float shadow = ShadowCalculation(fragPosLightSpace);

        vec3 Lo = (diffuse + specular) * lightColor * NdotL * shadow;

        // === Point lights ===
        for (int i = 0; i < frame.iparams.y; ++i) {
            // PERFORMANCE: a switched-off torch (black color) gives exactly zero contribution: skip it
            // (all the torches are off during the day). The branch is uniform, hence cheap.
            if (frame.pointLightColors[i].rgb == vec3(0.0)) continue;
            vec3 lightPos = frame.pointLightPositions[i].xyz;
            vec3 Lp = lightPos - fragPos;
            float distance = length(Lp);
            Lp = normalize(Lp);

            vec3 Hp = normalize(V + Lp);
            vec3 radianceP = frame.pointLightColors[i].rgb;

            float attenuation = 1.0 / (distance * distance);
            radianceP *= attenuation;

            float NdotLp = max(dot(N, Lp), 0.0);
            float NdotHp = max(dot(N, Hp), 0.0);
            float VdotHp = max(dot(V, Hp), 0.0);

            vec3 Fp = fresnelSchlick(VdotHp, specularColor);
            float specTermP = pow(NdotHp, shininess);
            vec3 specP = Fp * specTermP;

            float oneMinusSpecP = 1.0 - max(max(specularColor.r, specularColor.g), specularColor.b);
            vec3 diffP = albedo * oneMinusSpecP / PI;

            Lo += (diffP + specP) * radianceP * NdotLp;
        }

        vec3 ambient = vec3(AO_FACTOR) * albedo * ao;

        vec3 color = Lo + ambient;
        outColor = vec4(color, 1.0);
    }
}