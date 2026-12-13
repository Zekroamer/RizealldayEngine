#include "EditorSuiteInternal.h"
#include "render/DofMath.h"
#include <cfloat>

void EditorSuite::CalculateLightViewProjection()
{
	Vector3 lightDir = { 0.5f, -1.0f, 0.5f };
	for (const auto& obj : gameObjects_) {
		if (obj.isActive && obj.hasLight && obj.lightEnabled && obj.lightType == GameObject::LightType::Directional) {
			lightDir = obj.lightDirection;
			break;
		}
	}
	float len = std::sqrt(lightDir.x * lightDir.x + lightDir.y * lightDir.y + lightDir.z * lightDir.z);
	if (len > 0.0001f) {
		lightDir = { lightDir.x / len, lightDir.y / len, lightDir.z / len };
	} else {
		lightDir = { 0.0f, -1.0f, 0.0f };
	}

	Vector3 minBound = { 1e9f, 1e9f, 1e9f };
	Vector3 maxBound = { -1e9f, -1e9f, -1e9f };
	bool hasCasters = false;

	for (const auto& obj : gameObjects_) {
		if (obj.isActive && obj.hasMesh && obj.meshEnabled && obj.castShadow) {
			hasCasters = true;
			Vector3 wPos{};
			Quaternion wRot = Quaternion::Identity();
			Vector3 wScale{};
			GetWorldTRS(obj, wPos, wRot, wScale);
			float maxExtent = (std::max)({ wScale.x, wScale.y, wScale.z });
			minBound.x = (std::min)(minBound.x, wPos.x - maxExtent);
			minBound.y = (std::min)(minBound.y, wPos.y - maxExtent);
			minBound.z = (std::min)(minBound.z, wPos.z - maxExtent);

			maxBound.x = (std::max)(maxBound.x, wPos.x + maxExtent);
			maxBound.y = (std::max)(maxBound.y, wPos.y + maxExtent);
			maxBound.z = (std::max)(maxBound.z, wPos.z + maxExtent);
		}
	}

	Vector3 center = { 0.0f, 0.0f, 0.0f };
	float orthoSize = 25.0f;
	if (hasCasters) {
		center = { (minBound.x + maxBound.x) * 0.5f, (minBound.y + maxBound.y) * 0.5f, (minBound.z + maxBound.z) * 0.5f };
		float dx = (maxBound.x - minBound.x) * 0.5f;
		float dy = (maxBound.y - minBound.y) * 0.5f;
		float dz = (maxBound.z - minBound.z) * 0.5f;
		float radius = std::sqrt(dx * dx + dy * dy + dz * dz);
		orthoSize = (std::max)(radius * 1.2f, 20.0f);
	}

	float lightDist = 50.0f;
	Vector3 lightPos = { center.x - lightDir.x * lightDist, center.y - lightDir.y * lightDist, center.z - lightDir.z * lightDist };

	Vector3 fwd = lightDir;
	Vector3 up = { 0.0f, 1.0f, 0.0f };
	if (std::abs(fwd.y) > 0.99f) {
		up = { 0.0f, 0.0f, 1.0f };
	}

	Vector3 right = {
		up.y * fwd.z - up.z * fwd.y,
		up.z * fwd.x - up.x * fwd.z,
		up.x * fwd.y - up.y * fwd.x
	};
	float rightLen = std::sqrt(right.x * right.x + right.y * right.y + right.z * right.z);
	if (rightLen > 0.0001f) {
		right = { right.x / rightLen, right.y / rightLen, right.z / rightLen };
	} else {
		right = { 1.0f, 0.0f, 0.0f };
	}

	Vector3 realUp = {
		fwd.y * right.z - fwd.z * right.y,
		fwd.z * right.x - fwd.x * right.z,
		fwd.x * right.y - fwd.y * right.x
	};

	Matrix4x4 viewMat = {};
	viewMat.m[0][0] = right.x;
	viewMat.m[1][0] = right.y;
	viewMat.m[2][0] = right.z;
	viewMat.m[3][0] = -(lightPos.x * right.x + lightPos.y * right.y + lightPos.z * right.z);

	viewMat.m[0][1] = realUp.x;
	viewMat.m[1][1] = realUp.y;
	viewMat.m[2][1] = realUp.z;
	viewMat.m[3][1] = -(lightPos.x * realUp.x + lightPos.y * realUp.y + lightPos.z * realUp.z);

	viewMat.m[0][2] = fwd.x;
	viewMat.m[1][2] = fwd.y;
	viewMat.m[2][2] = fwd.z;
	viewMat.m[3][2] = -(lightPos.x * fwd.x + lightPos.y * fwd.y + lightPos.z * fwd.z);

	viewMat.m[3][3] = 1.0f;

	float nearClip = 0.1f;
	float farClip = 120.0f;
	Matrix4x4 projMat = Mathematics::MakeOrthographicMatrix(-orthoSize, orthoSize, orthoSize, -orthoSize, nearClip, farClip);

	lightViewProjectionMatrix_ = Mathematics::Multiply(viewMat, projMat);
}

AABB EditorSuite::CullingBounds(const GameObject& obj, const Model& model, const Matrix4x4& world, bool animated) const
{
	if (const auto ragdoll = ragdolls_.find(obj.id); ragdoll != ragdolls_.end() && ragdoll->second.hasBounds) {
		// Body centres plus room for the limbs around them
		constexpr float kMargin = 0.6f;
		return { ragdoll->second.boundsMin - Vector3{ kMargin, kMargin, kMargin }, ragdoll->second.boundsMax + Vector3{ kMargin, kMargin, kMargin } };
	}
	AABB localBox = model.GetLocalAABB();
	if (animated) {
		// Expand bounding box slightly for animated meshes so bone motion does not clip prematurely
		const Vector3 halfExt = (localBox.max - localBox.min) * 0.5f;
		localBox.min = localBox.min - halfExt;
		localBox.max = localBox.max + halfExt;
	}
	return Frustum::TransformAABB(localBox, world);
}
Model* EditorSuite::ResolveMeshModel(const GameObject& obj)
{
	switch (obj.meshType) {
	case GameObject::MeshType::Cube: return Model::CreateCube();
	case GameObject::MeshType::Sphere: return Model::CreateSphere();
	case GameObject::MeshType::Plane: return Model::CreatePlane();
	case GameObject::MeshType::Quad: return Model::CreateQuad();
	case GameObject::MeshType::CustomModel:
		if (!obj.modelPath.empty()) {
			std::filesystem::path mp(ResolveAssetPath(obj.modelPath));
			return Model::CreateFromFile(mp.parent_path().string(), mp.filename().string());
		}
		return nullptr;
	default: return nullptr;
	}
}

Object3d* EditorSuite::EnsureEditObject3d(GameObject& obj)
{
	if (!obj.hasMesh || obj.meshType != GameObject::MeshType::CustomModel) return obj.editObject3d.get(); // only models carry bones
	if (!obj.editObject3d) {
		obj.editObject3d = std::make_unique<Object3d>();
		obj.editObject3d->Initialize();
	}
	if (!obj.editObject3d->GetModel()) {
		if (Model* model = ResolveMeshModel(obj)) obj.editObject3d->SetModel(model);
	}
	return obj.editObject3d.get();
}

int EditorSuite::ComputeShadowCascades(const Camera& camera, ShadowCascade outCascades[LightGroup::kMaxCascades])
{
	if (postSettings_.shadowCascades <= 0) {
		CalculateLightViewProjection();
		outCascades[0] = { lightViewProjectionMatrix_, FLT_MAX, 1.0f, 1.0f };
		return 1;
	}

	Vector3 lightDir = { 0.0f, -1.0f, 0.0f };
	for (const auto& obj : gameObjects_) {
		if (obj.isActive && obj.hasLight && obj.lightEnabled && obj.lightType == GameObject::LightType::Directional) {
			const float len = std::sqrt(obj.lightDirection.x * obj.lightDirection.x + obj.lightDirection.y * obj.lightDirection.y + obj.lightDirection.z * obj.lightDirection.z);
			if (len > 0.0001f) lightDir = { obj.lightDirection.x / len, obj.lightDirection.y / len, obj.lightDirection.z / len };
			break;
		}
	}
	const int count = (std::min)(postSettings_.shadowCascades, LightGroup::kMaxCascades);
	const float nearZ = (std::max)(camera.nearClip, 0.01f);
	const float farZ = std::clamp(postSettings_.shadowDistance, nearZ * 2.0f, (std::max)(camera.farClip, nearZ * 2.0f));
	const Matrix4x4& proj = camera.GetProjectionMatrix();
	const Matrix4x4 invViewProj = Mathematics::Inverse(camera.GetViewProjectionMatrix());
	const auto ndcDepth = [&](float z) { return (proj.m[2][2] * z + proj.m[3][2]) / (proj.m[2][3] * z + proj.m[3][3]); };
	const auto unproject = [&](float x, float y, float ndcZ) {
		const float wx = x * invViewProj.m[0][0] + y * invViewProj.m[1][0] + ndcZ * invViewProj.m[2][0] + invViewProj.m[3][0];
		const float wy = x * invViewProj.m[0][1] + y * invViewProj.m[1][1] + ndcZ * invViewProj.m[2][1] + invViewProj.m[3][1];
		const float wz = x * invViewProj.m[0][2] + y * invViewProj.m[1][2] + ndcZ * invViewProj.m[2][2] + invViewProj.m[3][2];
		const float w = x * invViewProj.m[0][3] + y * invViewProj.m[1][3] + ndcZ * invViewProj.m[2][3] + invViewProj.m[3][3];
		return Vector3{ wx / w, wy / w, wz / w };
	};

	Vector3 up = { 0.0f, 1.0f, 0.0f };
	if (std::abs(lightDir.y) > 0.99f) up = { 0.0f, 0.0f, 1.0f };
	const auto dot = [](const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
	const auto cross = [](const Vector3& a, const Vector3& b) { return Vector3{ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; };
	Vector3 right = cross(up, lightDir);
	const float rightLen = std::sqrt(dot(right, right));
	right = { right.x / rightLen, right.y / rightLen, right.z / rightLen };
	const Vector3 realUp = cross(lightDir, right);

	constexpr float kCasterReach = 100.0f; // casters this far behind a cascade still throw shadows into it
	constexpr float kLegacyDepthRange = 119.9f; // the shadow bias settings were tuned for this range
	constexpr float kLegacyOrthoSize = 20.0f;
	float previousEnd = nearZ;
	for (int i = 0; i < count; ++i) {
		const float t = static_cast<float>(i + 1) / static_cast<float>(count);
		const float uniform = nearZ + (farZ - nearZ) * t;
		const float logarithmic = nearZ * std::pow(farZ / nearZ, t);
		const float end = i == count - 1 ? farZ : logarithmic * 0.75f + uniform * 0.25f;

		Vector3 corners[8];
		int cornerIndex = 0;
		for (const float depth : { ndcDepth(previousEnd), ndcDepth(end) }) {
			for (const float x : { -1.0f, 1.0f }) {
				for (const float y : { -1.0f, 1.0f }) corners[cornerIndex++] = unproject(x, y, depth);
			}
		}
		Vector3 center{};
		for (const Vector3& c : corners) center = { center.x + c.x * 0.125f, center.y + c.y * 0.125f, center.z + c.z * 0.125f };
		float radius = 0.0f;
		for (const Vector3& c : corners) {
			const Vector3 d = { c.x - center.x, c.y - center.y, c.z - center.z };
			radius = (std::max)(radius, std::sqrt(dot(d, d)));
		}
		radius = std::ceil(radius * 16.0f) / 16.0f; // a constant size and whole-texel steps keep the edges from crawling

		const float texel = 2.0f * radius / static_cast<float>(ShadowMap::kTileSize);
		const float cx = std::round(dot(center, right) / texel) * texel;
		const float cy = std::round(dot(center, realUp) / texel) * texel;
		const float cz = dot(center, lightDir) - radius - kCasterReach;

		Matrix4x4 view = Mathematics::MakeIdentity4x4();
		view.m[0][0] = right.x; view.m[1][0] = right.y; view.m[2][0] = right.z; view.m[3][0] = -cx;
		view.m[0][1] = realUp.x; view.m[1][1] = realUp.y; view.m[2][1] = realUp.z; view.m[3][1] = -cy;
		view.m[0][2] = lightDir.x; view.m[1][2] = lightDir.y; view.m[2][2] = lightDir.z; view.m[3][2] = -cz;
		const float depthRange = 2.0f * radius + kCasterReach;
		const Matrix4x4 ortho = Mathematics::MakeOrthographicMatrix(-radius, radius, radius, -radius, 0.0f, depthRange);
		outCascades[i] = { Mathematics::Multiply(view, ortho), end, kLegacyDepthRange / depthRange, radius / kLegacyOrthoSize };
		previousEnd = end;
	}
	return count;
}

namespace {
	/// A Vertex offset moves the mesh up to `distance` world units (it is in object space, so it grows with the object's scale)
	AABB ExpandedForVertexOffset(const AABB& box, const Matrix4x4& world, float distance)
	{
		const float sx = std::sqrt(world.m[0][0] * world.m[0][0] + world.m[0][1] * world.m[0][1] + world.m[0][2] * world.m[0][2]);
		const float sy = std::sqrt(world.m[1][0] * world.m[1][0] + world.m[1][1] * world.m[1][1] + world.m[1][2] * world.m[1][2]);
		const float sz = std::sqrt(world.m[2][0] * world.m[2][0] + world.m[2][1] * world.m[2][1] + world.m[2][2] * world.m[2][2]);
		const float d = distance * (std::max)({ sx, sy, sz, 1.0f });
		AABB grown = box;
		grown.min = { box.min.x - d, box.min.y - d, box.min.z - d };
		grown.max = { box.max.x + d, box.max.y + d, box.max.z + d };
		return grown;
	}
}

void EditorSuite::RenderShadowPass(ID3D12GraphicsCommandList* cmdList, const Camera& camera)
{
	bool dirFound = false;
	bool castShadows = true;
	float shadowBias = 0.002f;
	float shadowStrength = 1.0f;
	float shadowNormalBias = 0.02f;

	for (const auto& obj : gameObjects_) {
		if (obj.isActive && obj.hasLight && obj.lightEnabled && obj.lightType == GameObject::LightType::Directional) {
			dirFound = true;
			castShadows = obj.lightCastShadow;
			shadowBias = obj.lightShadowBias;
			shadowStrength = obj.lightShadowStrength;
			shadowNormalBias = obj.lightShadowNormalBias;
			break;
		}
	}

	if (lights_) {
		lights_->ClearLocalShadows();
	}

	// Collect up to 4 nearest shadowed spot lights and 1 nearest shadowed point light for this view
	struct LocalShadowPick {
		size_t lightIndex = 0;
		float distSq = 0.0f;
	};
	std::vector<LocalShadowPick> spotPicks;
	LocalShadowPick pointPick{};
	bool hasPointShadow = false;
	if (lights_) {
		const size_t n = lights_->GetLightCount();
		for (size_t i = 0; i < n; ++i) {
			const LocalShadowMeta& meta = lights_->GetLocalShadowMeta(i);
			if (!meta.castShadows) continue;
			const LightGPU& l = lights_->GetLight(i);
			if (l.intensity <= 0.0f || l.radius <= 0.05f) continue;
			const float dx = l.position.x - camera.translation.x;
			const float dy = l.position.y - camera.translation.y;
			const float dz = l.position.z - camera.translation.z;
			const float d2 = dx * dx + dy * dy + dz * dz;
			if (l.isSpot != 0) {
				spotPicks.push_back({ i, d2 });
			} else if (!hasPointShadow || d2 < pointPick.distSq) {
				pointPick = { i, d2 };
				hasPointShadow = true;
			}
		}
		std::sort(spotPicks.begin(), spotPicks.end(), [](const LocalShadowPick& a, const LocalShadowPick& b) {
			return a.distSq < b.distSq;
		});
		if (spotPicks.size() > ShadowMap::kMaxSpotShadows) {
			spotPicks.resize(ShadowMap::kMaxSpotShadows);
		}
	}

	const bool renderDirShadow = dirFound && castShadows;
	if (!renderDirShadow && spotPicks.empty() && !hasPointShadow) {
		if (lights_) {
			lights_->SetShadowActive(0);
			lights_->Update();
		}
		shadowMap_.BeginShadowPass(cmdList);
		shadowMap_.EndShadowPass(cmdList);
		return;
	}

	ShadowCascade cascades[LightGroup::kMaxCascades];
	const int cascadeCount = renderDirShadow ? ComputeShadowCascades(camera, cascades) : 0;

	if (lights_) {
		lights_->ClearCascades();
		if (renderDirShadow) {
			for (int i = 0; i < cascadeCount; ++i) {
				lights_->SetCascade(i, cascades[i].lightViewProjection, cascades[i].end, cascades[i].depthScale, cascades[i].normalScale);
			}
			lights_->SetShadowActive(1);
			lights_->SetShadowBias(shadowBias);
			lights_->SetShadowStrength(shadowStrength);
			lights_->SetShadowNormalBias(shadowNormalBias);
		} else {
			lights_->SetShadowActive(0);
		}
	}

	// Build view matrices for selected spot lights and point light
	const auto makeBasisViewMatrix = [](const Vector3& eye, const Vector3& right, const Vector3& up, const Vector3& fwd) {
		Matrix4x4 v = Mathematics::MakeIdentity4x4();
		v.m[0][0] = right.x; v.m[0][1] = up.x; v.m[0][2] = fwd.x; v.m[0][3] = 0.0f;
		v.m[1][0] = right.y; v.m[1][1] = up.y; v.m[1][2] = fwd.y; v.m[1][3] = 0.0f;
		v.m[2][0] = right.z; v.m[2][1] = up.z; v.m[2][2] = fwd.z; v.m[2][3] = 0.0f;
		v.m[3][0] = -(eye.x * right.x + eye.y * right.y + eye.z * right.z);
		v.m[3][1] = -(eye.x * up.x + eye.y * up.y + eye.z * up.z);
		v.m[3][2] = -(eye.x * fwd.x + eye.y * fwd.y + eye.z * fwd.z);
		v.m[3][3] = 1.0f;
		return v;
	};

	Matrix4x4 spotViewProjs[ShadowMap::kMaxSpotShadows];
	for (size_t s = 0; s < spotPicks.size(); ++s) {
		const LightGPU& l = lights_->GetLight(spotPicks[s].lightIndex);
		const LocalShadowMeta& meta = lights_->GetLocalShadowMeta(spotPicks[s].lightIndex);
		const Vector3 fwd = l.direction;
		const Vector3 upRef = (std::abs(fwd.y) < 0.95f) ? Vector3{ 0.0f, 1.0f, 0.0f } : Vector3{ 0.0f, 0.0f, 1.0f };
		// D3D left-handed: right = normalize(cross(upRef, fwd)), up = cross(fwd, right)
		Vector3 right{
			upRef.y * fwd.z - upRef.z * fwd.y,
			upRef.z * fwd.x - upRef.x * fwd.z,
			upRef.x * fwd.y - upRef.y * fwd.x
		};
		const float rLen = std::sqrt(right.x * right.x + right.y * right.y + right.z * right.z);
		if (rLen > 1e-6f) right = { right.x / rLen, right.y / rLen, right.z / rLen };
		else right = { 1.0f, 0.0f, 0.0f };
		const Vector3 up{
			fwd.y * right.z - fwd.z * right.y,
			fwd.z * right.x - fwd.x * right.z,
			fwd.x * right.y - fwd.y * right.x
		};
		const float nearZ = (std::max)(0.1f, l.radius * 0.005f);
		const float farZ = (std::max)(l.radius, nearZ + 0.5f);
		const float outerHalf = std::acos(std::clamp(l.cosAngle, -0.99f, 0.9999f));
		const float fovY = std::clamp(outerHalf * 2.0f, 0.08f, 2.95f);
		const Matrix4x4 view = makeBasisViewMatrix(l.position, right, up, fwd);
		const Matrix4x4 proj = Mathematics::MakePerspectiveFovMatrix(fovY, 1.0f, nearZ, farZ);
		spotViewProjs[s] = Mathematics::Multiply(view, proj);
		lights_->SetLightShadowIndex(spotPicks[s].lightIndex, static_cast<int32_t>(s));
		lights_->SetSpotShadow(static_cast<int>(s), spotViewProjs[s], meta.shadowBias, meta.shadowNormalBias, meta.shadowStrength, nearZ);
	}

	Matrix4x4 pointFaceViewProjs[6];
	if (hasPointShadow && lights_) {
		const LightGPU& l = lights_->GetLight(pointPick.lightIndex);
		const LocalShadowMeta& meta = lights_->GetLocalShadowMeta(pointPick.lightIndex);
		const float nearZ = (std::max)(0.1f, l.radius * 0.005f);
		const float farZ = (std::max)(l.radius, nearZ + 0.5f);
		constexpr float kHalfPi = 3.14159265358979323846f * 0.5f;
		const Matrix4x4 proj = Mathematics::MakePerspectiveFovMatrix(kHalfPi, 1.0f, nearZ, farZ);
		// Exact D3D TextureCube face basis (+X, -X, +Y, -Y, +Z, -Z): right, up, forward
		static const float kCubeFaces[6][3][3] = {
			{ {  0, 0, -1 }, { 0, 1,  0 }, {  1,  0,  0 } },
			{ {  0, 0,  1 }, { 0, 1,  0 }, { -1,  0,  0 } },
			{ {  1, 0,  0 }, { 0, 0, -1 }, {  0,  1,  0 } },
			{ {  1, 0,  0 }, { 0, 0,  1 }, {  0, -1,  0 } },
			{ {  1, 0,  0 }, { 0, 1,  0 }, {  0,  0,  1 } },
			{ { -1, 0,  0 }, { 0, 1,  0 }, {  0,  0, -1 } },
		};
		for (int face = 0; face < 6; ++face) {
			const Vector3 right{ kCubeFaces[face][0][0], kCubeFaces[face][0][1], kCubeFaces[face][0][2] };
			const Vector3 up{ kCubeFaces[face][1][0], kCubeFaces[face][1][1], kCubeFaces[face][1][2] };
			const Vector3 fwd{ kCubeFaces[face][2][0], kCubeFaces[face][2][1], kCubeFaces[face][2][2] };
			pointFaceViewProjs[face] = Mathematics::Multiply(makeBasisViewMatrix(l.position, right, up, fwd), proj);
		}
		lights_->SetLightShadowIndex(pointPick.lightIndex, 4);
		lights_->SetPointShadow(l.position, nearZ, farZ, meta.shadowBias, meta.shadowNormalBias, meta.shadowStrength);
	}
	if (lights_) lights_->Update();

	struct Caster {
		GameObject* obj = nullptr;
		Model* model = nullptr;
		AABB bounds{};
		const EffectMaterialEntry* holes = nullptr; // a Masked mesh graph: the shadow runs it to cut the same holes
	};
	GraphicPipeline* pipeline = RizeEngine::GetGraphicPipeline();
	std::vector<Caster> casters;
	casters.reserve(gameObjects_.size());
	for (auto& obj : gameObjects_) {
		if (!obj.isActive || !obj.hasMesh || !obj.meshEnabled || !obj.castShadow || EffectLayerHidden(obj.id)) continue;
		Model* model = ResolveMeshModel(obj);
		if (!model) continue;
		const EffectMaterialEntry* holes = nullptr;
		AABB bounds = CullingBounds(obj, *model, obj.worldMatrix, false);
		if (const auto* m = obj.components.Empty() ? nullptr : obj.components.Get<MeshMaterialComponent>(kMeshMaterialComponent); m && m->graph[0] != '\0' && pipeline) {
			const EffectMaterialEntry* entry = GetMeshMaterial(m->graph);
			if (entry && entry->ok && !entry->castsShadow) continue; // a see-through graph with Shadow None
			if (entry && entry->ok && pipeline->MeshGraphShadowPso(entry->key)) holes = entry;
			if (entry && entry->ok && entry->offsetBounds > 0.0f) bounds = ExpandedForVertexOffset(bounds, obj.worldMatrix, entry->offsetBounds);
		}
		casters.push_back({ &obj, model, bounds, holes });
	}

	std::unordered_map<Model*, std::vector<Matrix4x4>> instances;
	WorldTransform shadowTransform; // one for every caster: Upload copies its matrices per draw
	shadowTransform.Initialize();

	const auto drawShadowView = [&](const Matrix4x4& lightViewProjection) {
		const Frustum frustum = Frustum::ExtractFromViewProjection(lightViewProjection);
		for (auto& [model, matrices] : instances) matrices.clear();

		cmdList->SetPipelineState(shadowMap_.GetPipelineState());
		for (const Caster& caster : casters) {
			if (enableFrustumCulling_ && !frustum.IsAABBVisible(caster.bounds)) continue;
			if (enableInstancing_ && !caster.model->HasBones() && !caster.holes) {
				instances[caster.model].push_back(Mathematics::Multiply(caster.obj->worldMatrix, lightViewProjection));
				continue;
			}
			GameObject& obj = *caster.obj;
			Vector3 wPos{};
			Quaternion wRot = Quaternion::Identity();
			Vector3 wScale{};
			GetWorldTRS(obj, wPos, wRot, wScale);
			shadowTransform.translation = wPos;
			shadowTransform.rotation = (obj.parentId == -1) ? obj.rotation : wRot.ToEuler();
			shadowTransform.scale = wScale;
			shadowTransform.rotationQuat = wRot;
			shadowTransform.UpdateMatrix(lightViewProjection);

			const D3D12_GPU_VIRTUAL_ADDRESS shadowTransformAddr = shadowTransform.Upload();
			if (shadowTransformAddr == 0) continue;
			cmdList->SetGraphicsRootConstantBufferView(1, shadowTransformAddr);
			const Object3d* paletteSource = obj.editObject3d.get();
			const D3D12_GPU_VIRTUAL_ADDRESS boneAddr = paletteSource ? paletteSource->UploadBonePalette() : 0;
			if (boneAddr == 0) continue;
			cmdList->SetGraphicsRootConstantBufferView(4, boneAddr);
			cmdList->SetGraphicsRootConstantBufferView(20, boneAddr);
			if (!caster.holes) {
				caster.model->DrawGeometry(cmdList);
				continue;
			}
			Object3d* look = obj.editObject3d.get();
			const D3D12_GPU_VIRTUAL_ADDRESS materialAddr = look ? dxCommon_->UploadConstants(*look->GetMaterial()) : dxCommon_->UploadConstants(Material{});
			const D3D12_GPU_VIRTUAL_ADDRESS cameraAddr = camera.GetGPUVirtualAddress();
			if (materialAddr == 0 || cameraAddr == 0) continue;
			cmdList->SetPipelineState(pipeline->MeshGraphShadowPso(caster.holes->key));
			cmdList->SetGraphicsRootConstantBufferView(0, materialAddr);
			if (lights_) lights_->Draw(cmdList, 3);
			cmdList->SetGraphicsRootConstantBufferView(5, cameraAddr);
			cmdList->SetGraphicsRootDescriptorTable(16, viewTextures_.GetNeutralTable());
			D3D12_GPU_VIRTUAL_ADDRESS graphAddr = 0;
			if (auto* meshMat = obj.components.Empty() ? nullptr : obj.components.Get<MeshMaterialComponent>(kMeshMaterialComponent); meshMat && caster.holes) {
				const MeshGraphConstants fresh = MeshMaterialConstants(obj.id, *meshMat, *caster.holes);
				if (look) look->SetGraphConstants(fresh);
				graphAddr = dxCommon_->UploadConstants(fresh);
			} else {
				graphAddr = look ? look->UploadGraphConstants() : dxCommon_->UploadConstants(MeshGraphConstants{});
			}
			if (graphAddr == 0) continue;
			cmdList->SetGraphicsRootConstantBufferView(15, graphAddr);
			MaterialMaps maps = look ? look->GetMaterialMaps() : MaterialMaps{};
			const UINT shadowInstances = (caster.holes && caster.holes->shellLayers > 1 && caster.holes->shellShadows)
				? static_cast<UINT>(caster.holes->shellLayers) : 1u;
			caster.model->Draw(cmdList, look ? look->GetTextureHandle() : obj.textureHandle, &maps, shadowInstances, nullptr);
			cmdList->SetPipelineState(shadowMap_.GetPipelineState());
		}

		cmdList->SetPipelineState(shadowMap_.GetInstancedPipelineState());
		for (const auto& [model, matrices] : instances) {
			if (matrices.empty()) continue;
			const D3D12_GPU_VIRTUAL_ADDRESS address = dxCommon_->UploadData(matrices.data(), matrices.size() * sizeof(Matrix4x4));
			if (address == 0) continue;
			cmdList->SetGraphicsRootShaderResourceView(14, address);
			model->DrawGeometry(cmdList, static_cast<UINT>(matrices.size()));
		}
	};

	if (renderDirShadow) {
		shadowMap_.BeginShadowPass(cmdList);
		for (int cascade = 0; cascade < cascadeCount; ++cascade) {
			shadowMap_.SetCascadeTile(cmdList, cascade);
			drawShadowView(cascades[cascade].lightViewProjection);
		}
		shadowMap_.EndShadowPass(cmdList);
	} else {
		shadowMap_.BeginShadowPass(cmdList);
		shadowMap_.EndShadowPass(cmdList);
	}

	if (!spotPicks.empty()) {
		RIZE_PROFILE_GPU(cmdList, "Spot Shadow Pass");
		shadowMap_.BeginSpotShadowPass(cmdList);
		for (size_t s = 0; s < spotPicks.size(); ++s) {
			shadowMap_.SetSpotTile(cmdList, static_cast<int>(s));
			drawShadowView(spotViewProjs[s]);
		}
		shadowMap_.EndSpotShadowPass(cmdList);
	}

	if (hasPointShadow) {
		RIZE_PROFILE_GPU(cmdList, "Point Shadow Pass");
		shadowMap_.BeginPointShadowPass(cmdList);
		for (int face = 0; face < 6; ++face) {
			shadowMap_.SetPointFace(cmdList, face);
			drawShadowView(pointFaceViewProjs[face]);
		}
		shadowMap_.EndPointShadowPass(cmdList);
	}
}

void EditorSuite::RenderScene3D(ID3D12GraphicsCommandList* cmdList, Camera& camera, bool isEditView)
{
	camera.shaderTime = graphShaderTime_;
	camera.Update();
	if (lights_) {
		lights_->SetCameraPosition(camera.translation);
	}

	Frustum camFrustum = Frustum::ExtractFromViewProjection(camera.GetViewProjectionMatrix());
	int visibleCount = 0;
	int culledCount = 0;

	// Static meshes with the same model and material become one instanced draw
	struct InstanceGroup {
		Object3d* first = nullptr;
		std::vector<TransformationMatrix> matrices;
	};
	std::unordered_map<uint64_t, size_t> groupIndex;
	std::vector<InstanceGroup> groups;
	std::vector<Object3d*> singles;
	decalExcluded_.clear();
	translucent_.clear();
	bool sceneHasDecals = false;
	for (const auto& obj : gameObjects_) {
		if (obj.isActive && obj.components.Has(kDecalComponent)) { sceneHasDecals = true; break; }
	}

	for (auto& obj : gameObjects_) {
		if (!obj.isActive || !obj.hasMesh || !obj.meshEnabled || EffectLayerHidden(obj.id)) {
			continue;
		}

		auto& obj3d = obj.editObject3d; // one object for every view: all of it is set again below
		bool freshObject = false;
		if (!obj3d) {
			obj3d = std::make_unique<Object3d>();
			obj3d->Initialize();
			freshObject = true;
		}

		// Bind Model Primitive or Custom 3D Mesh
		Model* model = ResolveMeshModel(obj);

		if (model && obj3d->GetModel() != model) {
			obj3d->SetModel(model);
			freshObject = true;
		}

		Material* mat = obj3d->GetMaterial();
		if (mat) {
			*mat = Material{};
			mat->color = obj.materialColor;
			mat->enableLighting = (obj.isLit && enableLighting_) ? 1 : 0;
			mat->lightingType = obj.lightingType; // Unlit, Lambert, Half-Lambert, Phong, Blinn-Phong
			mat->shininess = obj.shininess;
			mat->specularColor = obj.specularColor;
			mat->receiveShadows = (obj.receiveShadow && obj.lightingType != 0) ? 1 : 0;
			mat->explodeAmount = obj.explodeAmount;
			mat->uvOffset = obj.uvOffset;
			mat->uvTiling = obj.uvTiling;
			mat->uvRotation = obj.uvRotation;
			mat->outlineWidth = obj.meshEnabled ? obj.outlineWidth : 0.0f;
			mat->outlineColor = obj.outlineColor;
		}

		MaterialMaps maps;
		uint32_t albedoHandle = obj.textureHandle;
		if (mat) {
			ApplyPbrMaterial(obj, *mat, maps, albedoHandle);
			ApplyStylizedMaterial(obj, *mat, maps, camera);
		}
		// A Mesh Material that compiles replaces the look (Mesh Renderer / PBR values stay as they are)
		uint64_t meshGraph = 0;
		uint32_t meshGraphInstances = 1;
		bool meshGraphInstanced = true; // Object Position reads the object's own transform, which instanced draws do not bind
		float meshGraphBounds = 0.0f;   // how far a Vertex offset may move the mesh
		MeshBlend meshBlend = MeshBlend::Opaque;
		bool meshGraphReadsScene = false;
		if (auto* meshMaterial = obj.components.Empty() ? nullptr : obj.components.Get<MeshMaterialComponent>(kMeshMaterialComponent); meshMaterial && meshMaterial->graph[0] != '\0') {
			if (const EffectMaterialEntry* entry = GetMeshMaterial(meshMaterial->graph); entry && entry->ok) {
				meshGraph = entry->key;
				MeshGraphConstants constants = MeshMaterialConstants(obj.id, *meshMaterial, *entry);
				if (entry->vatDuration > 0.0f && model && (model->HasBones() || !model->HasUV2())) constants.vat.z = 0.0f; // a VAT does not move this mesh
				obj3d->SetGraphConstants(constants);
				if (entry->shellLayers > 1) {
					meshGraphInstances = static_cast<uint32_t>(entry->shellLayers);
					meshGraphInstanced = false; // SV_InstanceID selects the shell layer
				} else {
					meshGraphInstanced = entry->body.find("objectPosition") == std::string::npos && entry->body.find("gMeshObject") == std::string::npos;
				}
				meshBlend = entry->blend;
				meshGraphReadsScene = entry->readsScene;
				meshGraphBounds = entry->offsetBounds;
				if (IsTranslucent(meshBlend) && mat) mat->outlineWidth = 0.0f; // see-through objects have no outline
				// Graph texture slots: 0 = the object's texture unless the graph picks one, 1..3 go into the map slots
				const std::vector<uint32_t>& slots = entry->textureHandles;
				if (!slots.empty() && slots[0] != 0) albedoHandle = slots[0];
				maps.normal = slots.size() > 1 ? slots[1] : 0;
				maps.orm = slots.size() > 2 ? slots[2] : 0;
				maps.emissive = slots.size() > 3 ? slots[3] : 0;
			}
		}
		obj3d->SetMeshGraph(meshGraph);
		obj3d->SetMeshGraphInstanceCount(meshGraphInstances);
		obj3d->SetMaterialMaps(maps);
		obj3d->SetTextureHandle(albedoHandle);
		GeometryShaderMode gsMode = static_cast<GeometryShaderMode>(obj.geometryShaderEffect);
		if (gsMode == GeometryShaderMode::None && obj.useGeometryShader) {
			gsMode = GeometryShaderMode::PassThrough;
		}
		obj3d->SetGeometryShaderMode(gsMode);
		obj3d->SetUseGeometryShader(obj.useGeometryShader);
		{
			Vector3 wPos{};
			Quaternion wRot = Quaternion::Identity();
			Vector3 wScale{};
			GetWorldTRS(obj, wPos, wRot, wScale);
			obj3d->worldTransform.translation = wPos;
			obj3d->worldTransform.rotation = (obj.parentId == -1) ? obj.rotation : wRot.ToEuler();
			obj3d->worldTransform.scale = wScale;
			obj3d->worldTransform.rotationQuat = wRot;
		}
		obj3d->SetCamera(&camera);
#ifdef USE_IMGUI
		const uint32_t motionViewIdx = isEditView ? 0u : 1u;
#else
		const uint32_t motionViewIdx = 1u;
#endif
		obj3d->SetMotionViewIndex(motionViewIdx);

		// Animation time is advanced by UpdateAnimations (game time); rendering only evaluates the pose, once a frame:
		// in the Scene view, or in the Game view when the Scene view did not draw it
		if (isEditView || freshObject || !sceneViewRenderedThisFrame_) obj3d->Update(0.0f);
		else obj3d->worldTransform.UpdateMatrix(camera.GetViewProjectionMatrix(), camera.GetUnjitteredViewProjectionMatrix(),
			obj3d->GetPrevWorldMatrix(motionViewIdx), camera.GetPrevUnjitteredViewProjectionMatrix());

		if (enableFrustumCulling_ && model) {
			AABB worldBox = CullingBounds(obj, *model, obj3d->worldTransform.matWorld, model->GetAnimationCount() > 0);
			if (meshGraphBounds > 0.0f) worldBox = ExpandedForVertexOffset(worldBox, obj3d->worldTransform.matWorld, meshGraphBounds);
			if (!camFrustum.IsAABBVisible(worldBox)) {
				culledCount++;
				continue;
			}
		}

		visibleCount++;
		if (IsTranslucent(meshBlend)) {
			const Vector3& p = obj3d->worldTransform.translation;
			const float dx = p.x - camera.translation.x, dy = p.y - camera.translation.y, dz = p.z - camera.translation.z;
			translucent_.push_back({ obj3d.get(), meshBlend == MeshBlend::AlphaBlend, dx * dx + dy * dy + dz * dz, meshGraphReadsScene });
			continue;
		}
		if (sceneHasDecals && !ReceivesDecals(obj, model)) {
			decalExcluded_.push_back(obj3d.get());
			continue;
		}
		if (enableInstancing_ && model && mat && meshGraphInstanced && !model->HasBones() && gsMode == GeometryShaderMode::None && !obj.useGeometryShader &&
			obj3d->GetBlendMode() == BlendMode::Opaque && mat->outlineWidth <= 0.0f) {
			// FNV-1a over everything that must match. A 64-bit collision would only give one object the other's material.
			uint64_t hash = 14695981039346656037ull;
			const auto mix = [&hash](const void* data, size_t size) {
				const auto* bytes = static_cast<const unsigned char*>(data);
				for (size_t i = 0; i < size; ++i) { hash ^= bytes[i]; hash *= 1099511628211ull; }
			};
			mix(&model, sizeof(model));
			mix(&meshGraph, sizeof(meshGraph));
			if (meshGraph != 0) mix(&obj3d->GetGraphConstants(), sizeof(MeshGraphConstants)); // other parameter values = another group
			mix(&albedoHandle, sizeof(albedoHandle));
			mix(&maps, sizeof(maps));
			mix(mat, sizeof(Material));
			const auto [entry, isNew] = groupIndex.try_emplace(hash, groups.size());
			if (isNew) groups.push_back({ obj3d.get(), {} });
			groups[entry->second].matrices.push_back(obj3d->worldTransform.GetMatrices());
			continue;
		}
		singles.push_back(obj3d.get());
	}

	// Instanced groups are opaque, so they go first: blended singles must see them in the depth buffer
	GraphicPipeline* pipeline = RizeEngine::GetGraphicPipeline();
	for (const InstanceGroup& group : groups) {
		if (group.matrices.size() == 1 || !pipeline) {
			singles.insert(singles.begin(), group.first);
			continue;
		}
		const D3D12_GPU_VIRTUAL_ADDRESS materialAddr = dxCommon_->UploadConstants(*group.first->GetMaterial());
		const D3D12_GPU_VIRTUAL_ADDRESS instanceAddr = dxCommon_->UploadData(group.matrices.data(), group.matrices.size() * sizeof(TransformationMatrix));
		if (materialAddr == 0 || instanceAddr == 0) continue;
		const uint64_t groupGraph = group.first->GetMeshGraph();
		if (groupGraph == 0 || !pipeline->BindMeshGraphInstanced(cmdList, groupGraph)) pipeline->BindInstanced(cmdList);
		else if (const D3D12_GPU_VIRTUAL_ADDRESS graphAddr = group.first->UploadGraphConstants(); graphAddr != 0) cmdList->SetGraphicsRootConstantBufferView(15, graphAddr);
		cmdList->SetGraphicsRootConstantBufferView(0, materialAddr);
		cmdList->SetGraphicsRootShaderResourceView(14, instanceAddr);
		Object3d::BindSceneData(cmdList, &camera);
		group.first->GetModel()->Draw(cmdList, group.first->GetTextureHandle(), &group.first->GetMaterialMaps(), static_cast<UINT>(group.matrices.size()), group.first->GetMaterial());
	}
	for (Object3d* single : singles) single->Draw(cmdList);

	if (isEditView) {
		lastVisibleObjects_ = visibleCount;
		lastCulledObjects_ = culledCount;
	}
}

bool EditorSuite::ReceivesDecals(const GameObject& obj, const Model* model)
{
	return !obj.hasRigidbody && !(model && model->HasBones());
}

void EditorSuite::RenderViewports(ID3D12GraphicsCommandList* cmdList)
{
	if (!dxCommon_ || dxCommon_->IsDeviceLost() || !cmdList) {
		return;
	}

	RIZE_PROFILE_CPU("Record 3D");

	UpdateWorldMatrices();
	UpdateGpuParticles(cmdList);
	SyncSunToTimeOfDay();
	{
		const Vector3 skyCamPos = gameCamera_ ? gameCamera_->translation : editorCamera_.translation;
		skybox_.UpdateAtmosphere(cmdList, skybox_.GetSunDirection(), static_cast<float>(gameTime_), skyCamPos);
	}

	environmentProbe_.Update(cmdList, skybox_);
	if (lights_) lights_->SetEnvironment(postSettings_.environmentIntensity, environmentProbe_.GetMaxMip());
	if (previewLights_) previewLights_->SetEnvironment(1.0f, environmentProbe_.GetMaxMip());

	// Shadows and light clusters depend on the camera, so each view prepares its own.
	// Upload current graphShaderTime_ before RenderShadowPass so animated vertex graphs (Foliage Wind, Gerstner Waves)
	// match their shadows on the very same frame.
	const auto prepareView = [&](Camera& camera, const RenderTexture& target) {
		camera.shaderTime = graphShaderTime_;
		camera.Update();
		RIZE_PROFILE_GPU(cmdList, "Shadow Pass");
		RenderShadowPass(cmdList, camera);
		if (lights_) lights_->SetView(camera, target.GetWidth(), target.GetHeight());
	};
	const auto setPostCamera = [&](PostProcess& post, const Camera& camera) {
		const Matrix4x4& proj = camera.GetUnjitteredProjectionMatrix();
		const bool perspective = (proj.m[3][3] == 0.0f);
		post.SetCamera(1.0f / proj.m[0][0], 1.0f / proj.m[1][1], camera.nearClip, camera.farClip, perspective);
		const Matrix4x4& view = camera.GetViewMatrix();
		post.SetCameraHeight(camera.translation.y, view.m[1][0], view.m[1][1], view.m[1][2]);

		Vector3 camFwd = { view.m[0][2], view.m[1][2], view.m[2][2] };
		const float fwdLen = std::sqrt(camFwd.x * camFwd.x + camFwd.y * camFwd.y + camFwd.z * camFwd.z);
		if (fwdLen > 1e-6f) camFwd = { camFwd.x / fwdLen, camFwd.y / fwdLen, camFwd.z / fwdLen };
		else camFwd = { 0.0f, 0.0f, 1.0f };

		bool sunActive = false;
		Vector3 lightDir = { 0.5f, -1.0f, 0.5f };
		if (lights_ && lights_->GetDirectionalLight().active != 0) {
			sunActive = true;
			lightDir = lights_->GetDirectionalLight().direction;
		} else {
			for (const GameObject& obj : gameObjects_) {
				if (obj.isActive && obj.hasLight && obj.lightEnabled && obj.lightType == GameObject::LightType::Directional) {
					sunActive = true;
					lightDir = obj.lightDirection;
					break;
				}
			}
		}
		Vector3 sunDir = { -lightDir.x, -lightDir.y, -lightDir.z };
		const float sunLen = std::sqrt(sunDir.x * sunDir.x + sunDir.y * sunDir.y + sunDir.z * sunDir.z);
		if (sunLen > 1e-6f) sunDir = { sunDir.x / sunLen, sunDir.y / sunLen, sunDir.z / sunLen };
		else sunDir = { 0.0f, 1.0f, 0.0f };

		const Matrix4x4& vp = camera.GetViewProjectionMatrix();
		Vector2 sunUv = { 0.5f, 0.5f };
		float sunVisible = 0.0f;
		if (sunActive) {
			float cx = 0.0f, cy = 0.0f, cw = 0.0f;
			if (perspective) {
				// Direction at infinity: (sunDir, 0) * VP
				cx = sunDir.x * vp.m[0][0] + sunDir.y * vp.m[1][0] + sunDir.z * vp.m[2][0];
				cy = sunDir.x * vp.m[0][1] + sunDir.y * vp.m[1][1] + sunDir.z * vp.m[2][1];
				cw = sunDir.x * vp.m[0][3] + sunDir.y * vp.m[1][3] + sunDir.z * vp.m[2][3];
			} else {
				const Vector3 p = { camera.translation.x + sunDir.x * 100.0f, camera.translation.y + sunDir.y * 100.0f, camera.translation.z + sunDir.z * 100.0f };
				cx = p.x * vp.m[0][0] + p.y * vp.m[1][0] + p.z * vp.m[2][0] + vp.m[3][0];
				cy = p.x * vp.m[0][1] + p.y * vp.m[1][1] + p.z * vp.m[2][1] + vp.m[3][1];
				cw = (sunDir.x * camFwd.x + sunDir.y * camFwd.y + sunDir.z * camFwd.z) > 0.0f ? 1.0f : -1.0f;
			}
			if (cw > 1e-5f) {
				sunUv.x = (cx / cw) * 0.5f + 0.5f;
				sunUv.y = 0.5f - (cy / cw) * 0.5f;
				if (sunUv.x >= 0.0f && sunUv.x <= 1.0f && sunUv.y >= 0.0f && sunUv.y <= 1.0f) {
					sunVisible = 1.0f;
				}
			}
		}
		const Matrix4x4& unjitteredVp = camera.GetUnjitteredViewProjectionMatrix();
		const Matrix4x4 invUnjitteredVp = Mathematics::Inverse(unjitteredVp);
		post.SetViewInfo(camera.translation, camFwd, invUnjitteredVp, sunDir, sunUv, sunVisible);
		post.SetTemporalMatrices(camera.GetPrevUnjitteredViewProjectionMatrix(), invUnjitteredVp);
	};
	// Halton(2, 3) 8-sample sub-pixel projection jitter + camera-cut TAA history reset (Ticket 25)
	const auto applyTaaJitter = [&](Camera& camera, PostProcess& post, const RenderTexture& target, uint32_t viewIdx, bool enableTaa) {
		if (!enableTaa || camera.orthographic || target.GetWidth() == 0 || target.GetHeight() == 0) {
			if (taaJitterApplied_[viewIdx]) {
				camera.jitterNdc = { 0.0f, 0.0f };
				camera.Update();
				taaJitterApplied_[viewIdx] = false;
			}
			hasLastTaaCam_[viewIdx] = false;
			return;
		}
		const Matrix4x4& v = camera.GetViewMatrix();
		Vector3 fwd{ v.m[0][2], v.m[1][2], v.m[2][2] };
		const float fLen = std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z);
		if (fLen > 1e-6f) fwd = { fwd.x / fLen, fwd.y / fLen, fwd.z / fLen };
		if (hasLastTaaCam_[viewIdx]) {
			const float dx = camera.translation.x - lastTaaCamPos_[viewIdx].x;
			const float dy = camera.translation.y - lastTaaCamPos_[viewIdx].y;
			const float dz = camera.translation.z - lastTaaCamPos_[viewIdx].z;
			const float distSq = dx * dx + dy * dy + dz * dz;
			const float dotFwd = fwd.x * lastTaaCamFwd_[viewIdx].x + fwd.y * lastTaaCamFwd_[viewIdx].y + fwd.z * lastTaaCamFwd_[viewIdx].z;
			if (distSq > 25.0f || dotFwd < 0.7f) {
				post.ResetTaaHistory();
				camera.ResetPreviousViewProjection();
				taaFrameIndex_[viewIdx] = 0;
			}
		}
		lastTaaCamPos_[viewIdx] = camera.translation;
		lastTaaCamFwd_[viewIdx] = fwd;
		hasLastTaaCam_[viewIdx] = true;

		const uint32_t sampleIdx = (taaFrameIndex_[viewIdx] % 8u) + 1u;
		const float jx = HaltonSequence(sampleIdx, 2u) - 0.5f;
		const float jy = HaltonSequence(sampleIdx, 3u) - 0.5f;
		camera.jitterNdc = {
			(2.0f * jx) / static_cast<float>(target.GetWidth()),
			(-2.0f * jy) / static_cast<float>(target.GetHeight())
		};
		camera.Update();
		taaJitterApplied_[viewIdx] = true;
		++taaFrameIndex_[viewIdx];
	};
	// Auto-focus: track the focusObject's view-space depth smoothly on real time
	if (postSettings_.enabled && postSettings_.dof && postSettings_.focusObject != 0 && gameCamera_) {
		if (const GameObject* focusTarget = FindGameObjectById(postSettings_.focusObject, false); focusTarget && focusTarget->isActive) {
			const Vector3 targetPos = { focusTarget->worldMatrix.m[3][0], focusTarget->worldMatrix.m[3][1], focusTarget->worldMatrix.m[3][2] };
			const Matrix4x4& v = gameCamera_->GetViewMatrix();
			const Vector3 camFwd = { v.m[0][2], v.m[1][2], v.m[2][2] };
			const Vector3 rel = { targetPos.x - gameCamera_->translation.x, targetPos.y - gameCamera_->translation.y, targetPos.z - gameCamera_->translation.z };
			const float viewDepth = rel.x * camFwd.x + rel.y * camFwd.y + rel.z * camFwd.z;
			if (viewDepth > 0.05f) {
				postSettings_.focusDistance = DofMath::SmoothFocusDistance(postSettings_.focusDistance, viewDepth, currentDeltaTime_, postSettings_.autoFocusSpeed);
			}
		}
	}
	const PostProcessSettings look = EffectivePostSettings();

	const auto commitViewMotion = [&](uint32_t viewIdx) {
		for (auto& obj : gameObjects_) {
			if (!obj.editObject3d) continue;
			// Same test as RenderScene3D: an object it skipped has no place in this frame, so it must not streak in from its old one
			if (obj.isActive && obj.hasMesh && obj.meshEnabled && !EffectLayerHidden(obj.id)) obj.editObject3d->CommitMotionForView(viewIdx);
			else obj.editObject3d->ResetMotionHistory();
		}
	};

	sceneViewRenderedThisFrame_ = false;
	GraphicPipeline* pipeline = RizeEngine::GetGraphicPipeline();
	const D3D12_GPU_DESCRIPTOR_HANDLE neutralViewTable = viewTextures_.GetNeutralTable();
#ifdef USE_IMGUI
	// A view hidden behind another tab costs a whole shadow + scene + post pass for nothing
	const bool renderSceneView = sceneViewShown_ || isRunningTests_;
	const bool renderGameView = gameViewShown_ || isRunningTests_;
	// 1. Render to EDIT VIEW (Scene Camera)
	const uint32_t sceneViewScope = Profiler::GetInstance()->BeginGpu(cmdList, "Scene View");
	if (renderSceneView) {
	sceneViewRenderedThisFrame_ = true;
	RIZE_PROFILE_CPU("Record Scene View");
	const SceneGbuffer::ViewMode activeViewMode = (sceneState_ == EditorSceneState::Edit) ? sceneViewMode_ : SceneGbuffer::ViewMode::Lit;
	editorCamera_.debugViewMode = static_cast<uint32_t>(activeViewMode);
	editorCamera_.aspectRatio = sceneViewAspect_;
	editorCamera_.Update();
	const bool sceneTaaActive = scenePostPreview_ && look.enabled && (look.EffectiveAntiAliasing() == AntiAliasingMode::TAA) && (activeViewMode == SceneGbuffer::ViewMode::Lit);
	applyTaaJitter(editorCamera_, scenePostProcess_, editSceneRT_, 0, sceneTaaActive);
	prepareView(editorCamera_, editSceneRT_);
	Object3d::StaticSetViewTextures(RenderCharacterDepthPrepass(cmdList, editorCamera_, editSceneRT_, 0, true));
	editSceneRT_.BeginRender();
	skybox_.Draw(cmdList, editorCamera_);
	editSceneRT_.BeginOpaqueMrt(cmdList);
	if (pipeline) pipeline->SetMrtActive(editSceneRT_.HasSceneGbuffer());
	RenderScene3D(cmdList, editorCamera_, true);
	DrawDecals(cmdList, editorCamera_, editSceneRT_, 0);
	commitViewMotion(0);
	if (showGrid_) {
		// Editor grid and gizmos must never jitter even when Scene View TAA preview is enabled
		const Vector2 savedSceneJitter = editorCamera_.jitterNdc;
		if (taaJitterApplied_[0]) {
			editorCamera_.jitterNdc = { 0.0f, 0.0f };
			editorCamera_.Update();
		}
		// Depth-tested ground grid: hidden behind scene geometry, unlike an ImGui overlay.
		// Lifted slightly above y = 0 so it does not z-fight with a ground plane at the origin.
		const Vector3 gridCenter = { editorCamera_.translation.x, 0.002f, editorCamera_.translation.z };
		PrimitiveDrawer::GetInstance()->DrawEditorGrid(gridCenter, 20,
			{ 0.60f, 0.60f, 0.64f, 0.55f },  // grid lines
			{ 0.85f, 0.25f, 0.25f, 0.85f },  // X axis (z = 0)
			{ 0.25f, 0.45f, 0.90f, 0.85f }); // Z axis (x = 0)
		PrimitiveDrawer::GetInstance()->Render(cmdList, editorCamera_);
		if (taaJitterApplied_[0]) {
			editorCamera_.jitterNdc = savedSceneJitter;
			editorCamera_.Update();
		}
	}
	DrawEffects(cmdList, editorCamera_, editSceneRT_);
	editSceneRT_.EndRender();
	editorCamera_.debugViewMode = 0;
	// The Scene view shows the scene itself, unless "Post FX" previews the game's look there (its own PostProcess)
	if (scenePostPreview_) {
		RIZE_PROFILE_GPU(cmdList, "Scene View Post");
		scenePostProcess_.SetHistoryEnabled(scenePostProcess_.AnyEffectReadsHistory());
		if (ID3D12Resource* hist = scenePostProcess_.GetHistoryResource()) {
			BindViewTextures(0, editSceneRT_, false, hist);
		}
		scenePostProcess_.SetViewTextures(lastViewTables_[0]);
		scenePostProcess_.SetDebugViewMode(activeViewMode);
		setPostCamera(scenePostProcess_, editorCamera_);
		const bool sceneProceduralSky = (skybox_.GetMode() == SkyboxMode::Procedural);
		if (sceneProceduralSky) skybox_.UpdateAerialPerspective(cmdList, editorCamera_);
		scenePostProcess_.SetAerialPerspective(skybox_.GetAerialPerspectiveSrv(), skybox_.GetAerialMaxDistance(), sceneProceduralSky);
		if (look.enabled && look.volumetricFog && lights_) {
			RIZE_PROFILE_GPU(cmdList, "Volumetric Fog");
			VolumetricFogSettings vf{};
			vf.density = look.volumetricDensity;
			vf.anisotropy = look.volumetricAnisotropy;
			vf.distance = look.volumetricDistance;
			vf.sunScattering = look.volumetricSunScattering;
			vf.localScattering = look.volumetricLocalScattering;
			vf.fogColor = look.fogColor;
			vf.fogHeight = look.fogHeight;
			vf.fogHeightFalloff = look.fogHeightFalloff;
			std::vector<FogVolumeGPU> volumes;
			CollectFogVolumes(volumes);
			const bool ok = volumetricFog_[0].Render(cmdList, editorCamera_, *lights_, shadowMap_, vf, volumes);
			scenePostProcess_.SetVolumetricFog(volumetricFog_[0].GetIntegratedSrv(), volumetricFog_[0].GetNearZ(), volumetricFog_[0].GetMaxDistance(), ok);
		} else {
			volumetricFog_[0].ResetHistory();
			scenePostProcess_.SetVolumetricFog({}, 0.1f, 60.0f, false);
		}
		const SceneSubsurfaceInfo sssInfo = ScanSceneSubsurface();
		scenePostProcess_.SetSubsurface(sssInfo.active, sssInfo.strength, sssInfo.color);
		scenePostProcess_.Prepare(cmdList, editSceneRT_, look, static_cast<float>(gameTime_), currentDeltaTime_);
		editViewRT_.BeginRender(false);
		scenePostProcess_.Composite(cmdList);
	} else {
		postProcess_.SetViewTextures(lastViewTables_[0]);
		if (activeViewMode != SceneGbuffer::ViewMode::Lit) setPostCamera(postProcess_, editorCamera_);
		editViewRT_.BeginRender(false);
		postProcess_.Resolve(cmdList, editSceneRT_, activeViewMode);
	}
	editViewRT_.EndRender();
	editorCamera_.CommitPreviousViewProjection();
	if (taaJitterApplied_[0]) {
		editorCamera_.jitterNdc = { 0.0f, 0.0f };
		editorCamera_.Update();
		taaJitterApplied_[0] = false;
	}
	}
	Profiler::GetInstance()->EndGpu(cmdList, sceneViewScope);

	// 2. Render to GAME VIEW (Player Game Camera)
	const uint32_t gameViewScope = Profiler::GetInstance()->BeginGpu(cmdList, "Game View");
	if (gameCamera_) {
		gameCamera_->debugViewMode = 0;
		gameCamera_->aspectRatio = gameViewAspect_;
		gameCamera_->Update(); // scripts and audio use its matrices even when the view is hidden
	}
	if (renderGameView) {
	RIZE_PROFILE_CPU("Record Game View");
	D3D12_GPU_DESCRIPTOR_HANDLE gameOpaqueViewTable = neutralViewTable;
	if (gameCamera_) {
		const bool gameTaaActive = look.enabled && (look.EffectiveAntiAliasing() == AntiAliasingMode::TAA);
		applyTaaJitter(*gameCamera_, postProcess_, gameSceneRT_, 1, gameTaaActive);
		prepareView(*gameCamera_, gameSceneRT_);
		setPostCamera(postProcess_, *gameCamera_);
		gameOpaqueViewTable = RenderCharacterDepthPrepass(cmdList, *gameCamera_, gameSceneRT_, 1, !sceneViewRenderedThisFrame_);
	} else {
		viewHasCharacterDepth_[1] = false;
	}
	Object3d::StaticSetViewTextures(gameOpaqueViewTable);
	gameSceneRT_.BeginRender();
	if (gameCamera_) {
		skybox_.Draw(cmdList, *gameCamera_);
		gameSceneRT_.BeginOpaqueMrt(cmdList);
		if (pipeline) pipeline->SetMrtActive(gameSceneRT_.HasSceneGbuffer());
		RenderScene3D(cmdList, *gameCamera_, false);
		DrawDecals(cmdList, *gameCamera_, gameSceneRT_, 1);
		commitViewMotion(1);
		DrawEffects(cmdList, *gameCamera_, gameSceneRT_);
	} else {
		lastViewTables_[1] = neutralViewTable;
	}
	gameSceneRT_.EndRender();
	{
		RIZE_PROFILE_CPU("Post Process");
		RIZE_PROFILE_GPU(cmdList, "Post Process");
		postProcess_.SetHistoryEnabled(postProcess_.AnyEffectReadsHistory());
		if (ID3D12Resource* hist = postProcess_.GetHistoryResource()) {
			BindViewTextures(1, gameSceneRT_, false, hist);
		}
		postProcess_.SetViewTextures(lastViewTables_[1]);
		postProcess_.SetDebugViewMode(SceneGbuffer::ViewMode::Lit);
		const bool gameProceduralSky = (skybox_.GetMode() == SkyboxMode::Procedural) && (gameCamera_ != nullptr);
		if (gameProceduralSky) skybox_.UpdateAerialPerspective(cmdList, *gameCamera_);
		postProcess_.SetAerialPerspective(skybox_.GetAerialPerspectiveSrv(), skybox_.GetAerialMaxDistance(), gameProceduralSky);
		if (look.enabled && look.volumetricFog && gameCamera_ && lights_) {
			RIZE_PROFILE_GPU(cmdList, "Volumetric Fog");
			VolumetricFogSettings vf{};
			vf.density = look.volumetricDensity;
			vf.anisotropy = look.volumetricAnisotropy;
			vf.distance = look.volumetricDistance;
			vf.sunScattering = look.volumetricSunScattering;
			vf.localScattering = look.volumetricLocalScattering;
			vf.fogColor = look.fogColor;
			vf.fogHeight = look.fogHeight;
			vf.fogHeightFalloff = look.fogHeightFalloff;
			std::vector<FogVolumeGPU> volumes;
			CollectFogVolumes(volumes);
			const bool ok = volumetricFog_[1].Render(cmdList, *gameCamera_, *lights_, shadowMap_, vf, volumes);
			postProcess_.SetVolumetricFog(volumetricFog_[1].GetIntegratedSrv(), volumetricFog_[1].GetNearZ(), volumetricFog_[1].GetMaxDistance(), ok);
		} else {
			volumetricFog_[1].ResetHistory();
			postProcess_.SetVolumetricFog({}, 0.1f, 60.0f, false);
		}
		const SceneSubsurfaceInfo sssInfo = ScanSceneSubsurface();
		postProcess_.SetSubsurface(sssInfo.active, sssInfo.strength, sssInfo.color);
		postProcess_.Prepare(cmdList, gameSceneRT_, look, static_cast<float>(gameTime_), currentDeltaTime_);
		gameViewRT_.BeginRender(false);
		postProcess_.Composite(cmdList);
	}
	// Game UI stays sharp on top of the post-processed view: the scene's canvases (Edit and Play), then the
	// immediate UI from scripts (Play only). Laid out for the size the Game view image is shown at.
	if (gameViewRect_[2] > 0.0f && gameViewRect_[3] > 0.0f) {
		DrawGameUI(gameViewRect_[2], gameViewRect_[3]);
	} else {
		DrawGameUI(static_cast<float>(gameViewRT_.GetWidth()), static_cast<float>(gameViewRT_.GetHeight()));
	}
	UIRenderer::GetInstance()->Render(cmdList, sceneState_ != EditorSceneState::Edit || IsStandaloneMode());
	gameViewRT_.EndRender();
	if (gameCamera_) {
		gameCamera_->CommitPreviousViewProjection();
		if (taaJitterApplied_[1]) {
			gameCamera_->jitterNdc = { 0.0f, 0.0f };
			gameCamera_->Update();
			taaJitterApplied_[1] = false;
		}
	}
	}
	Profiler::GetInstance()->EndGpu(cmdList, gameViewScope);

	// 3. Render 3D Asset Preview (if a 3D model is currently selected in the Asset Browser)
	if (previewModel_ && previewObject3d_ && modelPreviewRT_.IsInitialized() && !IsStandaloneMode()) {
		RIZE_PROFILE_GPU(cmdList, "Asset Preview");
		if (pipeline) pipeline->SetMrtActive(false);
		Object3d::StaticSetViewTextures(neutralViewTable);
		previewSceneRT_.BeginRender();
		TextureManager::GetInstance()->SetDescriptorHeaps(cmdList);
		previewCamera_.Update();

		if (previewLights_) {
			previewLights_->SetCameraPosition(previewCamera_.translation);
			previewLights_->SetView(previewCamera_, previewSceneRT_.GetWidth(), previewSceneRT_.GetHeight());
			Object3d::StaticSetLightGroup(previewLights_.get());
		}

		previewObject3d_->worldTransform.scale = { previewModelScale_, previewModelScale_, previewModelScale_ };
		previewObject3d_->worldTransform.rotation = { 0.0f, previewRotationY_, 0.0f };
		previewObject3d_->worldTransform.rotationQuat = Quaternion::FromEuler(previewObject3d_->worldTransform.rotation);

		// Center the scaled model around the origin regardless of its Y rotation angle
		const float cx = previewModelOffset_.x * previewModelScale_;
		const float cy = previewModelOffset_.y * previewModelScale_;
		const float cz = previewModelOffset_.z * previewModelScale_;
		const float cosY = std::cos(previewRotationY_);
		const float sinY = std::sin(previewRotationY_);
		const float rx = cx * cosY + cz * sinY;
		const float ry = cy;
		const float rz = -cx * sinY + cz * cosY;
		previewObject3d_->worldTransform.translation = { -rx, -ry, -rz };

		previewObject3d_->SetCamera(&previewCamera_);
		previewObject3d_->Update(currentDeltaTime_);
		previewObject3d_->Draw(cmdList);

		if (lights_) {
			Object3d::StaticSetLightGroup(lights_);
		}
		previewSceneRT_.EndRender();
		modelPreviewRT_.BeginRender(false);
		postProcess_.SetViewTextures(neutralViewTable);
		postProcess_.Resolve(cmdList, previewSceneRT_);
		modelPreviewRT_.EndRender();
	}

	// 3b. The Material Graph's preview (the same target as the model preview, which wins when both are open)
	if (MaterialPreviewActive() || EffectPanelPreviewActive()) {
		RIZE_PROFILE_GPU(cmdList, "Graph / Effect Preview");
		if (pipeline) pipeline->SetMrtActive(false);
		Object3d::StaticSetViewTextures(neutralViewTable);
		postProcess_.SetViewTextures(neutralViewTable);
		RenderPreviewPanel(cmdList);
	}

	// 4. Restore to swapchain backbuffer for ImGui UI drawing
	dxCommon_->BindMainRenderTarget();
#else
	// Release build without ImGui: same scene -> post-process -> UI path as the editor's Game view, at the window's size
	if (dxCommon_->GetClientWidth() != gameSceneRT_.GetWidth() || dxCommon_->GetClientHeight() != gameSceneRT_.GetHeight()) {
		dxCommon_->SignalAndWaitFence(); // the scene descriptors are rewritten in place
		InitializeGameSceneTarget(dxCommon_->GetClientWidth(), dxCommon_->GetClientHeight());
	}
	// Release creates scene G-buffer targets only when an active feature or screen graph reads them
	const bool wantGbuffer = NeedsReleaseSceneGbuffer();
	if (wantGbuffer && !gameSceneRT_.HasSceneGbuffer()) {
		gameSceneRT_.EnableSceneGbuffer(DirectXCommon::kSceneGbufferRtvBaseIndex + 3, DirectXCommon::kSceneGbufferRtvBaseIndex + 4, DirectXCommon::kSceneGbufferRtvBaseIndex + 5);
	} else if (!wantGbuffer && gameSceneRT_.HasSceneGbuffer()) {
		gameSceneRT_.DisableSceneGbuffer();
	}
	D3D12_GPU_DESCRIPTOR_HANDLE releaseOpaqueViewTable = neutralViewTable;
	if (gameCamera_) {
		// The game's window decides its shape (any resolution, windowed or full screen)
		gameCamera_->debugViewMode = 0;
		gameCamera_->aspectRatio = ViewAspect(static_cast<float>(dxCommon_->GetClientWidth()), static_cast<float>(dxCommon_->GetClientHeight()), gameCamera_->aspectRatio);
		gameCamera_->Update();
		const bool gameTaaActive = look.enabled && (look.EffectiveAntiAliasing() == AntiAliasingMode::TAA);
		applyTaaJitter(*gameCamera_, postProcess_, gameSceneRT_, 1, gameTaaActive);
		prepareView(*gameCamera_, gameSceneRT_);
		setPostCamera(postProcess_, *gameCamera_);
		releaseOpaqueViewTable = RenderCharacterDepthPrepass(cmdList, *gameCamera_, gameSceneRT_, 1, true);
	} else {
		viewHasCharacterDepth_[1] = false;
	}
	Object3d::StaticSetViewTextures(releaseOpaqueViewTable);
	RIZE_PROFILE_GPU(cmdList, "Game View");
	gameSceneRT_.BeginRender();
	if (gameCamera_) {
		skybox_.Draw(cmdList, *gameCamera_);
		gameSceneRT_.BeginOpaqueMrt(cmdList);
		if (pipeline) pipeline->SetMrtActive(gameSceneRT_.HasSceneGbuffer());
		RenderScene3D(cmdList, *gameCamera_, true);
		DrawDecals(cmdList, *gameCamera_, gameSceneRT_, 1);
		commitViewMotion(1);
		DrawEffects(cmdList, *gameCamera_, gameSceneRT_);
	} else {
		lastViewTables_[1] = neutralViewTable;
	}
	gameSceneRT_.EndRender();
	{
		RIZE_PROFILE_CPU("Post Process");
		postProcess_.SetHistoryEnabled(postProcess_.AnyEffectReadsHistory());
		if (ID3D12Resource* hist = postProcess_.GetHistoryResource()) {
			BindViewTextures(1, gameSceneRT_, false, hist);
		}
		postProcess_.SetViewTextures(lastViewTables_[1]);
		postProcess_.SetDebugViewMode(SceneGbuffer::ViewMode::Lit);
		const bool gameProceduralSky = (skybox_.GetMode() == SkyboxMode::Procedural) && (gameCamera_ != nullptr);
		if (gameProceduralSky) skybox_.UpdateAerialPerspective(cmdList, *gameCamera_);
		postProcess_.SetAerialPerspective(skybox_.GetAerialPerspectiveSrv(), skybox_.GetAerialMaxDistance(), gameProceduralSky);
		if (look.enabled && look.volumetricFog && gameCamera_ && lights_) {
			RIZE_PROFILE_GPU(cmdList, "Volumetric Fog");
			VolumetricFogSettings vf{};
			vf.density = look.volumetricDensity;
			vf.anisotropy = look.volumetricAnisotropy;
			vf.distance = look.volumetricDistance;
			vf.sunScattering = look.volumetricSunScattering;
			vf.localScattering = look.volumetricLocalScattering;
			vf.fogColor = look.fogColor;
			vf.fogHeight = look.fogHeight;
			vf.fogHeightFalloff = look.fogHeightFalloff;
			std::vector<FogVolumeGPU> volumes;
			CollectFogVolumes(volumes);
			const bool ok = volumetricFog_[1].Render(cmdList, *gameCamera_, *lights_, shadowMap_, vf, volumes);
			postProcess_.SetVolumetricFog(volumetricFog_[1].GetIntegratedSrv(), volumetricFog_[1].GetNearZ(), volumetricFog_[1].GetMaxDistance(), ok);
		} else {
			volumetricFog_[1].ResetHistory();
			postProcess_.SetVolumetricFog({}, 0.1f, 60.0f, false);
		}
		const SceneSubsurfaceInfo sssInfo = ScanSceneSubsurface();
		postProcess_.SetSubsurface(sssInfo.active, sssInfo.strength, sssInfo.color);
		postProcess_.Prepare(cmdList, gameSceneRT_, look, static_cast<float>(gameTime_), currentDeltaTime_);
		dxCommon_->BindMainRenderTarget();
		postProcess_.Composite(cmdList);
	}
	DrawGameUI(static_cast<float>(dxCommon_->GetClientWidth()), static_cast<float>(dxCommon_->GetClientHeight()));
	UIRenderer::GetInstance()->Render(cmdList);
	if (gameCamera_) {
		gameCamera_->CommitPreviousViewProjection();
		if (taaJitterApplied_[1]) {
			gameCamera_->jitterNdc = { 0.0f, 0.0f };
			gameCamera_->Update();
			taaJitterApplied_[1] = false;
		}
	}
#endif
}

void EditorSuite::CaptureScreen()
{
	postProcess_.RequestCapture();
#ifdef USE_IMGUI
	scenePostProcess_.RequestCapture();
#endif
}

void EditorSuite::ReleaseCapturedScreen()
{
	postProcess_.ReleaseCapture();
#ifdef USE_IMGUI
	scenePostProcess_.ReleaseCapture();
#endif
}

bool EditorSuite::IsScreenCaptured() const
{
	return postProcess_.IsCaptured();
}

void EditorSuite::ResetExposure()
{
	postProcess_.ResetExposure();
	postProcess_.ResetTaaHistory();
#ifdef USE_IMGUI
	scenePostProcess_.ResetExposure();
	scenePostProcess_.ResetTaaHistory();
#endif
	ResetVolumetricFogHistory();
	taaFrameIndex_[0] = taaFrameIndex_[1] = 0;
	hasLastTaaCam_[0] = hasLastTaaCam_[1] = false;
	editorCamera_.ResetPreviousViewProjection();
	if (gameCamera_) gameCamera_->ResetPreviousViewProjection();
	for (auto& obj : gameObjects_) {
		if (obj.editObject3d) obj.editObject3d->ResetMotionHistory();
	}
}

void EditorSuite::ResetVolumetricFogHistory()
{
	volumetricFog_[0].ResetHistory();
	volumetricFog_[1].ResetHistory();
}

void EditorSuite::CollectFogVolumes(std::vector<FogVolumeGPU>& out) const
{
	out.clear();
	for (const GameObject& obj : gameObjects_) {
		if (!obj.isActive || obj.components.Empty()) continue;
		const auto* fv = obj.components.Get<FogVolumeComponent>(kFogVolumeComponent);
		if (!fv || fv->density <= 1e-5f) continue;
		if (out.size() >= VolumetricFog::kMaxVolumes) break;
		FogVolumeGPU gpu{};
		gpu.invWorld = Mathematics::Inverse(obj.worldMatrix);
		gpu.color = fv->color;
		gpu.density = (std::max)(fv->density, 0.0f);
		gpu.edgeFade = std::clamp(fv->edgeFade, 0.0f, 0.5f);
		out.push_back(gpu);
	}
}

void EditorSuite::SetTimeOfDay(float hours)
{
	skybox_.GetProcedural().timeOfDay = ProceduralSkyMath::WrapTimeOfDay(hours);
	SyncSunToTimeOfDay();
}

void EditorSuite::SyncSunToTimeOfDay()
{
	if (skybox_.GetMode() != SkyboxMode::Procedural) return;
	const ProceduralSkySettings& p = skybox_.GetProcedural();
	if (p.sunFollowsTime) {
		const Vector3 sunDir = ProceduralSkyMath::ComputeSunDirection(p.timeOfDay, p.latitude);
		const Vector3 lightDir = { -sunDir.x, -sunDir.y, -sunDir.z };
		const Vector3 euler = ProceduralSkyMath::DirectionToEuler(lightDir);
		const Quaternion rotQ = Quaternion::FromEuler(euler);
		for (GameObject& obj : gameObjects_) {
			if (!obj.isActive || !obj.hasLight || !obj.lightEnabled || obj.lightType != GameObject::LightType::Directional) continue;
			obj.rotation = euler;
			obj.rotationQuat = rotQ;
			obj.lightDirection = lightDir;
			break;
		}
		if (lights_ && lights_->GetDirectionalLight().active != 0) {
			lights_->GetDirectionalLight().direction = lightDir;
			lights_->Update();
		}
		skybox_.SetSunDirection(sunDir);
	} else {
		Vector3 lightDir = { 0.5f, -1.0f, 0.5f };
		if (lights_ && lights_->GetDirectionalLight().active != 0) {
			lightDir = lights_->GetDirectionalLight().direction;
		} else {
			for (const GameObject& obj : gameObjects_) {
				if (obj.isActive && obj.hasLight && obj.lightEnabled && obj.lightType == GameObject::LightType::Directional) {
					lightDir = obj.lightDirection;
					break;
				}
			}
		}
		skybox_.SetSunDirection({ -lightDir.x, -lightDir.y, -lightDir.z });
	}
}

float EditorSuite::GetCurrentExposure() const
{
	return postSettings_.autoExposure ? postProcess_.GetCurrentExposure() : postSettings_.exposure;
}

EditorSuite::SceneSubsurfaceInfo EditorSuite::ScanSceneSubsurface() const
{
	SceneSubsurfaceInfo info{};
	float weightSum = 0.0f;
	Vector3 weightedColor{ 0.0f, 0.0f, 0.0f };
	const auto& meshCache = graphCaches_[static_cast<size_t>(GraphKind::Mesh)];
	for (const GameObject& obj : gameObjects_) {
		if (!obj.isActive || !obj.hasMesh || !obj.meshEnabled) continue;
		if (obj.components.Empty()) continue;
		float strength = 0.0f;
		Vector3 color{ 1.0f, 0.35f, 0.2f };
		if (const auto* meshMat = obj.components.Get<MeshMaterialComponent>(kMeshMaterialComponent); meshMat && meshMat->graph[0] != '\0') {
			const auto it = meshCache.find(meshMat->graph);
			if (it != meshCache.end() && it->second.ok) {
				if (it->second.usesSubsurface) {
					strength = 1.0f;
					color = it->second.subsurfaceColor;
				}
			}
		} else if (const auto* st = obj.components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent)) {
			strength = std::clamp(st->subsurface, 0.0f, 1.0f);
			color = st->subsurfaceColor;
		} else if (const auto* pbr = obj.components.Get<PbrMaterialComponent>(kPbrMaterialComponent)) {
			strength = std::clamp(pbr->subsurface, 0.0f, 1.0f);
			color = pbr->subsurfaceColor;
		}
		if (strength > 0.001f) {
			info.active = true;
			info.strength = (std::max)(info.strength, strength);
			weightedColor.x += color.x * strength;
			weightedColor.y += color.y * strength;
			weightedColor.z += color.z * strength;
			weightSum += strength;
		}
	}
	if (weightSum > 1e-5f) {
		info.color = { weightedColor.x / weightSum, weightedColor.y / weightSum, weightedColor.z / weightSum };
	}
	return info;
}

bool EditorSuite::NeedsReleaseSceneGbuffer() const
{
	// Enabled in Release when any active screen graph reads Scene Normal / Material Flags,
	// when ambient-only SSAO / SSR / SSS reads scene normals & ambient, or when lit/angle-faded decals exist.
	if (postProcess_.AnyEffectReadsNormals()
		|| (postSettings_.enabled && postSettings_.ssao && postSettings_.aoOnlyAmbient)
		|| (postSettings_.enabled && postSettings_.ssr)
		|| (postSettings_.enabled && (postSettings_.EffectiveAntiAliasing() == AntiAliasingMode::TAA || postSettings_.motionBlur))
		|| ScanSceneSubsurface().active) {
		return true;
	}
	for (const GameObject& obj : gameObjects_) {
		if (obj.isActive && obj.components.Has(kDecalComponent)) return true;
	}
	return false;
}

D3D12_GPU_DESCRIPTOR_HANDLE EditorSuite::RenderCharacterDepthPrepass(
	ID3D12GraphicsCommandList* cmdList, const Camera& camera, RenderTexture& target, uint32_t viewIndex, bool evaluateBones)
{
	const D3D12_GPU_DESCRIPTOR_HANDLE neutral = viewTextures_.GetNeutralTable();
	if (viewIndex < 2) viewHasCharacterDepth_[viewIndex] = false;
	if (!cmdList || !dxCommon_ || dxCommon_->IsDeviceLost() || !shadowMap_.GetDepthPrepassPipelineState()) return neutral;

	bool anyReceiver = false;
	struct DepthCaster {
		GameObject* obj = nullptr;
		Model* model = nullptr;
	};
	std::vector<DepthCaster> casters;
	const Frustum frustum = Frustum::ExtractFromViewProjection(camera.GetViewProjectionMatrix());
	for (auto& obj : gameObjects_) {
		if (!obj.isActive || !obj.hasMesh || !obj.meshEnabled || EffectLayerHidden(obj.id)) continue;
		const auto* st = obj.components.Empty() ? nullptr : obj.components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
		if (!st) continue;
		if (st->contactShadow) anyReceiver = true;
		if (!st->contactShadowCaster) continue;
		Model* model = ResolveMeshModel(obj);
		if (!model) continue;
		if (enableFrustumCulling_ && !frustum.IsAABBVisible(CullingBounds(obj, *model, obj.worldMatrix, model->GetAnimationCount() > 0))) {
			continue;
		}
		casters.push_back({ &obj, model });
	}
	if (!anyReceiver || casters.empty()) return neutral;

	const uint32_t dsvIndex = DirectXCommon::kCharacterDepthDsvBaseIndex + viewIndex;
	if (!target.BeginCharacterDepthPass(cmdList, dsvIndex)) return neutral;

	{
		RIZE_PROFILE_GPU(cmdList, "Character Depth");
		cmdList->SetGraphicsRootSignature(shadowMap_.GetRootSignature());
		cmdList->SetPipelineState(shadowMap_.GetDepthPrepassPipelineState());

		const Matrix4x4& viewProj = camera.GetViewProjectionMatrix();
		std::unordered_map<Model*, std::vector<Matrix4x4>> instances;
		WorldTransform depthTransform;
		depthTransform.Initialize();

		for (const DepthCaster& caster : casters) {
			if (enableInstancing_ && !caster.model->HasBones()) {
				instances[caster.model].push_back(Mathematics::Multiply(caster.obj->worldMatrix, viewProj));
				continue;
			}
			GameObject& obj = *caster.obj;
			Vector3 wPos{};
			Quaternion wRot = Quaternion::Identity();
			Vector3 wScale{};
			GetWorldTRS(obj, wPos, wRot, wScale);
			depthTransform.translation = wPos;
			depthTransform.rotation = (obj.parentId == -1) ? obj.rotation : wRot.ToEuler();
			depthTransform.scale = wScale;
			depthTransform.rotationQuat = wRot;
			depthTransform.UpdateMatrix(viewProj);

			const D3D12_GPU_VIRTUAL_ADDRESS transformAddr = depthTransform.Upload();
			if (transformAddr == 0) continue;
			cmdList->SetGraphicsRootConstantBufferView(1, transformAddr);

			D3D12_GPU_VIRTUAL_ADDRESS boneAddr = 0;
			if (caster.model->HasBones()) {
				const bool fresh = !obj.editObject3d || obj.editObject3d->GetModel() != caster.model;
				Object3d* obj3d = EnsureEditObject3d(obj);
				if (obj3d && (evaluateBones || fresh)) {
					obj3d->SetCamera(const_cast<Camera*>(&camera));
					obj3d->Update(0.0f);
				}
				boneAddr = obj3d ? obj3d->UploadBonePalette() : Object3d::UploadIdentityBonePalette();
			} else {
				boneAddr = Object3d::UploadIdentityBonePalette();
			}
			if (boneAddr == 0) continue;
			cmdList->SetGraphicsRootConstantBufferView(4, boneAddr);
			cmdList->SetGraphicsRootConstantBufferView(20, boneAddr);
			caster.model->DrawGeometry(cmdList);
		}

		if (!instances.empty()) {
			cmdList->SetPipelineState(shadowMap_.GetDepthPrepassInstancedPipelineState());
			for (const auto& [model, matrices] : instances) {
				if (matrices.empty()) continue;
				const D3D12_GPU_VIRTUAL_ADDRESS address = dxCommon_->UploadData(matrices.data(), matrices.size() * sizeof(Matrix4x4));
				if (address == 0) continue;
				cmdList->SetGraphicsRootShaderResourceView(14, address);
				model->DrawGeometry(cmdList, static_cast<UINT>(matrices.size()));
			}
		}
	}

	target.EndCharacterDepthPass(cmdList);
	if (viewIndex < 2) viewHasCharacterDepth_[viewIndex] = true;

	ViewTextures::Bindings opaqueBindings{};
	if (ID3D12Resource* charDepth = target.GetCharacterDepthResource()) {
		opaqueBindings.Set(SceneGbuffer::ViewTextureSlot::CharacterDepth, charDepth, DXGI_FORMAT_R32_FLOAT);
	}
	return viewTextures_.Bind(ViewTextures::kOpaqueViewBase + viewIndex, opaqueBindings);
}

D3D12_GPU_DESCRIPTOR_HANDLE EditorSuite::BindViewTextures(uint32_t viewIndex, const RenderTexture& target, bool includeOpaqueCopy, ID3D12Resource* historyRes)
{
	ViewTextures::Bindings bindings{};
	if (target.HasSceneGbuffer()) {
		bindings.Set(SceneGbuffer::ViewTextureSlot::SceneNormals, target.GetNormalResource(), SceneGbuffer::kNormalFormat);
		bindings.Set(SceneGbuffer::ViewTextureSlot::SceneAmbient, target.GetAmbientResource(), SceneGbuffer::kAmbientFormat);
		bindings.Set(SceneGbuffer::ViewTextureSlot::MotionVectors, target.GetMotionResource(), SceneGbuffer::kMotionFormat);
	}
	if (includeOpaqueCopy) {
		if (ID3D12Resource* opaqueColor = target.GetOpaqueColorCopyResource()) {
			bindings.Set(SceneGbuffer::ViewTextureSlot::OpaqueColor, opaqueColor, DirectXCommon::kSceneColorFormat);
		}
		if (ID3D12Resource* opaqueDepth = target.GetOpaqueDepthCopyResource()) {
			bindings.Set(SceneGbuffer::ViewTextureSlot::OpaqueDepth, opaqueDepth, DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
		}
	}
	if (viewIndex < 2 && viewHasCharacterDepth_[viewIndex]) {
		if (ID3D12Resource* charDepth = target.GetCharacterDepthResource()) {
			bindings.Set(SceneGbuffer::ViewTextureSlot::CharacterDepth, charDepth, DXGI_FORMAT_R32_FLOAT);
		}
	}
	if (historyRes) {
		bindings.Set(SceneGbuffer::ViewTextureSlot::HistoryColor, historyRes, DirectXCommon::kSceneColorFormat);
	}
	const D3D12_GPU_DESCRIPTOR_HANDLE handle = viewTextures_.Bind(viewIndex, bindings);
	if (viewIndex < ViewTextures::kMaxViews) lastViewTables_[viewIndex] = handle;
	return handle;
}

void EditorSuite::InitializeGameSceneTarget(uint32_t width, uint32_t height)
{
	if (gameDepthSrvIndex_ == DirectXCommon::kInvalidSrvIndex) {
		gameSceneSrvIndex_ = dxCommon_->AllocateSrvIndex();
		gameDepthSrvIndex_ = dxCommon_->AllocateSrvIndex();
	}
	const float clearColor[4] = { 0.08f, 0.18f, 0.35f, 1.0f };
	gameSceneRT_.Initialize(dxCommon_, width, height, DirectXCommon::kSceneRtvBaseIndex + 1, DirectXCommon::kSceneDsvBaseIndex + 1,
		gameSceneSrvIndex_, clearColor, true, gameDepthSrvIndex_);
#ifdef USE_IMGUI
	gameSceneRT_.EnableSceneGbuffer(DirectXCommon::kSceneGbufferRtvBaseIndex + 3, DirectXCommon::kSceneGbufferRtvBaseIndex + 4, DirectXCommon::kSceneGbufferRtvBaseIndex + 5);
#else
	if (NeedsReleaseSceneGbuffer()) {
		gameSceneRT_.EnableSceneGbuffer(DirectXCommon::kSceneGbufferRtvBaseIndex + 3, DirectXCommon::kSceneGbufferRtvBaseIndex + 4, DirectXCommon::kSceneGbufferRtvBaseIndex + 5);
	}
#endif
}

