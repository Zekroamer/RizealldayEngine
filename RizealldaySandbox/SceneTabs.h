#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

// Scene tabs above the viewport (pure, no editor state): which scenes have a tab, which are pinned, and the
// Back / Forward history. Paths are project asset paths ("Assets/Scenes/Stage1.scene.json"). Saved per project in
// Library/editor_state.json (Library/ is not in git: every teammate keeps their own tabs).
struct SceneTabs {
	static constexpr size_t kMaxUnpinned = 8; // older unpinned tabs make room for new ones
	static constexpr size_t kMaxHistory = 32;

	std::vector<std::string> tabs;   // bar order: pinned first, then the others in the order they were opened
	std::vector<std::string> pinned;
	std::vector<std::string> history;
	int historyIndex = -1;           // the entry shown now

	bool Has(const std::string& path) const { return std::find(tabs.begin(), tabs.end(), path) != tabs.end(); }
	bool IsPinned(const std::string& path) const { return std::find(pinned.begin(), pinned.end(), path) != pinned.end(); }
	bool CanGoBack() const { return historyIndex > 0; }
	bool CanGoForward() const { return historyIndex >= 0 && historyIndex + 1 < static_cast<int>(history.size()); }

	/// A scene was opened (or saved under a new name). `fromHistory`: by Back / Forward, which keeps the history as it is.
	void Opened(const std::string& path, bool fromHistory = false)
	{
		if (path.empty()) return;
		if (!fromHistory) {
			if (historyIndex < 0 || history[historyIndex] != path) {
				history.resize(static_cast<size_t>(historyIndex + 1));
				history.push_back(path);
				if (history.size() > kMaxHistory) history.erase(history.begin());
			}
			historyIndex = static_cast<int>(history.size()) - 1;
		}
		if (!Has(path)) tabs.push_back(path);
		// Too many unpinned tabs: the oldest one that is not the scene just opened goes
		size_t unpinned = 0;
		for (const std::string& t : tabs) unpinned += IsPinned(t) ? 0 : 1;
		for (auto it = tabs.begin(); unpinned > kMaxUnpinned && it != tabs.end();) {
			if (!IsPinned(*it) && *it != path) { it = tabs.erase(it); --unpinned; }
			else ++it;
		}
	}

	/// The scene to open for Back / Forward ("" = none); call Opened(path, true) once it is open
	std::string Back() { return CanGoBack() ? history[--historyIndex] : std::string(); }
	std::string Forward() { return CanGoForward() ? history[++historyIndex] : std::string(); }
	/// Undoes a Back / Forward step whose scene could not be opened (the user cancelled, the file is gone)
	void StepFailed(bool wasBack)
	{
		historyIndex += wasBack ? 1 : -1;
		historyIndex = std::clamp(historyIndex, -1, static_cast<int>(history.size()) - 1);
	}

	void Close(const std::string& path)
	{
		tabs.erase(std::remove(tabs.begin(), tabs.end(), path), tabs.end());
		pinned.erase(std::remove(pinned.begin(), pinned.end(), path), pinned.end());
	}

	/// Pinned tabs stay (never pushed out) and sit at the front of the bar
	void TogglePin(const std::string& path)
	{
		if (IsPinned(path)) {
			pinned.erase(std::remove(pinned.begin(), pinned.end(), path), pinned.end());
		} else if (Has(path)) {
			pinned.push_back(path);
		}
		std::stable_partition(tabs.begin(), tabs.end(), [&](const std::string& t) { return IsPinned(t); });
	}

	/// The tab next to `current` (Ctrl+Tab = +1, Ctrl+Shift+Tab = -1), wrapping around; "" when there is no other tab
	std::string Next(const std::string& current, int direction) const
	{
		if (tabs.empty()) return {};
		const auto it = std::find(tabs.begin(), tabs.end(), current);
		if (it == tabs.end()) return tabs.front() == current ? std::string() : tabs.front();
		const int n = static_cast<int>(tabs.size());
		const int i = static_cast<int>(it - tabs.begin());
		const std::string& next = tabs[static_cast<size_t>(((i + direction) % n + n) % n)];
		return next == current ? std::string() : next;
	}

	/// A file or folder was moved / renamed in the Project panel: every path at or under `from` follows
	void Renamed(const std::string& from, const std::string& to)
	{
		const auto move = [&](std::string& p) {
			if (p == from) p = to;
			else if (p.size() > from.size() && p.compare(0, from.size(), from) == 0 && p[from.size()] == '/') p = to + p.substr(from.size());
		};
		for (auto* list : { &tabs, &pinned, &history }) for (std::string& p : *list) move(p);
	}

	/// A file or folder was deleted: its tabs and history entries go
	void Removed(const std::string& path)
	{
		const auto gone = [&](const std::string& p) {
			return p == path || (p.size() > path.size() && p.compare(0, path.size(), path) == 0 && p[path.size()] == '/');
		};
		std::string shown = historyIndex >= 0 && historyIndex < static_cast<int>(history.size()) ? history[historyIndex] : std::string();
		for (auto* list : { &tabs, &pinned, &history }) list->erase(std::remove_if(list->begin(), list->end(), gone), list->end());
		const auto it = std::find(history.begin(), history.end(), shown);
		historyIndex = it != history.end() ? static_cast<int>(it - history.begin()) : static_cast<int>(history.size()) - 1;
	}

	std::string ToJson() const
	{
		nlohmann::json j = nlohmann::json::object();
		j["sceneTabs"] = tabs;
		j["pinnedScenes"] = pinned;
		return j.dump(1, '\t') + '\n';
	}

	/// Tabs and pins from editor_state.json (anything not usable is skipped); the history starts empty
	static SceneTabs FromJson(const std::string& text)
	{
		SceneTabs t;
		const nlohmann::json j = nlohmann::json::parse(text, nullptr, false);
		if (!j.is_object()) return t;
		const auto read = [&](const char* key, std::vector<std::string>& out) {
			const auto it = j.find(key);
			if (it == j.end() || !it->is_array()) return;
			for (const auto& v : *it) if (v.is_string() && !v.get<std::string>().empty()) out.push_back(v.get<std::string>());
		};
		read("sceneTabs", t.tabs);
		read("pinnedScenes", t.pinned);
		t.pinned.erase(std::remove_if(t.pinned.begin(), t.pinned.end(), [&](const std::string& p) { return !t.Has(p); }), t.pinned.end());
		std::stable_partition(t.tabs.begin(), t.tabs.end(), [&](const std::string& p) { return t.IsPinned(p); });
		return t;
	}
};
