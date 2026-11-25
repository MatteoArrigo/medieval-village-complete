#pragma once

#include "scene/World.hpp"
#include "scene/Components.hpp"
#include "render/FrameData.hpp"

/**
 * Point lights: every LightComponent becomes one entry of the point light arrays of the FrameUBO.
 * A light is lit while its entity is active.
 */
class LightSystem {
public:
	/** Assigns the light indices (in entity order). Returns false if there are too many lights. */
	bool init(World &world);
	/** Writes positions, colors and count of the point lights in the frame uniforms. The color written is the
	 *  luminous intensity (cd) per channel, times the pre-exposure (see Environment / main.cpp) */
	void fill(World &world, FrameUBO &ubo, float time, float exposure);
	/** Switches the "nightAuto" lights on when the night starts, off when it ends */
	void setNight(World &world, bool night);
	int count() const { return nLights; }
private:
	int nLights = 0;
};
