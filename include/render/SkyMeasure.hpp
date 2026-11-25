#pragma once

#include <string>
#include <glm/glm.hpp>

struct FloatImage;		// modules/Starter.hpp

/**
 * What an HDR sky map (equirectangular radiance, Radiance .hdr) says about its light, measured by integrating
 * its pixels over the sphere (docs/improvements/01.hdr/02-hdr-render-target.md, section 2.4).
 *
 * Every pixel covers a solid angle  dw = (2 pi / W) (pi / H) sin(theta),  theta = polar angle of its row.
 *  - the sun disc: the pixels near the brightest one, within DISC_RADIUS_DEG of it, whose luminance is at least
 *    DISC_FRACTION of the peak (the core and the bright halo around it)
 *  - sun illuminance on a surface facing the sun:  E_sun = sum over the disc of L dw  (the disc is small: cos ~ 1)
 *  - sky illuminance on the horizontal ground, without the disc:  E_sky = sum over the upper half, disc
 *    excluded, of L cos(theta) dw
 * The values are in the map's own units (each map has its own exposure): only their ratios mean something
 * until a scale is chosen.
 *
 * Directions are in the convention of dirToEquirectUV() (shaders/lib/common.glsl), before any sky rotation.
 */
struct SkyMeasurement {
	bool valid = false;
	glm::vec3 sunDirection{0.0f, 1.0f, 0.0f};	// towards the disc's centroid (unit)
	float sunAzimuthDeg = 0.0f;					// atan2(x, z) of sunDirection, degrees
	float sunElevationDeg = 90.0f;				// above the horizon, degrees
	float sunPeak = 0.0f;						// luminance of the brightest pixel
	glm::vec3 sunIlluminance{0.0f};				// E_sun, rgb
	glm::vec3 skyIlluminance{0.0f};				// E_sky on the horizontal ground, rgb
	int discPixels = 0;

	static constexpr float DISC_FRACTION = 0.01f;
	static constexpr float DISC_RADIUS_DEG = 3.0f;
};

/** Measures a map (float RGBA pixels, as decoded by the texture loading; name: for the log).
 *  valid = false if the image is empty */
SkyMeasurement measureSky(const FloatImage &map, const std::string &name);

/** Luminance (Rec. 709) */
inline float luminance(const glm::vec3 &c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }
