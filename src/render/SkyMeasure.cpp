#include "render/SkyMeasure.hpp"
#include "modules/Starter.hpp"		// FloatImage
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

SkyMeasurement measureSky(const FloatImage &map, const std::string &name) {
	SkyMeasurement m;
	if(map.empty()) {
		std::cout << "measureSky: no pixels for " << name << "\n";
		return m;
	}
	const int W = map.width, H = map.height;
	const float *p = map.rgba.data();
	const double PI = 3.14159265358979323846;
	auto radiance = [&](int x, int y) { const float *q = p + 4 * ((size_t)y * W + x); return glm::vec3(q[0], q[1], q[2]); };

	// The brightest pixel: the sun's core
	int px = 0, py = 0;
	for(int y = 0; y < H; y++) {
		for(int x = 0; x < W; x++) {
			float Y = luminance(radiance(x, y));
			if(Y > m.sunPeak) { m.sunPeak = Y; px = x; py = y; }
		}
	}
	const glm::vec3 peakDir = pixelDirection(px, py, W, H);
	m.peakDirection = peakDir;
	const float cosDisc = std::cos(glm::radians(SkyMeasurement::DISC_RADIUS_DEG));
	const float threshold = SkyMeasurement::DISC_FRACTION * m.sunPeak;

	const float cosRing = std::cos(glm::radians(SkyMeasurement::RING_RADIUS_DEG));

	// Sums in double precision (millions of pixels); the SH parts: sky, ground, disc and the basis integrals
	glm::dvec3 Esun(0.0), Esky(0.0), centroid(0.0), ringSum(0.0);
	double ringArea = 0.0;
	std::array<glm::dvec3, 9> sky{}, ground{}, disc{};
	std::array<double, 9> discB{}, lowerB{};
	for(int y = 0; y < H; y++) {
		const double theta = PI * (y + 0.5) / H;							// polar angle of the row
		const double dw = (2.0 * PI / W) * (PI / H) * std::sin(theta);		// solid angle of its pixels
		const bool upper = theta < PI / 2;
		for(int x = 0; x < W; x++) {
			const glm::vec3 L = radiance(x, y);
			const glm::vec3 dir = pixelDirection(x, y, W, H);
			const std::array<float, 9> Y = SH9::basis(dir);
			const float cosPeak = glm::dot(dir, peakDir);
			if(!upper) for(int i = 0; i < 9; i++) lowerB[i] += Y[i] * dw;
			if(cosPeak >= cosDisc && luminance(L) >= threshold) {
				Esun += glm::dvec3(L) * dw;
				centroid += glm::dvec3(dir) * (double)luminance(L) * dw;
				m.discPixels++;
				for(int i = 0; i < 9; i++) { disc[i] += glm::dvec3(L) * (Y[i] * dw); discB[i] += Y[i] * dw; }
				continue;
			}
			if(cosPeak >= cosRing) { ringSum += glm::dvec3(L) * dw; ringArea += dw; }
			std::array<glm::dvec3, 9> &part = upper ? sky : ground;
			for(int i = 0; i < 9; i++) part[i] += glm::dvec3(L) * (Y[i] * dw);
			if(upper) Esky += glm::dvec3(L) * (dw * std::cos(theta));
		}
	}
	for(int i = 0; i < 9; i++) {
		m.shSky.c[i] = glm::vec3(sky[i]);
		m.shGround.c[i] = glm::vec3(ground[i]);
		m.shDisc.c[i] = glm::vec3(disc[i]);
		m.discBasis[i] = (float)discB[i];
		m.lowerBasis[i] = (float)lowerB[i];
	}
	m.ringRadiance = ringArea > 0.0 ? glm::vec3(ringSum / ringArea) : glm::vec3(0.0f);
	m.sunDirection = glm::normalize(glm::vec3(centroid));
	m.sunAzimuthDeg = glm::degrees(std::atan2(m.sunDirection.x, m.sunDirection.z));
	m.sunElevationDeg = glm::degrees(std::asin(glm::clamp(m.sunDirection.y, -1.0f, 1.0f)));
	m.sunIlluminance = glm::vec3(Esun);
	m.skyIlluminance = glm::vec3(Esky);
	m.valid = true;
	std::cout << "Sky " << name << ": sun at azimuth " << m.sunAzimuthDeg << ", elevation " << m.sunElevationDeg
			  << " (" << m.discPixels << " px, peak " << m.sunPeak << "), E_sun " << luminance(m.sunIlluminance)
			  << ", E_sky " << luminance(m.skyIlluminance) << ", ring " << luminance(m.ringRadiance)
			  << " (peak / ring " << m.sunPeak / std::max(luminance(m.ringRadiance), 1e-9f) << ")\n";
	return m;
}
