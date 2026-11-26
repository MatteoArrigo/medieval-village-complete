#include "render/AutoExposure.hpp"
#include <algorithm>
#include <cmath>

float AutoExposure::meterEV100(float log2Luminance) {
	const float S = 100.0f, K = 12.5f;
	return log2Luminance + std::log2(S / K);
}

void AutoExposure::update(const ExposureMeter &meter, float dt, float minEV, float maxEV, float compensation) {
	// 1-2. A new measurement: its target
	if(meter.valid() && meter.frame() != lastFrame) {
		lastFrame = meter.frame();
		float avg;
		if(meter.percentileAverage(settings.lowPercentile, settings.highPercentile, avg)) {
			metered = avg;
			target = std::clamp(meterEV100(avg) - compensation, minEV, maxEV);
			const bool snapNow = snapFrame >= 0 && meter.frame() >= snapFrame;
			if(!hasValue || snapNow) {
				ev = target;
				hasValue = true;
				snapFrame = -1;
				return;
			}
		}
	}
	if(!hasValue) return;
	// The range or the compensation may have changed since the measurement
	target = std::clamp(meterEV100(metered) - compensation, minEV, maxEV);
	// 3. Exponential adaptation, frame-rate independent: the share of the gap closed in dt is 1 - e^(-speed dt)
	const float speed = target > ev ? settings.speedBrighter : settings.speedDarker;
	ev += (target - ev) * (1.0f - std::exp(-speed * dt));
}
