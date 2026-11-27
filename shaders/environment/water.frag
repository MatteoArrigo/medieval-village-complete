#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Water surface (vertex shader environment/water.vert, transparent queue): two scrolling normal maps, shaded by the
 * shared BRDF like every other surface (shadeSurface, lib/lighting.glsl): a dielectric (F0 = 0.02) with the roughness
 * of the calm surface between the ripples, and the water body's color as its diffuse albedo.
 *  - the sky: reflected through the specular IBL (the prefiltered cube map at the ripples' roughness, without the
 *    sun's disc), the body lit by the SH9 irradiance
 *  - the sun: its glints come from the BRDF's GGX lobe, with the full sun light, and its shadow (the shadow map):
 *    the shore and the boats shadow the glitter
 *  - the torches and fires: reflected by the same lobe at night
 * More opaque at grazing angles (the Fresnel reflectance sets the alpha).
 */

#include "../lib/common.glsl"
#include "../lib/lighting.glsl"

layout(location = 0) in vec2 fragUV1;
layout(location = 1) in vec2 fragUV2;
layout(location = 2) in vec3 fragPosWorld;
layout(location = 3) in vec3 fragNormalWorld;
layout(location = 4) in vec3 fragTangentWorld;
layout(location = 5) in vec3 fragBitangentWorld;

layout(location = 0) out vec4 outColor;

// Material (set 1)
layout(set = 1, binding = 0) uniform sampler2D normalMaps[2];
layout(set = 1, binding = 1) uniform sampler2DShadow shadowMap;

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
/* Perceptual roughness of the calm surface between the ripples: the GGX of the former normalized Blinn-Phong exponent
 * 2048, alpha = sqrt(2 / (2048 + 2)) = 0.031, r = sqrt(alpha) */
const float WATER_ROUGHNESS = 0.18;

void main() {
    // ---- Sample 2 normal maps and blend them ----
    vec3 n1 = texture(normalMaps[0], rotateUV(fragUV1, radians(-20.0))).rgb * 2.0 - 1.0;  // [0,1] -> [-1,1]
    vec3 n2 = texture(normalMaps[1], fragUV2).rgb * 2.0 - 1.0;  // [0,1] -> [-1,1]
    // blendFactor is in [0,1], where 0 gives n1 and 1 gives n2
    float blendFactor = 0.3;
    vec3 normalTangent = normalize(mix(n1, n2, blendFactor));
    mat3 TBN = mat3(fragTangentWorld, fragBitangentWorld, fragNormalWorld);

    Surface s;
    s.P = fragPosWorld;
    s.N = normalize(TBN * normalTangent);
    s.Ng = normalize(fragNormalWorld);
    s.V = normalize(frame.eyePos - fragPosWorld);
    s.diffuse = WATER_ALBEDO;
    s.F0 = vec3(WATER_F0);
    s.roughness = WATER_ROUGHNESS;

    float shadow = shadowFactor(shadowMap, frame.lightVP * vec4(fragPosWorld, 1.0), fragPosWorld, 1, 1);    // 3x3 PCF
    vec4 color = shadeSurface(s, 1.0, shadow, vec3(0.0));

    // Fresnel (Schlick): the share of light reflected, from 2% looking straight down to all of it at grazing angles;
    // where the water reflects more it lets less of what is under it through
    float fresnel = fresnelSchlick(clamp(dot(s.V, s.N), 0.0, 1.0), vec3(WATER_F0)).x;
    outColor = vec4(color.rgb, mix(0.3, 0.9, fresnel));
}
