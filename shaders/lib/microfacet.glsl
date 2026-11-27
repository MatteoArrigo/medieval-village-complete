/*
 * The terms of the microfacet BRDF (docs/improvements/02.ibl-pbr/01-rendering-equation-and-brdf.md), without any
 * resource binding: brdf.glsl shades with them, and the compute shaders of the sky's image-based lighting
 * (shaders/ibl) integrate the same terms, so that the precomputed tables describe the BRDF of the light loop.
 */

#ifndef MICROFACET_GLSL
#define MICROFACET_GLSL

#include "math.glsl"

// ---------------------------------------------------------------------------------------------------
// BRDF terms
// ---------------------------------------------------------------------------------------------------

// Fresnel term, Schlick's approximation: reflectance from F0 (normal incidence) to 1 (grazing angles)
vec3 fresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(1.0 - cosTheta, 5.0);
}

// Normalized Blinn-Phong microfacet distribution
float distributionBlinnPhong(float NdotH, float exponent) {
    return ((exponent + 2.0) / (2.0 * PI)) * pow(NdotH, exponent);
}

/* GGX (Trowbridge-Reitz) microfacet distribution (Walter et al. 2007): a sharper core than Blinn-Phong's and a
 * much longer tail, as measured materials have. alpha: its width */
float distributionGGX(float NdotH, float alpha) {
    float a2 = alpha * alpha;
    float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}

/* The GGX width whose highlight core matches a normalized Blinn-Phong exponent n: alpha = sqrt(2 / (n + 2)) */
float blinnPhongToGGXAlpha(float exponent) {
    return sqrt(2.0 / (exponent + 2.0));
}

// Smith geometry (shadowing-masking) term with the Schlick-GGX approximation for each direction
float geometrySchlickGGX(float NdotX, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotX / (NdotX * (1.0 - k) + k);
}

float geometrySmith(float NdotV, float NdotL, float roughness) {
    return geometrySchlickGGX(NdotV, roughness) * geometrySchlickGGX(NdotL, roughness);
}

/* Visibility term V = G2 / (4 NdotL NdotV) of GGX: Smith's masking-shadowing in its exact height-correlated form
 * (Heitz 2014; a microfacet high enough to be seen from V is more likely to be lit from L too), derived from the
 * same alpha as the distribution. The division by 4 NdotL NdotV is inside it */
float visibilitySmithGGXCorrelated(float NdotV, float NdotL, float alpha) {
    float a2 = alpha * alpha;
    float lambdaV = NdotL * sqrt(NdotV * NdotV * (1.0 - a2) + a2);
    float lambdaL = NdotV * sqrt(NdotL * NdotL * (1.0 - a2) + a2);
    return 0.5 / (lambdaV + lambdaL);
}

/* The smallest perceptual roughness: below it alpha^2 is so small that D becomes a peak narrower than a pixel and its
 * value overflows half floats (Filament's limit) */
const float MIN_ROUGHNESS = 0.045;

#endif
