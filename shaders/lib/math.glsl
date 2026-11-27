/*
 * Constants and functions of directions on the sphere, without any resource binding: shared by the scene shaders
 * (through common.glsl) and by the compute shaders that preprocess the sky (shaders/ibl).
 *
 *   dirToEquirectUV()      texture coordinates of a direction in an equirectangular map
 *   cubeTexelDirection()   the direction of a texel of a cube map face (Vulkan's face selection)
 *   hammersley()           a low-discrepancy point set in the unit square (deterministic sampling)
 *   importanceSampleGGX()  a half vector distributed like the GGX lobe around a normal
 */

#ifndef MATH_GLSL
#define MATH_GLSL

const float PI = 3.14159265359;

// Texture coordinates of a direction in an equirectangular (latitude-longitude) map: u from the
// angle around the Y axis, v from the elevation above the XZ plane
vec2 dirToEquirectUV(vec3 dir) {
    float yaw = -(atan(dir.x, dir.z) / (2.0 * PI) + 0.5);
    float pitch = -(atan(dir.y, length(dir.xz)) / PI + 0.5);
    return vec2(yaw, pitch);
}

/* The direction (unit) through point st (0..1 across the face, t down the rows) of face `face` of a cube map: the
 * inverse of the cube-map face selection of the Vulkan specification (faces +X, -X, +Y, -Y, +Z, -Z) */
vec3 cubeFaceDirection(vec2 st, int face) {
    vec2 uv = st * 2.0 - 1.0;
    vec3 d;
    switch (face) {
    case 0:  d = vec3( 1.0, -uv.y, -uv.x); break;
    case 1:  d = vec3(-1.0, -uv.y,  uv.x); break;
    case 2:  d = vec3( uv.x,  1.0,  uv.y); break;
    case 3:  d = vec3( uv.x, -1.0, -uv.y); break;
    case 4:  d = vec3( uv.x, -uv.y,  1.0); break;
    default: d = vec3(-uv.x, -uv.y, -1.0); break;
    }
    return normalize(d);
}

/* The direction of the centre of texel p of face `face` of a size x size cube map */
vec3 cubeTexelDirection(ivec2 p, int face, int size) {
    return cubeFaceDirection((vec2(p) + 0.5) / float(size), face);
}

/* Point i of the n points of the Hammersley set: (i / n, the radical inverse of i in base 2). Evenly spread, and the
 * same at every run (the captures are deterministic) */
vec2 hammersley(uint i, uint n) {
    return vec2(float(i) / float(n), float(bitfieldReverse(i)) * 2.3283064365386963e-10);
}

/* A half vector H drawn with the density D_GGX(H) (N.H) around the unit normal N, from a point xi of the unit square
 * (docs/improvements/02.ibl-pbr/04-specular-ibl.md, 4.2): phi = 2 pi xi.x, cos(theta) = sqrt((1 - xi.y) /
 * (1 + (alpha^2 - 1) xi.y)) */
vec3 importanceSampleGGX(vec2 xi, vec3 N, float alpha) {
    float a2 = alpha * alpha;
    float phi = 2.0 * PI * xi.x;
    float cosTheta = sqrt((1.0 - xi.y) / (1.0 + (a2 - 1.0) * xi.y));
    float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    vec3 h = vec3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta);
    vec3 up = abs(N.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
    vec3 T = normalize(cross(up, N));
    vec3 B = cross(N, T);
    return normalize(T * h.x + B * h.y + N * h.z);
}

#endif
