#include "EditorCommandPalette.h"

#include <algorithm>
#include <cctype>

namespace CommandPalette {

namespace {
	char Lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

	bool IsWordStart(std::string_view text, size_t i)
	{
		if (i == 0) return true;
		const char prev = text[i - 1];
		const char cur = text[i];
		if (prev == ' ' || prev == '_' || prev == '-' || prev == '.' || prev == '/' || prev == '\\' || prev == '(' || prev == '>') return true;
		return std::islower(static_cast<unsigned char>(prev)) && std::isupper(static_cast<unsigned char>(cur)); // camelCase
	}
}

int FuzzyScore(std::string_view query, std::string_view text)
{
	// Spaces in the query only separate words; they need not be in the text
	std::string q;
	for (char c : query) {
		if (c != ' ') q += Lower(c);
	}
	if (q.empty()) return 0;

	int score = 0;
	size_t qi = 0;
	size_t previous = std::string_view::npos;
	for (size_t i = 0; i < text.size() && qi < q.size(); ++i) {
		if (Lower(text[i]) != q[qi]) continue;
		score += 1;
		if (IsWordStart(text, i)) score += 8;
		if (previous != std::string_view::npos && previous + 1 == i) score += 5;
		previous = i;
		++qi;
	}
	if (qi < q.size()) return -1;

	// The query as one piece (spaces kept) counts most, at the start more
	std::string lowerText(text.size(), '\0');
	std::transform(text.begin(), text.end(), lowerText.begin(), Lower);
	std::string wholeQuery(query.size(), '\0');
	std::transform(query.begin(), query.end(), wholeQuery.begin(), Lower);
	if (const size_t at = lowerText.find(wholeQuery); at != std::string::npos) score += at == 0 ? 40 : 20;
	score -= static_cast<int>((std::min)(text.size(), static_cast<size_t>(60)) / 6); // shorter text ranks first
	return (std::max)(score, 0);
}

std::vector<size_t> Rank(const std::vector<Item>& items, std::string_view query, size_t limit)
{
	struct Scored {
		size_t index;
		int score;
	};
	std::vector<Scored> scored;
	const bool empty = query.find_first_not_of(' ') == std::string_view::npos;
	for (size_t i = 0; i < items.size(); ++i) {
		if (empty) {
			scored.push_back({ i, 0 });
			continue;
		}
		int s = FuzzyScore(query, items[i].label);
		if (s < 0) {
			const int d = FuzzyScore(query, items[i].detail);
			if (d >= 0) s = d / 2; // found only in the folder / parent: weaker
		}
		if (s >= 0) scored.push_back({ i, s });
	}
	if (!empty) {
		std::stable_sort(scored.begin(), scored.end(), [&](const Scored& a, const Scored& b) {
			if (a.score != b.score) return a.score > b.score;
			const Item& ia = items[a.index];
			const Item& ib = items[b.index];
			if (ia.kind != ib.kind) return ia.kind < ib.kind;
			return ia.label.size() < ib.label.size();
		});
	}
	std::vector<size_t> out;
	for (size_t i = 0; i < scored.size() && out.size() < limit; ++i) out.push_back(scored[i].index);
	return out;
}

} // namespace CommandPalette
