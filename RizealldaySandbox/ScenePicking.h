#pragma once
#include "math/MathUtil.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Scene view picking (U3), pure: the mouse ray, ray vs. an object's box, which object a click takes and box selection.
// The editor glue (EditorSuite_ScenePicking.cpp) supplies each object's box and world matrix.
namespace ScenePicking {

struct Ray {
	Vector3 origin{};
	Vector3 direction{ 0.0f, 0.0f, 1.0f }; // unit length
};

/// The ray through a point of the view (NDC: x right, y up, -1..1). Works for perspective and orthographic cameras.
inline Ray MakeRay(const Matrix4x4& viewProjection, float ndcX, float ndcY)
{
	const Matrix4x4 inverse = Mathematics::Inverse(viewProjection);
	const Vector3 nearPoint = Mathematics::Transform({ ndcX, ndcY, 0.0f }, inverse);
	const Vector3 farPoint = Mathematics::Transform({ ndcX, ndcY, 1.0f }, inverse);
	Vector3 d = { farPoint.x - nearPoint.x, farPoint.y - nearPoint.y, farPoint.z - nearPoint.z };
	const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
	if (length > 0.0f) d = { d.x / length, d.y / length, d.z / length };
	return { nearPoint, d };
}

/// Distance along the ray to a box given in the object's own space (min..max) placed by `world` (scale, rotation, position).
/// A box the ray starts inside counts at distance 0. False: missed, or the matrix cannot be inverted (zero scale).
inline bool RayHitsBox(const Ray& ray, const Matrix4x4& world, const Vector3& localMin, const Vector3& localMax, float& outDistance)
{
	const Matrix4x4 inverse = Mathematics::Inverse(world);
	const Vector3 o = Mathematics::Transform(ray.origin, inverse);
	const Vector3 tip = Mathematics::Transform({ ray.origin.x + ray.direction.x, ray.origin.y + ray.direction.y, ray.origin.z + ray.direction.z }, inverse);
	// An affine map keeps the ray parameter, so t in object space is the distance in world space
	const float d[3] = { tip.x - o.x, tip.y - o.y, tip.z - o.z };
	const float origin[3] = { o.x, o.y, o.z };
	const float lo[3] = { localMin.x, localMin.y, localMin.z };
	const float hi[3] = { localMax.x, localMax.y, localMax.z };
	if (!std::isfinite(d[0]) || !std::isfinite(d[1]) || !std::isfinite(d[2])) return false;
	float tMin = 0.0f;
	float tMax = 1e30f;
	for (int axis = 0; axis < 3; ++axis) {
		if (std::abs(d[axis]) < 1e-12f) {
			if (origin[axis] < lo[axis] || origin[axis] > hi[axis]) return false;
			continue;
		}
		float t0 = (lo[axis] - origin[axis]) / d[axis];
		float t1 = (hi[axis] - origin[axis]) / d[axis];
		if (t0 > t1) std::swap(t0, t1);
		tMin = (std::max)(tMin, t0);
		tMax = (std::min)(tMax, t1);
		if (tMin > tMax) return false;
	}
	outDistance = tMin;
	return true;
}

struct Hit {
	uint32_t id = 0;
	float distance = 0.0f;
};

/// The object a click takes. hits: everything under the mouse (any order). current: the selected object.
/// cycle (a second click on the same spot): the one behind `current`, back to the nearest after the last;
/// otherwise the nearest. 0 = nothing under the mouse.
inline uint32_t ChoosePick(std::vector<Hit> hits, uint32_t current, bool cycle)
{
	if (hits.empty()) return 0;
	std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.distance < b.distance; });
	if (cycle) {
		for (size_t i = 0; i < hits.size(); ++i) {
			if (hits[i].id == current) return hits[(i + 1) % hits.size()].id;
		}
	}
	return hits.front().id;
}

/// Box selection: true when a point (screen pixels) lies in the rectangle spanned by two corners in any order.
inline bool InRect(float x, float y, float ax, float ay, float bx, float by)
{
	return x >= (std::min)(ax, bx) && x <= (std::max)(ax, bx) && y >= (std::min)(ay, by) && y <= (std::max)(ay, by);
}

/// A press that moved less than this many pixels is a click, more starts a box
constexpr float kDragThreshold = 4.0f;

/// The sides the Scene view can look from (orientation widget). Front = from -Z looking along +Z (the default view).
enum class ViewSide { Right, Left, Top, Bottom, Front, Back, Iso };

/// Camera rotation (x = pitch down, y = yaw) that looks at the scene from that side. Top/Bottom stop just short of
/// straight down/up, like the fly camera's own limit, so the yaw stays meaningful.
inline Vector3 ViewSideRotation(ViewSide side)
{
	constexpr float kHalfPi = 1.5707963f;
	switch (side) {
	case ViewSide::Right: return { 0.0f, -kHalfPi, 0.0f }; // camera on +X, looking along -X
	case ViewSide::Left: return { 0.0f, kHalfPi, 0.0f };
	case ViewSide::Top: return { 1.5f, 0.0f, 0.0f };
	case ViewSide::Bottom: return { -1.5f, 0.0f, 0.0f };
	case ViewSide::Back: return { 0.0f, 2.0f * kHalfPi, 0.0f }; // camera on +Z
	case ViewSide::Iso: return { 0.6154797f, 0.7853982f, 0.0f }; // 35.26 degrees down, 45 degrees round
	case ViewSide::Front:
	default: return { 0.0f, 0.0f, 0.0f };
	}
}

/// The largest box of the given aspect (width / height) centred in an area. aspect <= 0 = the whole area.
struct FitRect { float x = 0.0f; float y = 0.0f; float width = 0.0f; float height = 0.0f; };
inline FitRect FitToAspect(float areaWidth, float areaHeight, float aspect)
{
	if (aspect <= 0.0f || areaWidth <= 0.0f || areaHeight <= 0.0f) return { 0.0f, 0.0f, areaWidth, areaHeight };
	float width = areaWidth;
	float height = areaWidth / aspect;
	if (height > areaHeight) {
		height = areaHeight;
		width = areaHeight * aspect;
	}
	return { (areaWidth - width) * 0.5f, (areaHeight - height) * 0.5f, width, height };
}

/// Game view aspect choices: Free (the panel's shape), 16:9, 16:10, 4:3, 21:9
constexpr int kGameAspectCount = 5;
inline float GameAspectValue(int choice)
{
	constexpr float values[kGameAspectCount] = { 0.0f, 16.0f / 9.0f, 16.0f / 10.0f, 4.0f / 3.0f, 21.0f / 9.0f };
	return (choice >= 0 && choice < kGameAspectCount) ? values[choice] : 0.0f;
}

} // namespace ScenePicking
