#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : require

#include "common.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNorm;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inTangent;
layout(location = 4) in uvec4 inJointIndex;
layout(location = 5) in vec4 inJointWeight;

layout(location = 0) out vec3 fragPos;
layout(location = 1) out vec3 fragNorm;
layout(location = 2) out vec2 fragUV;
layout(location = 3) out vec4 fragTan;
layout(location = 4) out int toBeDiscarded;

layout(location = 5) out vec4 fragPosLightSpace;
// Per-object material factors: x = metallic factor, y = roughness factor
layout(location = 6) flat out vec2 matMR;

void main() {
	ObjectData obj = objects[OBJECT_INDEX];
	int base = obj.i0.x;			// first joint of this character in the Joints buffer
	uint jointsCount = uint(obj.i0.y);
	MaterialData mat = materials[obj.i0.w];
	matMR = vec2(mat.p[0].a, mat.p[1].a);	// metallic, roughness

	if(	inJointIndex.x >= jointsCount ||
		inJointIndex.y >= jointsCount ||
		inJointIndex.z >= jointsCount ||
		inJointIndex.w >= jointsCount
	) {
		toBeDiscarded = 1;
		gl_Position = vec4(0.0);
		return;
	} else
		toBeDiscarded = 0;

	JointData J0 = joints[base + int(inJointIndex.x)];
	JointData J1 = joints[base + int(inJointIndex.y)];
	JointData J2 = joints[base + int(inJointIndex.z)];
	JointData J3 = joints[base + int(inJointIndex.w)];
	vec4 p = vec4(inPosition, 1.0);

	// Linear blend skinning. The weighted sum of the transformed positions is computed once and then
	// projected (the view-projection is linear, so this is equal to summing the projected positions)
	vec4 skinnedPos = inJointWeight.x * (J0.model * p) +
					  inJointWeight.y * (J1.model * p) +
					  inJointWeight.z * (J2.model * p) +
					  inJointWeight.w * (J3.model * p);

	gl_Position = frame.viewProj * skinnedPos;
	fragPos = skinnedPos.xyz;
	fragNorm = inJointWeight.x * (J0.normal * vec4(inNorm, 0.0)).xyz +
			   inJointWeight.y * (J1.normal * vec4(inNorm, 0.0)).xyz +
			   inJointWeight.z * (J2.normal * vec4(inNorm, 0.0)).xyz +
			   inJointWeight.w * (J3.normal * vec4(inNorm, 0.0)).xyz;

	fragPosLightSpace = frame.lightVP * skinnedPos;

	fragUV = inUV;

	vec3 tanTmp = vec3(0.0);
	tanTmp += inJointWeight.x * (mat3(J0.model) * inTangent.xyz);
	tanTmp += inJointWeight.y * (mat3(J1.model) * inTangent.xyz);
	tanTmp += inJointWeight.z * (mat3(J2.model) * inTangent.xyz);
	tanTmp += inJointWeight.w * (mat3(J3.model) * inTangent.xyz);
	tanTmp = normalize(tanTmp);
	fragTan = vec4(tanTmp, inTangent.w);
}
