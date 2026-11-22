#version 450
#extension GL_GOOGLE_include_directive : require

/*
 * Skinned textured and normal-mapped meshes (VDchar): the characters.
 * Same outputs as surface/rigid.vert (see lib/surface.glsl), so the same fragment shaders can be used; the vertex
 * is moved by its joints (see lib/skinning.glsl) instead of the object's model matrix.
 */

#define SURFACE_VERTEX
#include "../lib/common.glsl"
#include "../lib/surface.glsl"
#include "../lib/skinning.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNorm;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inTangent;
layout(location = 4) in uvec4 inJointIndex;
layout(location = 5) in vec4 inJointWeight;

void main() {
	ObjectData obj = objects[OBJECT_INDEX];
	SkinMatrices skin = skinMatrices(obj, inJointIndex, inJointWeight);
	emitSurface(	obj, skin.model * vec4(inPosition, 1.0), 
					(skin.normal * vec4(inNorm, 0.0)).xyz,
					mat3(skin.model) * inTangent.xyz, inTangent.w, inUV);
}
