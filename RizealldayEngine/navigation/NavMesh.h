#pragma once
#include "math/Vector3.h"
#include "physics/PhysicsWorld.h"
#include <memory>
#include <string>
#include <vector>

/// Navigation mesh built with Recast and searched with Detour. Pure: knows physics shapes, not GameObjects.
/// Boxes, spheres and capsules are filled in as solids; meshes (terrain, Mesh Collider) are used as surfaces.
class NavMesh {
public:
	struct Settings {
		float cellSize = 0.2f;       // voxel width; larger = faster build, rougher edges
		float cellHeight = 0.1f;     // voxel height
		float agentRadius = 0.4f;    // paths keep this far from walls
		float agentHeight = 1.8f;    // lower gaps (under tables, low ceilings) are not walkable
		float agentClimb = 0.3f;     // steps up to this height are walkable
		float maxSlopeDegrees = 45.0f;
	};

	NavMesh();
	~NavMesh();
	NavMesh(const NavMesh&) = delete;
	NavMesh& operator=(const NavMesh&) = delete;

	/// Builds from the shapes of static bodies. False (and empty) when nothing is walkable or Recast fails;
	/// `error` then says why ("" when there was simply no geometry).
	bool Build(const std::vector<Physics::BodyDesc>& bodies, const Settings& settings, std::string* error = nullptr);
	void Clear();
	bool IsEmpty() const;
	int PolygonCount() const;
	/// Cell size the build really used (raised for very large levels)
	float UsedCellSize() const;

	/// Corners of the shortest path, on the walkable surface: first = start, last = goal (both moved onto the
	/// mesh when they lie a little off it). Empty when either end is not near the mesh or the goal cannot be reached.
	std::vector<Vector3> FindPath(const Vector3& from, const Vector3& to) const;

	/// The walkable surface for drawing: `triangles` = surface triangles (3 points each, with the real floor height),
	/// `edges` = polygon edges inside the mesh, `outline` = edges along walls and drops (2 points each)
	struct DebugGeometry {
		std::vector<Vector3> triangles;
		std::vector<Vector3> edges;
		std::vector<Vector3> outline;
	};
	DebugGeometry Debug() const;

	/// shortcut: one tile (solo mesh), so a level is capped at about 65k polygon vertices; tile it when levels outgrow that
	static constexpr int kMaxCellColumns = 2048 * 2048;

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};
