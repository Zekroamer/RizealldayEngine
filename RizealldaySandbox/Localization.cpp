#include "Localization.h"
#include "StudioLayout.h"
#include <cmath>
#include <nlohmann/json.hpp>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <sstream>
#include <string_view>
#include <unordered_map>

namespace fs = std::filesystem;

namespace EditorSuiteDetail { bool WriteFileAtomic(const std::filesystem::path& file, std::string_view text); } // EditorSuiteInternal.h

namespace {
	struct State {
		fs::path directory = fs::path("Resources") / "Localization";
		std::string language = "en";
		std::unordered_map<std::string, std::string> table;  // English -> translation
		std::unordered_map<std::string, std::string> idCache; // English -> "translation###English"
	};

	State& S()
	{
		static State state;
		return state;
	}

	std::optional<nlohmann::json> ReadJson(const fs::path& file)
	{
		std::ifstream in(file, std::ios::binary);
		if (!in) return std::nullopt;
		std::stringstream buffer;
		buffer << in.rdbuf();
		nlohmann::json j = nlohmann::json::parse(buffer.str(), nullptr, false);
		if (!j.is_object()) return std::nullopt;
		return j;
	}

	fs::path& SettingsOverride()
	{
		static fs::path path;
		return path;
	}

	fs::path SettingsFilePath()
	{
		if (!SettingsOverride().empty()) return SettingsOverride();
		char* localAppData = nullptr;
		size_t len = 0;
		fs::path base;
		if (_dupenv_s(&localAppData, &len, "LOCALAPPDATA") == 0 && localAppData) {
			base = localAppData;
		}
		free(localAppData);
		if (base.empty()) return {};
		return base / "RizealldayEngine" / "editor_settings.json";
	}
}

namespace Localization {

void SetLanguageDirectory(const fs::path& directory)
{
	S().directory = directory;
}

const fs::path& GetLanguageDirectory()
{
	return S().directory;
}

std::vector<LanguageInfo> AvailableLanguages()
{
	std::vector<LanguageInfo> result{ { "en", "English" } };
	std::error_code ec;
	for (const auto& entry : fs::directory_iterator(S().directory, ec)) {
		if (!entry.is_regular_file(ec) || entry.path().extension() != ".json") continue;
		const std::string code = entry.path().stem().string();
		if (code == "en") continue;
		std::string name = code;
		if (const auto j = ReadJson(entry.path())) {
			if (auto it = j->find("_language"); it != j->end() && it->is_string()) name = it->get<std::string>();
		}
		result.push_back({ code, name });
	}
	return result;
}

bool SetLanguage(const std::string& code)
{
	State& s = S();
	if (code.empty() || code == "en") {
		s.language = "en";
		s.table.clear();
		s.idCache.clear();
		return true;
	}
	const auto j = ReadJson(s.directory / (code + ".json"));
	if (!j) return false;
	std::unordered_map<std::string, std::string> table;
	for (auto it = j->begin(); it != j->end(); ++it) {
		if (it.key().starts_with('_') || !it->is_string()) continue;
		const std::string value = it->get<std::string>();
		if (!value.empty()) table.emplace(it.key(), value);
	}
	s.language = code;
	s.table = std::move(table);
	s.idCache.clear();
	return true;
}

const std::string& CurrentLanguage()
{
	return S().language;
}

size_t TranslationCount()
{
	return S().table.size();
}

const char* Tr(const char* english)
{
	if (!english) return "";
	const State& s = S();
	if (s.table.empty()) return english;
	auto it = s.table.find(english);
	return (it != s.table.end()) ? it->second.c_str() : english;
}

const char* TrId(const char* english)
{
	if (!english) return "";
	State& s = S();
	if (s.table.empty()) return english; // English: labels (and IDs) exactly as written
	auto cached = s.idCache.find(english);
	if (cached != s.idCache.end()) return cached->second.c_str();

	// "Label##suffix": translate the visible part, keep the whole English text as the ID
	const std::string_view text(english);
	const size_t hashes = text.find("##");
	const std::string visible(text.substr(0, hashes));
	const std::string id = (hashes != std::string_view::npos && text.compare(hashes, 3, "###") == 0)
		? std::string(text.substr(hashes)) // already "###id"
		: "###" + std::string(text);
	auto translated = s.table.find(visible);
	if (translated == s.table.end()) return english;
	return s.idCache.emplace(english, translated->second + id).first->second.c_str();
}

void LoadPreference()
{
	const fs::path file = SettingsFilePath();
	if (file.empty()) return;
	const auto j = ReadJson(file);
	if (!j) return;
	if (auto it = j->find("language"); it != j->end() && it->is_string()) {
		SetLanguage(it->get<std::string>());
	}
}

bool EditorSettingBool(const char* key, bool fallback)
{
	const fs::path file = SettingsFilePath();
	if (file.empty() || !key) return fallback;
	const auto j = ReadJson(file);
	if (!j) return fallback;
	const auto it = j->find(key);
	return (it != j->end() && it->is_boolean()) ? it->get<bool>() : fallback;
}

std::string EditorSettingString(const char* key, const std::string& fallback)
{
	const fs::path file = SettingsFilePath();
	if (file.empty() || !key) return fallback;
	const auto j = ReadJson(file);
	if (!j) return fallback;
	const auto it = j->find(key);
	return (it != j->end() && it->is_string()) ? it->get<std::string>() : fallback;
}

void SetEditorSettingString(const char* key, const std::string& value)
{
	const fs::path file = SettingsFilePath();
	if (file.empty() || !key) return;
	nlohmann::json j = ReadJson(file).value_or(nlohmann::json::object()); // keep the other settings
	j[key] = value;
	std::error_code ec;
	fs::create_directories(file.parent_path(), ec);
	EditorSuiteDetail::WriteFileAtomic(file, j.dump(1, '\t') + '\n');
}

void SetEditorSettingBool(const char* key, bool value)
{
	const fs::path file = SettingsFilePath();
	if (file.empty() || !key) return;
	nlohmann::json j = ReadJson(file).value_or(nlohmann::json::object()); // keep the other settings
	j[key] = value;
	std::error_code ec;
	fs::create_directories(file.parent_path(), ec);
	EditorSuiteDetail::WriteFileAtomic(file, j.dump(1, '\t') + '\n'); // a crash while writing must not wipe every setting
}

} // namespace Localization

StudioLayout LoadStudioLayout(const char* prefix, const StudioLayout& defaults)
{
	StudioLayout layout = defaults;
	const std::string p = prefix ? prefix : "studio";
	const fs::path file = SettingsFilePath();
	const auto j = file.empty() ? std::nullopt : ReadJson(file);
	if (!j) return layout;
	const auto width = [&](const char* key, float& out) {
		const auto it = j->find(key);
		if (it == j->end() || !it->is_number()) return;
		const float value = it->get<float>();
		if (std::isfinite(value) && value > 0.0f) out = value;
	};
	const auto flag = [&](const char* key, bool& out) {
		const auto it = j->find(key);
		if (it != j->end() && it->is_boolean()) out = it->get<bool>();
	};
	width((p + "Left").c_str(), layout.left);
	width((p + "Right").c_str(), layout.right);
	flag((p + "LeftFolded").c_str(), layout.leftFolded);
	flag((p + "RightFolded").c_str(), layout.rightFolded);
	width((p + "Bottom").c_str(), layout.bottom);
	flag((p + "BottomFolded").c_str(), layout.bottomFolded);
	return layout;
}

void SaveStudioLayout(const StudioLayout& layout, const char* prefix)
{
	const fs::path file = SettingsFilePath();
	if (file.empty()) return;
	const std::string p = prefix ? prefix : "studio";
	nlohmann::json j = ReadJson(file).value_or(nlohmann::json::object()); // keep the other settings
	j[p + "Left"] = layout.left;
	j[p + "Right"] = layout.right;
	j[p + "LeftFolded"] = layout.leftFolded;
	j[p + "RightFolded"] = layout.rightFolded;
	j[p + "Bottom"] = layout.bottom;
	j[p + "BottomFolded"] = layout.bottomFolded;
	std::error_code ec;
	fs::create_directories(file.parent_path(), ec);
	EditorSuiteDetail::WriteFileAtomic(file, j.dump(1, '\t') + '\n'); // a crash while writing must not wipe every setting
}

namespace Localization {

void SetSettingsFileOverride(const std::filesystem::path& file)
{
	SettingsOverride() = file;
}

void SavePreference()
{
	const fs::path file = SettingsFilePath();
	if (file.empty()) return;
	nlohmann::json j = ReadJson(file).value_or(nlohmann::json::object()); // keep settings written by others
	j["language"] = S().language;
	std::error_code ec;
	fs::create_directories(file.parent_path(), ec);
	EditorSuiteDetail::WriteFileAtomic(file, j.dump(1, '\t') + '\n'); // a crash while writing must not wipe every setting
}

} // namespace Localization
