#pragma once
// Project panel and Console logic without ImGui (U5): folder history, breadcrumbs, a cached folder listing,
// console rows (filter, search, collapse) and the source location of a compiler message.
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

namespace ProjectBrowser {

/// "Models/" and "Models" are one folder
inline std::filesystem::path NormalFolder(const std::filesystem::path& p)
{
	std::filesystem::path n = p.lexically_normal();
	if (!n.has_filename() && n.has_relative_path()) n = n.parent_path();
	return n;
}

inline bool SamePath(const std::filesystem::path& a, const std::filesystem::path& b)
{
	return NormalFolder(a) == NormalFolder(b);
}

/// Back / Forward like a file explorer: visiting a folder drops the forward list
struct History {
	static constexpr size_t kMax = 64;
	std::vector<std::filesystem::path> back;
	std::vector<std::filesystem::path> forward;

	/// Call before current changes to next
	void Visit(const std::filesystem::path& current, const std::filesystem::path& next)
	{
		if (SamePath(current, next)) return;
		back.push_back(current);
		if (back.size() > kMax) back.erase(back.begin());
		forward.clear();
	}
	bool GoBack(std::filesystem::path& current)
	{
		if (back.empty()) return false;
		forward.push_back(current);
		current = back.back();
		back.pop_back();
		return true;
	}
	bool GoForward(std::filesystem::path& current)
	{
		if (forward.empty()) return false;
		back.push_back(current);
		current = forward.back();
		forward.pop_back();
		return true;
	}
};

struct Crumb {
	std::string label;
	std::filesystem::path path;
};

/// One crumb per folder of dir. Inside base (the project root) the crumbs start at base's own name,
/// so a project folder reads "MyGame / Assets / Models" instead of the whole drive path.
inline std::vector<Crumb> Breadcrumbs(const std::filesystem::path& dir, const std::filesystem::path& base = {})
{
	std::vector<Crumb> crumbs;
	const std::filesystem::path normal = dir.lexically_normal();
	std::filesystem::path start;
	std::filesystem::path rest = normal;
	if (!base.empty()) {
		const std::filesystem::path b = base.lexically_normal();
		const std::filesystem::path rel = normal.lexically_relative(b);
		if (!rel.empty() && *rel.begin() != "..") {
			start = b;
			std::string name = b.filename().string();
			if (name.empty()) name = b.parent_path().filename().string(); // "D:/Game/" has an empty file name
			crumbs.push_back({ name.empty() ? b.string() : name, b });
			rest = rel == "." ? std::filesystem::path() : rel;
		}
	}
	std::filesystem::path acc = start;
	for (const std::filesystem::path& part : rest) {
		const std::string text = part.string();
		if (text.empty() || text == "/" || text == "\\") continue;
		acc = acc.empty() ? part : acc / part;
		if (text == ".") {
			crumbs.push_back({ "Workspace", acc });
			continue;
		}
		// "D:" alone is not a folder to open: keep the root with it
		if (part.has_root_name() && !part.has_root_directory()) {
			acc /= "/";
			crumbs.push_back({ text, acc });
			continue;
		}
		crumbs.push_back({ text, acc });
	}
	return crumbs;
}

inline bool ContainsNoCase(std::string_view text, std::string_view needle)
{
	if (needle.empty()) return true;
	const auto it = std::search(text.begin(), text.end(), needle.begin(), needle.end(), [](char a, char b) {
		return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
	});
	return it != text.end();
}

struct Entry {
	std::filesystem::path path;
	std::string name;
	bool directory = false;
};

/// The listing of one folder, read again only when the folder changes (its write time moves when an entry is
/// added, removed or renamed), another folder is asked for, or the generation changes (Refresh). Without it
/// the panel walked the folder every frame.
struct ListingCache {
	std::filesystem::path dir;
	std::filesystem::file_time_type stamp{};
	unsigned generation = ~0u;
	bool valid = false;
	std::vector<Entry> entries; // folders first, then files, each by name (case ignored)
	int scans = 0;

	/// skip: entries the panel never shows (.meta, dot files). Returns true when it read the folder again.
	template <class Skip>
	bool Update(const std::filesystem::path& folder, unsigned gen, Skip skip)
	{
		std::error_code ec;
		const std::filesystem::file_time_type now = std::filesystem::last_write_time(folder, ec);
		if (valid && gen == generation && !ec && now == stamp && SamePath(folder, dir)) return false;
		dir = folder;
		stamp = ec ? std::filesystem::file_time_type{} : now;
		generation = gen;
		valid = true;
		entries.clear();
		++scans;
		for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
			if (skip(it->path())) continue;
			std::error_code typeEc;
			entries.push_back({ it->path(), it->path().filename().string(), it->is_directory(typeEc) });
		}
		std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
			if (a.directory != b.directory) return a.directory;
			return std::lexicographical_compare(a.name.begin(), a.name.end(), b.name.begin(), b.name.end(), [](char x, char y) {
				return std::tolower(static_cast<unsigned char>(x)) < std::tolower(static_cast<unsigned char>(y));
			});
		});
		return true;
	}
};

// ---- Console

enum ConsoleTypeBit : unsigned { kConsoleInfo = 1u, kConsoleWarning = 2u, kConsoleError = 4u, kConsoleAll = 7u };
inline unsigned ConsoleBit(int type) { return type == 2 ? kConsoleError : type == 1 ? kConsoleWarning : kConsoleInfo; }

struct ConsoleRow {
	size_t index = 0; // the newest message of the row
	int count = 1;    // > 1: the same message came several times (Collapse)
};

/// Rows of the Console: messages whose type is in mask and whose text contains search (case ignored).
/// collapse: one row per distinct text and type, placed where it first came, showing the newest one.
template <class Logs, class TextOf, class TypeOf>
std::vector<ConsoleRow> BuildConsoleRows(const Logs& logs, TextOf textOf, TypeOf typeOf, unsigned mask, std::string_view search, bool collapse)
{
	std::vector<ConsoleRow> rows;
	std::vector<std::pair<std::string_view, int>> keys; // per row when collapsing
	for (size_t i = 0; i < logs.size(); ++i) {
		const int type = typeOf(logs[i]);
		if ((mask & ConsoleBit(type)) == 0) continue;
		const std::string_view text = textOf(logs[i]);
		if (!ContainsNoCase(text, search)) continue;
		if (collapse) {
			const auto it = std::find(keys.begin(), keys.end(), std::pair<std::string_view, int>(text, type));
			if (it != keys.end()) {
				ConsoleRow& row = rows[static_cast<size_t>(it - keys.begin())];
				row.index = i;
				++row.count;
				continue;
			}
			keys.emplace_back(text, type);
		}
		rows.push_back({ i, 1 });
	}
	return rows;
}

struct SourceLocation {
	std::string file;
	int line = 0;
};

/// "D:\x\Player.cpp(42): error C2065", "Player.cpp(42,7): warning", "shaders/Foo.hlsl:12:5: error: ..."
inline bool ParseSourceLocation(std::string_view message, SourceLocation& out)
{
	static const std::regex pattern(
		R"re(((?:[A-Za-z]:[\\/])?[^\s:()"'<>|*?\[\]]+\.(?:cpp|cc|h|hpp|inl|hlsl|hlsli))(?:\((\d+)(?:,\d+)?\)|:(\d+)))re",
		std::regex::icase | std::regex::optimize);
	std::match_results<std::string_view::const_iterator> m;
	if (!std::regex_search(message.begin(), message.end(), m, pattern)) return false;
	out.file = m[1].str();
	out.line = std::stoi(m[2].matched ? m[2].str() : m[3].str());
	return out.line > 0;
}

} // namespace ProjectBrowser
