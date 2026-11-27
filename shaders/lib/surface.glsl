/*
 * Interface between the vertex and the fragment shaders of the lit surfaces:
 *   vertex shaders:   surface/rigid.vert (rigid meshes), surface/skinned.vert (characters), surface/grass.vert
 *   fragment shaders: surface/specGloss.frag, surface/terrain.frag, surface/grass.frag, surface/torchFlame.frag
 * Both sides include this file, so locations and types always match. A vertex shader defines
 * SURFACE_VERTEX before including it, and writes all the outputs with emitSurface().
 * Includes common.glsl.
 */

#ifndef SURFACE_GLSL
#define SURFACE_GLSL

#include "common.glsl"

#ifdef SURFACE_VERTEX
#define SURFACE_IO out
#else
#define SURFACE_IO in
#endif

layout(location = 0) SURFACE_IO vec3 fragPos;            // world space
layout(location = 1) SURFACE_IO vec3 fragNorm;           // world space (no more unit length after interpolation)
layout(location = 2) SURFACE_IO vec2 fragUV;
layout(location = 3) SURFACE_IO vec4 fragTan;            // xyz: world-space tangent, w: handedness (+1 or -1)
layout(location = 4) SURFACE_IO vec4 fragPosLightSpace;  // clip space of the sun, for the shadow map
// Per-object constants: not interpolated (flat), the value of the provoking vertex is used
layout(location = 5) flat SURFACE_IO vec4 matF0;         // material parameters p[0] (meaning: see the technique)
layout(location = 6) flat SURFACE_IO vec4 matF1;         // material parameters p[1]
layout(location = 7) flat SURFACE_IO int userInt;        // user integer of the object: the index of its entity's light, -1 if none
layout(location = 8) flat SURFACE_IO vec4 matF2;         // material parameters p[2]
layout(location = 9) flat SURFACE_IO vec4 matF3;         // material parameters p[3]

#ifdef SURFACE_VERTEX
/* Writes gl_Position and all the outputs from the vertex in world space.
 * The tangent transforms with the world matrix and the normal with its inverse transpose (the caller
 * does it), so that the two stay perpendicular also with a non-uniform scale. */
void emitSurface(ObjectData obj, vec4 worldPos, vec3 worldNorm, vec3 worldTan, float handedness, vec2 uv) {
    gl_Position = frame.viewProj * worldPos;
    fragPos = worldPos.xyz;
    fragNorm = normalize(worldNorm);
    fragUV = uv;
    fragTan = vec4(normalize(worldTan), handedness);
    fragPosLightSpace = frame.lightVP * worldPos;
    MaterialData mat = materials[obj.i0.w];
    matF0 = mat.p[0];
    matF1 = mat.p[1];
    matF2 = mat.p[2];
    matF3 = mat.p[3];
    userInt = obj.i0.z;
}
#else
/* Tangent frame of the fragment (fragment shaders): columns T (direction of increasing u), B (direction of v), N.
 * TBN * n converts a tangent-space normal (as stored in a normal map) to world space. The bitangent is
 * rebuilt from N and T; the handedness (fragTan.w) flips it where the UVs are mirrored. */
mat3 tangentFrame() {
    vec3 N = normalize(fragNorm);
    vec3 T = normalize(fragTan.xyz);
    vec3 B = normalize(cross(N, T) * fragTan.w);
    return mat3(T, B, N);
}
#endif

#endif
