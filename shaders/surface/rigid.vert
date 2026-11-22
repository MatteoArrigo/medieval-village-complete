#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Rigid textured and normal-mapped meshes (VDtan): buildings, props, terrain, torches.
 * Outputs: see lib/surface.glsl. Skinned meshes use surface/skinned.vert, which has the same outputs.
 *
 * Spaces:
 *   object (model) space --model--> world space --view--> camera space --proj--> clip space
 *        inPosition                   worldPos                                   gl_Position
 *                     (obj.model)            (view and proj composed in frame.viewProj)
 */

#define SURFACE_VERTEX
#include "../lib/common.glsl"
#include "../lib/surface.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNorm;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inTangent;

void main() {
	ObjectData obj = objects[OBJECT_INDEX];
	emitSurface(	obj, obj.model * vec4(inPosition, 1.0), 
					(obj.normal * vec4(inNorm, 0.0)).xyz,
					mat3(obj.model) * inTangent.xyz, inTangent.w, inUV);
}
