#pragma once

#include <array>
#include <glm/glm.hpp>

/**
 * Real spherical harmonics up to band 2 (9 functions), rgb coefficients: the representation of the sky's diffuse
 * light (docs/improvements/02.ibl-pbr/03-diffuse-ibl.md).
 *
 * The basis is written directly in the engine's axes (y up), in this order, the same as irradianceSH() in
 * shaders/lib/lighting.glsl:
 *   0: 0.282095                1: 0.488603 x             2: 0.488603 y             3: 0.488603 z
 *   4: 1.092548 xz             5: 1.092548 xy            6: 1.092548 yz
 *   7: 0.315392 (3 y^2 - 1)    8: 0.546274 (x^2 - z^2)
 *
 * A radiance L(w) is projected as L_i = integral of L(w) Y_i(w) dw. Its irradiance on a surface of normal n (the
 * clamped-cosine convolution, Ramamoorthi and Hanrahan 2001) is E(n) = sum_i A_band(i) L_i Y_i(n), with
 * A_0 = pi, A_1 = 2 pi / 3, A_2 = pi / 4: irradiance() returns the coefficients A_band(i) L_i, which the shader
 * only has to multiply by Y_i(n).
 */
struct SH9 {
	std::array<glm::vec3, 9> c{};

	static constexpr int SIZE = 9;

	static std::array<float, 9> basis(const glm::vec3 &d) {
		return {0.282095f,
				0.488603f * d.x, 0.488603f * d.y, 0.488603f * d.z,
				1.092548f * d.x * d.z, 1.092548f * d.x * d.y, 1.092548f * d.y * d.z,
				0.315392f * (3.0f * d.y * d.y - 1.0f), 0.546274f * (d.x * d.x - d.z * d.z)};
	}

	SH9 &operator+=(const SH9 &o) { for(int i = 0; i < SIZE; i++) c[i] += o.c[i]; return *this; }
	SH9 operator+(const SH9 &o) const { SH9 r = *this; return r += o; }
	SH9 operator*(const glm::vec3 &s) const { SH9 r = *this; for(auto &v : r.c) v *= s; return r; }
	SH9 operator*(float s) const { return *this * glm::vec3(s); }

	/** A uniform rgb radiance L over the region whose basis integrals (sum of Y_i dw) are b */
	static SH9 uniform(const glm::vec3 &L, const std::array<float, 9> &b) {
		SH9 r;
		for(int i = 0; i < SIZE; i++) r.c[i] = L * b[i];
		return r;
	}

	/** The value of the function in direction d */
	glm::vec3 eval(const glm::vec3 &d) const {
		const std::array<float, 9> y = basis(d);
		glm::vec3 r(0.0f);
		for(int i = 0; i < SIZE; i++) r += c[i] * y[i];
		return r;
	}

	/** The clamped-cosine convolution: from radiance coefficients to irradiance coefficients */
	SH9 irradiance() const {
		const float PI = 3.14159265358979f;
		const float A[9] = {PI, 2.0f * PI / 3.0f, 2.0f * PI / 3.0f, 2.0f * PI / 3.0f,
							PI / 4.0f, PI / 4.0f, PI / 4.0f, PI / 4.0f, PI / 4.0f};
		SH9 r;
		for(int i = 0; i < SIZE; i++) r.c[i] = c[i] * A[i];
		return r;
	}

	/** The same function turned by the rotation R: g(R w) = f(w). Band 0 is invariant; band 1 is a linear form
	 *  (its coefficients rotate as a vector); band 2 is a traceless quadratic form w^T Q w (Q -> R Q R^T) */
	SH9 rotated(const glm::mat3 &R) const {
		const float k1 = 1.092548f, k2 = 0.315392f, k3 = 0.546274f;
		SH9 r;
		r.c[0] = c[0];
		for(int ch = 0; ch < 3; ch++) {
			const glm::vec3 v = R * glm::vec3(c[1][ch], c[2][ch], c[3][ch]);
			r.c[1][ch] = v.x; r.c[2][ch] = v.y; r.c[3][ch] = v.z;
			// on the unit sphere 3 y^2 - 1 = 2 y^2 - x^2 - z^2
			glm::mat3 Q(0.0f);		// Q[col][row]; symmetric
			Q[0][0] = -c[7][ch] * k2 + c[8][ch] * k3;
			Q[1][1] = 2.0f * c[7][ch] * k2;
			Q[2][2] = -c[7][ch] * k2 - c[8][ch] * k3;
			Q[0][2] = Q[2][0] = 0.5f * k1 * c[4][ch];
			Q[0][1] = Q[1][0] = 0.5f * k1 * c[5][ch];
			Q[1][2] = Q[2][1] = 0.5f * k1 * c[6][ch];
			const glm::mat3 P = R * Q * glm::transpose(R);
			r.c[4][ch] = 2.0f * P[0][2] / k1;
			r.c[5][ch] = 2.0f * P[0][1] / k1;
			r.c[6][ch] = 2.0f * P[1][2] / k1;
			r.c[7][ch] = P[1][1] / (2.0f * k2);
			r.c[8][ch] = (P[0][0] - P[2][2]) / (2.0f * k3);
		}
		return r;
	}
};
