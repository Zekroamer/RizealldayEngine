#pragma once
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

/// Pure shader hot-reload registry and recursive `#include "..."` dependency tracker (no D3D12 dependency).
namespace ShaderHotReload {

inline std::string NormalizeName(std::string_view raw)
{
	std::string name = std::filesystem::path(raw).filename().string();
	std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return name;
}

/// Extracts filenames from local `#include "..."` directives in HLSL text (ignores `//` comments and `<...>`).
inline std::vector<std::string> ParseDirectIncludes(const std::string& text)
{
	std::vector<std::string> out;
	size_t pos = 0;
	while (pos < text.size()) {
		const size_t end = text.find('\n', pos);
		const std::string_view line = (end == std::string::npos)
			? std::string_view(text).substr(pos)
			: std::string_view(text).substr(pos, end - pos);
		pos = (end == std::string::npos) ? text.size() : end + 1;

		size_t i = 0;
		while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) ++i;
		// Skip UTF-8 BOM on line 0 if present
		if (i + 2 < line.size() && static_cast<unsigned char>(line[i]) == 0xEF &&
			static_cast<unsigned char>(line[i + 1]) == 0xBB && static_cast<unsigned char>(line[i + 2]) == 0xBF) {
			i += 3;
			while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
		}
		if (i + 1 < line.size() && line[i] == '/' && line[i + 1] == '/') continue;
		if (i >= line.size() || line[i] != '#') continue;
		++i;
		while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
		if (line.substr(i).starts_with("include")) {
			i += 7;
			while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
			if (i < line.size() && line[i] == '"') {
				const size_t start = i + 1;
				const size_t close = line.find('"', start);
				if (close != std::string_view::npos && close > start) {
					const std::string norm = NormalizeName(line.substr(start, close - start));
					if (!norm.empty()) out.push_back(norm);
				}
			}
		}
	}
	return out;
}

class IncludeCache {
public:
	/// Returns cached direct `#include "..."` filenames for `filename` inside `shaderDir`, re-reading only when mtime changes.
	const std::vector<std::string>& DirectIncludes(const std::filesystem::path& shaderDir, const std::string& filename)
	{
		static const std::vector<std::string> kEmpty;
		const std::string key = NormalizeName(filename);
		std::error_code ec;
		// Find actual file on disk (Windows filesystem is case-insensitive)
		const std::filesystem::path fullPath = shaderDir / filename;
		const auto stamp = std::filesystem::last_write_time(fullPath, ec);
		if (ec) {
			cache_.erase(key);
			return kEmpty;
		}
		auto it = cache_.find(key);
		if (it != cache_.end() && it->second.dir == shaderDir && it->second.stamp == stamp) {
			return it->second.includes;
		}
		std::ifstream in(fullPath, std::ios::binary);
		if (!in) return kEmpty;
		const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		Entry& entry = cache_[key];
		entry.dir = shaderDir;
		entry.stamp = stamp;
		entry.includes = ParseDirectIncludes(text);
		return entry.includes;
	}

	/// Transitive closure of `entryFiles` plus every recursively `#include`d file (normalized lowercase).
	std::set<std::string> TransitiveDependencies(const std::filesystem::path& shaderDir, const std::vector<std::string>& entryFiles)
	{
		std::set<std::string> visited;
		std::vector<std::string> stack;
		for (const std::string& f : entryFiles) {
			const std::string norm = NormalizeName(f);
			if (visited.insert(norm).second) stack.push_back(f);
		}
		while (!stack.empty()) {
			const std::string current = std::move(stack.back());
			stack.pop_back();
			const std::vector<std::string>& inc = DirectIncludes(shaderDir, current);
			for (const std::string& child : inc) {
				if (visited.insert(child).second) stack.push_back(child);
			}
		}
		return visited;
	}

	void Clear() { cache_.clear(); }

private:
	struct Entry {
		std::filesystem::path dir;
		std::filesystem::file_time_type stamp{};
		std::vector<std::string> includes;
	};
	std::unordered_map<std::string, Entry> cache_;
};

struct Owner {
	std::string name;
	std::vector<std::string> entryFiles;
	std::function<bool(const std::filesystem::path& dir, std::string* error)> reload;
};

class Registry {
public:
	void Clear()
	{
		owners_.clear();
		includeCache_.Clear();
	}

	void Register(Owner owner) { owners_.push_back(std::move(owner)); }
	const std::vector<Owner>& Owners() const { return owners_; }
	bool Empty() const { return owners_.empty(); }

	/// Indices of registered owners whose entry files or transitive `#include`s intersect `changedFiles`.
	std::vector<size_t> AffectedOwners(const std::filesystem::path& shaderDir, const std::vector<std::string>& changedFiles)
	{
		std::set<std::string> changed;
		for (const std::string& f : changedFiles) changed.insert(NormalizeName(f));
		std::vector<size_t> affected;
		for (size_t i = 0; i < owners_.size(); ++i) {
			const std::set<std::string> deps = includeCache_.TransitiveDependencies(shaderDir, owners_[i].entryFiles);
			for (const std::string& c : changed) {
				if (deps.count(c) != 0) {
					affected.push_back(i);
					break;
				}
			}
		}
		return affected;
	}

	const Owner* Find(std::string_view name) const
	{
		for (const Owner& o : owners_) {
			if (o.name == name) return &o;
		}
		return nullptr;
	}

private:
	std::vector<Owner> owners_;
	IncludeCache includeCache_;
};

} // namespace ShaderHotReload
