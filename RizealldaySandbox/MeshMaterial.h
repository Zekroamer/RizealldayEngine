#pragma once

inline constexpr const char* kMeshMaterialComponent = "Mesh Material";

/// Data component "Mesh Material": a Mesh-domain Material Graph (.vfxmesh.json) draws the object instead of the
/// Mesh Renderer / PBR Material look. Their values stay saved, so removing it brings the old look back. A graph
/// that does not compile leaves the old look too.
struct MeshMaterialComponent {
	char graph[260] = "";
};
