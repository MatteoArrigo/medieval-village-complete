#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : require

#include "common.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNorm;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inTangent;

layout(location = 0) out vec3 fragPos;
layout(location = 1) out vec3 fragNorm;
layout(location = 2) out vec2 fragUV;
layout(location = 3) out vec4 fragTan;
layout(location = 4) out vec4 fragPosLightSpace;
// Per-object material factors (constant over the whole draw of an object)
layout(location = 5) flat out vec4 matF0;
layout(location = 6) flat out vec4 matF1;
layout(location = 7) flat out int userInt;

void main() {
	ObjectData obj = objects[OBJECT_INDEX];
	vec4 worldPos = obj.model * vec4(inPosition, 1.0);

	gl_Position = frame.viewProj * worldPos;
	fragPos = worldPos.xyz;
	fragNorm = normalize((obj.normal * vec4(inNorm, 0.0)).xyz);
	fragUV = inUV;
	fragTan = vec4(normalize(mat3(obj.model) * inTangent.xyz), inTangent.w);

	fragPosLightSpace = frame.lightVP * worldPos;
	MaterialData mat = materials[obj.i0.w];
	matF0 = mat.p[0];
	matF1 = mat.p[1];
	userInt = obj.i0.z;
}
