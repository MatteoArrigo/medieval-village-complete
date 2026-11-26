#pragma once

#include "render/ExposureMeter.hpp"

/**
 * Automatic exposure (eye adaptation): the camera's EV100 follows the luminance of what it sees.
 *
 *  1. Metering (ExposureMeter): the average log2 luminance of the pixels between two percentiles of the histogram
 *     (lowPercentile..highPercentile: neither the darkest pixels, a night sky or deep shadows, nor the brightest,
 *     the sun, fires and lamps, pull it).
 *  2. Target: the EV100 that a reflected-light meter sets for that average, EV100 = log2(L_avg * S / K) with ISO
 *     S = 100 and the meters' calibration constant K = 12.5 (ISO 2720). With the saturation-based exposure
 *     1 / (1.2 * 2^EV100) (Environment::exposure), the average lands at ~0.1 before tone mapping: the mid-tones.
 *     Minus the compensation (stops, + = brighter), clamped to the environment's range: the limits of the camera
 *     (or of the eye), which also keep a night darker than a fully adapted view of it.
 *  3. Adaptation: the EV100 moves towards the target exponentially, faster when the scene gets brighter (the
 *     iris closes fast) than when it gets darker (dark adaptation is slow).
 *
 * The histogram arrives a couple of frames late (ExposureMeter): the adaptation hides it. snap() jumps to the
 * target as soon as a frame rendered after the call has been measured: on cuts (another environment, a capture
 * shot), where an adaptation from the previous view would be wrong (and the captures must be deterministic).
 * Until then the exposure is held. Startup is such a cut: the exposure starts from start()'s value (the
 * environment's fixed EV100) and jumps at the first measurement.
 */
class AutoExposure {
public:
	struct Settings {
		float lowPercentile = 0.5f;
		float highPercentile = 0.95f;
		float speedBrighter = 3.0f;		// 1/s: towards a brighter scene (the EV100 goes up)
		float speedDarker = 1.0f;		// 1/s: towards a darker one
	};
	Settings settings;

	/** The reflected-light meter: the EV100 that exposes an average log2 luminance (nits) at the mid-tones */
	static float meterEV100(float log2Luminance);

	/**
	 * Called every frame: takes the meter's new measurement (if any), then adapts.
	 * @param dt            time step (s): the capture's fixed one in capture mode
	 * @param minEV, maxEV  the environment's range
	 * @param compensation  stops, + = brighter
	 */
	void update(const ExposureMeter &meter, float dt, float minEV, float maxEV, float compensation);
	/** The exposure before the first measurement (the environment's fixed EV100): called once, at startup */
	void start(float ev100) { ev = target = ev100; }
	/** A cut: hold the exposure, then jump to the target once a frame from now on has been measured */
	void snap(long currentFrame) { snapFrame = currentFrame; }

	float ev100() const { return ev; }
	float targetEV100() const { return target; }
	/** The last metered average (log2 nits) */
	float meteredLog2() const { return metered; }

private:
	float ev = 0.0f, target = 0.0f, metered = 0.0f;
	long lastFrame = -1;		// the frame of the last measurement taken
	long snapFrame = 0;			// jump at the first measurement of a frame >= this (-1: none pending); startup is a cut
};
