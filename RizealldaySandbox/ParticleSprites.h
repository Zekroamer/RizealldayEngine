#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Built-in particle shapes (pure): what a GPU Particles emitter draws while its Texture is empty.
// Each shape is a signed distance (inside < 0) turned into a white texture with a one-pixel soft edge.

enum class ParticleSprite { SoftCircle, Circle, Square, Triangle, Diamond, Star, Ring, Count };

/// Inspector names, in ParticleSprite order
inline constexpr const char* kParticleSpriteNames[] = { "Soft Circle", "Circle", "Square", "Triangle", "Diamond", "Star", "Ring" };
static_assert(sizeof(kParticleSpriteNames) / sizeof(kParticleSpriteNames[0]) == static_cast<size_t>(ParticleSprite::Count));

namespace ParticleSprites {

/// Distance from (x, y) in -1..1 (y up) to the edge of the shape, in the same units; negative inside
inline float Distance(ParticleSprite sprite, float x, float y)
{
	constexpr float kPi = 3.14159265f;
	const float r = std::sqrt(x * x + y * y);
	switch (sprite) {
	case ParticleSprite::Circle: return r - 0.9f;
	case ParticleSprite::Square: return (std::max)(std::abs(x), std::abs(y)) - 0.8f;
	case ParticleSprite::Diamond: return (std::abs(x) + std::abs(y) - 0.95f) * 0.7071f;
	case ParticleSprite::Ring: return std::abs(r - 0.72f) - 0.16f;
	case ParticleSprite::Triangle: {
		// Equilateral, pointing up (tip 2*size/k above its centroid, base size/k below), moved to the middle of its height
		const float k = std::sqrt(3.0f);
		const float size = 0.95f;
		float px = std::abs(x) - size;
		float py = y + size / k * 1.5f;
		if (px + k * py > 0.0f) {
			const float nx = (px - k * py) * 0.5f;
			const float ny = (-k * px - py) * 0.5f;
			px = nx;
			py = ny;
		}
		px -= std::clamp(px, -2.0f * size, 0.0f);
		return -std::sqrt(px * px + py * py) * (py < 0.0f ? -1.0f : 1.0f);
	}
	case ParticleSprite::Star: {
		// Five points: the edge radius goes linearly from a tip (0.95) to the notch between two tips (0.4)
		const float sector = 2.0f * kPi / 5.0f;
		float angle = std::atan2(x, y); // 0 = straight up, so one tip points up
		angle = std::fmod(angle + 2.0f * kPi, sector);
		const float t = std::abs(angle / sector * 2.0f - 1.0f); // 1 at a tip, 0 at a notch
		const float edge = 0.4f + (0.95f - 0.4f) * t;
		return (r - edge) * 0.6f; // flatter than a true distance: keeps the edge about one pixel wide
	}
	case ParticleSprite::SoftCircle:
	case ParticleSprite::Count:
		break;
	}
	return r - 1.0f;
}

/// RGBA8 pixels (white, shape in alpha), `size` x `size`, row 0 at the top
inline std::vector<uint8_t> Pixels(ParticleSprite sprite, uint32_t size)
{
	std::vector<uint8_t> rgba(static_cast<size_t>(size) * size * 4, 255);
	for (uint32_t row = 0; row < size; ++row) {
		for (uint32_t column = 0; column < size; ++column) {
			const float x = (column + 0.5f) / size * 2.0f - 1.0f;
			const float y = 1.0f - (row + 0.5f) / size * 2.0f;
			float alpha;
			if (sprite == ParticleSprite::SoftCircle) {
				// The original look: a smooth falloff from the centre
				const float t = std::clamp(1.0f - std::sqrt(x * x + y * y), 0.0f, 1.0f);
				alpha = t * t * (3.0f - 2.0f * t);
			} else {
				const float pixels = Distance(sprite, x, y) * size * 0.5f;
				alpha = std::clamp(0.5f - pixels, 0.0f, 1.0f);
			}
			rgba[(static_cast<size_t>(row) * size + column) * 4 + 3] = static_cast<uint8_t>(alpha * 255.0f + 0.5f);
		}
	}
	return rgba;
}

} // namespace ParticleSprites
