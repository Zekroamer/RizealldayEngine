#pragma once
#include <d3d12.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "math/Vector2.h"
#include "math/Vector3.h"

/// Shared formats, flags, view texture slots and octahedral normal math for the scene G-buffer.
/// View-space normal convention: +X right, +Y up, +Z toward the camera (-viewForward), so a
/// surface facing the camera has normal (0, 0, +1) and octahedral UV (0.5, 0.5).
namespace SceneGbuffer {

// Normal target format choice: R8G8B8A8_UNORM over R10G10B10A2_UNORM.
// Alpha must hold at least 4 material flag bits plus a valid-surface bit (R10G10B10A2 only has 2 alpha bits).
// 8-bit octahedral RG encodes view-space normals to ~0.3 deg max error at the same 4 B/px bandwidth,
// and B stores 8-bit roughness matching ORM maps.
inline constexpr DXGI_FORMAT kNormalFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
inline constexpr DXGI_FORMAT kAmbientFormat = DXGI_FORMAT_R11G11B10_FLOAT;
inline constexpr DXGI_FORMAT kMotionFormat = DXGI_FORMAT_R16G16_FLOAT;

// Material flag bits stored in the normal target alpha byte (A = flags / 255.0).
// Sky pixels clear to (0, 0, 0, 0), so kFlagSurfaceValid == 0 unambiguously marks "no surface".
inline constexpr uint8_t kFlagStylized     = 1u << 0; // bit 0: stylized / toon surface
inline constexpr uint8_t kFlagSkinSss      = 1u << 1; // bit 1: skin subsurface scattering
inline constexpr uint8_t kFlagNoOutline    = 1u << 2; // bit 2: suppress screen-space ink outline
inline constexpr uint8_t kFlagReceivesSsr  = 1u << 3; // bit 3: receives screen-space reflections
inline constexpr uint8_t kFlagSurfaceValid = 1u << 7; // bit 7: set on every rendered opaque surface

/// Debug view modes for the editor Scene view (Edit only, not saved).
enum class ViewMode : uint32_t {
	Lit       = 0,
	Albedo    = 1,
	Normals   = 2,
	Roughness = 3,
	Depth     = 4,
	Ambient   = 5,
	Unlit     = 6,
	Count     = 7,
};

/// Contiguous 8-SRV view textures table bound to Object3d (t0..t7, space2) and PostProcess (t0..t7, space1).
enum class ViewTextureSlot : uint32_t {
	SceneNormals   = 0,
	SceneAmbient   = 1,
	OpaqueColor    = 2,
	OpaqueDepth    = 3,
	CharacterDepth = 4,
	HistoryColor   = 5,
	MotionVectors  = 6,
	Spare          = 7,
	Count          = 8,
};

inline Vector2 OctSignNotZero(const Vector2& v)
{
	return { v.x >= 0.0f ? 1.0f : -1.0f, v.y >= 0.0f ? 1.0f : -1.0f };
}

/// Encodes a unit view-space normal into [0, 1]^2 (matches SceneGbuffer.hlsli).
inline Vector2 EncodeOctahedral(const Vector3& n)
{
	const float len = std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
	Vector2 p = len > 1e-6f ? Vector2{ n.x / len, n.y / len } : Vector2{ 0.0f, 0.0f };
	if (n.z < 0.0f) {
		const Vector2 s = OctSignNotZero(p);
		p = { (1.0f - std::abs(p.y)) * s.x, (1.0f - std::abs(p.x)) * s.y };
	}
	return { p.x * 0.5f + 0.5f, p.y * 0.5f + 0.5f };
}

/// Decodes a [0, 1]^2 octahedral normal back into a unit view-space normal (matches SceneGbuffer.hlsli).
inline Vector3 DecodeOctahedral(const Vector2& e)
{
	const Vector2 p = { e.x * 2.0f - 1.0f, e.y * 2.0f - 1.0f };
	Vector3 n = { p.x, p.y, 1.0f - std::abs(p.x) - std::abs(p.y) };
	if (n.z < 0.0f) {
		const Vector2 s = OctSignNotZero({ n.x, n.y });
		const float nx = (1.0f - std::abs(n.y)) * s.x;
		const float ny = (1.0f - std::abs(n.x)) * s.y;
		n.x = nx;
		n.y = ny;
	}
	const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
	if (len > 1e-6f) {
		return { n.x / len, n.y / len, n.z / len };
	}
	return { 0.0f, 0.0f, 1.0f };
}

} // namespace SceneGbuffer
