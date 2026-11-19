#include "CurveKeyEditor.h"
#include "Localization.h"
#include <algorithm>
#ifdef USE_IMGUI
#include <imgui.h>
#endif

using Localization::Tr;
using Localization::TrId;

bool DrawCurveKeys(std::vector<GraphKey>& keys, bool gradient, bool& finished, const char* timeTooltip)
{
#ifdef USE_IMGUI
	if (keys.empty()) keys.push_back({ 0.0f, { 1.0f, 1.0f, 1.0f, 1.0f } });
	bool changed = false;
	ImDrawList* dl = ImGui::GetWindowDrawList();
	const ImVec2 box = ImGui::GetCursorScreenPos();
	const ImVec2 size(ImGui::GetContentRegionAvail().x, gradient ? 22.0f : 90.0f);
	dl->AddRectFilled(box, ImVec2(box.x + size.x, box.y + size.y), IM_COL32(30, 30, 36, 255), 3.0f);
	const auto u8 = [](float f) { return static_cast<int>(std::clamp(f, 0.0f, 1.0f) * 255.0f); };
	if (gradient) {
		const auto color = [&](const Vector4& c) { return IM_COL32(u8(c.x), u8(c.y), u8(c.z), 255); };
		float x = box.x;
		ImU32 left = color(keys.front().value);
		for (const GraphKey& k : keys) {
			const float to = box.x + size.x * k.time;
			dl->AddRectFilledMultiColor(ImVec2(x, box.y), ImVec2((std::max)(to, x), box.y + size.y), left, color(k.value), color(k.value), left);
			x = (std::max)(to, x);
			left = color(k.value);
		}
		dl->AddRectFilled(ImVec2(x, box.y), ImVec2(box.x + size.x, box.y + size.y), left);
		for (const GraphKey& k : keys) {
			const float at = box.x + size.x * k.time;
			dl->AddTriangleFilled(ImVec2(at, box.y + size.y - 7.0f), ImVec2(at - 5.0f, box.y + size.y), ImVec2(at + 5.0f, box.y + size.y), IM_COL32(255, 255, 255, 230));
		}
		ImGui::Dummy(size);
	} else {
		float low = 0.0f, high = 0.0f;
		for (const GraphKey& k : keys) {
			low = (std::min)(low, k.value.x);
			high = (std::max)(high, k.value.x);
		}
		high = (std::max)(high, low + 0.1f); // a flat curve still gets some room
		high += (high - low) * 0.15f;
		const auto point = [&](float t, float v) { return ImVec2(box.x + size.x * t, box.y + size.y * (1.0f - (v - low) / (high - low))); };
		for (size_t i = 1; i < keys.size(); ++i) {
			dl->AddLine(point(keys[i - 1].time, keys[i - 1].value.x), point(keys[i].time, keys[i].value.x), IM_COL32(255, 170, 60, 255), 2.0f);
		}
		dl->AddLine(point(0.0f, keys.front().value.x), point(keys.front().time, keys.front().value.x), IM_COL32(255, 170, 60, 160), 1.0f);
		dl->AddLine(point(keys.back().time, keys.back().value.x), point(1.0f, keys.back().value.x), IM_COL32(255, 170, 60, 160), 1.0f);
		// Points: drag up/down for the value and sideways for the time
		for (size_t i = 0; i < keys.size(); ++i) {
			const ImVec2 at = point(keys[i].time, keys[i].value.x);
			ImGui::SetCursorScreenPos(ImVec2(at.x - 6.0f, at.y - 6.0f));
			ImGui::PushID(static_cast<int>(i));
			ImGui::InvisibleButton("##key", ImVec2(12.0f, 12.0f));
			ImGui::PopID();
			const bool active = ImGui::IsItemActive();
			dl->AddCircleFilled(at, 5.0f, active || ImGui::IsItemHovered() ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 200, 120, 255));
			if (active) {
				const ImVec2 delta = ImGui::GetIO().MouseDelta;
				keys[i].value.x -= delta.y / size.y * (high - low);
				keys[i].time = std::clamp(keys[i].time + delta.x / size.x, 0.0f, 1.0f);
				changed |= delta.x != 0.0f || delta.y != 0.0f;
			}
			finished |= ImGui::IsItemDeactivated();
		}
		ImGui::SetCursorScreenPos(ImVec2(box.x, box.y + size.y + 4.0f));
	}
	// One row per key: time, value, remove
	int remove = -1;
	for (size_t i = 0; i < keys.size(); ++i) {
		ImGui::PushID(static_cast<int>(i) + 100);
		ImGui::SetNextItemWidth(70.0f);
		changed |= ImGui::DragFloat("##time", &keys[i].time, 0.005f, 0.0f, 1.0f, "%.2f");
		finished |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::SetItemTooltip("%s", timeTooltip);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(gradient ? 0.0f : 90.0f);
		if (gradient) changed |= ImGui::ColorEdit4("##value", &keys[i].value.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float | ImGuiColorEditFlags_NoInputs);
		else changed |= ImGui::DragFloat("##value", &keys[i].value.x, 0.01f);
		finished |= ImGui::IsItemDeactivatedAfterEdit();
		if (keys.size() > 1) {
			ImGui::SameLine();
			if (ImGui::SmallButton("x")) remove = static_cast<int>(i);
			ImGui::SetItemTooltip("%s", Tr("Remove this key"));
		}
		ImGui::PopID();
	}
	if (remove >= 0) {
		keys.erase(keys.begin() + remove);
		changed = finished = true;
	}
	ImGui::BeginDisabled(keys.size() >= kMaxGraphKeys);
	if (ImGui::Button(TrId("Add Key"))) {
		// In the middle of the widest gap, with the value the curve already has there
		size_t at = 0;
		float widest = -1.0f;
		for (size_t i = 0; i + 1 < keys.size(); ++i) {
			if (keys[i + 1].time - keys[i].time > widest) {
				widest = keys[i + 1].time - keys[i].time;
				at = i;
			}
		}
		GraphKey key;
		if (keys.size() < 2) {
			key = { keys.front().time < 0.5f ? 1.0f : 0.0f, keys.front().value };
		} else {
			const GraphKey& a = keys[at];
			const GraphKey& b = keys[at + 1];
			key.time = (a.time + b.time) * 0.5f;
			key.value = { (a.value.x + b.value.x) * 0.5f, (a.value.y + b.value.y) * 0.5f, (a.value.z + b.value.z) * 0.5f, (a.value.w + b.value.w) * 0.5f };
		}
		keys.push_back(key);
		changed = finished = true;
	}
	ImGui::EndDisabled();
	return changed;
#else
	(void)keys;
	(void)gradient;
	(void)finished;
	(void)timeTooltip;
	return false;
#endif
}
