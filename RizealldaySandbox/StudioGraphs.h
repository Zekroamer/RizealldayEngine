#pragma once
#include "MeshMaterial.h"
#include "ScreenEffectComponent.h"
#include "NodeGraph.h"
#include <string>
#include <utility>
#include <vector>

// Effect Studio, pure: which graphs a layer carries, and where else a graph is used.

/// One graph a layer can carry (the path is empty when the slot has no graph yet)
struct GraphSlot {
	GraphKind kind = GraphKind::Material;
	const char* component = ""; // the data component that holds it
	const char* field = "";     // its Asset field
	const char* label = "";     // the tab above the graph
	std::string path;
};

/// The graph slots of a layer, empty ones included: GPU Particles (Particle Graph, Material), Trail (Material),
/// Mesh Material (Mesh Graph), Screen Effect (Screen Graph; a shader file there is not a graph). nullptr = no such component.
std::vector<GraphSlot> LayerGraphSlots(const GpuParticlesComponent* particles, const TrailComponent* trail, const MeshMaterialComponent* mesh,
	const ScreenEffectComponent* screen = nullptr);

/// Where a graph is used: objects whose data component fields point at it. A field with a "<field>Guid" next to it
/// matches by GUID (so moved files still count), else by path.
struct GraphUses {
	int count = 0;
	std::vector<std::string> users; // "Object" for the scene, "Prefab: Object" for prefabs
};
GraphUses CountGraphUses(const std::string& guid, const std::string& path, const std::string& sceneJson,
	const std::vector<std::pair<std::string, std::string>>& prefabs); // (prefab name, file text)
