#pragma once
#include "math/Vector4.h"
#include <span>
#include <string_view>

// Effect Studio, pure: which parameter tab shows each field of a node's emitter (Effekseer-style categories).
// A tab is only a view: the values stay in the components, so nothing is stored twice.

enum class EffectParamTab { Common, Spawn, Position, Rotation, Scale, Color, Render, Advanced, Count };

inline constexpr const char* kEffectParamTabNames[] = { "Common", "Spawn", "Position", "Rotation", "Scale", "Color", "Render", "Advanced" };
static_assert(std::size(kEffectParamTabNames) == static_cast<size_t>(EffectParamTab::Count));

/// One field (or a min/max pair shown as one Fixed / Random row) and its tab
struct EffectParamEntry {
	const char* component;
	const char* field;
	EffectParamTab tab;
	const char* rangeMax = nullptr; // set: field is the min, this the max of one range row
};

/// Every GPU Particles and Trail field, in the order the tabs show them
std::span<const EffectParamEntry> EffectParamEntries();
/// The entry of one field; nullptr when the field is not listed (a range's max included)
const EffectParamEntry* FindEffectParam(std::string_view component, std::string_view field);

/// A range is Random while its ends differ
inline bool IsRandomRange(float lo, float hi) { return lo != hi; }
/// Fixed: one value (the max follows the min)
inline void SetRangeFixed(float& lo, float& hi) { hi = lo; }
/// Size / colour keys (start, middle, end): Fixed while every key that is used holds the same value
inline bool IsFixedKeys(float start, float middle, float end, bool useMiddle) { return start == end && (!useMiddle || middle == start); }
inline bool IsFixedKeys(const Vector4& start, const Vector4& middle, const Vector4& end, bool useMiddle)
{
	const auto same = [](const Vector4& a, const Vector4& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; };
	return same(start, end) && (!useMiddle || same(middle, start));
}
/// Fixed: every key takes the start value (the middle flag stays: size and colour share it)
inline void SetKeysFixed(float& start, float& middle, float& end) { middle = end = start; }
inline void SetKeysFixed(const Vector4& start, Vector4& middle, Vector4& end) { middle = end = start; }
/// Curve from Fixed: from the value to nothing (size 0, colour alpha 0), so the change shows at once;
/// a value that is already 0 grows to 1 instead (else the keys would stay Fixed)
inline void SetKeysCurve(float& start, float& middle, float& end)
{
	if (start != end) return;
	middle = start;
	end = start != 0.0f ? 0.0f : 1.0f;
}
inline void SetKeysCurve(const Vector4& start, Vector4& middle, Vector4& end)
{
	if (IsFixedKeys(start, middle, end, false)) {
		middle = start;
		end = { start.x, start.y, start.z, start.w != 0.0f ? 0.0f : 1.0f };
	}
}

/// Random from a fixed value: +50 % (or +1 at 0) as a starting spread
inline void SetRangeRandom(float& lo, float& hi)
{
	if (hi <= lo) hi = lo > 0.0f ? lo * 1.5f : lo + 1.0f;
}
