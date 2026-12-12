#pragma once
#include <d3d12.h>
#include <wrl.h>
#include <cstdint>

class DirectXCommon;

class RenderTexture
{
public:
	~RenderTexture();

	void Initialize(
		DirectXCommon* dxCommon,
		uint32_t width,
		uint32_t height,
		uint32_t rtvIndex,
		uint32_t dsvIndex,
		uint32_t srvIndex,
		const float clearColor[4] = nullptr,
		bool hdrScene = false, // linear DirectXCommon::kSceneColorFormat instead of sRGB 8-bit
		uint32_t depthSrvIndex = 0xFFFFFFFFu // lets shaders read the depth buffer (BeginDepthRead)
	);

	void BeginRender(bool clearColor = true);
	/// The colour BeginRender clears to. A new colour remakes the target with it as its optimized clear value
	/// (clearing to another one is a debug-layer warning); the same colour does nothing.
	void SetClearColor(const float color[4]);
	void EndRender();
	/// Depth becomes readable through GetDepthSrvGPUHandle until the next BeginRender
	void BeginDepthRead(ID3D12GraphicsCommandList* cmdList);
	D3D12_GPU_DESCRIPTOR_HANDLE GetDepthSrvGPUHandle() const { return depthSrvGpuHandle_; }
	bool IsDepthReadable() const { return depthReadable_; }
	/// Inside a pass: read the depth while drawing to color only (decals), then go back to color + depth
	void BeginColorOnlyWithDepthRead(ID3D12GraphicsCommandList* cmdList);
	void EndColorOnlyWithDepthRead(ID3D12GraphicsCommandList* cmdList);

	/// Optional scene G-buffer attachments (view-space octahedral normals/roughness/flags + HDR ambient/IBL + RG16F motion vectors).
	/// Editor views always enable them; Release enables them only when a pass or screen graph reads them.
	void EnableSceneGbuffer(uint32_t normalRtvIndex, uint32_t ambientRtvIndex, uint32_t motionRtvIndex);
	void DisableSceneGbuffer();
	bool HasSceneGbuffer() const { return gbufferEnabled_ && normalResource_ != nullptr && ambientResource_ != nullptr && motionResource_ != nullptr; }
	ID3D12Resource* GetNormalResource() const { return normalResource_.Get(); }
	ID3D12Resource* GetAmbientResource() const { return ambientResource_.Get(); }
	ID3D12Resource* GetMotionResource() const { return motionResource_.Get(); }
	/// Binds color + normal + ambient + motion MRT targets and clears normal/ambient/motion to 0.
	void BeginOpaqueMrt(ID3D12GraphicsCommandList* cmdList);
	/// Unbinds G-buffer MRT targets (back to color + depth) and transitions them to shader-read state.
	void EndOpaqueMrt(ID3D12GraphicsCommandList* cmdList);
	/// Copies current HDR color and depth into lazy opaque-copy textures so translucent Mesh graphs can sample them.
	/// Call after opaque geometry + decals and before translucent draws. Only allocates on first use.
	bool CopyOpaqueScene(ID3D12GraphicsCommandList* cmdList);
	ID3D12Resource* GetOpaqueColorCopyResource() const { return opaqueColorCopy_.Get(); }
	ID3D12Resource* GetOpaqueDepthCopyResource() const { return opaqueDepthCopy_.Get(); }
	uint64_t GetOpaqueCopyCount() const { return opaqueCopyCount_; }

	/// Lazy R32_TYPELESS depth target sized to this view for the stylized character depth prepass (Ticket 11).
	/// Allocates on first use, transitions to DEPTH_WRITE, binds DSV and clears to 1.0.
	bool BeginCharacterDepthPass(ID3D12GraphicsCommandList* cmdList, uint32_t dsvIndex);
	/// Transitions the character depth target to PIXEL_SHADER_RESOURCE so the opaque stylized pass can sample it.
	void EndCharacterDepthPass(ID3D12GraphicsCommandList* cmdList);
	ID3D12Resource* GetCharacterDepthResource() const { return characterDepthResource_.Get(); }

	/// Records a copy of the color target into a new readback buffer (call after EndRender, map it after the frame's fence).
	/// The buffer holds tightly addressed rows of outRowPitch bytes.
	bool RecordReadback(ID3D12GraphicsCommandList* cmdList, Microsoft::WRL::ComPtr<ID3D12Resource>& outBuffer, uint32_t& outRowPitch);
	bool RecordNormalReadback(ID3D12GraphicsCommandList* cmdList, Microsoft::WRL::ComPtr<ID3D12Resource>& outBuffer, uint32_t& outRowPitch);
	bool RecordAmbientReadback(ID3D12GraphicsCommandList* cmdList, Microsoft::WRL::ComPtr<ID3D12Resource>& outBuffer, uint32_t& outRowPitch);
	bool RecordMotionReadback(ID3D12GraphicsCommandList* cmdList, Microsoft::WRL::ComPtr<ID3D12Resource>& outBuffer, uint32_t& outRowPitch);

	bool IsInitialized() const { return isInitialized_; }
	ID3D12Resource* GetColorResource() const { return colorResource_.Get(); }
	D3D12_GPU_DESCRIPTOR_HANDLE GetSrvGPUHandle() const { return srvGpuHandle_; }
	D3D12_GPU_DESCRIPTOR_HANDLE GetNormalSrvGPUHandle() const { return normalSrvGpuHandle_; }
	uint32_t GetSrvIndex() const { return srvIndex_; }
	uint32_t GetDepthSrvIndex() const { return depthSrvIndex_; }
	uint32_t GetWidth() const { return width_; }
	uint32_t GetHeight() const { return height_; }

private:
	DirectXCommon* dxCommon_ = nullptr;
	uint32_t width_ = 1280;
	uint32_t height_ = 720;
	float clearColor_[4] = { 0.12f, 0.12f, 0.15f, 1.0f };
	// What Initialize was given: SetClearColor remakes the target with them
	uint32_t rtvIndex_ = 0, dsvIndex_ = 0, srvIndex_ = 0, depthSrvIndex_ = 0xFFFFFFFFu;
	bool hdrScene_ = false;
	bool isInitialized_ = false;
	D3D12_RESOURCE_STATES currentState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	bool depthReadable_ = false;
	bool depthInReadState_ = false;
	D3D12_GPU_DESCRIPTOR_HANDLE depthSrvGpuHandle_{};

	Microsoft::WRL::ComPtr<ID3D12Resource> colorResource_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12Resource> depthResource_ = nullptr;

	D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle_{};
	D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle_{};
	D3D12_CPU_DESCRIPTOR_HANDLE srvCpuHandle_{};
	D3D12_GPU_DESCRIPTOR_HANDLE srvGpuHandle_{};

	D3D12_VIEWPORT viewport_{};
	D3D12_RECT scissorRect_{};

	void CreateGbufferResources();
	bool RecordResourceReadback(ID3D12GraphicsCommandList* cmdList, ID3D12Resource* resource, D3D12_RESOURCE_STATES state,
		Microsoft::WRL::ComPtr<ID3D12Resource>& outBuffer, uint32_t& outRowPitch);

	bool gbufferEnabled_ = false;
	bool mrtBound_ = false;
	bool gbufferPausedForDecals_ = false;
	uint32_t normalRtvIndex_ = 0;
	uint32_t ambientRtvIndex_ = 0;
	uint32_t motionRtvIndex_ = 0;
	uint32_t normalSrvIndex_ = 0xFFFFFFFFu;
	D3D12_RESOURCE_STATES gbufferState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	Microsoft::WRL::ComPtr<ID3D12Resource> normalResource_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12Resource> ambientResource_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12Resource> motionResource_ = nullptr;
	D3D12_CPU_DESCRIPTOR_HANDLE normalRtvHandle_{};
	D3D12_CPU_DESCRIPTOR_HANDLE ambientRtvHandle_{};
	D3D12_CPU_DESCRIPTOR_HANDLE motionRtvHandle_{};
	D3D12_GPU_DESCRIPTOR_HANDLE normalSrvGpuHandle_{};

	// Lazy copies of HDR color + depth taken only when a visible translucent mesh graph reads the scene
	Microsoft::WRL::ComPtr<ID3D12Resource> opaqueColorCopy_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12Resource> opaqueDepthCopy_ = nullptr;
	uint64_t opaqueCopyCount_ = 0;

	// Lazy view-sized R32_TYPELESS depth target for stylized contact shadows (allocated only when used)
	Microsoft::WRL::ComPtr<ID3D12Resource> characterDepthResource_ = nullptr;
	D3D12_CPU_DESCRIPTOR_HANDLE characterDepthDsvHandle_{};
	uint32_t characterDepthDsvIndex_ = 0xFFFFFFFFu;
	D3D12_RESOURCE_STATES characterDepthState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
};
