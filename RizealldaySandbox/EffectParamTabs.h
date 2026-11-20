#pragma once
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
/// Random from a fixed value: +50 % (or +1 at 0) as a starting spread
inline void SetRangeRandom(float& lo, float& hi)
{
	if (hi <= lo) hi = lo > 0.0f ? lo * 1.5f : lo + 1.0f;
}
