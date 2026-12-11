#pragma once
// Command palette (Ctrl+K, U6): one search box over editor commands, scenes, GameObjects and assets.
// Pure: the editor fills the item list when the palette opens and runs what the user picks.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace CommandPalette {

enum class Kind { Command, Scene, Object, Asset };

struct Item {
	Kind kind = Kind::Command;
	std::string label;  // what is searched first and shown
	std::string detail; // second line: shortcut, folder, parent (searched when the label does not match)
	uint32_t id = 0;    // command index or GameObject id
	std::string path;   // scene / asset path
};

/// How well query matches text, case ignored: -1 when the query's characters do not all appear in order.
/// Higher is better: the whole query as one piece, a match at the start or at word starts, letters in a row, short text.
int FuzzyScore(std::string_view query, std::string_view text);

/// Indices of the items that match, best first, at most limit. Ties: commands, scenes, objects, assets, then the
/// shorter label. An empty query lists the items in their own order.
std::vector<size_t> Rank(const std::vector<Item>& items, std::string_view query, size_t limit = 50);

} // namespace CommandPalette
