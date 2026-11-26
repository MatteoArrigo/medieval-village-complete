#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Water surface (vertex shader environment/water.vert, transparent queue): two scrolling normal maps, the
 * reflection of the current environment's sky, and a Fresnel mix between the water's own color and the reflection.
 * More opaque at grazing angles. The sun's glints are its disc in the reflected sky map (with its real luminance);
 * only the part of the sun light that the map does not contain (frame.sunOutsideSky: a clear-sky sun stronger than the map's
 * hazy disc) is added as a highlight, so the sun is reflected once with its full energy.
 */

#include "../lib/common.glsl"

layout(location = 0) in vec2 fragUV1;
layout(location = 1) in vec2 fragUV2;
layout(location = 2) in vec3 fragPosWorld;
layout(location = 3) in vec3 fragNormalWorld;
layout(location = 4) in vec3 fragTangentWorld;
layout(location = 5) in vec3 fragBitangentWorld;

layout(location = 0) out vec4 outColor;

// Material (set 1)
layout(set = 1, binding = 0) uniform sampler2D normalMaps[2];
// (the sky it reflects: the current environment's map, set 0, skyRadiance() in common.glsl)

float fresnelSchlick(float cosTheta, float F0) {
    return F0 + (1.0 - F0) * pow(1.0 - cosTheta, 5.0);
}

vec2 rotateUV(vec2 uv, float angle) {
    float cosA = cos(angle);
    float sinA = sin(angle);
    vec2 centeredUV = uv - 0.5;
    vec2 rotatedUV = vec2(
    cosA * centeredUV.x - sinA * centeredUV.y,
    sinA * centeredUV.x + cosA * centeredUV.y
    );
    return rotatedUV + 0.5;
}

const vec3 WATER_ALBEDO = vec3(0.0, 0.2, 0.35);  // the light scattered back by the water body (a lake's blue-green)
const float WATER_F0 = 0.02;                       // reflectance at normal incidence: ((1.33 - 1) / (1.33 + 1))^2
const float WATER_EXPONENT = 2048.0;               // normalized Blinn-Phong exponent of the calm surface (between ripples)

void main() {
    // ---- Sample 2 normal maps and blend them ----

    vec3 n1 = texture(normalMaps[0], rotateUV(fragUV1, radians(-20.0))).rgb * 2.0 - 1.0;  // [0,1] -> [-1,1]
    vec3 n2 = texture(normalMaps[1], fragUV2).rgb * 2.0 - 1.0;  // [0,1] -> [-1,1]

    // Blend the two normal maps
    // blendFactor is in [0,1], where 0 gives n1 and 1 gives n2
    float blendFactor = 0.3;
    vec3 normalTangent = normalize(mix(n1, n2, blendFactor));
    mat3 TBN = mat3(fragTangentWorld, fragBitangentWorld, fragNormalWorld);
    vec3 N = normalize(TBN * normalTangent);

    // ----- Compute reflection through cubemap sampling -----

    vec3 viewDir = normalize(frame.eyePos - fragPosWorld);
    vec3 reflectDir = reflect(-viewDir, N);

    // The sky seen in the reflected direction
    vec3 reflectionColor = skyRadiance(reflectDir);

    // ---- Coefficients for mixing effects ----

    // Fresnel (Schlick): the share of light reflected, from 2% looking straight down to all of it at grazing angles
    float cosTheta = clamp(dot(viewDir, N), 0.0, 1.0);
    float fresnel = fresnelSchlick(cosTheta, WATER_F0);

    // Lambertian diffuse lighting --> Controls how much light is scattered in all directions
    float diffuse = max(dot(N, normalize(frame.sunDirection)), 0.0);

    // ---- Final color computation ----

    // The water's own color, lit by the sun and the sky: a Lambertian body color, albedo / pi times the illuminance
    vec3 body = WATER_ALBEDO * (frame.sunIlluminance * diffuse + frame.ambient) / PI;
    // The sun light that the sky map lacks, reflected by the microfacets: D * F / (4 NdotV) * E (G ~ 1 for a smooth
    // surface), with a normalized Blinn-Phong distribution
    vec3 L = normalize(frame.sunDirection);
    vec3 H = normalize(viewDir + L);
    float D = (WATER_EXPONENT + 2.0) / (2.0 * PI) * pow(max(dot(N, H), 0.0), WATER_EXPONENT);
    float Fsun = fresnelSchlick(max(dot(viewDir, H), 0.0), WATER_F0);
    vec3 sunGlint = (dot(N, L) > 0.0 ? D * Fsun / (4.0 * max(cosTheta, 0.05)) : 0.0) * frame.sunIlluminance * frame.sunOutsideSky;

    vec3 finalColor = mix(body, reflectionColor, fresnel) + sunGlint;
    float alpha = mix(0.3, 0.9, fresnel); // more transparent at grazing angles
    outColor = vec4(toTarget(finalColor), alpha);
}
