#include "StudioGraphs.h"
#include "SceneJson.h"
#include <algorithm>
#include <functional>

std::vector<GraphSlot> LayerGraphSlots(const GpuParticlesComponent* particles, const TrailComponent* trail, const MeshMaterialComponent* mesh,
	const ScreenEffectComponent* screen)
{
	std::vector<GraphSlot> slots;
	if (particles) {
		slots.push_back({ GraphKind::Particle, kGpuParticlesComponent, "graph", "Particle Graph", particles->graph });
		slots.push_back({ GraphKind::Material, kGpuParticlesComponent, "material", "Material", particles->material });
	}
	if (trail) slots.push_back({ GraphKind::Material, kTrailComponent, "material", "Trail Material", trail->material });
	if (mesh) slots.push_back({ GraphKind::Mesh, kMeshMaterialComponent, "graph", "Mesh Graph", mesh->graph });
	if (screen) {
		const std::string effect = screen->effect;
		slots.push_back({ GraphKind::Screen, kScreenEffectComponent, "effect", "Screen Graph", effect.ends_with(".vfxscreen.json") ? effect : std::string() });
	}
	return slots;
}

namespace {
	/// True when a field of one of the object's data components points at the graph
	bool UsesGraph(const SceneJson::Json& components, const std::string& guid, const std::string& path)
	{
		for (const auto& [name, component] : components.items()) {
			if (!component.is_object()) continue;
			for (const auto& [field, value] : component.items()) {
				if (!value.is_string() || field.ends_with("Guid")) continue;
				const auto savedGuid = component.find(field + "Guid");
				// A saved GUID decides (the file may have moved since); without one the path does
				const bool match = savedGuid != component.end() && savedGuid->is_string() && !savedGuid->get<std::string>().empty()
					? savedGuid->get<std::string>() == guid && !guid.empty()
					: value.get<std::string>() == path && !path.empty();
				if (match) return true;
			}
		}
		return false;
	}

	/// Every object (a JSON object with "components") in `text`, wherever it sits (scene list, prefab, children)
	void CountIn(const std::string& text, const std::string& prefix, const std::string& guid, const std::string& path, GraphUses& uses)
	{
		const auto root = SceneJson::Parse(text);
		if (!root) return;
		std::function<void(const SceneJson::Json&)> visit = [&](const SceneJson::Json& node) {
			if (node.is_object()) {
				const auto components = node.find("components");
				if (components != node.end() && components->is_object() && UsesGraph(*components, guid, path)) {
					const auto name = node.find("name");
					++uses.count;
					uses.users.push_back(prefix + (name != node.end() && name->is_string() ? name->get<std::string>() : std::string("?")));
				}
				for (const auto& [key, child] : node.items()) {
					if (key != "components") visit(child);
				}
			} else if (node.is_array()) {
				for (const auto& child : node) visit(child);
			}
		};
		visit(*root);
	}
}

GraphUses CountGraphUses(const std::string& guid, const std::string& path, const std::string& sceneJson,
	const std::vector<std::pair<std::string, std::string>>& prefabs)
{
	GraphUses uses;
	CountIn(sceneJson, "", guid, path, uses);
	for (const auto& [name, text] : prefabs) CountIn(text, name + ": ", guid, path, uses);
	return uses;
}
