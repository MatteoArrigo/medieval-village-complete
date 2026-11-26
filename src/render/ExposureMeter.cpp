#include "render/ExposureMeter.hpp"
#include <algorithm>

void ExposureMeter::read(const uint32_t *bins, long frame) {
	total = 0;
	for(int i = 0; i < BINS; i++) {
		counts[i] = bins[i];
		total += bins[i];
	}
	measuredFrame = frame;
}

float ExposureMeter::binLog2(float bin) {
	return PostProcess::HISTOGRAM_LOG2_MIN + bin / BINS * (PostProcess::HISTOGRAM_LOG2_MAX - PostProcess::HISTOGRAM_LOG2_MIN);
}

float ExposureMeter::log2ToBin(float log2Luminance) {
	return (log2Luminance - PostProcess::HISTOGRAM_LOG2_MIN) / (PostProcess::HISTOGRAM_LOG2_MAX - PostProcess::HISTOGRAM_LOG2_MIN) * BINS;
}

bool ExposureMeter::percentileAverage(float low, float high, float &log2Luminance) const {
	if(total == 0) return false;
	/* Walk the bins in order, keeping only the part of each bin's count that falls between the two percentiles
	 * (a bin can be cut by them), and average the bins' centers weighted by those counts */
	const double lo = low * (double)total, hi = high * (double)total;
	double below = 0.0, weight = 0.0, sum = 0.0;
	for(int i = 0; i < BINS; i++) {
		const double c = counts[i];
		const double inside = std::max(0.0, std::min(below + c, hi) - std::max(below, lo));
		sum += inside * binLog2(i + 0.5f);
		weight += inside;
		below += c;
	}
	if(weight <= 0.0) return false;
	log2Luminance = (float)(sum / weight);
	return true;
}

float ExposureMeter::percentile(float p) const {
	const double target = p * (double)total;
	double below = 0.0;
	for(int i = 0; i < BINS; i++) {
		if(below + counts[i] >= target && counts[i] > 0) {
			const double f = (target - below) / counts[i];		// position inside the bin
			return binLog2(i + (float)f);
		}
		below += counts[i];
	}
	return binLog2((float)BINS);
}
