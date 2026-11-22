#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Grass and bushes (VDtan): the vertices sway with the wind, more at the top of the plant (local y =
 * height above the base) and not at all at its base. Outputs: see lib/surface.glsl.
 */

#define SURFACE_VERTEX
#include "../lib/common.glsl"
#include "../lib/surface.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNorm;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inTangent;

// Wind (the culling margin of the Grass technique must cover the displacement: amplitude * 2)
const vec3 windDir = normalize(vec3(1.0, 0.0, 1.0));
const float frequency = 2.0;    // speed of swaying
const float amplitude = 0.1;    // sway amount

void main() {
    ObjectData obj = objects[OBJECT_INDEX];
    vec3 pos = inPosition;
    float sway = sin(pos.y * 5.0 + frame.params.x * frequency) * amplitude;
    pos += windDir * sway * clamp(pos.y, 0.0, 2.0);

    emitSurface(obj, obj.model * vec4(pos, 1.0), (obj.normal * vec4(inNorm, 0.0)).xyz,
                mat3(obj.model) * inTangent.xyz, inTangent.w, inUV);
}
