#pragma once

#include <array>
#include <cstdint>
#include "render/PostProcess.hpp"

/**
 * The light meter: the luminance histogram of a rendered frame (PostProcess::measureLuminance, computed on the GPU)
 * read back on the CPU, and the statistics of it that the exposure needs.
 *
 * The histogram is in PHYSICAL luminance (log2 of nits), whatever the exposure the frame was rendered with: the
 * meter's results do not depend on the exposure, which is what lets the automatic exposure (AutoExposure) adjust it
 * without a feedback loop on its own value.
 *
 * Latency: a frame's bins are read when its frame-in-flight slot comes round again, after its fence
 * (MAX_FRAMES_IN_FLIGHT frames later): the GPU never waits for the CPU.
 */
class ExposureMeter {
public:
	static constexpr int BINS = PostProcess::HISTOGRAM_BINS;

	/** Copies the bins of a finished frame. frame: the number of the frame they were measured on */
	void read(const uint32_t *bins, long frame);
	bool valid() const { return measuredFrame >= 0 && total > 0; }
	long frame() const { return measuredFrame; }
	const std::array<uint32_t, BINS> &bins() const { return counts; }
	uint64_t pixels() const { return total; }

	/** log2 of the luminance (nits) at the lower edge of a bin, and the bin of a log2 luminance */
	static float binLog2(float bin);
	static float log2ToBin(float log2Luminance);

	/**
	 * Average log2 luminance (the geometric mean of the luminance, Reinhard 2002) of the pixels between two
	 * percentiles of the histogram: low = 0.5 ignores the darker half of the image, high = 0.95 the brightest 5%
	 * (lights, the sun, fires), which would otherwise pull the average. Returns false without pixels.
	 */
	bool percentileAverage(float low, float high, float &log2Luminance) const;
	/** The log2 luminance below which a fraction p of the pixels lie */
	float percentile(float p) const;

private:
	std::array<uint32_t, BINS> counts{};
	uint64_t total = 0;
	long measuredFrame = -1;
};
