#include "render/SunShadowBox.hpp"

void SunShadowBox::update(const glm::mat4 &sunFrame, const glm::vec3 &focus, uint32_t mapSize) {
	/* Light view: the inverse of the sun's frame (the world as seen from the sun, which looks towards -z of its
	 * frame). Rotations preserve distances, so a sphere of radius R around the focus is, in light space, inside
	 * the cube of half side R around the focus' light-space position */
	const glm::mat4 lightView = glm::inverse(sunFrame);
	const glm::vec3 c = glm::vec3(lightView * glm::vec4(focus, 1.0f));

	const float half = DISTANCE + MARGIN;
	const glm::vec3 d = glm::abs(c - center);
	if(valid && sunFrame == frame && d.x <= MARGIN && d.y <= MARGIN && d.z <= MARGIN)
		return;		// same sun, and the sphere is still inside the box: keep it (and the cached static shadows)

	// Re-center the box, snapped to the texel grid
	const float texel = 2.0f * half / (float)mapSize;
	center = glm::vec3(glm::round(glm::vec2(c) / texel) * texel, c.z);
	frame = sunFrame;
	valid = true;
	ver++;

	/* Orthographic projection of the box. Vulkan's clip space: x, y in [-1,1] with y pointing DOWN, z in [0,1]
	 *   - orthoRH_ZO already gives z in [0,1]; its near/far are distances along -z, hence the minus signs:
	 *     the box goes from DISTANCE + MARGIN below the focus (away from the sun) to
	 *     DISTANCE + MARGIN + CASTER_REACH above it (towards the sun)
	 *   - y is flipped by negating the whole y row ([1][1] and the translation [3][1]): without it the
	 *     shadow map would be mirrored, and the reversed triangle winding would make back-face culling
	 *     drop the faces facing the sun. NOTE: negating only [1][1] (as for the camera matrices) works only
	 *     for a box centered on the light's axis; off-center, it mirrors the box to the opposite side */
	const float zNear = -(center.z + half + CASTER_REACH);
	const float zFar  = -(center.z - half);
	glm::mat4 lightProj = glm::orthoRH_ZO(center.x - half, center.x + half, center.y - half, center.y + half, zNear, zFar);
	lightProj[1][1] *= -1;
	lightProj[3][1] *= -1;
	VP = lightProj * lightView;
}
