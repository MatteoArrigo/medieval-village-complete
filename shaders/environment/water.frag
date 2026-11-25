#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Water surface (vertex shader environment/water.vert, transparent queue): two scrolling normal maps,
 * reflection of the sky from the equirectangular environment map of the current sun light, Fresnel
 * mix between the water color and the reflection, Blinn-Phong sun highlight. More opaque at grazing angles.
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
layout(set = 1, binding = 1) uniform sampler2D envMap[N_SUNLIGHTS];     // equirectangular, one for each sun light
layout(set = 1, binding = 2) uniform sampler2D envMapHDR[N_SUNLIGHTS];  // the same, HDR (see skyRadiance)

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

const vec3 mainDiffColor = vec3(0.0, 0.2, 0.35);

void main() {
    if(SUN_INDEX < 0 || SUN_INDEX >= N_SUNLIGHTS)
        discard;  // Invalid index, skip rendering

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

    vec3 viewDir = normalize(frame.eyePos.xyz - fragPosWorld);
    vec3 reflectDir = reflect(-viewDir, N);

    // The sky seen in the reflected direction
    vec3 reflectionColor = skyRadiance(envMap[SUN_INDEX], envMapHDR[SUN_INDEX], reflectDir);

    // ---- Coefficients for mixing effects ----

    // Fresnel effect for water-like surface
    // Controls how much reflection vs diffuse color is used
    // For grazing angles, more reflection is used
    // Adjust F0 to control the strength of the Fresnel effect (0.04 is typical for water)
    float F0 = 0.1; // Increase to make reflections stronger
    float cosTheta = clamp(dot(viewDir, N), 0.0, 1.0);
    float fresnel = fresnelSchlick(cosTheta, F0);

    // Lambertian diffuse lighting --> Controls how much light is scattered in all directions
    float diffuse = max(dot(N, normalize(frame.lightDir.xyz)), 0.0);

    // ---- Specular reflection with Blinn-Phong model, for sunlight ----

    vec3 halfwayDir = normalize(viewDir + normalize(frame.lightDir.xyz));
    // Adjust the exponent to control the shininess of the surface (how large is the specular highlight)
    // The greater the exponent, the shinier the surface, the thinner the specular highlight
    float spec = pow(max(dot(N, halfwayDir), 0.0), 300.0);
    // Adjust the intensity of the specular highlight
    vec3 specular = frame.lightColor.rgb * spec * fresnel * 15.0;

    // ---- Final color computation ----

    // The water's own color, lit: with the sky lighting by the sun and the sky (a Lambertian body color: albedo / pi
    // times the illuminance; frame.ambient is E_sky / (0.5 pi)), with the original lights by N.L only (its brightness
    // did not depend on the sun's intensity, so the water glowed at night)
    vec3 body = frame.ambient.w > 0.0
        ? mainDiffColor * (frame.lightColor.rgb * diffuse / PI + 0.5 * frame.ambient.rgb)
        : mainDiffColor * diffuse;
    vec3 finalColor = mix(body + specular, reflectionColor, fresnel);
    float alpha = mix(0.3, 0.9, fresnel); // more transparent at grazing angles
    outColor = vec4(finalColor, alpha);
}
