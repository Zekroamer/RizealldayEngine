#pragma once
#include "math/Vector3.h"
#include <algorithm>
#include <cmath>

/// Pure CPU mirror of the HLSL Gerstner wave vertex displacement in `shaders/GraphCommon.hlsli`.
/// Supports up to `kMaxGerstnerWaves` directional waves on an XZ surface (Y up), returning both
/// the vertex displacement and exact analytic surface normal.
struct GerstnerWaveParams {
	float dirX = 1.0f;
	float dirZ = 0.0f;
	float wavelength = 6.0f;
	float steepness = 0.25f;
	float speed = 1.0f;
};

struct GerstnerWaveSample {
	Vector3 offset{ 0.0f, 0.0f, 0.0f };
	Vector3 normal{ 0.0f, 1.0f, 0.0f };
};

inline constexpr int kMaxGerstnerWaves = 4;

inline GerstnerWaveSample EvaluateGerstnerWaves(
	const Vector3& worldPos,
	float time,
	float steepnessScale,
	float speedScale,
	const GerstnerWaveParams* waves,
	int waveCount)
{
	GerstnerWaveSample out{};
	if (!waves || waveCount <= 0) {
		return out;
	}
	const int count = (std::min)(waveCount, kMaxGerstnerWaves);

	// Clamp combined steepness to 0.95 so multi-wave sums do not form self-intersecting loops
	// while keeping the analytic partial derivatives exact.
	float sumQ = 0.0f;
	float clampedQ[kMaxGerstnerWaves] = {};
	for (int i = 0; i < count; ++i) {
		const float dLenSq = waves[i].dirX * waves[i].dirX + waves[i].dirZ * waves[i].dirZ;
		if (dLenSq <= 1.0e-10f) continue;
		const float q = std::clamp(waves[i].steepness * steepnessScale, 0.0f, 1.0f);
		clampedQ[i] = q;
		sumQ += q;
	}
	const float normQ = sumQ > 0.95f ? (0.95f / sumQ) : 1.0f;

	Vector3 offset{ 0.0f, 0.0f, 0.0f };
	Vector3 tangent{ 1.0f, 0.0f, 0.0f };   // dP / dx
	Vector3 bitangent{ 0.0f, 0.0f, 1.0f }; // dP / dz

	constexpr float kTwoPi = 6.28318530718f;
	constexpr float kGravity = 9.8f;

	for (int i = 0; i < count; ++i) {
		const float q = clampedQ[i] * normQ;
		if (q <= 0.0f) continue;
		const float dLen = std::sqrt(waves[i].dirX * waves[i].dirX + waves[i].dirZ * waves[i].dirZ);
		if (dLen <= 1.0e-5f) continue;
		const float dx = waves[i].dirX / dLen;
		const float dz = waves[i].dirZ / dLen;

		const float wl = (std::max)(waves[i].wavelength, 0.01f);
		const float k = kTwoPi / wl;
		const float c = std::sqrt(kGravity / k) * waves[i].speed * speedScale;
		const float phase = k * (dx * worldPos.x + dz * worldPos.z - c * time);
		const float s = std::sin(phase);
		const float co = std::cos(phase);
		const float amp = q / k;

		offset.x += dx * amp * co;
		offset.y += amp * s;
		offset.z += dz * amp * co;

		tangent.x -= dx * dx * q * s;
		tangent.y += dx * q * co;
		tangent.z -= dx * dz * q * s;

		bitangent.x -= dx * dz * q * s;
		bitangent.y += dz * q * co;
		bitangent.z -= dz * dz * q * s;
	}

	// Upward normal = normalize(bitangent x tangent) so flat (0,0,1) x (1,0,0) = (0,1,0).
	const float nx = bitangent.y * tangent.z - bitangent.z * tangent.y;
	const float ny = bitangent.z * tangent.x - bitangent.x * tangent.z;
	const float nz = bitangent.x * tangent.y - bitangent.y * tangent.x;
	const float nLen = std::sqrt(nx * nx + ny * ny + nz * nz);
	out.offset = offset;
	if (nLen > 1.0e-6f) {
		out.normal = { nx / nLen, ny / nLen, nz / nLen };
	} else {
		out.normal = { 0.0f, 1.0f, 0.0f };
	}
	return out;
}
