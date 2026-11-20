#include "EffectTree.h"
#include <algorithm>
#include <format>
#include <unordered_map>

namespace {
	using NodeMap = std::unordered_map<uint32_t, const EffectTreeNode*>;

	NodeMap MapNodes(const std::vector<EffectTreeNode>& nodes)
	{
		NodeMap map;
		for (const EffectTreeNode& n : nodes) map.emplace(n.id, &n);
		return map;
	}

	/// The ids under (and including) start, depth first; `seen` stops a cycle
	void Collect(const NodeMap& map, uint32_t id, int depth, const std::unordered_set<uint32_t>& folded,
		std::unordered_set<uint32_t>& seen, std::vector<EffectTreeRow>& rows)
	{
		const auto it = map.find(id);
		if (it == map.end() || !seen.insert(id).second) return;
		rows.push_back({ id, depth, !it->second->children.empty() });
		if (folded.count(id) > 0) return;
		for (uint32_t child : it->second->children) Collect(map, child, depth + 1, folded, seen, rows);
	}
}

std::vector<EffectTreeRow> BuildEffectTreeRows(const std::vector<EffectTreeNode>& nodes, uint32_t rootId,
	const std::unordered_set<uint32_t>& folded)
{
	std::vector<EffectTreeRow> rows;
	std::unordered_set<uint32_t> seen;
	Collect(MapNodes(nodes), rootId, 0, folded, seen, rows);
	return rows;
}

bool CanReparentEffectNode(const std::vector<EffectTreeNode>& nodes, uint32_t rootId, uint32_t node, uint32_t newParent)
{
	if (node == rootId || node == newParent) return false;
	const NodeMap map = MapNodes(nodes);
	std::vector<EffectTreeRow> all;
	std::unordered_set<uint32_t> seen;
	Collect(map, rootId, 0, {}, seen, all);
	bool nodeInside = false, parentInside = false;
	for (const EffectTreeRow& row : all) {
		nodeInside = nodeInside || row.id == node;
		parentInside = parentInside || row.id == newParent;
	}
	if (!nodeInside || !parentInside) return false;
	// Not under its own subtree
	std::vector<EffectTreeRow> below;
	seen.clear();
	Collect(map, node, 0, {}, seen, below);
	for (const EffectTreeRow& row : below) {
		if (row.id == newParent) return false;
	}
	// Already its parent: nothing to do
	const auto parent = map.find(newParent);
	for (uint32_t child : parent->second->children) {
		if (child == node) return false;
	}
	return true;
}

std::string UniqueChildName(const std::vector<std::string>& siblingNames, const std::string& base)
{
	const auto taken = [&](const std::string& name) { return std::find(siblingNames.begin(), siblingNames.end(), name) != siblingNames.end(); };
	std::string name = base;
	for (int n = 2; taken(name); ++n) name = std::format("{} {}", base, n);
	return name;
}

std::vector<uint32_t> EffectSubtree(const std::vector<EffectTreeNode>& nodes, uint32_t node)
{
	std::vector<EffectTreeRow> rows;
	std::unordered_set<uint32_t> seen;
	Collect(MapNodes(nodes), node, 0, {}, seen, rows);
	std::vector<uint32_t> ids;
	for (const EffectTreeRow& row : rows) ids.push_back(row.id);
	return ids;
}

bool CanDeleteEffectNode(const std::vector<EffectTreeNode>& nodes, uint32_t rootId, uint32_t node)
{
	if (node == rootId) return false;
	const std::vector<uint32_t> effect = EffectSubtree(nodes, rootId);
	return std::find(effect.begin(), effect.end(), node) != effect.end();
}

bool CanDuplicateEffectNode(const std::vector<EffectTreeNode>& nodes, uint32_t rootId, uint32_t node)
{
	return CanDeleteEffectNode(nodes, rootId, node); // the same nodes: inside the effect, not the root
}
