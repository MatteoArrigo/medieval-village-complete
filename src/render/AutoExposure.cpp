#include "render/AutoExposure.hpp"
#include <algorithm>
#include <cmath>

float AutoExposure::meterEV100(float log2Luminance) {
	const float S = 100.0f, K = 12.5f;
	return log2Luminance + std::log2(S / K);
}

void AutoExposure::update(const ExposureMeter &meter, float dt, float minEV, float maxEV, float compensation) {
	// 1. A new measurement; the first one of the view after a cut ends the wait
	bool cut = false;
	if(meter.valid() && meter.frame() != lastFrame) {
		lastFrame = meter.frame();
		float avg;
		if(meter.percentileAverage(settings.lowPercentile, settings.highPercentile, avg)) {
			metered = avg;
			if(snapFrame >= 0 && meter.frame() >= snapFrame) {
				snapFrame = -1;
				cut = true;
			}
		}
	}
	// No measurement of this view yet (startup, cut): hold the exposure
	if(snapFrame >= 0) return;
	// 2. The target (recomputed every frame: the range or the compensation may have changed since the measurement)
	target = std::clamp(meterEV100(metered) - compensation, minEV, maxEV);
	if(cut) {
		ev = target;
		return;
	}
	// 3. Exponential adaptation, frame-rate independent: the share of the gap closed in dt is 1 - e^(-speed dt)
	const float speed = target > ev ? settings.speedBrighter : settings.speedDarker;
	ev += (target - ev) * (1.0f - std::exp(-speed * dt));
}
