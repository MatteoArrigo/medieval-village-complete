#pragma once

#include "modules/Starter.hpp"

/**
 * The box covered by the sun's shadow map, and its view-projection matrix (the light's "camera").
 *
 * The box FOLLOWS THE CAMERA (see update()): every point closer than DISTANCE to the focus point (the camera) is
 * inside the shadow map, whatever the sun direction. Farther away the shadows fade out (shadowFactor() in
 * lighting.glsl), so the end of the shadow map is never visible as a hard edge.
 *
 * The box does not move at every frame: it is a bit larger than needed (MARGIN on each side) and is re-centered
 * only when the camera gets closer than that to its border, or when the sun moves. This keeps the ShadowRenderer's
 * cache of the static shadows valid most of the time: it is re-rendered only when the box moves (version()
 * changes), i.e. once every MARGIN units of walking.
 */
class SunShadowBox {
public:
	/** Radius around the camera where the shadows are guaranteed (the camera's far plane is much farther:
	 *  covering it all with one map would make the texels huge) */
	static constexpr float DISTANCE = 120.0f;
	/** Slack between the needed sphere and the box: how far the camera moves before the box is re-centered */
	static constexpr float MARGIN = 20.0f;
	/** Extra depth of the box towards the sun, for the casters outside the sphere whose shadows fall inside
	 *  it (long shadows at sunset). NOTE: SHADOW_BIAS in lighting.glsl is relative to the box depth
	 *  (2 * (DISTANCE + MARGIN) + CASTER_REACH = 380 units, about as the old fixed box) */
	static constexpr float CASTER_REACH = 100.0f;

	/**
	 * Places the box around the focus point (call every frame, before using lightVP()).
	 * @param sunFrame  the sun's frame: a rotation whose +z axis points towards the sun (the light looks along -z)
	 * @param focus     world point the shadows are centered on (the camera)
	 * @param mapSize   resolution of the shadow map: the box is moved by whole texels, so that the shadows of the
	 *                  static objects do not shift by fractions of a texel when it is re-centered
	 */
	void update(const glm::mat4 &sunFrame, const glm::vec3 &focus, uint32_t mapSize);

	const glm::mat4 &lightVP() const { return VP; }
	/** Changes whenever lightVP() changes (the sun moved, or the box was re-centered): the static shadows must be
	 *  rendered again */
	uint32_t version() const { return ver; }

private:
	bool valid = false;
	glm::mat4 frame{0.0f};			// the sun's frame the box was computed for
	glm::vec3 center{0.0f};			// box center in light space
	glm::mat4 VP{1.0f};
	uint32_t ver = 0;
};
