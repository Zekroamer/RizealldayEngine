#pragma once
#include <algorithm>
#include <cmath>

namespace DofMath {

/// Computes the signed Circle of Confusion (pixels at 1080p) for a linear view-space depth.
/// - Returns 0 inside [focusDistance - focusRange * 0.5, focusDistance + focusRange * 0.5].
/// - Negative values (-nearBlur..0) indicate the near (foreground) field.
/// - Positive values (0..+farBlur) indicate the far (background) field.
/// - Symmetric around focusDistance when nearBlur == farBlur.
/// Keep in sync with Post.DofDown.PS.hlsl / Post.DofComposite.PS.hlsl.
inline float ComputeSignedCoC(float linearDepth, float focusDistance, float focusRange, float nearBlur, float farBlur)
{
	const float safeFocus = (std::max)(focusDistance, 0.05f);
	const float halfRange = (std::max)(focusRange, 0.0f) * 0.5f;
	const float delta = linearDepth - safeFocus;
	const float absDelta = std::abs(delta);
	if (absDelta <= halfRange) {
		return 0.0f;
	}
	const float excess = absDelta - halfRange;
	const float transitionSpan = (std::max)(safeFocus * 0.5f, 1.0f);
	const float t = std::clamp(excess / transitionSpan, 0.0f, 1.0f);
	return (delta < 0.0f) ? (-t * (std::max)(nearBlur, 0.0f)) : (t * (std::max)(farBlur, 0.0f));
}

/// Smoothly adapts focus distance toward targetDistance using exponential decay (speed <= 0 snaps immediately).
inline float SmoothFocusDistance(float currentDistance, float targetDistance, float deltaTime, float autoFocusSpeed)
{
	const float target = (std::max)(targetDistance, 0.05f);
	if (autoFocusSpeed <= 0.0f || deltaTime <= 0.0f || currentDistance <= 0.0f) {
		return target;
	}
	const float alpha = 1.0f - std::exp(-deltaTime * autoFocusSpeed);
	return currentDistance + (target - currentDistance) * alpha;
}

} // namespace DofMath
