#include "navigation/NavMesh.h"
#include "Recast.h"
#include "DetourNavMesh.h"
#include "DetourNavMeshBuilder.h"
#include "DetourNavMeshQuery.h"
#include <algorithm>
#include <cmath>

namespace {
	Vector3 Rotate(const Quaternion& q, const Vector3& v)
	{
		// v + w t + q x t, with t = 2 (q x v)
		const Vector3 t = { 2.0f * (q.y * v.z - q.z * v.y), 2.0f * (q.z * v.x - q.x * v.z), 2.0f * (q.x * v.y - q.y * v.x) };
		return { v.x + q.w * t.x + (q.y * t.z - q.z * t.y), v.y + q.w * t.y + (q.z * t.x - q.x * t.z), v.z + q.w * t.z + (q.x * t.y - q.y * t.x) };
	}
	Vector3 Add(const Vector3& a, const Vector3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }

	// A solid volume: where a vertical line through (x, z) enters and leaves it, and how steep it is on top
	struct Solid {
		enum class Kind { Box, Sphere } kind = Kind::Box;
		Vector3 center{};
		Vector3 axes[3]{};  // Box
		Vector3 half{};     // Box
		float radius = 0.0f; // Sphere
		Vector3 min{}, max{};

		bool Column(float x, float z, float& yLow, float& yHigh, float& topNormalY) const
		{
			if (kind == Kind::Sphere) {
				const float d2 = (x - center.x) * (x - center.x) + (z - center.z) * (z - center.z);
				if (d2 > radius * radius) return false;
				const float t = std::sqrt(radius * radius - d2);
				yLow = center.y - t;
				yHigh = center.y + t;
				topNormalY = radius > 0.0f ? t / radius : 1.0f;
				return true;
			}
			yLow = -1e30f;
			yHigh = 1e30f;
			topNormalY = 1.0f;
			for (int i = 0; i < 3; ++i) {
				const Vector3& a = axes[i];
				const float h = i == 0 ? half.x : i == 1 ? half.y : half.z;
				const float k = a.x * (x - center.x) + a.z * (z - center.z);
				if (std::abs(a.y) < 1e-6f) {
					if (std::abs(k) > h) return false;
					continue;
				}
				float lo = (-h - k) / a.y, hi = (h - k) / a.y;
				if (lo > hi) std::swap(lo, hi);
				yLow = (std::max)(yLow, center.y + lo);
				if (center.y + hi < yHigh) {
					yHigh = center.y + hi;
					topNormalY = std::abs(a.y);
				}
			}
			return yLow <= yHigh;
		}
	};

	template <class T, void (*Free)(T*)> struct RecastDeleter { void operator()(T* p) const { Free(p); } };
	template <class T, void (*Free)(T*)> using RecastPtr = std::unique_ptr<T, RecastDeleter<T, Free>>;
}

struct NavMesh::Impl {
	dtNavMesh* mesh = nullptr;
	dtNavMeshQuery* query = nullptr;
	int polygons = 0;
	float cellSize = 0.0f;

	~Impl() { Reset(); }
	void Reset()
	{
		dtFreeNavMeshQuery(query);
		dtFreeNavMesh(mesh);
		query = nullptr;
		mesh = nullptr;
		polygons = 0;
	}
};

NavMesh::NavMesh() : impl_(std::make_unique<Impl>()) {}
NavMesh::~NavMesh() = default;

void NavMesh::Clear() { impl_->Reset(); }
bool NavMesh::IsEmpty() const { return impl_->query == nullptr; }
int NavMesh::PolygonCount() const { return impl_->polygons; }
float NavMesh::UsedCellSize() const { return impl_->cellSize; }

bool NavMesh::Build(const std::vector<Physics::BodyDesc>& bodies, const Settings& settings, std::string* error)
{
	impl_->Reset();
	const auto fail = [&](const char* why) {
		if (error) *error = why;
		return false;
	};
	if (error) error->clear();

	// ---- Gather: solids (box, sphere, capsule as spheres) and surface triangles (meshes) in world space ----
	std::vector<Solid> solids;
	std::vector<float> vertices;
	std::vector<int> triangles;
	Vector3 lo{ 1e30f, 1e30f, 1e30f }, hi{ -1e30f, -1e30f, -1e30f };
	const auto grow = [&](const Vector3& a, const Vector3& b) {
		lo = { (std::min)(lo.x, a.x), (std::min)(lo.y, a.y), (std::min)(lo.z, a.z) };
		hi = { (std::max)(hi.x, b.x), (std::max)(hi.y, b.y), (std::max)(hi.z, b.z) };
	};
	const auto addSphere = [&](const Vector3& c, float r) {
		Solid s;
		s.kind = Solid::Kind::Sphere;
		s.center = c;
		s.radius = r;
		s.min = { c.x - r, c.y - r, c.z - r };
		s.max = { c.x + r, c.y + r, c.z + r };
		grow(s.min, s.max);
		solids.push_back(s);
	};
	for (const Physics::BodyDesc& body : bodies) {
		for (const Physics::ShapeDesc& shape : body.shapes) {
			const Vector3 center = Add(body.position, Rotate(body.rotation, shape.center));
			switch (shape.type) {
			case Physics::ShapeType::Box: {
				Solid s;
				s.center = center;
				s.half = shape.halfExtents;
				s.axes[0] = Rotate(body.rotation, { 1.0f, 0.0f, 0.0f });
				s.axes[1] = Rotate(body.rotation, { 0.0f, 1.0f, 0.0f });
				s.axes[2] = Rotate(body.rotation, { 0.0f, 0.0f, 1.0f });
				Vector3 extent{};
				for (int i = 0; i < 3; ++i) {
					const float h = i == 0 ? s.half.x : i == 1 ? s.half.y : s.half.z;
					extent = { extent.x + std::abs(s.axes[i].x) * h, extent.y + std::abs(s.axes[i].y) * h, extent.z + std::abs(s.axes[i].z) * h };
				}
				s.min = { center.x - extent.x, center.y - extent.y, center.z - extent.z };
				s.max = { center.x + extent.x, center.y + extent.y, center.z + extent.z };
				grow(s.min, s.max);
				solids.push_back(s);
				break;
			}
			case Physics::ShapeType::Sphere:
				addSphere(center, shape.radius);
				break;
			case Physics::ShapeType::Capsule: {
				// Spheres along the axis, half a radius apart: the same top, and close enough on the sides
				const Vector3 axis = Rotate(body.rotation, { 0.0f, 1.0f, 0.0f });
				const int steps = shape.radius > 0.0f ? static_cast<int>(std::ceil(2.0f * shape.halfHeight / (0.5f * shape.radius))) : 0;
				for (int i = 0; i <= steps; ++i) {
					const float t = steps == 0 ? 0.0f : -shape.halfHeight + 2.0f * shape.halfHeight * i / steps;
					addSphere({ center.x + axis.x * t, center.y + axis.y * t, center.z + axis.z * t }, shape.radius);
				}
				break;
			}
			case Physics::ShapeType::Mesh: {
				if (!shape.mesh) break;
				const int base = static_cast<int>(vertices.size() / 3);
				for (const Vector3& v : shape.mesh->vertices) {
					const Vector3 w = Add(body.position, Rotate(body.rotation, v));
					vertices.insert(vertices.end(), { w.x, w.y, w.z });
					grow(w, w);
				}
				for (uint32_t index : shape.mesh->indices) triangles.push_back(base + static_cast<int>(index));
				triangles.resize(triangles.size() - triangles.size() % 3);
				break;
			}
			}
		}
	}
	if (solids.empty() && triangles.empty()) return fail("");

	// ---- Recast config ----
	rcConfig cfg{};
	cfg.cs = (std::max)(settings.cellSize, 0.02f);
	cfg.bmin[0] = lo.x - 1.0f; cfg.bmin[1] = lo.y - 1.0f; cfg.bmin[2] = lo.z - 1.0f;
	cfg.bmax[0] = hi.x + 1.0f; cfg.bmax[1] = hi.y + settings.agentHeight + 1.0f; cfg.bmax[2] = hi.z + 1.0f;
	rcCalcGridSize(cfg.bmin, cfg.bmax, cfg.cs, &cfg.width, &cfg.height);
	if (static_cast<double>(cfg.width) * cfg.height > kMaxCellColumns) {
		// Very large level: coarser voxels keep memory and build time bounded
		cfg.cs *= static_cast<float>(std::sqrt(static_cast<double>(cfg.width) * cfg.height / kMaxCellColumns)) * 1.01f;
		rcCalcGridSize(cfg.bmin, cfg.bmax, cfg.cs, &cfg.width, &cfg.height);
	}
	cfg.ch = (std::max)(settings.cellHeight, 0.01f);
	cfg.walkableSlopeAngle = settings.maxSlopeDegrees;
	cfg.walkableHeight = (std::max)(3, static_cast<int>(std::ceil(settings.agentHeight / cfg.ch)));
	cfg.walkableClimb = (std::max)(0, static_cast<int>(std::floor(settings.agentClimb / cfg.ch)));
	cfg.walkableRadius = (std::max)(0, static_cast<int>(std::ceil(settings.agentRadius / cfg.cs)));
	cfg.maxEdgeLen = static_cast<int>(12.0f / cfg.cs);
	cfg.maxSimplificationError = 1.3f;
	cfg.minRegionArea = (std::max)(1, static_cast<int>(2.0f / (cfg.cs * cfg.cs)));    // drop islands under 2 m2
	cfg.mergeRegionArea = (std::max)(1, static_cast<int>(20.0f / (cfg.cs * cfg.cs)));
	cfg.maxVertsPerPoly = DT_VERTS_PER_POLYGON;
	cfg.detailSampleDist = cfg.cs * 6.0f;
	cfg.detailSampleMaxError = cfg.ch;
	impl_->cellSize = cfg.cs;

	rcContext ctx(false);
	RecastPtr<rcHeightfield, rcFreeHeightField> hf(rcAllocHeightfield());
	if (!hf || !rcCreateHeightfield(&ctx, *hf, cfg.width, cfg.height, cfg.bmin, cfg.bmax, cfg.cs, cfg.ch)) return fail("out of memory (heightfield)");

	// ---- Rasterize: meshes as surfaces (either winding), solids column by column ----
	const float walkableNormalY = std::cos(cfg.walkableSlopeAngle * 3.14159265f / 180.0f);
	if (!triangles.empty()) {
		const int triCount = static_cast<int>(triangles.size() / 3);
		std::vector<unsigned char> areas(triCount, RC_NULL_AREA);
		for (int t = 0; t < triCount; ++t) {
			const float* a = &vertices[triangles[t * 3] * 3];
			const float* b = &vertices[triangles[t * 3 + 1] * 3];
			const float* c = &vertices[triangles[t * 3 + 2] * 3];
			const float e0[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
			const float e1[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
			const float n[3] = { e0[1] * e1[2] - e0[2] * e1[1], e0[2] * e1[0] - e0[0] * e1[2], e0[0] * e1[1] - e0[1] * e1[0] };
			const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
			if (len > 0.0f && std::abs(n[1]) / len >= walkableNormalY) areas[t] = RC_WALKABLE_AREA;
		}
		if (!rcRasterizeTriangles(&ctx, vertices.data(), static_cast<int>(vertices.size() / 3), triangles.data(), areas.data(), triCount, *hf, cfg.walkableClimb)) {
			return fail("could not rasterize the meshes");
		}
	}
	for (const Solid& s : solids) {
		const int x0 = (std::max)(0, static_cast<int>(std::floor((s.min.x - cfg.bmin[0]) / cfg.cs)));
		const int x1 = (std::min)(cfg.width - 1, static_cast<int>(std::floor((s.max.x - cfg.bmin[0]) / cfg.cs)));
		const int z0 = (std::max)(0, static_cast<int>(std::floor((s.min.z - cfg.bmin[2]) / cfg.cs)));
		const int z1 = (std::min)(cfg.height - 1, static_cast<int>(std::floor((s.max.z - cfg.bmin[2]) / cfg.cs)));
		for (int z = z0; z <= z1; ++z) {
			for (int x = x0; x <= x1; ++x) {
				float yLow = 0.0f, yHigh = 0.0f, normalY = 1.0f;
				if (!s.Column(cfg.bmin[0] + (x + 0.5f) * cfg.cs, cfg.bmin[2] + (z + 0.5f) * cfg.cs, yLow, yHigh, normalY)) continue;
				const int spanMin = std::clamp(static_cast<int>(std::floor((yLow - cfg.bmin[1]) / cfg.ch)), 0, RC_SPAN_MAX_HEIGHT - 1);
				const int spanMax = std::clamp(static_cast<int>(std::ceil((yHigh - cfg.bmin[1]) / cfg.ch)), spanMin + 1, RC_SPAN_MAX_HEIGHT);
				const unsigned char area = normalY >= walkableNormalY ? RC_WALKABLE_AREA : RC_NULL_AREA;
				if (!rcAddSpan(&ctx, *hf, x, z, static_cast<unsigned short>(spanMin), static_cast<unsigned short>(spanMax), area, cfg.walkableClimb)) {
					return fail("out of memory (spans)");
				}
			}
		}
	}

	// ---- Filter, regions, polygons (the standard Recast pipeline) ----
	rcFilterLowHangingWalkableObstacles(&ctx, cfg.walkableClimb, *hf);
	rcFilterLedgeSpans(&ctx, cfg.walkableHeight, cfg.walkableClimb, *hf);
	rcFilterWalkableLowHeightSpans(&ctx, cfg.walkableHeight, *hf);
	RecastPtr<rcCompactHeightfield, rcFreeCompactHeightfield> chf(rcAllocCompactHeightfield());
	if (!chf || !rcBuildCompactHeightfield(&ctx, cfg.walkableHeight, cfg.walkableClimb, *hf, *chf)) return fail("out of memory (compact heightfield)");
	hf.reset();
	if (!rcErodeWalkableArea(&ctx, cfg.walkableRadius, *chf)) return fail("could not erode by the agent radius");
	if (!rcBuildDistanceField(&ctx, *chf) || !rcBuildRegions(&ctx, *chf, 0, cfg.minRegionArea, cfg.mergeRegionArea)) return fail("could not build regions");
	RecastPtr<rcContourSet, rcFreeContourSet> contours(rcAllocContourSet());
	if (!contours || !rcBuildContours(&ctx, *chf, cfg.maxSimplificationError, cfg.maxEdgeLen, *contours)) return fail("could not build contours");
	RecastPtr<rcPolyMesh, rcFreePolyMesh> poly(rcAllocPolyMesh());
	if (!poly || !rcBuildPolyMesh(&ctx, *contours, cfg.maxVertsPerPoly, *poly)) return fail("too many polygons for one navigation mesh");
	RecastPtr<rcPolyMeshDetail, rcFreePolyMeshDetail> detail(rcAllocPolyMeshDetail());
	if (!detail || !rcBuildPolyMeshDetail(&ctx, *poly, *chf, cfg.detailSampleDist, cfg.detailSampleMaxError, *detail)) return fail("could not build the detail mesh");
	if (poly->npolys == 0) return fail("");
	for (int i = 0; i < poly->npolys; ++i) poly->flags[i] = poly->areas[i] == RC_WALKABLE_AREA ? 1 : 0;

	// ---- Detour ----
	dtNavMeshCreateParams params{};
	params.verts = poly->verts;
	params.vertCount = poly->nverts;
	params.polys = poly->polys;
	params.polyAreas = poly->areas;
	params.polyFlags = poly->flags;
	params.polyCount = poly->npolys;
	params.nvp = poly->nvp;
	params.detailMeshes = detail->meshes;
	params.detailVerts = detail->verts;
	params.detailVertsCount = detail->nverts;
	params.detailTris = detail->tris;
	params.detailTriCount = detail->ntris;
	params.walkableHeight = settings.agentHeight;
	params.walkableRadius = settings.agentRadius;
	params.walkableClimb = settings.agentClimb;
	std::copy(poly->bmin, poly->bmin + 3, params.bmin);
	std::copy(poly->bmax, poly->bmax + 3, params.bmax);
	params.cs = cfg.cs;
	params.ch = cfg.ch;
	params.buildBvTree = true;
	unsigned char* data = nullptr;
	int dataSize = 0;
	if (!dtCreateNavMeshData(&params, &data, &dataSize)) return fail("too many vertices for one navigation mesh");
	impl_->mesh = dtAllocNavMesh();
	if (!impl_->mesh || dtStatusFailed(impl_->mesh->init(data, dataSize, DT_TILE_FREE_DATA))) {
		dtFree(data); // the mesh owns the data only after a successful init
		impl_->Reset();
		return fail("could not create the navigation mesh");
	}
	impl_->query = dtAllocNavMeshQuery();
	if (!impl_->query || dtStatusFailed(impl_->query->init(impl_->mesh, 4096))) {
		impl_->Reset();
		return fail("could not create the path query");
	}
	impl_->polygons = poly->npolys;
	return true;
}

NavMesh::DebugGeometry NavMesh::Debug() const
{
	DebugGeometry out;
	const dtNavMesh* mesh = impl_->mesh;
	if (!mesh) return out;
	for (int t = 0; t < mesh->getMaxTiles(); ++t) {
		const dtMeshTile* tile = mesh->getTile(t);
		if (!tile || !tile->header) continue;
		const auto vertex = [&](const float* v) { return Vector3{ v[0], v[1], v[2] }; };
		for (int p = 0; p < tile->header->polyCount; ++p) {
			const dtPoly& poly = tile->polys[p];
			if (poly.getType() == DT_POLYTYPE_OFFMESH_CONNECTION) continue;
			const dtPolyDetail& detail = tile->detailMeshes[p];
			for (int i = 0; i < detail.triCount; ++i) {
				const unsigned char* tri = &tile->detailTris[(detail.triBase + i) * 4];
				for (int k = 0; k < 3; ++k) {
					out.triangles.push_back(tri[k] < poly.vertCount
						? vertex(&tile->verts[poly.verts[tri[k]] * 3])
						: vertex(&tile->detailVerts[(detail.vertBase + tri[k] - poly.vertCount) * 3]));
				}
			}
			for (int i = 0; i < poly.vertCount; ++i) {
				auto& list = poly.neis[i] == 0 ? out.outline : out.edges;
				list.push_back(vertex(&tile->verts[poly.verts[i] * 3]));
				list.push_back(vertex(&tile->verts[poly.verts[(i + 1) % poly.vertCount] * 3]));
			}
		}
	}
	return out;
}

std::vector<Vector3> NavMesh::FindPath(const Vector3& from, const Vector3& to) const
{
	if (!impl_->query) return {};
	constexpr float kSearch[3] = { 2.0f, 4.0f, 2.0f }; // how far off the mesh an end may lie
	dtQueryFilter filter;
	dtPolyRef startRef = 0, endRef = 0;
	float start[3]{}, end[3]{};
	const float a[3] = { from.x, from.y, from.z };
	const float b[3] = { to.x, to.y, to.z };
	if (dtStatusFailed(impl_->query->findNearestPoly(a, kSearch, &filter, &startRef, start)) || !startRef) return {};
	if (dtStatusFailed(impl_->query->findNearestPoly(b, kSearch, &filter, &endRef, end)) || !endRef) return {};

	constexpr int kMaxPolys = 1024;
	std::vector<dtPolyRef> polys(kMaxPolys);
	int polyCount = 0;
	const dtStatus status = impl_->query->findPath(startRef, endRef, start, end, &filter, polys.data(), &polyCount, kMaxPolys);
	if (dtStatusFailed(status) || polyCount == 0 || (status & DT_PARTIAL_RESULT) || polys[polyCount - 1] != endRef) return {};

	constexpr int kMaxPoints = 256;
	std::vector<float> points(kMaxPoints * 3);
	int pointCount = 0;
	if (dtStatusFailed(impl_->query->findStraightPath(start, end, polys.data(), polyCount, points.data(), nullptr, nullptr, &pointCount, kMaxPoints))) return {};
	std::vector<Vector3> path(pointCount);
	for (int i = 0; i < pointCount; ++i) path[i] = { points[i * 3], points[i * 3 + 1], points[i * 3 + 2] };
	return path;
}
