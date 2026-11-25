#pragma once

/*
 * Data formats shared between the CPU code and the shaders:
 *  - the vertex formats of the models (must match the VertexDescriptors and the shader inputs)
 *  - the per-frame uniform block (must match FrameUBO in shaders/common.glsl, std140 layout)
 */

#include "modules/Starter.hpp"

#define MAX_POINT_LIGHTS 64
#define MAX_JOINTS 100

///////////////////////////////////////////////
/// VERTEX FORMATS						  /////
///////////////////////////////////////////////

/** Skinned characters */
struct VertexChar {
	glm::vec3 pos;
	glm::vec3 norm;
	glm::vec2 UV;
    glm::vec4 tan;
	glm::uvec4 jointIndices;
	glm::vec4 weights;
};

/** Skybox */
struct VertexPos {
	glm::vec3 pos;
};

/** Water */
struct VertexNormUV {
	glm::vec3 pos;
	glm::vec3 norm;
	glm::vec2 UV;
};

/** Everything else (terrain, buildings, props, vegetation, torches) */
struct VertexTan {
	glm::vec3 pos;
	glm::vec3 norm;
	glm::vec2 UV;
	glm::vec4 tan;
};

///////////////////////////////////////////////
/// FRAME UNIFORMS						  /////
///////////////////////////////////////////////

/**
 * Data of the frame, shared by all the objects and all the pipelines (set 0, binding 0).
 * It must match the FrameUBO block in shaders/common.glsl (std140 layout).
 * The per-object data (world matrix, normal matrix, material factors) is managed by the Scene
 * (storage buffer, set 0 binding 1), the per-joint data of the characters too (binding 3).
 */
struct FrameUBO {
	alignas(16) glm::mat4 viewProj;
	alignas(16) glm::mat4 lightVP;
	alignas(16) glm::mat4 skyInvViewProj;	// clip space -> view direction (inverse of the camera's rotation-projection)
	// Light values (sun color, ambient, point light colors, sky scale) are photometric (lux, candela, nits), times
	// the pre-exposure (params.z): see Environment and main.cpp
	alignas(16) glm::vec4 lightDir;
	alignas(16) glm::vec4 lightColor;
	alignas(16) glm::vec4 eyePos;
	alignas(16) glm::vec4 debug;
	alignas(16) glm::vec4 params;		// x: time, y: emission on (1) / off (0), z: pre-exposure multiplier
	alignas(16) glm::vec4 shadowFocus;	// xyz: point the shadow map is centered on, w: shadow distance
	alignas(16) glm::ivec4 iparams;		// x: sun light index, y: number of point lights
	alignas(16) glm::vec4 sky;			// x: 1 = HDR sky maps, 0 = the 8-bit ones; y: scale to nits (pre-exposed); z: yaw (radians);
										// w: share of the sun light not in the sky map (Environment::sunOutsideSky)
	alignas(16) glm::vec4 ambient;		// rgb: the sky's illuminance on the ground, E_sky (the ambient light)
    // For padding mismatch reasons, positions are in vec4 format, but the last coordinate is not used
	alignas(16) glm::vec4 pointLightPositions[MAX_POINT_LIGHTS];
	alignas(16) glm::vec4 pointLightColors[MAX_POINT_LIGHTS];
};
// NOTE: Up to now, the point light calculations are present only in terrain, buildings and characters pipelines.
// If you want the torches to enlight also other meshes, add those calculations in the corresponding pipelines, too
