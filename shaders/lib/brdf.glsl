/*
 * The BRDF of every lit surface (docs/improvements/02.ibl-pbr/01-rendering-equation-and-brdf.md). Includes common.glsl.
 *
 *   Surface      what the BRDF needs to know about the surface at the fragment, whatever the material's workflow:
 *                each fragment shader decodes its textures into one
 *   BRDF terms   Fresnel (Schlick), Blinn-Phong and GGX distributions, Smith geometry and visibility terms:
 *                microfacet.glsl (no resource bindings: the compute shaders of the sky's IBL use them too)
 *   brdfCos()    the BRDF times the cosine of the incidence angle
 */

#ifndef BRDF_GLSL
#define BRDF_GLSL

#include "common.glsl"
#include "microfacet.glsl"

struct Surface {
    vec3 P;             // position (world space)
    vec3 N;             // shading normal (world space, unit length)
    vec3 Ng;            // geometric normal: the interpolated vertex normal (unit, on the same side as N), for the
                        // horizon occlusion of the reflections (lighting.glsl)
    vec3 V;             // direction towards the eye (unit length)
    vec3 diffuse;       // diffuse albedo (linear)
    vec3 F0;            // specular color: the reflectance at normal incidence (linear)
    float roughness;    // perceptual roughness: 0 smooth ... 1 rough (= 1 - glossiness)
};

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
 * The specular term is multiplied by specularScale: the multiple-scattering compensation (energyCompensation in
 * lighting.glsl; 1 without it). Plus a Lambertian
 * diffuse albedo / pi scaled by the light not reflected specularly (1 - F). Energy-conserving: a white diffuse
 * surface lit by E reflects at most E / pi. */
vec3 brdfCos(Surface s, vec3 L, vec3 specularScale) {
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
    return (kD * s.diffuse / PI + specular * specularScale) * NdotL;
}

#endif
