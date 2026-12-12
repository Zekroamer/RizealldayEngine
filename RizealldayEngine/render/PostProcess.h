#pragma once
#include <d3d12.h>
#include <wrl.h>
#include <cstdint>
#include <map>
#include <string>
#include "math/Matrix4x4.h"
#include "math/Vector2.h"
#include "math/Vector3.h"
#include "math/Vector4.h"
#include "render/SceneGbuffer.h"

class DirectXCommon;
class DXCManager;
class RenderTexture;
struct IDxcBlob;

/// Anti-aliasing mode (Ticket 25; FXAA remains the default)
enum class AntiAliasingMode : int {
	None = 0,
	FXAA = 1,
	TAA = 2,
};

/// Halton low-discrepancy sequence in [0, 1) for TAA projection jitter (1-based `index`, prime `base` 2 or 3)
inline float HaltonSequence(uint32_t index, uint32_t base)
{
	float f = 1.0f;
	float r = 0.0f;
	while (index > 0u) {
		f /= static_cast<float>(base);
		r += f * static_cast<float>(index % base);
		index /= base;
	}
	return r;
}

/// What a scene saves. `enabled == false` shows the scene as it was rendered.
struct PostProcessSettings {
	bool enabled = false;
	bool toneMapping = true;
	bool bloom = true;
	bool fxaa = true;
	float exposure = 1.0f;
	float bloomThreshold = 1.0f;
	float bloomIntensity = 0.4f;
	float contrast = 1.0f;
	float saturation = 1.0f;
	Vector3 tint = { 1.0f, 1.0f, 1.0f };
	float vignette = 0.0f;
	float letterbox = 0.0f; // fraction of the height covered at the top and at the bottom
	bool ssao = false;
	float ssaoRadius = 0.6f; // world units
	float ssaoIntensity = 1.0f;
	bool aoOnlyAmbient = false; // Ticket 16: darken only ambient/IBL light (on for new scenes, off for old scenes without the key)
	// Lighting quality of the scene; saved here with the rest of its look, read by the renderer
	int shadowCascades = 0; // 0 = one shadow map over all casters (scenes from before cascades)
	float shadowDistance = 80.0f;
	float environmentIntensity = 1.0f;
	bool fogEnabled = false;
	Vector3 fogColor = { 0.7f, 0.75f, 0.8f };
	float fogDensity = 0.02f;
	float fogHeight = 0.0f;        // world height where it is as dense as fogDensity
	float fogHeightFalloff = 0.1f; // how fast it thins out above that; 0 = the same everywhere
	// Auto exposure / eye adaptation (Ticket 14, default off so old scenes and Baseline.* stay unchanged)
	bool autoExposure = false;
	float exposureCompensation = 0.0f; // EV offset (-5..+5)
	float minEV = -6.0f;
	float maxEV = 8.0f;
	float adaptSpeedUp = 1.5f;   // seconds to brighten when entering dark areas
	float adaptSpeedDown = 0.8f; // seconds to darken when entering bright areas
	float lowPercent = 0.50f;    // lower histogram percentile cutoff (0..1)
	float highPercent = 0.95f;   // upper histogram percentile cutoff (0..1)
	float centerWeight = 2.5f;   // centre-weighted metering multiplier (>= 1)
	// Diffusion / soft anime glow (Ticket 15, composited in display-referred space as c + d / (1 + c))
	bool diffusion = false;
	float diffusionThreshold = 0.4f;
	int diffusionRadius = 4;     // mip levels (2..kBloomLevels)
	float diffusionIntensity = 0.20f;
	// Depth of Field (Ticket 17, half-res separated near/far bokeh gather)
	bool dof = false;
	float focusDistance = 10.0f; // world units
	float focusRange = 2.0f;     // in-focus band width (world units)
	float nearBlur = 6.0f;       // max near CoC in pixels at 1080p
	float farBlur = 8.0f;        // max far CoC in pixels at 1080p
	uint32_t focusObject = 0;    // optional GameObject id for auto-focus (0 = manual)
	float autoFocusSpeed = 6.0f; // auto-focus tracking speed (1/s; <= 0 snaps immediately)
	// Screen-Space Reflections (Ticket 18, default off)
	bool ssr = false;
	float ssrMaxDistance = 25.0f;
	float ssrThickness = 0.25f;
	float ssrRoughnessCutoff = 0.6f;
	float ssrIntensity = 1.0f;
	// Volumetric Fog + Light Shafts (Ticket 24, default off)
	bool volumetricFog = false;
	float volumetricDensity = 0.02f;
	float volumetricAnisotropy = 0.5f;
	float volumetricDistance = 60.0f;
	float volumetricSunScattering = 1.0f;
	float volumetricLocalScattering = 1.0f;
	// Anti-aliasing & Camera Motion Blur (Ticket 25: -1 defers to legacy `fxaa` bool so old scenes/scripts stay exact)
	int antiAliasing = -1; // -1 = defer to fxaa, 0 = None, 1 = FXAA (default), 2 = TAA
	bool motionBlur = false;
	float motionBlurStrength = 0.5f;
	float motionBlurMaxPx = 24.0f;

	AntiAliasingMode EffectiveAntiAliasing() const
	{
		if (antiAliasing == 0) return AntiAliasingMode::None;
		if (antiAliasing == 1) return AntiAliasingMode::FXAA;
		if (antiAliasing == 2) return AntiAliasingMode::TAA;
		return fxaa ? AntiAliasingMode::FXAA : AntiAliasingMode::None;
	}
};

/// HDR scene -> 8-bit output. Knows nothing about the editor: it takes textures and settings.
/// Usage per view: Prepare (off-screen passes), bind the output target, Composite. UI is drawn after that.
class PostProcess {
public:
	/// A screen graph's generated code inside a screen-effect pixel shader (Post.hlsli + ScreenGraph.hlsli): it reads
	/// `uv` and `sceneColor`, writes `screenColor` / `screenIntensity`; the result is lerp(scene, screenColor, intensity)
	static std::string ScreenGraphShaderSource(const std::string& code);
	static constexpr int kMaxScreenEffects = 5; // the editor keeps the last one for its impact pulse
	static constexpr int kBloomLevels = 5;
	static constexpr int kScreenEffectParams = 32; // gParams[8]
	static constexpr uint32_t kRtvCount = 3 + 1 + kBloomLevels + 2 + 1 + 3 + 1 + 2; // effect targets, FXAA source, bloom chain, SSAO, diffusion, DoF, SSR, TAA history[2]
	static constexpr int kScreenEffectTextures = 4; // t4..t7 of a screen effect
	static constexpr int kMaxEffectRepeats = 8;
	/// How a screen effect pass runs (screen graphs: from the Screen Output node and the graph's textures)
	struct ScreenEffectOptions {
		int passes = 1;                // runs this often; each pass reads the last one's picture as gScene
		bool afterToneMapping = false; // false: on the HDR scene before bloom; true: on the finished picture
		bool readsNormals = false;     // true when the screen graph reads Scene Normal / Material Flags (enables G-buffer in Release)
		bool readsHistory = false;     // true when the screen graph reads Previous Frame (enables pre-UI frame copy)
		D3D12_GPU_DESCRIPTOR_HANDLE textures[kScreenEffectTextures] = {}; // t4..t7 (ptr 0 = none)
	};

	/// The camera of the next Prepare (ambient occlusion rebuilds positions from depth)
	void SetCamera(float tanHalfFovX, float tanHalfFovY, float nearZ, float farZ, bool perspective);
	/// Height of the camera, and the height component of its right, up and forward axes (height fog)
	void SetCameraHeight(float worldY, float rightY, float upY, float forwardY);
	/// Per-view camera & sun data for Screen graphs (World Position, Camera Position/Forward, Sun Direction/Screen/Visible)
	void SetViewInfo(const Vector3& cameraPos, const Vector3& cameraForward, const Matrix4x4& invViewProj,
		const Vector3& sunDirection, const Vector2& sunScreenUv, float sunVisible);
	/// Contiguous 8-SRV view textures table (t0..t7, space1) bound on every fullscreen pass
	void SetViewTextures(D3D12_GPU_DESCRIPTOR_HANDLE table) { viewTextures_ = table; }
	/// Debug view mode for the final composite (Lit = normal rendering; non-Lit shows the chosen buffer directly)
	void SetDebugViewMode(SceneGbuffer::ViewMode mode) { debugViewMode_ = mode; }
	/// Procedural sky aerial perspective + height fog 3D froxel LUT (Ticket 19, bound at t5 in Post.Composite)
	void SetAerialPerspective(D3D12_GPU_DESCRIPTOR_HANDLE lut3dSrv, float maxDistance, bool enabled)
	{
		aerialLutSrv_ = lut3dSrv;
		aerialMaxDistance_ = maxDistance;
		aerialEnabled_ = enabled;
	}
	/// Screen-space subsurface scattering parameters for the next Prepare (Ticket 22; active only when >= 1 scene surface opts in)
	void SetSubsurface(bool active, float strength, const Vector3& scatterColor)
	{
		sssActive_ = active && strength > 0.001f;
		sssStrength_ = strength;
		sssColor_ = scatterColor;
	}
	/// Volumetric fog + light shafts integrated 3D froxel volume (Ticket 24, bound at t6 in Post.Composite)
	void SetVolumetricFog(D3D12_GPU_DESCRIPTOR_HANDLE volumeSrv, float nearZ, float maxDistance, bool enabled)
	{
		volumetricSrv_ = volumeSrv;
		volumetricNear_ = nearZ;
		volumetricMaxDistance_ = maxDistance;
		volumetricEnabled_ = enabled && volumeSrv.ptr != 0;
	}
	/// Unjittered current inverse VP and previous frame's unjittered VP for TAA & Motion Blur sky velocity (Ticket 25)
	void SetTemporalMatrices(const Matrix4x4& prevUnjitteredVP, const Matrix4x4& invUnjitteredVP)
	{
		prevUnjitteredVP_ = prevUnjitteredVP;
		invUnjitteredVP_ = invUnjitteredVP;
		hasTemporalMatrices_ = true;
	}
	/// Discards TAA history so the next frame starts fresh (camera cuts, scene loads, resizes)
	void ResetTaaHistory() { taaHistoryValid_ = false; }

	/// Previous-frame & CaptureScreen history (copied before UI so UI never smears into feedback/transitions).
	void SetHistoryEnabled(bool enabled) { recordHistory_ = enabled; }
	void RequestCapture() { captureRequested_ = true; }
	void ReleaseCapture() { captureRequested_ = false; hasCapturedScreen_ = false; }
	bool IsCaptured() const { return hasCapturedScreen_ || captureRequested_; }
	/// Active history texture for ViewTextures slot 5: held CaptureScreen() wins over rolling Previous Frame.
	ID3D12Resource* GetHistoryResource() const;
	bool AnyEffectReadsNormals() const {
		for (const ScreenEffect& e : effects_) if (e.pso && e.options.readsNormals) return true;
		return false;
	}
	bool AnyEffectReadsHistory() const {
		for (const ScreenEffect& e : effects_) if (e.pso && e.options.readsHistory) return true;
		return false;
	}

	~PostProcess();
	/// `rtvBase`: first of the kRtvCount render target descriptors this instance owns
	void Initialize(DirectXCommon* dxCommon, DXCManager* dxc, uint32_t rtvBase);
	/// Hot-reloads all built-in post-processing PSOs and cached screen-effect shader PSOs; keeps old PSOs on failure.
	bool Reload(DXCManager* dxc, const std::wstring& shaderDir, std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>>& retired, std::string* error);
	/// Recreates the size-dependent targets when the size changed
	void Resize(uint32_t width, uint32_t height);

	/// Runs screen effects, bloom and (when needed) the first half of FXAA. `scene` must have finished rendering.
	/// `realDeltaTime` is unscaled wall/frame delta (not paused by Hitstop) used by auto-exposure eye adaptation.
	void Prepare(ID3D12GraphicsCommandList* cmdList, RenderTexture& scene, const PostProcessSettings& settings, float gameTime, float realDeltaTime = 1.0f / 60.0f);
	/// Jumps auto exposure straight to the target on the next Prepare (scene load, camera cut, scripts, Timeline).
	void ResetExposure() { exposureResetPending_ = true; }
	/// Latest GPU-adapted exposure multiplier (updated with zero stall via double-buffered 4-byte readback).
	float GetCurrentExposure() const { return lastAdaptedExposure_; }
	/// Draws the result of the last Prepare into the bound target (sRGB 8-bit with a D24S8 depth buffer)
	void Composite(ID3D12GraphicsCommandList* cmdList);
	/// Shows `scene` unchanged in the bound target (Scene view, previews): no Prepare needed.
	/// When `debugMode != Lit`, displays the chosen debug buffer directly.
	void Resolve(ID3D12GraphicsCommandList* cmdList, RenderTexture& scene, SceneGbuffer::ViewMode debugMode = SceneGbuffer::ViewMode::Lit);

	/// Applies a pixel shader (see shaders/Post.hlsli) to the HDR scene, in slot order. Compiled once per file;
	/// a shader that does not compile returns false with the reason in `error` and leaves the slot empty.
	bool SetScreenEffect(int slot, const std::wstring& shaderFile, const float params[kScreenEffectParams], std::string* error);
	/// The same from shader text (a screen graph, see ScreenGraphShaderSource). `key` names the compiled shader: the same key
	/// is compiled once; pipelines of keys no slot uses any more are released (an edited graph gets a new key).
	bool SetScreenEffectSource(int slot, uint64_t key, const std::string& source, const float params[kScreenEffectParams], std::string* error);
	void ClearScreenEffect(int slot);
	/// Clears the slots (scripts, impact pulse); the scene's stack and the preview stay
	void ClearScreenEffects();
	bool HasScreenEffect(int slot) const;

	/// Every screen effect pass in drawing order: the scene's own effects, the objects' Screen Effect components (by Priority),
	/// the slots above, the editor's preview last
	static constexpr int kMaxStackEffects = 16;
	static constexpr int kMaxComponentEffects = 8;
	static constexpr int kFirstComponentPass = kMaxStackEffects;
	static constexpr int kFirstSlotPass = kFirstComponentPass + kMaxComponentEffects;
	static constexpr int kPreviewPass = kFirstSlotPass + kMaxScreenEffects;
	static constexpr int kEffectPasses = kPreviewPass + 1;
	bool SetEffectPass(int pass, const std::wstring& shaderFile, const float params[kScreenEffectParams], std::string* error);
	bool SetEffectPassSource(int pass, uint64_t key, const std::string& source, const float params[kScreenEffectParams], std::string* error);
	/// How much of the pass shows (0..1), and a before / after wipe: it shows from screen x `wipe` (0..1, 0 = everywhere).
	/// Setting the pass again keeps these; clearing it resets them.
	void SetEffectPassBlend(int pass, float intensity, float wipe);
	/// One gParams[index] (index 0..7) of a pass that is set; the others stay
	void SetEffectPassParameter(int pass, int index, const float value[4]);
	/// Passes, stage and textures of a pass set from source (a shader file has none: SetEffectPass resets them)
	void SetEffectPassOptions(int pass, const ScreenEffectOptions& options);
	void ClearEffectPass(int pass);
	bool HasEffectPass(int pass) const;

private:
	struct Target {
		Microsoft::WRL::ComPtr<ID3D12Resource> resource;
		D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
		D3D12_GPU_DESCRIPTOR_HANDLE srv{};
		uint32_t rtvIndex = 0;
		uint32_t srvIndex = 0xFFFFFFFFu;
		uint32_t width = 0;
		uint32_t height = 0;
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	};
	struct Constants {
		float exposure, contrast, saturation, vignette;
		Vector3 tint;
		float letterbox;
		float bloomIntensity, bloomThreshold;
		uint32_t flags;
		float time;
		float texelSize[2];
		float effectIntensity; // screen effects only
		float effectWipe;
		uint32_t effectPass;
		uint32_t effectPassCount;
		float effectPad[2];
		float params[kScreenEffectParams];
		Vector4 cameraPos;     // xyz = camera world pos, w = 1 if ortho else 0
		Vector4 cameraForward; // xyz = unit world forward, w = nearClip
		Vector4 sunDirection;  // xyz = unit dir toward sun, w = farClip
		Vector4 sunScreen;     // xy = sun screen UV, z = sunVisible (0..1), w = 0
		Matrix4x4 invViewProj;
	};
	struct ScreenEffect {
		ID3D12PipelineState* pso = nullptr;
		float params[kScreenEffectParams] = {};
		float intensity = 1.0f;
		float wipe = 0.0f;
		ScreenEffectOptions options;
	};
	void ReleaseUnusedGraphPsos(const std::wstring& keep);
	/// Runs the effects of one stage over `source`; returns the result
	D3D12_GPU_DESCRIPTOR_HANDLE RunEffects(ID3D12GraphicsCommandList* cmdList, const Constants& constants, D3D12_GPU_DESCRIPTOR_HANDLE source,
		D3D12_GPU_DESCRIPTOR_HANDLE depth, bool afterToneMapping, Target** outTarget = nullptr);
	void CopyToHistoryTexture(ID3D12GraphicsCommandList* cmdList, ID3D12Resource* src, Microsoft::WRL::ComPtr<ID3D12Resource>& dst);
	/// An effect target that is neither `a` nor `b` (three targets: a pass may read the last one and the effect's input)
	Target& FreeEffectTarget(D3D12_GPU_DESCRIPTOR_HANDLE a, D3D12_GPU_DESCRIPTOR_HANDLE b);

	void CreateRootSignature();
	void CreateAutoExposureResources(DXCManager* dxc);
	void RunAutoExposure(ID3D12GraphicsCommandList* cmdList, ID3D12Resource* sourceResource, D3D12_GPU_DESCRIPTOR_HANDLE source, uint32_t width, uint32_t height,
		const PostProcessSettings& settings, float realDeltaTime);
	Microsoft::WRL::ComPtr<ID3D12PipelineState> CreatePso(IDxcBlob* ps, DXGI_FORMAT format, bool withDepthFormat, bool additive, IDxcBlob* vsOverride = nullptr);
	void CreateTarget(Target& target, uint32_t rtvIndex, uint32_t width, uint32_t height, DXGI_FORMAT format);
	void ReleaseTarget(Target& target);
	void BeginPass(ID3D12GraphicsCommandList* cmdList, Target& target, bool clear);
	void EndPass(ID3D12GraphicsCommandList* cmdList, Target& target);
	/// `extra`: t4..t8 of a screen effect (null or ptr 0 = `source`)
	void DrawFullscreen(ID3D12GraphicsCommandList* cmdList, ID3D12PipelineState* pso, const Constants& constants,
		D3D12_GPU_DESCRIPTOR_HANDLE source, D3D12_GPU_DESCRIPTOR_HANDLE bloom, D3D12_GPU_DESCRIPTOR_HANDLE depth,
		const D3D12_GPU_DESCRIPTOR_HANDLE* extra = nullptr);

	DirectXCommon* dxCommon_ = nullptr;
	DXCManager* dxc_ = nullptr;
	uint32_t rtvBase_ = 0;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
	Microsoft::WRL::ComPtr<IDxcBlob> vertexShader_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> compositeFinal_, compositeTemp_, compositeToEffect_, fxaaFinal_, bloomDown_, bloomUp_, ssaoPass_, ssaoBlur_, dofDown_, dofGather_, dofComposite_, ssrPass_, ssrComposite_, sssPass_, taaPass_, motionBlurPass_;
	// Auto exposure compute pipeline + 64-bin histogram + 1-float adapted exposure buffer (Ticket 14)
	Microsoft::WRL::ComPtr<ID3D12RootSignature> autoExposureRootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> autoExposureHistPso_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> autoExposureAdaptPso_;
	Microsoft::WRL::ComPtr<ID3D12Resource> histogramBuffer_;
	Microsoft::WRL::ComPtr<ID3D12Resource> exposureBuffer_;
	D3D12_RESOURCE_STATES exposureBufferState_ = D3D12_RESOURCE_STATE_COMMON;
	Microsoft::WRL::ComPtr<ID3D12Resource> exposureReadback_[2];
	bool exposureReadbackValid_[2] = {};
	bool exposureResetPending_ = true;
	float lastAdaptedExposure_ = 1.0f;
	std::map<std::wstring, Microsoft::WRL::ComPtr<ID3D12PipelineState>> effectPsos_;
	ScreenEffect effects_[kEffectPasses];

	Target effectTargets_[3];
	Target fxaaSource_;
	Target bloom_[kBloomLevels];
	Target ssao_[2];
	Target diffusion_;
	Target dofHalf_;
	Target dofNear_;
	Target dofFar_;
	Target ssr_;
	Target taaHistory_[2];
	uint32_t taaHistoryIdx_ = 0;
	bool taaHistoryValid_ = false;
	bool hasTemporalMatrices_ = false;
	Matrix4x4 prevUnjitteredVP_{};
	Matrix4x4 invUnjitteredVP_{};
	float cameraInfo_[4] = { 1.0f, 1.0f, 0.1f, 1000.0f };
	bool cameraPerspective_ = true;
	float cameraHeight_[4] = { 0.0f, 0.0f, 1.0f, 0.0f };
	Vector3 cameraPos_{ 0.0f, 0.0f, -10.0f };
	Vector3 cameraForward_{ 0.0f, 0.0f, 1.0f };
	Matrix4x4 invViewProj_{};
	Vector3 sunDirection_{ 0.0f, 1.0f, 0.0f };
	Vector2 sunScreenUv_{ 0.5f, 0.5f };
	float sunVisible_ = 0.0f;
	D3D12_GPU_DESCRIPTOR_HANDLE occlusion_{};
	D3D12_GPU_DESCRIPTOR_HANDLE viewTextures_{};
	SceneGbuffer::ViewMode debugViewMode_ = SceneGbuffer::ViewMode::Lit;

	Microsoft::WRL::ComPtr<ID3D12Resource> historyTex_;
	Microsoft::WRL::ComPtr<ID3D12Resource> capturedTex_;
	bool recordHistory_ = false;
	bool hasHistory_ = false;
	bool captureRequested_ = false;
	bool hasCapturedScreen_ = false;

	// Result of the last Prepare, consumed by Composite
	Constants composite_{};
	D3D12_GPU_DESCRIPTOR_HANDLE compositeSource_{};
	D3D12_GPU_DESCRIPTOR_HANDLE compositeBloom_{};
	D3D12_GPU_DESCRIPTOR_HANDLE compositeDepth_{};
	D3D12_GPU_DESCRIPTOR_HANDLE compositeDiffusion_{};
	Microsoft::WRL::ComPtr<ID3D12Resource> neutral3dTex_;
	uint32_t neutral3dSrvIndex_ = 0xFFFFFFFFu;
	D3D12_GPU_DESCRIPTOR_HANDLE neutral3dSrv_{};
	D3D12_GPU_DESCRIPTOR_HANDLE aerialLutSrv_{};
	float aerialMaxDistance_ = 300.0f;
	bool aerialEnabled_ = false;
	bool sssActive_ = false;
	float sssStrength_ = 0.0f;
	Vector3 sssColor_{ 1.0f, 0.35f, 0.2f };
	D3D12_GPU_DESCRIPTOR_HANDLE volumetricSrv_{};
	float volumetricNear_ = 0.1f;
	float volumetricMaxDistance_ = 60.0f;
	bool volumetricEnabled_ = false;
	bool useFxaa_ = false;
	bool compositeCopy_ = false; // effects after tone mapping already composited: Composite copies (or runs FXAA)
};
