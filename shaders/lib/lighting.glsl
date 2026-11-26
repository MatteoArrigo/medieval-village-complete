/*
 * Lighting code shared by the fragment shaders of the lit surfaces. Includes common.glsl
 * and surface.glsl.
 *
 *   shadowFactor()      sun shadow from the shadow map, with percentage-closer filtering
 *   tangentFrame()      TBN matrix of the fragment, for normal mapping
 *   BRDF terms          Fresnel (Schlick), Blinn-Phong distribution, Smith geometry term
 *   brdfCos()           the BRDF of every lit surface (Cook-Torrance specular + Lambertian diffuse)
 *   directLighting()    sun + point lights
 *   debugView()         the debug views selected by frame.lightingView
 */

#ifndef LIGHTING_GLSL
#define LIGHTING_GLSL

#include "common.glsl"
#include "surface.glsl"

// ---------------------------------------------------------------------------------------------------
// Shadows
// ---------------------------------------------------------------------------------------------------

const float SHADOW_BIAS = 0.001;    // depth offset against shadow acne

/* Fraction of sun light reaching the fragment: 1 fully lit, 0 fully in shadow.
 *   0. the shadow map covers only the points closer than SunShadowBox::DISTANCE (frame.shadowDistance) to the
 *      camera: the shadows fade out over the last 20% of that distance, so their end is not a hard edge
 *   1. light clip space -> NDC (divide by w; the sun projection is orthographic, so w = 1 anyway)
 *   2. NDC xy [-1,1] -> shadow map UV [0,1]; outside the shadow map the fragment is lit
 *   3. percentage-closer filtering on a (2 * pcfRadius / pcfStride + 1)^2 grid of texels: each lookup on
 *      the comparison sampler COMPARES the fragment depth (minus the bias) with the stored depth and
 *      returns 1 if lit, 0 if in shadow (with LINEAR filtering, averaged over the 4 nearest texels).
 *      The average of the lookups is the lit fraction, which gives soft shadow edges. */
float shadowFactor(sampler2DShadow shadowMap, vec4 posLightSpace, int pcfRadius, int pcfStride) {
    float fade = smoothstep(0.8, 1.0, distance(fragPos, frame.shadowFocus) / frame.shadowDistance);
    if (fade >= 1.0)
        return 1.0;

    vec3 p = posLightSpace.xyz / posLightSpace.w;
    p.xy = p.xy * 0.5 + 0.5;
    if (any(lessThan(p.xy, vec2(0.0))) || any(greaterThan(p.xy, vec2(1.0))))
        return 1.0;

    vec2 texelSize = 1.0 / vec2(textureSize(shadowMap, 0));
    float lit = 0.0;
    int samples = 0;
    for (int x = -pcfRadius; x <= pcfRadius; x += pcfStride) {
        for (int y = -pcfRadius; y <= pcfRadius; y += pcfStride) {
            lit += texture(shadowMap, vec3(p.xy + vec2(x, y) * texelSize, p.z - SHADOW_BIAS));
            samples++;
        }
    }
    return mix(lit / float(samples), 1.0, fade);
}

// ---------------------------------------------------------------------------------------------------
// Normal mapping
// ---------------------------------------------------------------------------------------------------

/* Tangent frame of the fragment: columns T (direction of increasing u), B (direction of v), N.
 * TBN * n converts a tangent-space normal (as stored in a normal map) to world space. The bitangent is
 * rebuilt from N and T; the handedness (fragTan.w) flips it where the UVs are mirrored. */
mat3 tangentFrame() {
    vec3 N = normalize(fragNorm);
    vec3 T = normalize(fragTan.xyz);
    vec3 B = normalize(cross(N, T) * fragTan.w);
    return mat3(T, B, N);
}

// Tangent-space normal stored in a texel: each component remapped from [0,1] to [-1,1]
vec3 decodeNormal(vec4 texel) {
    return texel.xyz * 2.0 - 1.0;
}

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

// Smith geometry (shadowing-masking) term with the Schlick-GGX approximation for each direction
float geometrySchlickGGX(float NdotX, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotX / (NdotX * (1.0 - k) + k);
}

float geometrySmith(float NdotV, float NdotL, float roughness) {
    return geometrySchlickGGX(NdotV, roughness) * geometrySchlickGGX(NdotL, roughness);
}

// ---------------------------------------------------------------------------------------------------
// Light loop
// ---------------------------------------------------------------------------------------------------

// What a BRDF needs to know about the surface at the fragment
struct Surface {
    vec3 N;             // shading normal (world space, unit length)
    vec3 V;             // direction towards the eye (unit length)
    vec3 diffuse;       // diffuse color
    vec3 specular;      // specular color = reflectance at normal incidence (F0)
    float glossiness;   // 0 rough ... 1 smooth
};

/* The BRDF of every lit surface times the cosine of the incidence angle, for light coming from direction L (unit
 * length): the radiance reflected towards V per unit of illuminance from L.
 * Cook-Torrance microfacet specular D * G * F / (4 NdotV NdotL) with a normalized Blinn-Phong distribution
 * (exponent = 256 * glossiness), Smith's geometry term (Schlick-GGX) and Schlick's Fresnel, plus a Lambertian
 * diffuse albedo / pi scaled by the light not reflected specularly (1 - F). Energy-conserving: a white diffuse
 * surface lit by E reflects at most E / pi. */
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

/* Ambient light reflected by a Lambertian surface: albedo * occlusion * E_sky / pi */
vec3 ambientLighting(vec3 albedo, float occlusion) {
    return albedo * occlusion * frame.ambient / PI;
}

/* Light reflected towards the eye from the sun (attenuated by its shadow) and from the point lights
 * (inverse-square distance attenuation). */
vec3 directLighting(Surface s, float sunShadow) {
    vec3 Lo = brdfCos(s, normalize(frame.sunDirection)) * frame.sunIlluminance * sunShadow;
    for (int i = 0; i < frame.pointLightCount; ++i) {
        vec3 color = frame.pointLightColors[i].rgb;
        // PERFORMANCE: a switched-off torch (black color) gives exactly zero contribution: skip it
        // (all the torches are off during the day). The branch is uniform, hence cheap.
        if (color == vec3(0.0)) continue;
        vec3 toLight = frame.pointLightPositions[i].xyz - fragPos;
        float dist2 = dot(toLight, toLight);
        Lo += brdfCos(s, toLight * inversesqrt(dist2)) * color / dist2;
    }
    return Lo;
}

// ---------------------------------------------------------------------------------------------------
// Debug views
// ---------------------------------------------------------------------------------------------------

/* Debug views selected by frame.lightingView (returns false if none is active):
 *   1: sun shadow only: white where lit, black in shadow
 *   2: white within 4 units of a point light, black elsewhere */
bool debugView(float sunShadow, out vec4 color) {
    if (frame.lightingView == 1) {
        color = vec4(vec3(sunShadow), 1.0);
        return true;
    }
    if (frame.lightingView == 2) {
        color = vec4(0.0, 0.0, 0.0, 1.0);
        for (int i = 0; i < frame.pointLightCount; ++i) {
            if (distance(frame.pointLightPositions[i].xyz, fragPos) < 4.0) {
                color = vec4(1.0);
                break;
            }
        }
        return true;
    }
    return false;
}

#endif
