#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace AutoExposureMath {

static constexpr uint32_t kHistogramBins = 64;
static constexpr float kMinLogLum = -10.0f;
static constexpr float kMaxLogLum = 10.0f;
// Linear target key before ACES Narkowicz (c * 0.6): Aces(0.25) ~= 0.215 linear ~= 0.50 sRGB mid-grey.
static constexpr float kTargetKeyLuminance = 0.25f;

/// Maps linear luminance to a 0..63 histogram bin matching Post.AutoExposureHistogram.CS.hlsl.
inline uint32_t LuminanceToBin(float luma, float minLogLum = kMinLogLum, float maxLogLum = kMaxLogLum)
{
	if (luma <= 1e-5f) return 0u;
	const float range = (std::max)(maxLogLum - minLogLum, 1e-4f);
	const float t = std::clamp((std::log2(luma) - minLogLum) / range, 0.0f, 1.0f);
	const uint32_t bin = static_cast<uint32_t>(std::floor(t * static_cast<float>(kHistogramBins)));
	return (std::min)(bin, kHistogramBins - 1u);
}

/// Weighted average log2 luminance across the histogram slice [lowPercent, highPercent] (0..1).
/// Outliers below lowPercent (black pixels) and above highPercent (sun / specular spikes) are trimmed out.
inline float ComputePercentileLogLuminance(
	const uint32_t bins[kHistogramBins],
	float lowPercent,
	float highPercent,
	float minLogLum = kMinLogLum,
	float maxLogLum = kMaxLogLum)
{
	double totalWeight = 0.0;
	for (uint32_t i = 0; i < kHistogramBins; ++i) {
		totalWeight += static_cast<double>(bins[i]);
	}
	if (totalWeight <= 0.0) return 0.0f;

	const float lo = std::clamp(lowPercent, 0.0f, 0.99f);
	const float hi = std::clamp(highPercent, lo + 0.01f, 1.0f);
	const double lowCut = totalWeight * static_cast<double>(lo);
	const double highCut = totalWeight * static_cast<double>(hi);

	double cumulative = 0.0;
	double weightedLogSum = 0.0;
	double selectedWeight = 0.0;
	const double range = static_cast<double>(maxLogLum - minLogLum);

	for (uint32_t i = 0; i < kHistogramBins; ++i) {
		const double count = static_cast<double>(bins[i]);
		const double binStart = cumulative;
		const double binEnd = cumulative + count;
		cumulative = binEnd;
		if (count <= 0.0) continue;

		const double overlapStart = (std::max)(binStart, lowCut);
		const double overlapEnd = (std::min)(binEnd, highCut);
		if (overlapEnd > overlapStart) {
			const double w = overlapEnd - overlapStart;
			const double binCenterLog = static_cast<double>(minLogLum) + ((static_cast<double>(i) + 0.5) / static_cast<double>(kHistogramBins)) * range;
			weightedLogSum += binCenterLog * w;
			selectedWeight += w;
		}
	}
	if (selectedWeight <= 0.0) return 0.0f;
	return static_cast<float>(weightedLogSum / selectedWeight);
}

/// Target exposure multiplier from average log2 luminance, EV clamps and EV compensation.
inline float TargetExposureFromLogLum(float avgLogLum, float minEV, float maxEV, float exposureCompensation, float targetKey = kTargetKeyLuminance)
{
	const float loEV = (std::min)(minEV, maxEV);
	const float hiEV = (std::max)(minEV, maxEV);
	const float clampedEV = std::clamp(avgLogLum, loEV, hiEV);
	const float avgLum = std::exp2(clampedEV);
	return (targetKey / (std::max)(avgLum, 1e-5f)) * std::exp2(exposureCompensation);
}

/// Smoothly adapts exposure in EV space using separate brighten (speedUp) and darken (speedDown) time constants (seconds).
inline float AdaptExposure(float currentExposure, float targetExposure, float deltaTime, float adaptSpeedUp, float adaptSpeedDown, bool reset)
{
	const float safeTarget = (std::max)(targetExposure, 1e-4f);
	if (reset || deltaTime <= 0.0f || currentExposure <= 1e-5f) return safeTarget;
	const float tau = (safeTarget > currentExposure) ? adaptSpeedUp : adaptSpeedDown;
	if (tau <= 1e-4f) return safeTarget;
	const float alpha = 1.0f - std::exp(-deltaTime / tau);
	const float curLog = std::log2(currentExposure);
	const float tgtLog = std::log2(safeTarget);
	return std::exp2(curLog + (tgtLog - curLog) * alpha);
}

} // namespace AutoExposureMath
