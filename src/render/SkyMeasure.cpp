#include "render/SkyMeasure.hpp"
#include "modules/Starter.hpp"		// stb_image (stbi_loadf)
#include <cmath>
#include <iostream>

namespace {
	/* Direction of the centre of pixel (x, y) of a W x H equirectangular map: the inverse of dirToEquirectUV()
	 * in common.glsl (u = -(azimuth / 2 pi + 0.5) mod 1, v = 0.5 - elevation / pi) */
	glm::vec3 pixelDirection(int x, int y, int W, int H) {
		const double PI = 3.14159265358979323846;
		const double u = (x + 0.5) / W, v = (y + 0.5) / H;
		const double azimuth = -2.0 * PI * (u + 0.5);
		const double elevation = PI * (0.5 - v);
		return glm::vec3(std::sin(azimuth) * std::cos(elevation), std::sin(elevation), std::cos(azimuth) * std::cos(elevation));
	}
}

SkyMeasurement measureSky(const std::string &hdrFile) {
	SkyMeasurement m;
	int W, H, channels;
	float *p = stbi_loadf(hdrFile.c_str(), &W, &H, &channels, 3);
	if(!p) {
		std::cout << "measureSky: cannot read " << hdrFile << "\n";
		return m;
	}
	const double PI = 3.14159265358979323846;
	auto radiance = [&](int x, int y) { const float *q = p + 3 * ((size_t)y * W + x); return glm::vec3(q[0], q[1], q[2]); };

	// The brightest pixel: the sun's core
	int px = 0, py = 0;
	for(int y = 0; y < H; y++) {
		for(int x = 0; x < W; x++) {
			float Y = luminance(radiance(x, y));
			if(Y > m.sunPeak) { m.sunPeak = Y; px = x; py = y; }
		}
	}
	const glm::vec3 peakDir = pixelDirection(px, py, W, H);
	const float cosDisc = std::cos(glm::radians(SkyMeasurement::DISC_RADIUS_DEG));
	const float threshold = SkyMeasurement::DISC_FRACTION * m.sunPeak;

	glm::dvec3 Esun(0.0), Esky(0.0), centroid(0.0);
	for(int y = 0; y < H; y++) {
		const double theta = PI * (y + 0.5) / H;							// polar angle of the row
		const double dw = (2.0 * PI / W) * (PI / H) * std::sin(theta);		// solid angle of its pixels
		for(int x = 0; x < W; x++) {
			const glm::vec3 L = radiance(x, y);
			const glm::vec3 dir = pixelDirection(x, y, W, H);
			if(glm::dot(dir, peakDir) >= cosDisc && luminance(L) >= threshold) {
				Esun += glm::dvec3(L) * dw;
				centroid += glm::dvec3(dir) * (double)luminance(L) * dw;
				m.discPixels++;
			} else if(theta < PI / 2) {
				Esky += glm::dvec3(L) * (dw * std::cos(theta));
			}
		}
	}
	stbi_image_free(p);

	m.sunDirection = glm::normalize(glm::vec3(centroid));
	m.sunAzimuthDeg = glm::degrees(std::atan2(m.sunDirection.x, m.sunDirection.z));
	m.sunElevationDeg = glm::degrees(std::asin(glm::clamp(m.sunDirection.y, -1.0f, 1.0f)));
	m.sunIlluminance = glm::vec3(Esun);
	m.skyIlluminance = glm::vec3(Esky);
	m.valid = true;
	std::cout << "Sky " << hdrFile << ": sun at azimuth " << m.sunAzimuthDeg << ", elevation " << m.sunElevationDeg
			  << " (" << m.discPixels << " px, peak " << m.sunPeak << "), E_sun " << luminance(m.sunIlluminance)
			  << ", E_sky " << luminance(m.skyIlluminance) << "\n";
	return m;
}
