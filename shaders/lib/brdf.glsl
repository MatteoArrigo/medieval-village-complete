/*
 * The BRDF of every lit surface (docs/improvements/02.ibl-pbr/01-rendering-equation-and-brdf.md). Includes common.glsl.
 *
 *   Surface      what the BRDF needs to know about the surface at the fragment, whatever the material's workflow:
 *                each fragment shader decodes its textures into one
 *   BRDF terms   Fresnel (Schlick), Blinn-Phong and GGX distributions, Smith geometry and visibility terms
 *   brdfCos()    the BRDF times the cosine of the incidence angle
 */

#ifndef BRDF_GLSL
#define BRDF_GLSL

#include "common.glsl"

struct Surface {
    vec3 N;             // shading normal (world space, unit length)
    vec3 V;             // direction towards the eye (unit length)
    vec3 diffuse;       // diffuse albedo (linear)
    vec3 F0;            // specular color: the reflectance at normal incidence (linear)
    float roughness;    // perceptual roughness: 0 smooth ... 1 rough (= 1 - glossiness)
};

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

// ---------------------------------------------------------------------------------------------------
// The BRDF
// ---------------------------------------------------------------------------------------------------

/* The BRDF times the cosine of the incidence angle, for light coming from direction L (unit length): the radiance
 * reflected towards V per unit of illuminance from L.
 * Cook-Torrance microfacet specular D * G * F / (4 NdotV NdotL) and Schlick's Fresnel. By frame.brdf:
 *   2 (default): GGX with the standard roughness mapping alpha = roughness^2 (Burley 2012: what glTF, the Poly Haven
 *      maps and the spec-gloss glossiness g = 1 - roughness are authored for), roughness >= MIN_ROUGHNESS, and the
 *      height-correlated Smith visibility derived from the same alpha
 *   1: GGX with the highlight size of the old Blinn-Phong (alpha = sqrt(2 / (n + 2))), Schlick-GGX geometry
 *   0: the old normalized Blinn-Phong, exponent n = 256 * (1 - roughness), Schlick-GGX geometry on the roughness
 *      (0 and 1: comparisons; their D and G describe two different surfaces)
 * plus a Lambertian
 * diffuse albedo / pi scaled by the light not reflected specularly (1 - F). Energy-conserving: a white diffuse
 * surface lit by E reflects at most E / pi. */
vec3 brdfCos(Surface s, vec3 L) {
    vec3 H = normalize(s.V + L);
    float NdotL = max(dot(s.N, L), 0.0);
    float NdotV = max(dot(s.N, s.V), 0.0001);

    float NdotH = max(dot(s.N, H), 0.0001);
    vec3 F = fresnelSchlick(max(dot(H, s.V), 0.0), s.F0);
    vec3 specular;
    if (frame.brdf == 2) {
        float r = max(s.roughness, MIN_ROUGHNESS);
        float alpha = r * r;
        specular = distributionGGX(NdotH, alpha) * visibilitySmithGGXCorrelated(NdotV, NdotL, alpha) * F;
    } else {
        float exponent = (1.0 - s.roughness) * 256.0;
        float D = frame.brdf == 0 ? distributionBlinnPhong(NdotH, exponent)
                                  : distributionGGX(NdotH, blinnPhongToGGXAlpha(exponent));
        float G = geometrySmith(NdotV, max(NdotL, 0.0001), s.roughness);
        specular = (D * G * F) / max(4.0 * NdotV * NdotL, 0.0001);
    }

    vec3 kD = vec3(1.0) - F;
    return (kD * s.diffuse / PI + specular) * NdotL;
}

#endif
