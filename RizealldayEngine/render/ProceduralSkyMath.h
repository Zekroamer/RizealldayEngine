#pragma once
#include "math/Vector3.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

/// Settings for the physically based procedural sky and aerial perspective (Ticket 19).
struct ProceduralSkySettings {
	float timeOfDay = 12.0f;           // hours in [0, 24)
	bool sunFollowsTime = true;        // rotates the scene's first directional light with timeOfDay
	float latitude = 35.0f;            // observer latitude in degrees [-90, 90]
	float rayleighStrength = 1.0f;     // Rayleigh scattering multiplier
	float mieStrength = 1.0f;          // Mie scattering multiplier
	Vector3 groundAlbedo = { 0.3f, 0.3f, 0.3f };
	float heightFogDensity = 0.002f;   // exponential ground fog density
	float heightFogFalloff = 0.1f;     // vertical falloff rate above heightFogStart
	float heightFogStart = 0.0f;       // distance from camera where height fog begins (meters)
	float starsIntensity = 1.0f;       // night star brightness multiplier
	float moonSize = 1.0f;             // moon angular radius multiplier
	float moonPhase = 0.5f;            // 0 = new moon, 0.5 = full moon, 1 = new moon
	std::string starTexturePath;       // optional equirectangular star texture asset
};

namespace ProceduralSkyMath {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kProbeTimeStepHours = 0.05f;
inline constexpr float kAerialMaxDistanceMeters = 300.0f;

inline float WrapTimeOfDay(float hours)
{
	if (!std::isfinite(hours)) return 12.0f;
	float wrapped = std::fmod(hours, 24.0f);
	if (wrapped < 0.0f) wrapped += 24.0f;
	return wrapped;
}

/// Unit vector pointing TOWARD the sun (y > 0 = day, y == 0 = 6:00/18:00 horizon, y < 0 = night).
/// Noon (12:00) sits high in the +Z/+Y hemisphere; sunrise (6:00) is +X; sunset (18:00) is -X.
inline Vector3 ComputeSunDirection(float timeOfDayHours, float latitudeDeg)
{
	const float t = WrapTimeOfDay(timeOfDayHours);
	const float lat = std::clamp(latitudeDeg, -89.9f, 89.9f) * (kPi / 180.0f);
	const float hourAngle = (t - 12.0f) * (kPi / 12.0f); // -pi/2 at 6:00, 0 at 12:00, +pi/2 at 18:00
	const float sinH = std::sin(hourAngle);
	const float cosH = std::cos(hourAngle);
	const float sinLat = std::sin(lat);
	const float cosLat = std::cos(lat);

	Vector3 dir{
		-sinH,
		cosLat * cosH,
		sinLat * cosH
	};
	const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
	if (len > 1e-6f) {
		dir.x /= len;
		dir.y /= len;
		dir.z /= len;
	} else {
		dir = { 0.0f, 1.0f, 0.0f };
	}
	return dir;
}

/// Unit vector pointing TOWARD the moon (roughly opposite the sun with a slight orbital offset).
inline Vector3 ComputeMoonDirection(float timeOfDayHours, float latitudeDeg)
{
	const float moonTime = WrapTimeOfDay(timeOfDayHours + 12.0f);
	const float moonLat = std::clamp(latitudeDeg * 0.75f, -89.9f, 89.9f);
	return ComputeSunDirection(moonTime, moonLat);
}

/// Euler angles (pitch, yaw, 0) such that rotating +Z by Quaternion::FromEuler yields `forwardDir`.
inline Vector3 DirectionToEuler(const Vector3& forwardDir)
{
	const float len = std::sqrt(forwardDir.x * forwardDir.x + forwardDir.y * forwardDir.y + forwardDir.z * forwardDir.z);
	if (len <= 1e-6f) return { 0.0f, 0.0f, 0.0f };
	const float x = forwardDir.x / len;
	const float y = std::clamp(forwardDir.y / len, -1.0f, 1.0f);
	const float z = forwardDir.z / len;
	const float pitch = -std::asin(y);
	const float yaw = std::atan2(x, z);
	return { pitch, yaw, 0.0f };
}

/// Quantizes time-of-day into discrete buckets so EnvironmentProbe rebakes every ~0.05 h, not every frame.
inline int32_t QuantizeTimeBucket(float timeOfDayHours, float stepHours = kProbeTimeStepHours)
{
	const float t = WrapTimeOfDay(timeOfDayHours);
	const float step = (std::max)(stepHours, 1e-4f);
	return static_cast<int32_t>(std::floor(t / step + 0.5f));
}

} // namespace ProceduralSkyMath
