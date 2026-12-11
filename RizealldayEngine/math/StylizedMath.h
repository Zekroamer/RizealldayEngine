#pragma once
#include "math/Matrix4x4.h"
#include "math/Vector2.h"
#include "math/Vector3.h"
#include <algorithm>
#include <cmath>

/// Pure CPU mirrors of the Stylized Material shader math (Tickets 07-09: Face SDF, Hair Kajiya-Kay, Eye Parallax)
/// so the exact formulas are shared with CPU per-draw basis prep and verified by unit tests without a GPU.
namespace StylizedMath {

inline Vector3 SafeNormalize(const Vector3& v, const Vector3& fallback = { 0.0f, 0.0f, 0.0f })
{
	const float lenSq = ::Dot(v, v);
	if (lenSq <= 1.0e-10f) return fallback;
	const float inv = 1.0f / std::sqrt(lenSq);
	return { v.x * inv, v.y * inv, v.z * inv };
}

inline Vector3 TransformDir(const Vector3& v, const Matrix4x4& m)
{
	return {
		v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0],
		v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1],
		v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2]
	};
}

inline float Smoothstep(float edge0, float edge1, float x)
{
	const float t = std::clamp((x - edge0) / (std::max)(edge1 - edge0, 1.0e-6f), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

// ---- Ticket 07: Face SDF shadow ----

/// Computes an orthonormal world-space head basis (`outRight`, `outForward`; `up = cross(forward, right)`)
/// from `worldMatrix` and authored local axes. Returns false (and zeroes outputs) when degenerate.
inline bool ComputeHeadBasis(
	const Matrix4x4& worldMatrix,
	const Vector3& localRight,
	const Vector3& localForward,
	bool flipForward,
	Vector3& outRight,
	Vector3& outForward)
{
	const Vector3 lf = flipForward ? Vector3{ -localForward.x, -localForward.y, -localForward.z } : localForward;
	const Vector3 wf = TransformDir(lf, worldMatrix);
	const Vector3 wr = TransformDir(localRight, worldMatrix);
	if (Dot(wf, wf) <= 1.0e-10f) {
		outRight = { 0.0f, 0.0f, 0.0f };
		outForward = { 0.0f, 0.0f, 0.0f };
		return false;
	}
	const Vector3 fwd = SafeNormalize(wf);
	const float proj = Dot(wr, fwd);
	const Vector3 rOrtho{ wr.x - fwd.x * proj, wr.y - fwd.y * proj, wr.z - fwd.z * proj };
	if (Dot(rOrtho, rOrtho) <= 1.0e-10f) {
		outRight = { 0.0f, 0.0f, 0.0f };
		outForward = { 0.0f, 0.0f, 0.0f };
		return false;
	}
	outForward = fwd;
	outRight = SafeNormalize(rOrtho);
	return true;
}

struct FaceSdfEval {
	bool valid = false;
	float side = 0.0f;
	float front = 0.0f;
	bool mirrorU = false;
	float threshold = 0.5f;
};

/// Projects `lightDir` (unit vector toward key light) onto the head's horizontal plane and returns
/// UV mirror choice (`side < 0`) and shadow threshold in `[0, 1]`. Back faces mirror the basis.
inline FaceSdfEval EvaluateFaceSdfParams(
	const Vector3& lightDir,
	const Vector3& headRight,
	const Vector3& headForward,
	bool isFrontFace,
	float sdfBias)
{
	FaceSdfEval out{};
	if (Dot(headRight, headRight) <= 1.0e-6f || Dot(headForward, headForward) <= 1.0e-6f) {
		return out;
	}
	const Vector3 r = isFrontFace ? headRight : Vector3{ -headRight.x, -headRight.y, -headRight.z };
	const Vector3 f = isFrontFace ? headForward : Vector3{ -headForward.x, -headForward.y, -headForward.z };
	const Vector3 upRaw = Cross(f, r);
	if (Dot(upRaw, upRaw) <= 1.0e-6f) {
		return out;
	}
	const Vector3 up = SafeNormalize(upRaw);
	const Vector3 l = SafeNormalize(lightDir);
	const float lDotUp = Dot(l, up);
	const Vector3 lHorizRaw{ l.x - up.x * lDotUp, l.y - up.y * lDotUp, l.z - up.z * lDotUp };
	const Vector3 lHoriz = Dot(lHorizRaw, lHorizRaw) > 1.0e-8f ? SafeNormalize(lHorizRaw) : Vector3{ 0.0f, 0.0f, 0.0f };

	out.valid = true;
	out.side = Dot(lHoriz, r);
	out.front = Dot(lHoriz, f);
	out.mirrorU = (out.side < 0.0f);
	out.threshold = std::clamp(0.5f + sdfBias - out.front * 0.5f, 0.0f, 1.0f);
	return out;
}

inline float EvaluateFaceSdfLit(float sdfSample, float threshold, float sdfSoftness)
{
	const float soft = (std::max)(sdfSoftness, 1.0e-4f);
	return Smoothstep(threshold - soft, threshold + soft, sdfSample);
}

// ---- Ticket 08: Hair Kajiya-Kay highlight ----

/// Evaluates one shifted Kajiya-Kay hair specular lobe for unit/non-unit `tangent`, `normal`, `lightDir` (toward light),
/// and `viewDir` (toward camera). Returns 0 (never NaN) when `tangent` is zero or degenerate.
/// Maximum (1.0) holds at the half-angle condition T . (L + V) == 0 (i.e. T.L == -T.V).
inline float KajiyaKayLobe(
	const Vector3& tangent,
	const Vector3& normal,
	const Vector3& lightDir,
	const Vector3& viewDir,
	float shift,
	float exponent)
{
	if (::Dot(tangent, tangent) <= 1.0e-8f) {
		return 0.0f;
	}
	const Vector3 tNorm = SafeNormalize(tangent);
	const Vector3 nNorm = SafeNormalize(normal);
	const Vector3 shiftedRaw{ tNorm.x + nNorm.x * shift, tNorm.y + nNorm.y * shift, tNorm.z + nNorm.z * shift };
	if (::Dot(shiftedRaw, shiftedRaw) <= 1.0e-8f) {
		return 0.0f;
	}
	const Vector3 t = SafeNormalize(shiftedRaw);
	const Vector3 l = SafeNormalize(lightDir);
	const Vector3 v = SafeNormalize(viewDir);
	const float tDotL = std::clamp(::Dot(t, l), -1.0f, 1.0f);
	const float tDotV = std::clamp(::Dot(t, v), -1.0f, 1.0f);
	const float sinTL = std::sqrt((std::max)(1.0f - tDotL * tDotL, 0.0f));
	const float sinTV = std::sqrt((std::max)(1.0f - tDotV * tDotV, 0.0f));
	const float base = std::clamp(sinTL * sinTV - tDotL * tDotV, 0.0f, 1.0f);
	return std::pow(base, (std::max)(exponent, 1.0f));
}

// ---- Ticket 09: Eye parallax iris ----

/// Computes tangent-space UV shift for a recessed iris inside the circle (`irisCenter`, `irisRadius`).
/// `viewTangent` is the unit view direction (toward camera) expressed in tangent space (x = T, y = B, z = N).
/// Returns (0, 0) outside the iris circle, when depth/radius <= 0, or when viewing straight on (viewTangent.xy == 0).
inline Vector2 EyeParallaxOffset(
	const Vector2& uv,
	const Vector2& irisCenter,
	float irisRadius,
	float irisDepth,
	const Vector3& viewTangent)
{
	if (irisRadius <= 1.0e-5f || std::abs(irisDepth) <= 1.0e-6f) {
		return { 0.0f, 0.0f };
	}
	const float dx = uv.x - irisCenter.x;
	const float dy = uv.y - irisCenter.y;
	const float distSq = dx * dx + dy * dy;
	const float rSq = irisRadius * irisRadius;
	if (distSq >= rSq) {
		return { 0.0f, 0.0f };
	}
	// Smooth radial dome falloff: 1 at iris centre, 0 at the circle rim
	const float mask = std::sqrt((std::max)(1.0f - distSq / rSq, 0.0f));
	const float denom = (std::max)(std::abs(viewTangent.z), 0.25f);
	const float scale = (irisDepth * mask) / denom;
	return { -viewTangent.x * scale, -viewTangent.y * scale };
}

} // namespace StylizedMath
