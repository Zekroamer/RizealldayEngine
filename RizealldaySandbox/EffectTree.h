#pragma once
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

// Effect Studio, pure: the effect's node tree (the root and every object below it, in child order).

/// One object of the scene as the tree sees it: its id and its children in order
struct EffectTreeNode {
	uint32_t id = 0;
	std::vector<uint32_t> children;
};

/// One visible row of the Node Tree
struct EffectTreeRow {
	uint32_t id = 0;
	int depth = 0;            // 0 = the effect's root
	bool hasChildren = false; // even when folded
};

/// The rows under rootId, depth first in child order; children of folded nodes are left out.
/// Empty when rootId is not in nodes. A parent cycle in a broken file never repeats a node.
std::vector<EffectTreeRow> BuildEffectTreeRows(const std::vector<EffectTreeNode>& nodes, uint32_t rootId,
	const std::unordered_set<uint32_t>& folded);

/// Whether node may move under newParent: both inside the effect, node is not the root, newParent is not node or
/// one of its descendants, and newParent is not already its parent.
bool CanReparentEffectNode(const std::vector<EffectTreeNode>& nodes, uint32_t rootId, uint32_t node, uint32_t newParent);

/// `base`, else "base 2", "base 3", ...: the first that none of the siblings has
std::string UniqueChildName(const std::vector<std::string>& siblingNames, const std::string& base);
/// node and everything under it (what a delete removes); a parent cycle never repeats a node
std::vector<uint32_t> EffectSubtree(const std::vector<EffectTreeNode>& nodes, uint32_t node);
/// A node of the effect under rootId that is not the root itself (the root is the effect: it stays)
bool CanDeleteEffectNode(const std::vector<EffectTreeNode>& nodes, uint32_t rootId, uint32_t node);
bool CanDuplicateEffectNode(const std::vector<EffectTreeNode>& nodes, uint32_t rootId, uint32_t node);
