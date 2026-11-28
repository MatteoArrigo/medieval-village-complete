#pragma once

/*
 * Data formats shared between the CPU code and the shaders:
 *  - the vertex formats of the models (must match the VertexDescriptors and the shader inputs)
 *  - the per-frame uniform block (must match FrameUBO in shaders/common.glsl, std140 layout)
 */

#include "modules/Starter.hpp"

#define MAX_POINT_LIGHTS 64
#define MAX_PROBES 4		// = ReflectionProbes::MAX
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
	// std140: each vec3 is followed by a float that fills its 16 bytes. The light values are physical (lux, nits,
	// candela per channel); the shaders apply the exposure when they write their result (toTarget, common.glsl)
	alignas(16) glm::vec3 sunDirection;		// towards the sun (unit)
	float time;								// seconds
	alignas(16) glm::vec3 sunIlluminance;	// rgb illuminance on a surface facing the sun
	float exposure;							// the camera's exposure multiplier, 1 / (1.2 * 2^EV100)
	alignas(16) glm::vec3 ambient;			// the sky's illuminance on the ground, E_sky
	float skyScale;							// from the HDR sky map's pixels to nits
	alignas(16) glm::vec3 eyePos;			// camera position
	float skyYaw;							// rotation of the sky map around Y (radians)
	alignas(16) glm::vec3 shadowFocus;		// point the shadow map is centered on
	float shadowDistance;					// radius around it where the shadows are guaranteed
	alignas(16) int environment;			// index of the current environment (its sky maps)
	int pointLightCount;
	int lightingView;						// lighting debug view: 0 off, 1 sun shadow, 2 point-light range, 3-8 material, 9-15 sky light / furnace / spec. occlusion / probes only (lighting.glsl)
	int hdrSky;								// 1: the HDR sky; 0: the same sky clipped and quantized as an 8-bit image (comparisons)
	alignas(16) float emission;				// 1: emissive materials on, 0: off (comparisons)
	float pad1;
	int brdf;								// the specular distribution (lib/brdf.glsl): 0 Blinn-Phong, 1 GGX at Blinn-Phong's highlight size, 2 GGX (alpha = roughness^2)
	int ibl;								// the sky's diffuse light: 0 constant ambient (E_sky), 1 SH9 irradiance, 2 SH9 + specular IBL (split sum)
	alignas(16) glm::vec4 pointLightPositions[MAX_POINT_LIGHTS];	// xyz (w unused)
	alignas(16) glm::vec4 pointLightColors[MAX_POINT_LIGHTS];		// rgb: intensity in candela per channel; black = off
	alignas(16) glm::vec4 irradianceSH[9];	// rgb: the sky's irradiance coefficients in lux (SH9, Environment::irradiance)
	alignas(16) float specularLevels;		// the prefiltered cube maps' last level (SkyIBL::LEVELS - 1): lod = roughness * this
	float skyLod;							// debug: >= 0 draws the sky from that level of the prefiltered cube map
	int multiScatter;						// 1: the GGX lobe's multiple scattering compensated (Turquin for the lights, Fdez-Aguera for the IBL)
	int specOcclusion;						// 1: the specular IBL attenuated by the specular and horizon occlusion
	// The reflection probes (render/ReflectionProbes): at most MAX_PROBES, their maps are probeMaps[probeBase + i]
	alignas(16) glm::vec4 probePosition[MAX_PROBES];		// xyz: the capture point; w: the influence's fade margin (m)
	alignas(16) glm::vec4 probeBoxMin[MAX_PROBES];			// xyz: the parallax box
	alignas(16) glm::vec4 probeBoxMax[MAX_PROBES];
	alignas(16) glm::vec4 probeInfluenceCenter[MAX_PROBES];	// xyz: the influence box (oriented): its center,
	alignas(16) glm::vec4 probeInfluenceHalf[MAX_PROBES];	// its half size,
	alignas(16) glm::vec4 probeInfluenceAxes[3 * MAX_PROBES];	// and its local x, y, z axes (unit, world space)
	alignas(16) int probeCount;
	int probeBase;							// the current environment's first map
	int probesOn;							// 1: the reflections read the probes; 0: the sky only (and while capturing them)
	float probeExposure;					// the exposure multiplier the current environment's probes were captured with
	alignas(16) int probeDebug;				// debug view 13: the probe whose capture is projected on the scene
	int pad4, pad5, pad6;
};
// The std140 offsets of the GLSL block (shaders/lib/common.glsl): a mismatch would silently shift every field
static_assert(offsetof(FrameUBO, sunDirection) == 192 && offsetof(FrameUBO, time) == 204, "FrameUBO layout");
static_assert(offsetof(FrameUBO, shadowDistance) == 268 && offsetof(FrameUBO, environment) == 272, "FrameUBO layout");
static_assert(offsetof(FrameUBO, emission) == 288 && offsetof(FrameUBO, pointLightPositions) == 304, "FrameUBO layout");
static_assert(offsetof(FrameUBO, specularLevels) == 304 + 2 * 16 * MAX_POINT_LIGHTS + 9 * 16, "FrameUBO layout");
static_assert(offsetof(FrameUBO, probePosition) == 304 + 2 * 16 * MAX_POINT_LIGHTS + 9 * 16 + 16, "FrameUBO layout");
static_assert(offsetof(FrameUBO, probeCount) == offsetof(FrameUBO, probePosition) + 8 * 16 * MAX_PROBES, "FrameUBO layout");
static_assert(offsetof(FrameUBO, ibl) == 300 && offsetof(FrameUBO, irradianceSH) == 304 + 2 * 16 * MAX_POINT_LIGHTS, "FrameUBO layout");
// NOTE: Up to now, the point light calculations are present only in terrain, buildings and characters pipelines.
// If you want the torches to enlight also other meshes, add those calculations in the corresponding pipelines, too
