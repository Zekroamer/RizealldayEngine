#include "EditorSuiteInternal.h"
#include "base/GraphicPipeline.h"
#include "3d/CircleShadow.h"
#include "render/DecalRenderer.h"

// Shader hot reload (editor builds): save any .hlsl or .hlsli under RizealldayEngine/shaders and every
// pipeline owner that uses or #includes it reloads atomically within half a second.
#ifdef USE_IMGUI

namespace fs = std::filesystem;

namespace {
	/// Where shaders are edited: RizealldayEngine/shaders in the source tree (the run folder's shaders/ is a build copy), else ./shaders
	fs::path DefaultShaderSourceDir()
	{
		std::error_code ec;
		const fs::path source = ScriptModule::ResolveWorkspaceRoot() / "RizealldayEngine" / "shaders";
		return fs::is_directory(source, ec) ? source : fs::path("shaders");
	}
}

void EditorSuite::EnsureShaderOwnersRegistered()
{
	if (!shaderRegistry_.Empty()) return;

	auto deferAll = [this](std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired) {
		for (auto& pso : retired) {
			if (pso && dxCommon_) dxCommon_->DeferRelease(pso);
		}
	};

	shaderRegistry_.Register({
		"Object3d",
		{ "Object3d.VS.hlsl", "Object3d.PS.hlsl", "Object3d.GS.hlsl", "Object3d.Explode.GS.hlsl",
		  "Object3d.Outline.VS.hlsl", "Object3d.Outline.PS.hlsl", "Object3d.Instanced.VS.hlsl", "GraphCommon.hlsli" },
		[this, deferAll](const fs::path& dir, std::string* error) {
			GraphicPipeline* pipeline = RizeEngine::GetGraphicPipeline();
			if (!pipeline) return false;
			std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
			if (!pipeline->Reload(&dxc_, dir.wstring(), retired, error)) return false;
			deferAll(retired);
			graphCaches_[static_cast<size_t>(GraphKind::Mesh)].clear();
			return true;
		}
	});

	shaderRegistry_.Register({
		"ShadowMap",
		{ "Shadow.VS.hlsl", "Shadow.Instanced.VS.hlsl" },
		[this, deferAll](const fs::path& dir, std::string* error) {
			std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
			if (!shadowMap_.Reload(&dxc_, dir.wstring(), retired, error)) return false;
			deferAll(retired);
			return true;
		}
	});

	shaderRegistry_.Register({
		"Skybox",
		{ "Skybox.VS.hlsl", "Skybox.PS.hlsl",
		  "Sky.Transmittance.CS.hlsl", "Sky.MultiScatter.CS.hlsl",
		  "Sky.View.CS.hlsl", "Sky.AerialPerspective.CS.hlsl" },
		[this, deferAll](const fs::path& dir, std::string* error) {
			std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
			if (!skybox_.Reload(&dxc_, dir.wstring(), retired, error)) return false;
			deferAll(retired);
			environmentProbe_.Invalidate();
			return true;
		}
	});

	shaderRegistry_.Register({
		"PostProcess",
		{ "Post.VS.hlsl", "Post.Composite.PS.hlsl", "Post.Fxaa.PS.hlsl", "Post.BloomDown.PS.hlsl",
		  "Post.BloomUp.PS.hlsl", "Post.Ssao.PS.hlsl", "Post.SsaoBlur.PS.hlsl",
		  "Post.DofDown.PS.hlsl", "Post.DofGather.PS.hlsl", "Post.DofComposite.PS.hlsl",
		  "Post.Ssr.PS.hlsl", "Post.SsrComposite.PS.hlsl", "Post.Sss.PS.hlsl",
		  "Post.Taa.PS.hlsl", "Post.MotionBlur.PS.hlsl",
		  "Post.AutoExposureHistogram.CS.hlsl", "Post.AutoExposureAdapt.CS.hlsl",
		  "ScreenEffect.RadialBlur.PS.hlsl", "ScreenEffect.Slash.PS.hlsl", "ScreenGraph.hlsli" },
		[this, deferAll](const fs::path& dir, std::string* error) {
			std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
			if (!postProcess_.Reload(&dxc_, dir.wstring(), retired, error)) return false;
			if (!scenePostProcess_.Reload(&dxc_, dir.wstring(), retired, error)) {
				deferAll(retired);
				return false;
			}
			deferAll(retired);
			graphCaches_[static_cast<size_t>(GraphKind::Screen)].clear();
			ApplySceneScreenEffects();
			return true;
		}
	});

	shaderRegistry_.Register({
		"VolumetricFog",
		{ "VolumetricFog.Inject.CS.hlsl", "VolumetricFog.Integrate.CS.hlsl" },
		[this, deferAll](const fs::path& dir, std::string* error) {
			std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
			if (!volumetricFog_[0].Reload(&dxc_, dir.wstring(), retired, error)) return false;
			if (!volumetricFog_[1].Reload(&dxc_, dir.wstring(), retired, error)) {
				deferAll(retired);
				return false;
			}
			deferAll(retired);
			return true;
		}
	});

	shaderRegistry_.Register({
		"GpuParticles",
		{ "GpuParticle.CS.hlsl", "GpuParticleAlive.CS.hlsl", "GpuParticle.VS.hlsl", "GpuParticle.PS.hlsl",
		  "GpuParticleGraph.VS.hlsl", "GpuParticleMesh.VS.hlsl", "GpuParticleGraphMesh.VS.hlsl",
		  "GpuParticleMesh.PS.hlsl", "GraphCommon.hlsli" },
		[this, deferAll](const fs::path& dir, std::string* error) {
			std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
			if (!GpuParticles::GetInstance()->Reload(&dxc_, dir.wstring(), retired, error)) return false;
			deferAll(retired);
			graphCaches_[static_cast<size_t>(GraphKind::Material)].clear();
			graphCaches_[static_cast<size_t>(GraphKind::Particle)].clear();
			return true;
		}
	});

	shaderRegistry_.Register({
		"TrailRenderer",
		{ "Trail.VS.hlsl", "Trail.PS.hlsl", "GraphCommon.hlsli" },
		[this, deferAll](const fs::path& dir, std::string* error) {
			std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
			if (!TrailRenderer::GetInstance()->Reload(&dxc_, dir.wstring(), retired, error)) return false;
			deferAll(retired);
			graphCaches_[static_cast<size_t>(GraphKind::Material)].clear();
			return true;
		}
	});

	shaderRegistry_.Register({
		"DecalRenderer",
		{ "Decal.VS.hlsl", "Decal.PS.hlsl" },
		[this, deferAll](const fs::path& dir, std::string* error) {
			std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
			if (!DecalRenderer::GetInstance()->Reload(&dxc_, dir.wstring(), retired, error)) return false;
			deferAll(retired);
			return true;
		}
	});

	shaderRegistry_.Register({
		"UIRenderer",
		{ "UI.VS.hlsl", "UI.PS.hlsl" },
		[this, deferAll](const fs::path& dir, std::string* error) {
			std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
			if (!UIRenderer::GetInstance()->Reload(&dxc_, dir.wstring(), retired, error)) return false;
			deferAll(retired);
			return true;
		}
	});

	shaderRegistry_.Register({
		"PrimitiveDrawer",
		{ "Line.VS.hlsl", "Line.PS.hlsl" },
		[this, deferAll](const fs::path& dir, std::string* error) {
			std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
			if (!PrimitiveDrawer::GetInstance()->Reload(&dxc_, dir.wstring(), retired, error)) return false;
			deferAll(retired);
			return true;
		}
	});

	shaderRegistry_.Register({
		"CircleShadow",
		{ "CircleShadow.VS.hlsl", "CircleShadow.PS.hlsl" },
		[this, deferAll](const fs::path& dir, std::string* error) {
			std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
			if (!CircleShadow::Reload(&dxc_, dir.wstring(), retired, error)) return false;
			deferAll(retired);
			return true;
		}
	});

	shaderRegistry_.Register({
		"EnvironmentProbe",
		{ "Post.VS.hlsl", "Environment.Prefilter.PS.hlsl" },
		[this, deferAll](const fs::path& dir, std::string* error) {
			std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> retired;
			if (!environmentProbe_.Reload(&dxc_, dir.wstring(), retired, error)) return false;
			deferAll(retired);
			return true;
		}
	});
}

bool EditorSuite::ReloadShaderOwner(const std::string& ownerName, const fs::path& dir)
{
	EnsureShaderOwnersRegistered();
	const ShaderHotReload::Owner* owner = shaderRegistry_.Find(ownerName);
	if (!owner || !owner->reload) return false;
	std::string error;
	if (!owner->reload(dir, &error)) {
		LogMessage("[Shaders] " + owner->name + " reload failed, keeping the previous shaders:\n" + error, 2);
		return false;
	}
	++shaderReloadCount_;
	LogMessage("[Shaders] " + owner->name + " shaders reloaded.", 0);
	return true;
}

bool EditorSuite::ReloadShaders(const fs::path& dir)
{
	return ReloadShaderOwner("Object3d", dir);
}

void EditorSuite::PollShaderWatcher(float deltaTime)
{
	shaderPollTimer_ += deltaTime;
	if (shaderPollTimer_ < 0.5f) return;
	shaderPollTimer_ = 0.0f;

	EnsureShaderOwnersRegistered();

	const fs::path dir = shaderWatchDirOverride_.empty() ? DefaultShaderSourceDir() : shaderWatchDirOverride_;
	const fs::path deploy = shaderDeployDirOverride_.empty() ? fs::path("shaders") : shaderDeployDirOverride_;
	std::error_code ec;
	std::map<std::string, fs::file_time_type> stamps;
	for (const auto& entry : fs::directory_iterator(dir, ec)) {
		const std::string ext = entry.path().extension().string();
		if (entry.is_regular_file(ec) && (ext == ".hlsl" || ext == ".hlsli")) stamps[entry.path().filename().string()] = fs::last_write_time(entry.path(), ec);
	}
	if (!shaderWatcherInitialized_) {
		shaderStamps_ = std::move(stamps);
		shaderWatcherInitialized_ = true;
		return;
	}
	if (stamps == shaderStamps_) return;

	std::vector<std::string> changed;
	for (const auto& [name, time] : stamps) {
		auto it = shaderStamps_.find(name);
		if (it == shaderStamps_.end() || it->second != time) changed.push_back(name);
	}
	shaderStamps_ = std::move(stamps);

	// Keep the run folder (and so builds / exports) in step with the edited sources
	const bool separateDeploy = !fs::equivalent(dir, deploy, ec);
	if (separateDeploy) {
		fs::create_directories(deploy, ec);
		for (const std::string& name : changed) fs::copy_file(dir / name, deploy / name, fs::copy_options::overwrite_existing, ec);
	}

	lastReloadedShaderOwners_.clear();
	const std::vector<size_t> affected = shaderRegistry_.AffectedOwners(dir, changed);
	if (affected.empty()) {
		for (const std::string& name : changed) {
			LogMessage("[Shaders] " + name + " changed (not referenced by any active pipeline).", 0);
		}
		return;
	}
	const auto& owners = shaderRegistry_.Owners();
	for (const size_t idx : affected) {
		if (ReloadShaderOwner(owners[idx].name, dir)) {
			lastReloadedShaderOwners_.push_back(owners[idx].name);
		}
	}
}

#endif
