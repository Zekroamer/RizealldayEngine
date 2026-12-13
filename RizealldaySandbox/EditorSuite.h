#pragma once
#include <d3d12.h>
#include "base/RenderTexture.h"
#include "base/DirectXCommon.h"
#include "math/VertexData.h"
#include "render/PostProcess.h"
#include "render/VolumetricFog.h"
#include "render/SceneGbuffer.h"
#include "render/ViewTextures.h"
#include "physics/PhysicsWorld.h"
#include "render/EnvironmentProbe.h"
#include "PbrMaterial.h"
#include "StylizedMaterial.h"
#include "VfxComponents.h"
#include "MeshMaterial.h"
#include "ScreenEffectComponent.h"
#include "EffectCurves.h"
#include "PostLooks.h"
#include "EffectTiming.h"
#include "EffectParamTabs.h"
#include "EffectTree.h"
#include "NodeGraph.h"
#include "GraphEditorModel.h"
#include "PreviewPanel.h"
#include "StudioLayout.h"
#include "EditorLayout.h"
#include "SceneTabs.h"
#include "ScenePicking.h"
#include "ShaderHotReload.h"
#include "ProjectBrowser.h"
#include "EditorCommandPalette.h"
#include <atomic>
#include <future>
#include "Timeline.h"
#include "Terrain.h"
#include "MapchipTileSet.h"
#include "UILayout.h"
#include "3d/Camera.h"
#include "3d/ShadowMap.h"
#include "3d/Skybox.h"
#include "3d/WorldTransform.h"
#include "base/DXCManager.h"
#include "math/Vector2.h"
#include "math/Vector3.h"
#include "math/Vector4.h"
#include "math/Matrix4x4.h"
#include "math/Quaternion.h"
#include "math/Frustum.h"
#include "base/ScriptAPI.h"
#include "base/ScriptBase.h"
#include "base/ScriptModule.h"
#include "ComponentRegistry.h"
#include "AssetDatabase.h"
#include "AnimatorController.h"
#include "InputActions.h"
#include "navigation/NavMesh.h"
#include "SceneMerge.h"
#include "GitBranches.h"
#ifdef USE_IMGUI
#include <imgui.h>
#else
struct ImVec2 {
	float x = 0.0f;
	float y = 0.0f;
	constexpr ImVec2() = default;
	constexpr ImVec2(float _x, float _y) : x(_x), y(_y) {}
};
#endif
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <cstdint>
#include <memory>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <atomic>
#include <thread>
#include <functional>

class DirectXCommon;
class Input;
class LightGroup;
class Object3d;
class Model;

enum class EditorSceneState {
	Edit,
	Play,
	Pause
};

enum class GizmoType {
	None = -1,
	Hand = 0,
	Move = 1,
	Rotate = 2,
	Scale = 3,
	Bounds = 4,
	Collider = 5
};

enum class GizmoAxis {
	None = -1,
	X = 0,
	Y = 1,
	Z = 2,
	Center = 3
};

enum class UIObjectKind; // UIComponents.h
struct GameUIPointer;     // UIComponents.h
namespace UILayout { struct Rect; }

enum class GameObjectType {
	Empty,
	Cube,
	Sphere,
	Plane,
	Quad,
	Camera,
	DirectionalLight,
	PointLight,
	SpotLight,
	ParticleSystem,
	MapchipGrid,
	Sprite,
	AudioSource,
	Canvas
};

class AnimationPlayer;
struct GameObject {
	GameObject();
	~GameObject();
	GameObject(const GameObject& other);
	GameObject(GameObject&& other) noexcept;
	GameObject& operator=(const GameObject& other);
	GameObject& operator=(GameObject&& other) noexcept;

	uint32_t id = 0;
	std::string name = "GameObject";
	bool isActive = true;
	bool isStatic = false;
	std::string tag = "Untagged";
	uint32_t layer = 0;              // 0..31, names in ScriptLayer (ScriptAPI.h) / GetCollisionLayerName()
	uint32_t collisionMask = 0xFFFFFFFF;
	// Link to a prefab (saved with the scene): pooling and linked instances
	std::string prefabSource;
	int prefabNodeIndex = -1; // position in the prefab file
	int prefabNodeKey = -1;   // stable identity of the node: survives nodes added to or removed from the prefab
	std::vector<std::string> prefabOverrides; // JSON keys this instance keeps over the prefab ("materialColor", "components/Trail")
	std::string nestedPrefab; // part of a prefab placed inside the prefab of this instance (nested prefab)
	int nestedNodeKey = -1;   // its node key in that inner prefab
	GameObjectType type = GameObjectType::Empty;
	int parentIndex = -1;
	int parentId = -1;
	std::vector<uint32_t> childrenIds;

	// Transform Component
	Vector3 translation = { 0.0f, 0.0f, 0.0f };
	Vector3 rotation = { 0.0f, 0.0f, 0.0f }; // Radians
	Vector3 scale = { 1.0f, 1.0f, 1.0f };
	Quaternion rotationQuat = Quaternion::Identity();
	// Runtime only (not serialized): world matrix, refreshed by EditorSuite::UpdateWorldMatrices().
	// translation / rotation / rotationQuat / scale above are LOCAL (relative to the parent).
	Matrix4x4 worldMatrix = Mathematics::MakeIdentity4x4();

	// Mesh Filter & Mesh Renderer
	bool hasMesh = false;
	bool meshEnabled = true;
	enum class MeshType { Cube, Sphere, Plane, Quad, CustomModel };
	MeshType meshType = MeshType::Cube;
	Vector4 materialColor = { 0.8f, 0.8f, 0.82f, 1.0f };
	uint32_t textureHandle = 0;
	bool isLit = true;
	int lightingType = 4; // 0=Unlit, 1=Lambert, 2=HalfLambert, 3=Phong, 4=BlinnPhong
	float shininess = 32.0f;
	Vector3 specularColor = { 1.0f, 1.0f, 1.0f };
	bool castShadow = true;
	bool receiveShadow = true;
	bool useGeometryShader = false;
	int geometryShaderEffect = 0; // 0=None, 1=Standard Pass-Through, 2=Explode Faces Along Normals
	float explodeAmount = 0.5f;
	std::string texturePath = "";
	std::string modelPath = "";
	Vector2 uvOffset = { 0.0f, 0.0f };
	Vector2 uvTiling = { 1.0f, 1.0f };
	float uvRotation = 0.0f;
	float outlineWidth = 0.0f;                         // Mesh Renderer outline (world units, 0 = none)
	Vector4 outlineColor = { 0.0f, 0.0f, 0.0f, 1.0f };
	std::unique_ptr<Object3d> editObject3d; // draws the object in every view (each view sets it up again before drawing)

	// Animator / Skeletal Animation Component
	int animationIndex = 0;
	float animationSpeed = 1.0f;
	bool animationLoop = true;
	bool animationPlaying = true;

	// Box Collider Component
	bool hasBoxCollider = false;
	bool boxColliderEnabled = true;
	bool isTrigger = false;
	bool providesContacts = true;
	Vector3 boxCenter = { 0.0f, 0.0f, 0.0f };
	Vector3 boxSize = { 1.0f, 1.0f, 1.0f };
	bool isColliding = false;

	// Sphere Collider Component
	bool hasSphereCollider = false;
	bool sphereColliderEnabled = true;
	bool sphereIsTrigger = false;
	Vector3 sphereCenter = { 0.0f, 0.0f, 0.0f };
	float sphereRadius = 0.5f;

	// An object is one physics body and Jolt makes a whole body a sensor, so any enabled collider marked as trigger makes it one
	bool IsTriggerBody() const {
		return (hasBoxCollider && boxColliderEnabled && isTrigger) || (hasSphereCollider && sphereColliderEnabled && sphereIsTrigger);
	}

	// Camera Component
	bool hasCamera = false;
	bool cameraEnabled = true;
	float fov = 45.0f;
	float nearClip = 0.1f;
	float farClip = 1000.0f;
	bool isOrthographic = false;
	float orthoSize = 10.0f; // half the visible height (orthographic)

	// Light Component
	bool hasLight = false;
	bool lightEnabled = true;
	enum class LightType { Directional, Point, Spot };
	LightType lightType = LightType::Directional;
	Vector3 lightColor = { 1.0f, 0.95f, 0.9f };
	float lightIntensity = 1.0f;
	Vector3 lightDirection = { 0.5f, -1.0f, 0.5f };
	float lightRange = 10.0f;
	float lightDecay = 2.0f;
	float lightSpotAngle = 30.0f;
	float lightSpotFalloffStart = 20.0f;
	bool lightCastShadow = true;
	bool lightLocalCastShadow = false; // Point/Spot shadow casting (default off so legacy scenes stay unchanged)
	float lightShadowBias = 0.002f;
	float lightShadowStrength = 1.0f;
	float lightShadowNormalBias = 0.02f;

	// Mapchip Component
	bool hasMapchip = false;

	// Audio Source Component
	bool hasAudioSource = false;
	std::string audioClipName = "None";
	float audioVolume = 1.0f;
	bool audioPlayOnAwake = false;
	bool audioLoop = false;
	float audioPitch = 1.0f;
	int audioBus = 0; // AudioBus
	bool audioSpatial = false;
	float audioMinDistance = 1.0f;
	float audioMaxDistance = 50.0f;
	uint32_t runtimeSoundHandle = 0;
	uint32_t runtimeVoiceHandle = 0;

	// C++ Script Component
	struct ScriptSavedFieldValue {
		ScriptFieldType type = ScriptFieldType::Float;
		float floatVal = 0.0f;
		int intVal = 0;
		bool boolVal = false;
		Vector3 vec3Val = { 0.0f, 0.0f, 0.0f };
		std::string strVal = "";
	};

	struct ScriptComponent {
		std::string className = "";
		ScriptInstancePtr instance = nullptr;
		std::map<std::string, ScriptSavedFieldValue> savedFields;
		bool isMissingScript = false;
		bool isCompiling = false;

		ScriptComponent() = default;
		explicit ScriptComponent(const std::string& name) : className(name), instance(nullptr) {}
		ScriptComponent(const ScriptComponent& other)
			: className(other.className),
			  instance(nullptr),
			  savedFields(other.savedFields),
			  isMissingScript(other.isMissingScript),
			  isCompiling(other.isCompiling) {}
		ScriptComponent& operator=(const ScriptComponent& other) {
			if (this != &other) {
				className = other.className;
				instance.reset();
				savedFields = other.savedFields;
				isMissingScript = other.isMissingScript;
				isCompiling = other.isCompiling;
			}
			return *this;
		}
		ScriptComponent(ScriptComponent&&) noexcept = default;
		ScriptComponent& operator=(ScriptComponent&&) noexcept = default;
	};
	bool hasScript = false;
	std::string scriptClassName = "";
	std::vector<ScriptComponent> scripts;

	// Data components from the component registry (ComponentRegistry.h), e.g. Health
	ComponentStore components;

	// Rigidbody Component
	bool hasRigidbody = false;
	bool rbEnabled = true;
	float mass = 1.0f;
	float drag = 0.05f;
	float gravityScale = 1.0f;
	bool useGravity = true;
	bool isKinematic = false;
	float bounciness = 0.1f;
	float friction = 0.5f;
	bool freezeRotation = false;
	bool continuousCollision = false;
	Vector3 velocity = { 0.0f, 0.0f, 0.0f };
	bool isGrounded = false;
};

/// A material graph file turned into a particle pixel shader (EditorSuite::GetEffectMaterial)
struct EffectMaterialEntry {
	bool ok = false;                     // compiled: particles using it draw with it
	uint64_t key = 0;                    // GpuParticles material key
	std::vector<uint32_t> textureHandles; // per texture slot; 0 = the emitter's own texture
	std::vector<GraphError> errors;      // why it is not ok (shown on the nodes in the graph editor)
	std::string body;                    // the generated HLSL (trails build their own pipeline from it on first use)
	std::vector<GraphParameter> parameters; // particle graphs: their parameters, in slot order
	bool masked = false;                 // mesh graphs: cut holes, so shadows and outlines run the graph too
	MeshBlend blend = MeshBlend::Opaque; // mesh graphs: Alpha Blend / Additive draw in the see-through pass
	bool castsShadow = true;             // mesh graphs: see-through ones may cast nothing
	bool readsScene = false;             // mesh graphs: samples opaque scene color/depth copy (triggers copy when translucent & visible)
	bool usesObjectRandom = false;       // mesh graphs: reads Object Random (fills MeshGraphConstants::vat.w per object id)
	bool usesSubsurface = false;         // mesh graphs: Mesh Output "Subsurface" = On (Ticket 22)
	Vector3 subsurfaceColor{ 1.0f, 0.35f, 0.2f }; // mesh graphs: Mesh Output "Subsurface Color"
	int shellLayers = 0;                 // mesh graphs: shell draw instance count (0 = off, 2..16 = shells; Ticket 23)
	float shellLength = 0.08f;           // mesh graphs: total world-space shell extrusion along normal
	bool shellShadows = false;           // mesh graphs: true = every shell layer casts shadows, false = base layer only
	float offsetBounds = 0.0f;           // mesh graphs with a Vertex offset: how far it may move the mesh (culling)
	float vatDuration = 0.0f;            // mesh graphs with a VAT Sample: seconds of one pass (0 = no VAT)
	int screenPasses = 1;                // screen graphs: Screen Output "Passes"
	bool screenAfterToneMapping = false; // screen graphs: Screen Output "Stage" = After Tone Mapping
	bool readsNormals = false;           // screen graphs: reads Scene Normal / Material Flags (enables G-buffer in Release)
	bool readsHistory = false;           // screen graphs: reads Previous Frame (enables pre-UI frame copy)
	bool loaded = false;
	std::filesystem::file_time_type writeTime{};
	double lastCheck = -1.0;
	/// Shader files its Shader Function nodes call, with their write times: an edit of one rebuilds the graph
	std::vector<std::pair<std::string, std::filesystem::file_time_type>> shaderFiles;
};

class EditorSuite : public IScriptHost
{
public:
	EditorSuite();
	~EditorSuite() override;

	void Initialize(
		DirectXCommon* dxCommon,
		Camera* gameCamera,
		LightGroup* lights
	);

	void Update(float deltaTime, Input* input);

	// Render scene to EditViewRenderTexture and GameViewRenderTexture
	void RenderViewports(ID3D12GraphicsCommandList* cmdList);

	// Draw all Editor GUI panels (Hierarchy, Inspector, Viewports, Project, Console)
	void DrawEditorUI(float deltaTime);

	EditorSceneState GetSceneState() const { return sceneState_; }
	Camera& GetEditorCamera() { return editorCamera_; }

	// Creation & Lookup helpers
	GameObject& CreateGameObject(const std::string& name, GameObjectType type);
	GameObject& CreateCube(const std::string& name = "Cube", const Vector3& pos = { 0.0f, 0.0f, 0.0f });
	GameObject& CreateSphere(const std::string& name = "Sphere", const Vector3& pos = { 0.0f, 0.0f, 0.0f });
	GameObject& CreatePlane(const std::string& name = "Plane", const Vector3& pos = { 0.0f, 0.0f, 0.0f });
	GameObject& CreateQuad(const std::string& name = "Textured Quad", const Vector3& pos = { 0.0f, 0.0f, 0.0f });
	GameObject* FindGameObjectById(uint32_t id, bool warnIfMissing = true);
	// O(1) id -> index lookup. The cache is validated on every hit and rebuilt on a miss,
	// so code that mutates gameObjects_ does not have to invalidate it.
	int FindGameObjectIndexById(uint32_t id);
	static std::string GetCollisionLayerName(uint32_t layer);
	GameObject* FindGameObjectByName(const char* name, bool warnIfMissing = true);
	GameObject* FindGameObjectByName(const std::string& name, bool warnIfMissing = true) {
		return FindGameObjectByName(name.c_str(), warnIfMissing);
	}
	// Transform hierarchy (EditorSuite_Hierarchy.cpp). parentId is the source of truth;
	// parentIndex / childrenIds / worldMatrix are derived caches.
	void RebuildHierarchyLinks();
	void UpdateWorldMatrices();
	bool IsDescendantOf(uint32_t candidateId, uint32_t ancestorId) const;
	bool ReparentGameObject(uint32_t childId, int newParentId, bool keepWorldTransform = true);
	/// Moves an object one place up (-1) or down (+1) among its siblings; in the file only its sibling order changes
	bool MoveGameObjectAmongSiblings(uint32_t id, int direction);
	void GetWorldTRS(const GameObject& obj, Vector3& t, Quaternion& q, Vector3& s) const;

	void DeleteSelectedGameObject();
	void QueueDeleteGameObject(int index);
	void QueueDeleteGameObjectById(uint32_t id) override;
	void ProcessPendingDeletes();
	void LogScriptMessage(const char* msg, int logType = 0) override {
		if (msg) LogMessage(msg, logType);
	}

	void StartPlayMode();
	void StopPlayMode();
	void UpdateScripts(float deltaTime);
	// Collision events (EditorSuite_ScriptQueries.cpp): contacts are recorded during the collision check,
	// then OnCollisionEnter / OnCollision / OnCollisionExit are dispatched once per object pair.
	void RecordCollisionContact(uint32_t selfId, uint32_t otherId);
	void DispatchCollisionEvents();
	enum class CollisionEvent { Stay, Enter, Exit };
	void DispatchScriptCollision(uint32_t selfId, uint32_t otherId, CollisionEvent kind = CollisionEvent::Stay);
	// Animator (EditorSuite_Animator.cpp, roadmap 5.1)
	static void RegisterAnimatorComponent();
	static void RegisterPhysicsComponents();
	static void RegisterMaterialComponent();
	static void RegisterScreenEffectComponent();
	static void RegisterVfxComponents();
	static void RegisterTimelineComponent();
	static void RegisterTerrainComponent();
	// Game UI (EditorSuite_GameUI.cpp): Canvas, UI Rect, UI Image data components
	static void RegisterGameUIComponents();
	/// GameObject > UI: a new object under the selected canvas or element, else under the scene's first canvas
	/// (a new canvas when there is none). Returns its id.
	uint32_t CreateUIObject(UIObjectKind kind);
	/// Fills the UI renderer's canvas layer with the scene's canvases for a view of this size (pixels)
	void DrawGameUI(float viewWidth, float viewHeight);
	// UI Editor (EditorSuite_UIEditor.cpp). canvasRect = where the canvas is shown, in the caller's pixels.
	/// The canvas the UI Editor shows: the selection's canvas, else the one shown last, else the scene's first. 0 = none.
	uint32_t UIEditorCanvasId();
	/// The element's rectangle (and its parent's); false when it is not a UI element under a canvas
	bool UIElementRect(uint32_t id, const UILayout::Rect& canvasRect, UILayout::Rect& rect, UILayout::Rect* parentRect = nullptr);
	/// The canvas's elements in drawing order (later = on top) with their rectangles
	std::vector<std::pair<uint32_t, UILayout::Rect>> UIEditorElementRects(uint32_t canvasId, const UILayout::Rect& canvasRect);
	/// Drag and resize (UIEditing::Edge flags) by a pixel delta. No undo step: call PushUndoSnapshot when the drag ends.
	bool MoveUIElement(uint32_t id, float dx, float dy, const UILayout::Rect& canvasRect);
	bool ResizeUIElement(uint32_t id, int edges, float dx, float dy, const UILayout::Rect& canvasRect);
	/// Inspector preset grid (UIEditing::ApplyAnchorPreset) on the UI Editor's aspect; one undo step
	bool ApplyUIAnchorPreset(uint32_t id, int column, int row);
	static void DrawUIRectAnchorPresets(EditorSuite& suite, GameObject& obj);
	int uiEditorAspect_ = 0; // UIEditing::Aspect
	uint32_t uiEditorCanvasId_ = 0;
	bool showUIEditorWindow_ = false;
	uint32_t uiEditorDragId_ = 0;
	int uiEditorDragEdges_ = -1; // -1 = no drag, 0 = move, else UIEditing::Edge flags
	void DrawUIEditorWindow();
	/// Every active UI element with its screen rectangle, in draw order (later = on top), for a view of this size (pixels)
	/// Every drawn UI element in draw order with its rectangle and the area it may show in (`clip`: the view, or the
	/// overlap of the Scroll Views around it). Keeps each Scroll View's `scroll` within its children.
	void ForEachGameUIElement(float viewWidth, float viewHeight, const std::function<void(const GameObject&, const UILayout::Rect& rect, const UILayout::Rect& clip)>& fn);
	/// Topmost active UI element under a view pixel, or nullptr. Shared by button input and the UI Editor.
	const GameObject* HitTestGameUI(float x, float y, float viewWidth, float viewHeight);
	/// UI Button hover / press / click for one frame. Clicks call ScriptBase::OnUIButton only in Play and the exported game.
	void UpdateGameUIInput(const GameUIPointer& pointer);
	/// A UI element (object with UI Rect) by name, or nullptr
	GameObject* FindUIElementByName(const char* name);
	void DispatchUIButtonClick(const char* name);
	uint32_t uiHoverId_ = 0;          // UI Button under the mouse
	uint32_t uiPressedId_ = 0;        // UI Button the left button went down on
	uint32_t uiSelectedButtonId_ = 0; // set by scripts (SelectUIButton): drawn as hovered, clicked by Enter / pad A
	bool uiPointerWasDown_ = false;
	bool uiStickWasTilted_ = false; // the left stick moves the UI focus once per tilt
	/// During Play: advances every Timeline component and applies its tracks and events
	void UpdateTimelines(float deltaTime);
	std::shared_ptr<Timeline> GetTimeline(const std::string& assetPath);
	bool SaveTimeline(const std::string& assetPath, const Timeline& timeline);
	std::string CreateTimelineAsset(const std::string& name);
	void ApplyTimeline(const Timeline& timeline, float time);
	void DrawTimelineWindow();
	/// Timeline window preview: remembers the transforms of the timeline's objects, then lets the window move them; Stop puts them back
	void BeginTimelinePreview(const Timeline& timeline, uint32_t ownerId);
	void StopTimelinePreview();
	/// Stops the preview outside Edit, when the window is closed, or when another object than its owner is selected
	void SyncTimelinePreview();
	/// Bakes the object's Terrain component into a mesh file and makes it the object's model. False: nothing changed.
	/// heights: what to bake (a sculpt in progress); null = from the component (sculpted data, heightmap or noise)
	/// preview: a bake shown while dragging a brush (replaced, not kept for Undo)
	bool GenerateTerrain(GameObject& obj, const TerrainHeights* heights = nullptr, bool preview = false);
	/// Removes old terrain bakes and height files that Undo kept, once nothing in the scene uses them (scene closed)
	void CollectTerrainGarbage();
	std::vector<std::string> terrainGarbage_;
	std::unordered_set<std::string> terrainPreviewBakes_;
	bool keepTerrainGarbage_ = false; // Prefab Mode keeps the scene aside: its bakes are still used
	bool ComputeTerrainHeights(const TerrainComponent& terrain, TerrainHeights& out);
	/// One brush dab where the world ray meets the terrain object. False when it misses.
	bool SculptTerrainAt(uint32_t objectId, const Vector3& rayOrigin, const Vector3& rayDirection);
	/// Writes the sculpted heights next to the scene's assets and bakes the mesh once more
	bool FinishTerrainSculpt();
	/// Shows the stroke in progress: the first call bakes a preview mesh of its own, later ones move its vertices (no file)
	bool ShowTerrainSculptPreview(GameObject& obj);
	/// Points of the brush circle on the surface (world space), around where the ray meets the terrain
	bool TerrainBrushOutline(uint32_t objectId, const Vector3& rayOrigin, const Vector3& rayDirection, std::vector<Vector3>& ring);
	bool HitSculptedTerrain(const GameObject& obj, const TerrainComponent& terrain, const Vector3& rayOrigin, const Vector3& rayDirection, float& u, float& v);
	void UpdateTerrainSculptInput(const ImVec2& imagePos, const ImVec2& imageSize, bool hovered);
	struct TerrainSculptState {
		bool active = false; // Inspector "Sculpt": left drag in the Scene view paints
		TerrainBrush brush = TerrainBrush::Raise;
		float radius = 0.08f;   // part of the terrain's width
		float strength = 0.02f; // per dab
		float flattenTo = 0.5f;
		uint32_t objectId = 0;
		TerrainHeights heights; // being sculpted
		std::string source;     // the heightData they were loaded from
		bool changed = false;
		double lastBake = 0.0;
	};
	TerrainSculptState terrainSculpt_;
	/// Once a frame on game time: heads follow their objects. Trails run in Play, and in Edit for the previewed effect.
	void UpdateTrails();

	// Layered effects (EditorSuite_Effects.cpp): a root with Effect Timing + child layers with GPU Particles / Trail
	static void RegisterEffectComponents();
	/// Play: advances every effect root on game time (bursts, emission windows, pulses, loop, despawn when done)
	void UpdateEffects(float deltaTime);
	/// Every effect back to its start, emitters back to their own settings, the editor preview stopped
	void ResetEffects();
	/// Builds one of kEffectTemplates at `position` (selected, undoable); 0 for an unknown name
	uint32_t CreateEffectFromTemplate(const std::string& name, const Vector3& position);
	/// Effect assets: a template written as a new effect prefab (the open scene stays as it was); its name, "" on failure
	std::string CreateEffectAsset(const std::string& templateName);
	/// Opens an effect prefab in Prefab Mode with its root selected and the Effect Studio showing it
	bool OpenEffectAsset(const std::string& prefabName);
	/// Effect Player objects start their effect (Play only)
	void UpdateEffectPlayers();
	/// Topmost ancestor-or-self with Effect Timing, 0 when the object is not part of an effect
	uint32_t EffectRootOf(uint32_t id);
	// Edit-mode preview of one effect (Effect Editor transport); runs on the editor clock times the speed
	void StartEffectPreview(uint32_t rootId);
	void StopEffectPreview();
	void UpdateEffectPreview(float realDeltaTime);
	/// The playhead: the previewed effect runs to `time` and pauses there (fast-forward; a jump back starts it over)
	void SeekEffectPreview(uint32_t rootId, float time);
	void SetEffectPreviewMotion(EffectPreviewMotion motion, float radius, float cyclesPerSecond);
	// Effect Studio (EditorSuite_EffectStudio.cpp): layers + timeline | the layer's graph | details + preview, one window.
	// Opened from the Window menu or an effect: with the layer area; from a graph (Project panel, Inspector): without it.
	void DrawEffectStudioWindow();
	/// The primary selection, nullptr when nothing (or an index that is out of range) is selected
	GameObject* SelectedObject() { return selectedObjectIndex_ >= 0 && selectedObjectIndex_ < static_cast<int>(gameObjects_.size()) ? &gameObjects_[selectedObjectIndex_] : nullptr; }
	bool EffectStudioOpen() const { return showEffectEditor_ || showMaterialGraph_ || !shaderEditorPath_.empty(); }
	// Shader files (Assets/Shaders/*.hlsl) in the Studio's code tab
	bool OpenShaderFile(const std::string& assetPath); // opens the Studio on its code tab
	bool SaveShaderFile();                             // writes it, checks it; graphs that call it rebuild on their own
	bool CloseShaderFile();                            // saves it first when edited; false = could not save, still open
	/// A new shader file from a template with one function `function`, under a name not used yet; "" when it fails
	std::string CreateShaderFile(const std::string& name, const std::string& function);
	/// Compiles the file's text alone: its own mistakes, by line (empty = fine)
	std::vector<ShaderFileError> CheckShaderFile(const std::string& assetPath, const std::string& text);
	void DrawShaderCodePane();
	void DrawEffectLayersPane();                                // left: effect, transport, lanes, layer timing
	/// Effect Studio, middle: one parameter tab of the node (its emitter's fields of that tab, its transform, the graphs under Advanced)
	void DrawLayerComponentsPane(GameObject* layer, GameObject* root, EffectParamTab tab);
	/// One field of a data component as the Inspector draws it (label, tooltip, prefab override line, dirty + undo)
	void DrawComponentFieldRow(GameObject& obj, const ComponentInfo& info, unsigned char* base, const ComponentField& field);
	void DrawEffectPreviewPane(uint32_t rootId);                // middle (Viewer): the effect alone, large, with its view options
	void DrawEffectTimelinePane();                              // bottom: transport, time line, one lane per node
	/// A time field stored in seconds: seconds, or frames (60 per second) while the timeline shows frames
	bool DragEffectSeconds(const char* label, float& seconds, float maxSeconds);
	/// The effect's model nodes (mesh layers) drawn with another camera (the Viewer); their Scene view state stays
	void DrawEffectMeshLayers(ID3D12GraphicsCommandList* cmdList, Camera& camera, uint32_t rootId);
	void DrawGraphCanvasPane();                                 // middle: toolbar, node list, canvas (or the start page)
	void DrawGraphPreviewPane();                                // right: the open graph alone
	void DrawGraphDetailsPane();                                // right: node settings, parameters, tips, problems
	void DrawScreenGraphPreview(); // DrawGraphPreviewPane for a screen graph: the Game view with a Before / After line
	/// The text buffer of a graph slot (GPU Particles graph/material, Trail material, Mesh Material graph); nullptr otherwise
	static char* GraphSlotText(GameObject& obj, const char* component, const char* field, size_t& capacity);
	/// Closes the open graph (saved first; a file that cannot be saved stays open so its edits are not lost)
	void CloseOpenGraph();
	/// Prefabs read by the background scan (path -> write time, name, text), applied on the main thread
	struct StudioPrefabText {
		std::filesystem::file_time_type written{};
		std::string name;
		std::string text;
	};
	using StudioPrefabTexts = std::unordered_map<std::string, StudioPrefabText>;
	void UpdateStudioPrefabScan();
	// Effect Editor layer list (selected, undoable). Layers are children of the effect root.
	enum class EffectLayerKind { Particles, Trail, Mesh, Decal, Empty, Model, Screen }; // Node Tree: Sprite, Ribbon, Mesh, Decal, Empty, Model (mesh particles), Screen
	/// Mesh / Decal layers outside their time window are not drawn (an effect evaluated this session)
	bool EffectLayerHidden(uint32_t objectId) const { return effectHiddenLayers_.count(objectId) > 0 || EffectPreviewSilenced(objectId); }
	/// Muted (or not the solo) in the previewed effect: not drawn at all, also while the preview is paused
	bool EffectPreviewSilenced(uint32_t objectId) const;
	/// What Effect Curves multiply the layer's scale / decal opacity by now (1 = unchanged)
	float EffectLayerScale(uint32_t objectId) const { const auto it = effectLayerScale_.find(objectId); return it != effectLayerScale_.end() ? it->second : 1.0f; }
	float EffectLayerOpacity(uint32_t objectId) const { const auto it = effectLayerOpacity_.find(objectId); return it != effectLayerOpacity_.end() ? it->second : 1.0f; }
	/// A new node below parentId (the root or any node of an effect), selected, one undo step; 0 when parentId is not in an effect
	uint32_t AddEffectLayer(uint32_t parentId, EffectLayerKind kind);
	/// Node Tree: moves node under newParent inside the same effect (keeps its place in the world), one undo step.
	/// Refused for the root, outside the effect, or under its own children.
	bool ReparentEffectNode(uint32_t nodeId, uint32_t newParentId);
	/// Node Tree: renames a node of an effect, one undo step; an empty name is refused
	bool RenameEffectNode(uint32_t nodeId, const std::string& name);
	/// Every object as the Node Tree sees it (id + children in order), for EffectTree
	std::vector<EffectTreeNode> EffectTreeNodes() const;
	/// A copy of the layer (and its children) next to it, at the same place; 0 when it is not a layer below a root
	uint32_t DuplicateEffectLayer(uint32_t layerId);
	/// Removes one layer (with its children) at the end of the frame; the effect's root becomes the selection, so the
	/// Effect Editor and its preview stay on the effect. The root itself is refused.
	bool DeleteEffectLayer(uint32_t layerId);
	/// Preview only (never saved, ignored in Play): a muted layer does not emit, a solo layer is the only one that does
	void SetEffectLayerMuted(uint32_t layerId, bool muted);
	void SetEffectLayerSolo(uint32_t layerId); // 0 = no solo
	bool EffectLayerSilenced(uint32_t layerId) const;
	/// Where a new effect appears: in front of the Scene camera
	Vector3 NewEffectPosition() const;
	/// Trails and GPU particles; onlyEffectRoot != 0 draws just that effect's layers (the Effect Editor's preview panel)
	void DrawEffects(ID3D12GraphicsCommandList* cmdList, const Camera& camera, RenderTexture& target, uint32_t onlyEffectRoot = 0);
	/// The Effect Editor shows the effect it previews in its own panel (shares the asset preview target, which a model
	/// preview or the Material Graph's preview take first)
	bool EffectPanelPreviewActive() const;
	/// Which window shows the shared preview picture now (PickPreviewOwner over what each window wants)
	PreviewClaimant PreviewOwner() const;
	/// The preview picture with orbit controls: drag turns the camera, the wheel moves it closer
	void DrawOrbitPreviewImage(const char* id, float side, OrbitView& view, const char* tooltip);
	void RenderPreviewPanel(ID3D12GraphicsCommandList* cmdList); // graph window or Effect Editor preview, into modelPreviewRT_
	/// Decals, then the objects RenderScene3D held back (decalExcluded_). Call right after RenderScene3D.
	/// Only the decals (no held-back objects); onlyEffectRoot != 0 = the decals of that effect (Effect Studio Viewer)
	void DrawDecalMarks(ID3D12GraphicsCommandList* cmdList, const Camera& camera, RenderTexture& target, uint32_t onlyEffectRoot);
	void DrawDecals(ID3D12GraphicsCommandList* cmdList, const Camera& camera, RenderTexture& target, uint32_t viewIndex);
	/// Moving things (Rigidbody, skinned models) are drawn after the decals, so a mark on the floor never paints a character
	static bool ReceivesDecals(const GameObject& obj, const Model* model);
	std::vector<Object3d*> decalExcluded_; // filled by RenderScene3D, drawn by DrawDecals
	std::unordered_set<uint32_t> effectHiddenLayers_;       // mesh / decal layers outside their window (cleared by ResetEffects)
	std::unordered_map<uint32_t, float> effectLayerScale_;   // Effect Curves "scale" of a layer now
	std::unordered_map<uint32_t, float> effectLayerOpacity_; // Effect Curves "opacity" of a decal layer now
	std::unordered_set<uint32_t> effectCurveOverrides_;      // objects whose graph parameter an Effect Curve drives
	struct TranslucentDraw {
		Object3d* object = nullptr;
		bool sorted = false;  // Alpha Blend: back to front. Additive: any order.
		float distance = 0.0f; // squared, from the camera
		bool readsScene = false; // triggers opaque color + depth copy before translucent draws
	};
	std::vector<TranslucentDraw> translucent_; // see-through mesh graphs: filled by RenderScene3D, drawn last by DrawDecals
	/// Once per RenderViewports, outside any render pass
	void UpdateGpuParticles(ID3D12GraphicsCommandList* cmdList);
	/// Moves skeletal animation time: Animator state machines when `runStateMachines` (Play), else the Inspector clip
	/// (or the Animator's entry / previewed state). Called from Update with game time, never from rendering.
	void UpdateAnimations(float deltaTime, bool runStateMachines);
	AnimatorComponent* GetAnimator(GameObject& obj);
	/// Shared controller asset (cached, reloaded when the file changes on disk). nullptr when missing or invalid.
	std::shared_ptr<AnimatorController> GetAnimatorController(const std::string& assetPath);
	bool SaveAnimatorController(const std::string& assetPath, const AnimatorController& controller);
	/// Creates Assets/Animators/<name>.animator.json (unique name) and returns its project-relative path ("" on failure)
	std::string CreateAnimatorControllerAsset(const std::string& name);
	void ApplyAnimatorState(GameObject& obj, const AnimatorComponent& animator, const AnimState& state, float fadeSeconds);
	Model* ResolveClipModelPath(const std::string& clipModel);
	void ApplyRootMotion(GameObject& obj, AnimationPlayer& player, const Model& model);
	GameObject* FindAnimatedObject(uint32_t id, Model*& outModel);
	bool ResolveBoneAttachment(const GameObject& child, const GameObject& parent, Matrix4x4& outBoneMatrix) const;
	void UpdateRagdolls();
	std::vector<float> blendWeights_;
	struct Ragdoll {
		uint32_t handle = 0;
		struct Part {
			int node = -1;
			Matrix4x4 boneFromBody{}; // the bone's world matrix relative to its body
		};
		std::vector<Part> parts;
		// Where the bodies are (world): the object stays where it was, so culling must use this instead
		Vector3 boundsMin{ 0.0f, 0.0f, 0.0f };
		Vector3 boundsMax{ 0.0f, 0.0f, 0.0f };
		bool hasBounds = false;
	};
	std::unordered_map<uint32_t, Ragdoll> ragdolls_;
	/// World box for culling: the ragdoll bodies while one is active, else the model box placed by the object
	AABB CullingBounds(const GameObject& obj, const Model& model, const Matrix4x4& world, bool animated) const;
	/// Model that owns a state's clip: nullptr = the object's own model
	Model* ResolveClipModel(const AnimState& state);
	void DispatchScriptAnimationEvent(uint32_t objectId, const char* eventName);
	// Fixed timestep (EditorSuite_Physics.cpp): physics, collision events and rigidbodies advance in steps of exactly 1/60 s
	static constexpr double kFixedPhysicsStep = 1.0 / 60.0;
	static constexpr int kMaxPhysicsSteps = 5; // a longer frame drops the rest instead of falling further behind
	/// Runs as many fixed steps as `deltaTime` (plus the leftover from earlier frames) covers. Returns the step count.
	int StepPhysics(float deltaTime);
	/// Box collider = the mesh bounds of a custom model (centre and size, so scale 0.01 models get a correct box). False for primitives / no model.
	bool FitBoxColliderToMesh(GameObject& obj);
	// Input actions (EditorSuite_InputActions.cpp): <project>/ProjectSettings/input.json, defaults without the file
	void ReloadInputActions();
	const InputActions& GetInputActions(); // follows currentProjectRoot_
	bool SaveInputActions(const InputActions& actions);
	InputActions::Source InputSource() const;
	void DrawInputActionsWindow();
	// Game feel (EditorSuite_ScriptQueries.cpp). Both run on real time and reset on Play / Stop / scene load.
	/// Shakes the game camera with `strength` (world units) fading to 0 over `seconds`; a weaker shake never cuts a stronger one
	void ShakeCamera(float strength, float seconds);
	/// Freezes game time for `seconds` (scripts keep running with deltaTime 0); timeScale is not changed
	void Hitstop(float seconds);
	float CameraShakeStrength() const { return shakeLeft_ > 0.0f && shakeDuration_ > 0.0f ? shakeStrength_ * shakeLeft_ / shakeDuration_ : 0.0f; }
	Vector3 CameraShakeOffset() const;
	/// Extra bloom + radial blur (engine slot kImpactEffectSlot) fading over `seconds`, plus a camera shake.
	/// Runs on real time in Play and Edit (the Post Processing panel's Test Impact Pulse).
	void TriggerImpactPulse(const ImpactPulse& pulse);
	/// The look this frame: the scene's settings plus a running impact pulse
	PostProcessSettings EffectivePostSettings() const;
	void DrawAnimatorWindow();
	void DrawSkeletonOverlay(const ImVec2& vpPos, const ImVec2& vpSize);
	/// Scene view "Nav" toggle: the navigation mesh FindPath uses; rebuilt in Edit when Static colliders change
	void DrawNavMeshOverlay(const ImVec2& vpPos, const ImVec2& vpSize);
	// Animator window helpers (EditorSuite_AnimatorWindow.cpp)
	void AnimatorCommit();
	void AnimatorLoadWorking(const std::string& assetPath);
	/// Saves the Animator window's copy unless the file changed on disk since it was read (then that version is loaded)
	void SaveAnimatorWorking();
	void RecordAnimatorFile(const std::string& assetPath); // what AnimatorLoadWorking read
	void DrawAnimatorCanvas(AnimatorController& c, const AnimatorRuntime* live, const ImVec2& size);
	void DrawAnimatorSidePanel(AnimatorController& c, AnimatorComponent* liveAnimator, GameObject* liveObject);
	// World-space collider shapes shared by physics and script queries
	void ComputeBoxColliderBounds(const GameObject& obj, bool useAbsSize, Vector3& outMin, Vector3& outMax) const;
	/// The 8 world corners of the box collider as physics sees it (rotated with the object; same layout as BuildPhysicsBody).
	/// Order: bit 0 = +x, bit 1 = +y, bit 2 = +z of the box's own axes.
	void ComputeBoxColliderCorners(const GameObject& obj, Vector3 outCorners[8]) const;
	void ComputeSphereColliderWorld(const GameObject& obj, Vector3& outCenter, float& outRadius) const;
	bool ComputeCapsuleColliderWorld(const GameObject& obj, Vector3& outCenter, float& outRadius, float& outHalfHeight) const;
	/// An enabled box, sphere, capsule or mesh collider (a Rigidbody alone only has a tiny body to move with)
	static bool HasEnabledCollider(const GameObject& obj);
	Vector3 GetWorldPositionOf(const GameObject& obj) const;
	// Gizmo math, snapping, local/world axes, and camera framing (EditorSuite_Gizmos.cpp)
	static float SnapValue(float value, float step);
	/// Signed angle (radians) from `from` to `to` around `center` on screen; counter-clockwise is positive
	static float GizmoSweepAngle(const ImVec2& center, const ImVec2& from, const ImVec2& to);
	/// start turned by angle about axis (in the space start is expressed in)
	static Quaternion RotateAboutAxis(const Quaternion& start, const Vector3& axis, float angle);
	float GizmoTurnAngle(const Vector3& center, const Vector3& worldAxis, bool snap) const;
	static float ProjectGizmoDrag(const ImVec2& mouseDelta, const ImVec2& screenAxisFromOrigin, float probeMeters = 1.0f);
	void GetGizmoAxes(const GameObject& obj, Vector3& outAxisX, Vector3& outAxisY, Vector3& outAxisZ) const;
	bool FocusSelectedObject();
	// Scene view mouse (U3, EditorSuite_ScenePicking.cpp). ndc: -1..1, y up. The camera's matrices must be current.
	std::vector<ScenePicking::Hit> PickObjectsAt(const Camera& camera, float ndcX, float ndcY);
	/// Click: the nearest object under the point (cycle = the one behind the selected one). additive = Ctrl/Shift. Nothing hit clears.
	uint32_t ClickSelect(const Camera& camera, float ndcX, float ndcY, bool additive, bool cycle);
	/// Selection box: objects whose centre is inside. additive keeps the current selection.
	void BoxSelect(const Camera& camera, float ndcAX, float ndcAY, float ndcBX, float ndcBY, bool additive);
	/// A Project asset dropped on the Scene view (Edit only): prefab / model placed there, scene opened, screen graph added to the
	/// scene, texture / .material.json / mesh or particle graph onto the object under the point. False = nothing took it.
	bool DropAssetInScene(const std::string& assetPath, const Camera& camera, float ndcX, float ndcY);
	/// A new object showing the model, standing on `position`; records undo. Returns its id.
	uint32_t SpawnModelObject(const std::string& modelPath, const Vector3& position);
	/// Orientation widget: the Scene camera looks from that side at the selection (else at the point 10 m ahead).
	void SetSceneViewSide(ScenePicking::ViewSide side);
	bool AcceptQueryHit(uint32_t id, uint32_t layerMask, uint32_t ignoreId, const std::vector<uint32_t>& excluded) const; // excluded: sorted
	bool ScriptRaycast(const Vector3& origin, const Vector3& direction, float maxDistance, uint32_t layerMask, uint32_t ignoreId, ScriptRaycastHit& outHit);
	bool ScriptPlayAnimationLayer(uint32_t id, int layer, const char* clipName, const char* maskBone, bool loop, float speed, float fadeSeconds);
	bool ScriptStopAnimationLayer(uint32_t id, int layer, float fadeSeconds);
	bool ScriptGetBoneWorldPosition(uint32_t id, const char* bone, Vector3& out);
	bool ScriptSetBoneIK(uint32_t id, const char* endBone, const Vector3& worldTarget, const Vector3& worldPole, float weight);
	bool ScriptAttachToBone(uint32_t childId, uint32_t parentId, const char* bone);
	bool ScriptSetRagdoll(uint32_t id, bool enabled);
	int ScriptOverlapSphere(const Vector3& center, float radius, uint32_t layerMask, uint32_t* outIds, int maxCount);
	/// MoveCharacter (PhysicsWorld, Jolt CharacterVirtual) against every other non-trigger collider the object collides with
	bool ScriptMoveCharacter(uint32_t id, const Vector3& motion, float stepHeight, ScriptCharacterMove& out);
	/// Shortest path over the navigation mesh (Recast, from Static colliders); returns the full point count
	int ScriptFindPath(const Vector3& from, const Vector3& to, Vector3* outPoints, int maxPoints);
	std::vector<Physics::BodyDesc> CollectNavBodies();
	void BuildNavMesh(const std::vector<Physics::BodyDesc>& bodies, bool quiet);
	const GameObject* FindNearestObject(const Vector3& position, const char* tag, float maxDistance, uint32_t ignoreId) const;
	// Script requests that run outside script callbacks: timers, reparenting, particle bursts, music
	void SetupEngineAPIExtensions();
	void ResetScriptRuntimeState();
	void TickScriptTimers(float deltaTime);
	void ProcessDeferredScriptRequests();
	void BurstOneShotParticles(uint32_t id);
	void CancelDelayedDespawn(uint32_t id);
	size_t GetDelayedDespawnCount() const { return delayedDespawns_.size(); }
	void SavePlayModeSnapshot();
	void RestorePlayModeSnapshot();

	// GameScripts DLL Hot Reload, Reflection & Build Pipeline
	void SetupEngineAPI();
	void HotReloadScripts();
	void CaptureScriptFieldsToSaved(GameObject::ScriptComponent& sc);
	void ApplySavedFieldsToScript(GameObject::ScriptComponent& sc);
	void EnsureEditModeScriptInstances();
	void DestroyAllScriptInstances();
	void SyncGameObjectToView(const GameObject& src, ScriptGameObjectView& dst);
	/// Also turns a script's edit of `rotation` (Euler) into rotationQuat, which the world matrix uses, and the other way round
	void SyncViewToGameObject(const ScriptGameObjectView& src, GameObject& dst);
	// Views of other objects that a script got this callback (FindWithTag, InstantiatePrefab, ...): their edits are
	// written back after the callback and before the same object is handed out again
	std::unordered_map<uint32_t, ScriptGameObjectView> scriptViewBaselines_; // view as last synced from its object
	std::vector<uint32_t> scriptViewsHandedOut_;
	void FlushScriptViewEdit(uint32_t id);
	void FlushScriptViewEdits();
	void RefreshAllScriptObjectViews();
	ScriptGameObjectView* GetOrUpdateScriptViewById(uint32_t id);
	ScriptGameObjectView* FindPendingSpawnView(uint32_t id);
	ScriptGameObjectView* QueueScriptSpawn(const char* name, int primitiveType, const Vector3& position);
	// Prefabs + pooling (EditorSuite_Prefabs.cpp)
	std::filesystem::path GetPrefabDirectory() const;
	/// <Prefabs>/<name>.prefab.json, or wherever a prefab with that file name was moved to inside Assets/
	std::filesystem::path ResolvePrefabFile(const std::string& prefabName) const;
	/// variantOf: save as a variant of that prefab (only the differences are its own). Empty keeps a variant a variant.
	bool SavePrefab(uint32_t rootId, const std::string& prefabName, const std::string& variantOf = {});
	/// The base of a prefab variant, "" for an ordinary prefab
	std::string PrefabBaseOf(const std::string& prefabName);
	/// Saves the instance as "<prefab> Variant" and links it to the variant. Returns the variant name, "" on failure.
	std::string CreatePrefabVariant(uint32_t rootId);
	/// additive = Ctrl+click: toggles the object; otherwise it becomes the only selection. index -1 clears.
	void SelectObject(int index, bool additive);
	/// Shift+click range selection between the current primary selection and toIndex (inclusive).
	void SelectObjectRange(int toIndex);
	std::vector<uint32_t> SelectedIds() const; // primary first
	void SelectIds(const std::vector<uint32_t>& ids); // the reverse of SelectedIds; ids that no longer exist are skipped
	bool IsSelected(uint32_t id) const;
	/// The gizmo moved the primary by delta (local units): the other selected objects follow, except children of selected objects
	void MoveExtraSelection(const Vector3& delta);
	/// The gizmo turned or scaled the primary: the others turn by the same Euler angles and scale by the same ratio
	void RotateScaleExtraSelection(const Vector3& eulerDelta, const Vector3& scaleRatio);
	/// Copies objects with their children (ids, parents and joints inside the copy remapped); selects and returns the new roots.
	/// An id whose ancestor is also in the list is copied with that ancestor.
	std::vector<uint32_t> DuplicateObjects(const std::vector<uint32_t>& ids);
	/// A Joint connected to an object of a copied group follows the copy (prefab instances, duplicates)
	static void RemapJointTarget(GameObject& obj, const std::unordered_map<uint32_t, uint32_t>& idMap);
	// Linked prefab instances (EditorSuite_PrefabLinks.cpp)
	std::vector<uint32_t> PrefabInstanceRoots(const std::string& prefabName) const; // "" = every prefab
	/// Rebuilds from the prefab file and drops the overrides (Inspector "Revert")
	bool RevertPrefabInstance(uint32_t rootId);
	/// keepForeignChildren: objects the user put under the instance (not from this prefab) stay where they were.
	/// Apply / Create Variant pass false: those children were just saved into the prefab.
	bool RebuildPrefabInstance(uint32_t rootId, bool keepOverrides, bool keepForeignChildren = true);
	struct PrefabRebuild; // ids and override values of an instance being rebuilt
	const PrefabRebuild* prefabRebuild_ = nullptr;
	bool suppressOverrideRecording_ = false; // syncs change objects without the user
	uint32_t PrefabRebuildId(int nodeKey) const;
	void MergePrefabRebuild(int nodeKey, void* json) const;
	/// Drops one override of one object and rebuilds its instance. False when it had no such override.
	bool RevertPrefabOverride(uint32_t objectId, const std::string& key);
	/// True when the linked prefab object has an exact override `keyOrPrefix` or any override starting with `keyOrPrefix + "/"`.
	bool HasPrefabOverride(const GameObject& obj, std::string_view keyOrPrefix) const;
	/// Reverts all overrides on `objectId` matching `keyOrPrefix` (exact or `keyOrPrefix + "/"` prefix) and rebuilds its instance.
	bool RevertPrefabOverridesByPrefix(uint32_t objectId, std::string_view keyOrPrefix);
	/// Marks what an edit changed on linked objects as overrides (called by PushUndoSnapshot)
	void RecordPrefabOverrides(uint32_t objectId, const std::string& beforeJson, const std::string& afterJson);
	bool ApplyPrefabInstance(uint32_t rootId);
	void UnlinkPrefabInstance(uint32_t rootId);
	void SyncLinkedPrefabs();
	void DrawPrefabLinkInspector(GameObject& obj);
	// Prefab Mode: the prefab alone in the editor. Saving (Ctrl+S too) writes the prefab file; closing brings the scene back as it was.
	bool OpenPrefabMode(const std::string& prefabName);
	bool SavePrefabMode();
	/// Back to the scene; prefab edits that were not saved are dropped
	void ClosePrefabMode();
	bool IsInPrefabMode() const { return prefabMode_.active; }
	void DrawPrefabModeBar();
	// Pull while open (EditorSuite_ExternalChanges.cpp): what the open scene / prefab file held when it was last read or written
	struct OpenFileRecord {
		std::string path; ///< empty = nothing watched (new scene)
		std::string text;
		std::filesystem::file_time_type time{};
	};
	struct PrefabModeState {
		bool active = false;
		std::string prefab;
		uint32_t rootId = 0;
		std::string sceneJson; // the scene while the prefab is open
		std::string scenePath;
		std::string sceneName;
		bool sceneDirty = false;
		OpenFileRecord sceneRecord; // the scene's record, back when Prefab Mode closes
	};
	OpenFileRecord openFileRecord_; ///< the scene, or the prefab in Prefab Mode
	bool externalWatchInTests_ = false; // self-tests never poll unless a test asks
	float externalWatchTimer_ = 0.0f;
	bool externalChangeWaitLogged_ = false;
	void RecordOpenFile(const std::string& path, const std::string* writtenText = nullptr); ///< reads the file when no text is given
	void PollOpenFileChanges(float deltaTime);
	/// Applies a change of the open file on disk: reload when clean, in-editor scene merge when dirty, nothing in Play. True = applied.
	bool ApplyOpenFileChange();
	/// base = recorded text, ours = the open scene, theirs = `theirs`; the result replaces the open scene (one undo step)
	bool MergeOpenSceneWith(const std::string& theirs);
	/// Prefab Mode: maps the instance ids in `prefab` (a prefab file being written) to the recorded file's ids by prefabNodeKey
	void UseRecordedPrefabIds(void* prefabJson) const; // SceneJson::Json*
	void ReloadPrefabModeInstance();
	// Tile sets and Timelines save every finished edit, so a pulled file simply reloads; a save that finds the file changed
	// since it was read loads the pulled version and keeps the edit in Library/Conflicts instead of overwriting it
	OpenFileRecord tileSetRecord_;
	std::unordered_map<std::string, OpenFileRecord> timelineRecords_; // by asset path
	// The files open in the graph window, the code tab and the Animator window (same rule)
	OpenFileRecord materialEditorRecord_;
	OpenFileRecord shaderEditorRecord_;
	OpenFileRecord animatorRecord_;
	bool LoadMaterialGraphFile(const std::string& assetPath); // replaces what the graph window holds
	bool LoadShaderFileText(const std::string& assetPath);    // replaces what the code tab holds
	void RecordAssetFile(OpenFileRecord& record, const std::filesystem::path& file, const std::string* writtenText = nullptr);
	/// True when `file` is the recorded one and its text on disk differs from what was last read or written
	bool AssetFileChangedOnDisk(const OpenFileRecord& record, const std::filesystem::path& file) const;
	/// Save guard: when the file changed on disk, writes `ours` to <project>/Library/Conflicts, calls `reload` (the pulled
	/// version), logs it under `logTag` and returns true; the caller must then not write the file
	bool KeepPulledVersion(const OpenFileRecord& record, const std::filesystem::path& file, const std::string& ours,
		const char* logTag, const std::string& assetPath, const std::function<void()>& reload);
	void ApplyAssetFileChanges();
	void ReloadTimeline(const std::string& assetPath);
	// Git activity guard: while <project>/.git/index.lock exists no .meta, project-file migration or reload happens
	bool gitWasBusy_ = false;
	bool projectMigrationsPending_ = false;
	/// True (and the migration is retried once git is done) while git works in the project
	bool DeferWhileGitBusy();
	void RunProjectFileMigrations();
	// Branch menu (EditorSuite_GitBranch.cpp): the project's git branch at the right of the main menu bar
	enum class UnsavedChoice { Save, Discard };
	/// Reads the current branch (empty label = no git or not a working tree) and remembers .git/HEAD's time
	void RefreshGitBranch();
	/// `git switch <branch>` (a remote-only "origin/x" creates the local tracking branch), then reloads the open scene,
	/// assets and scripts. Unsaved edits are saved or dropped first by `unsaved`. False (and gitBranchError_) when refused.
	/// `keepAside`: uncommitted changes go into a git stash named after the current branch first (offered back by
	/// RestoreChangesAside when that branch is checked out again); put back at once when the switch still fails.
	bool SwitchGitBranch(const std::string& branch, UnsavedChoice unsaved, bool keepAside = false);
	/// Applies and drops the stash kept aside for the current branch, then reloads the scene and assets
	bool RestoreChangesAside();
	/// `git switch -c <name>` from the current branch; the name is checked with `git check-ref-format --branch`
	bool CreateGitBranch(const std::string& name);
	const std::string& GitBranchLabel() const { return gitBranch_; }
	void AddMergeResult(const SceneMerge::Result& result); ///< conflicts into the report + Merge Conflicts window
	PrefabModeState prefabMode_;
	bool HasPrefab(const std::string& prefabName);
	void ClearPrefabCache();
	// Creates the prefab's objects right away (editor use / deferred spawn processing). Returns the root id or 0.
	uint32_t InstantiatePrefabNow(const std::string& prefabName, const Vector3& position, uint32_t rootId = 0, const ScriptGameObjectView* rootOverride = nullptr, bool hidden = false);
	void StartScriptsOnSpawnedObject(uint32_t id, bool createInstances);
	void ResetPooledPrefabInstance(uint32_t rootId, const ScriptGameObjectView* rootView);
	// Script entry points: deferred like QueueScriptSpawn. Reuses a despawned instance when one is pooled.
	ScriptGameObjectView* QueuePrefabSpawn(const char* prefabName, const Vector3& position);
	// Prefab instances go back to their pool (hidden, scripts paused); other objects are deleted
	void QueueDespawn(uint32_t id);
	void ProcessPendingDespawns();
	void ResetPrefabPools();
	size_t GetPooledCount(const std::string& prefabName) const;
	PostProcessSettings& PostSettings() { return postSettings_; }
	/// The material graph at an "Assets/..." path, built and cached; rechecked when the file changes. nullptr for "".
	const EffectMaterialEntry* GetEffectMaterial(const std::string& assetPath);
	/// A particle graph (.vfxparticle.json) built into a compute shader, checked again twice a second like materials
	const EffectMaterialEntry* GetParticleGraph(const std::string& assetPath);
	/// A Mesh-domain Material Graph file turned into an object pipeline (entry.key = GraphicPipeline mesh graph key)
	const EffectMaterialEntry* GetMeshMaterial(const std::string& assetPath);
	/// A .vfxscreen.json: generated and compiled into a screen-effect pixel shader (ok / errors; body = the full HLSL)
	const EffectMaterialEntry* GetScreenGraph(const std::string& assetPath);
	/// The first material or particle graph used in the scene that is missing or does not compile ("" = all fine)
	std::string EffectGraphProblem();
	/// A script's value for one parameter of the object's particle graph (until Stop / scene load). False when the
	/// object has no GPU Particles with a graph that has this parameter.
	bool SetEffectParameter(uint32_t objectId, const std::string& name, const Vector4& value);
	/// A new particle graph from one of kParticleTemplates in Assets/Effects ("Fire 1" when "Fire" exists); "" without a project
	std::string CreateParticleGraph(const std::string& name, const std::string& templateName);
	/// Inspector rows of GPU Particles under its Graph field: status, one row per parameter, New Particle Graph...
	void DrawParticleGraphRows(GameObject& obj, GpuParticlesComponent& particles);
	/// One row per parameter of a graph with a Reset: edits `text` (FormatEffectParameterValues), with undo
	void DrawGraphParameterRows(char* text, size_t capacity, const std::vector<GraphParameter>& parameters, const char* tooltip);
	/// What a Mesh Material draws with: the graph's parameter values for this object (default < object < script / Timeline)
	MeshGraphConstants MeshMaterialConstants(uint32_t objectId, MeshMaterialComponent& meshMaterial, const EffectMaterialEntry& graph);
	/// VAT playback of every Mesh Material (Game time in Play, Wall clock in Edit; 0 while paused or in hitstop)
	void UpdateMeshMaterials(float deltaTime);
	/// The object's Mesh Material when its graph plays a VAT (scripts and the Timeline control it); nullptr otherwise
	MeshMaterialComponent* VatPlayback(uint32_t objectId);
	/// Why this object's Mesh Material cannot draw as its graph wants (a VAT on a skinned mesh or one without UV2); empty = fine
	std::string MeshMaterialProblem(const GameObject& obj);
	/// VAT Sample nodes: the numbers of their Bounds File, before the code is generated; problems name the node
	std::vector<GraphError> ResolveVatBounds(NodeGraph& graph);
	bool DrawParticleLifetimeCurves(GpuParticlesComponent& particles, bool size = true, bool color = true); // size curve / colour gradient, true while changed
	// Material Graph window (EditorSuite_MaterialGraph.cpp)
	/// A new material from one of kMaterialTemplates in Assets/Effects ("Fire 1" when "Fire" exists); "" without a project
	std::string CreateEffectMaterial(const std::string& name, const std::string& templateName);
	bool OpenMaterialGraph(const std::string& assetPath);
	bool SaveMaterialGraph();
	/// Commits a value still being typed and saves unsaved changes (before another file opens or the window closes)
	void FlushMaterialGraph();
	/// An edit builds a new shader: drops the pipelines of `oldKey` unless another file still uses them
	void ReleaseReplacedGraph(uint64_t oldKey, uint64_t newKey, GraphKind kind);
	/// The cached graph of either kind (GetEffectMaterial / GetParticleGraph)
	const EffectMaterialEntry* GetGraph(GraphKind kind, const std::string& assetPath);
	/// A new graph file of `kind` from one of its templates in Assets/Effects ("Fire 1" when "Fire" exists); "" without a project
	std::string CreateGraphFile(GraphKind kind, const std::string& name, const std::string& templateName);
	/// Puts the material on the selected object's GPU Particles (undoable)
	bool AssignMaterialToSelection(const std::string& assetPath);
	/// Gives the object a Mesh Material with this mesh graph (adds the component when missing); false for objects without a mesh
	bool AssignMeshGraph(uint32_t objectId, const std::string& assetPath);
	/// Make Unique: copies the graph in this object's `component.field` to "<name> (<object>)" next to it and points
	/// only this object at the copy (one undo step; the copy stays when it is undone). Returns the new path, "" when
	/// the slot is empty or the file cannot be copied.
	std::string MakeGraphUnique(uint32_t objectId, const char* component, const char* field);
	/// Sets a texture setting of a graph node and its GUID ("<param> Guid"), so a rename or move keeps it
	void SetMaterialTexture(GraphNode& node, const std::string& param, const std::string& assetPath);
	/// Texture settings follow their GUID to where the file is now (the graph file itself is not rewritten)
	void ResolveGraphTextures(NodeGraph& graph);
	/// Texture handles of a graph's slots (0 = the emitter's / object's own texture, or a file that was not found)
	std::vector<uint32_t> LoadGraphTextures(const std::vector<std::string>& textures, const char* label, const std::string& assetPath);
	/// Particle graphs: the list of their parameters (name, type, default) in the graph window
	void DrawGraphParametersPanel();
	std::string graphParameterProblem_; // why the last rename was refused
	/// Inspector row of GPU Particles / Trail: Edit Material, problems, New Material... (made from a template, given, opened)
	void DrawMaterialRow(GameObject& obj, char* material, size_t capacity);
	/// The Material Graph shows its material on a small cloud of particles (shares the asset preview target)
	bool MaterialPreviewActive() const;
	void SimulateMaterialPreview(ID3D12GraphicsCommandList* cmdList, double wallClock);
	/// The open mesh graph on the preview model (inside RenderPreviewPanel's target)
	void DrawMeshGraphPreview(ID3D12GraphicsCommandList* cmdList, Camera& camera);
	const PostProcess& PostEffects() const { return postProcess_; }
	// Script entry point: hidden instances go into the pool in ProcessPendingSpawns (no Initialize until they are spawned)
	bool QueuePrefabPrewarm(const char* prefabName, int count);
	void ProcessPendingPrewarms();

	// Runtime scene switching + save data (EditorSuite_Runtime.cpp)
	std::filesystem::path ResolveSceneRequest(const std::string& nameOrPath) const;
	void RequestSceneLoad(const std::string& nameOrPath); // deferred to the end of the frame
	/// LoadScene from scripts leaves this root object and its children in place (Play only; children: false)
	bool KeepAcrossScenes(uint32_t id);
	bool ProcessPendingSceneLoad();
	void RestoreRuntimeSceneOrigin();
	std::filesystem::path GetSaveDataPath() const;
	void SetSaveNumber(const std::string& key, double value);
	double GetSaveNumber(const std::string& key, double fallback);
	void SetSaveString(const std::string& key, const std::string& value);
	bool GetSaveString(const std::string& key, std::string& out);
	bool HasSaveKey(const std::string& key);
	void DeleteAllSaveData();

	// GameObject > Samples (EditorSuite_Samples.cpp)
	bool CreateSurvivorsDemo();
	/// Fixed load for performance runs: 300 chasing enemies + 500 bullets (scripts BenchScripts.*, not in the sample menu)
	bool CreateBenchmarkScene();
	/// Two GPU Particles objects, one with a material graph and one with a particle graph (export smoke test: --sample effects)
	bool CreateEffectGraphSample();
	/// Assets/Scenes/<Template>.scene.json: one effect template in front of the camera at dusk (`--sample tornado|firework`)
	bool CreateEffectTemplateSample(const std::string& templateName);
	bool CreateThirdPersonDemo();
	bool CancelPendingSpawn(uint32_t id);
	void ProcessPendingSpawns();
	void RetireScriptView(uint32_t id);
	void ClearRetiredScriptViews();

	/// fullRebuild = MSBuild /t:Rebuild (needed when old object files were built against another ScriptAPI.h)
	void TriggerScriptBuild(bool fullRebuild = false);
	static std::wstring ScriptBuildCommandLine(const std::filesystem::path& msbuildExe, const std::filesystem::path& vcxproj, bool fullRebuild);
	void PollScriptSourceWatcher(float deltaTime);
	/// Recompiles the Object3d shaders (or a named PSO owner) from `dir`; the old pipeline stays when anything fails (logged)
	bool ReloadShaders(const std::filesystem::path& dir);
	bool ReloadShaderOwner(const std::string& ownerName, const std::filesystem::path& dir);
	void EnsureShaderOwnersRegistered();
	/// Every 0.5 s: a changed .hlsl/.hlsli in RizealldayEngine/shaders (or ./shaders) is copied to ./shaders and reloaded
	void PollShaderWatcher(float deltaTime);
	void DrainScriptBuildLogs();
	void OpenFileInVisualStudio(const std::filesystem::path& filePath, int line = 0); // line > 0: the caret goes there
	std::filesystem::path ResolveGameScriptsDir() const;
	std::filesystem::path ResolveGameScriptsVcxproj() const;
	std::filesystem::path ResolveSolutionFilePath() const;
	std::string ResolveMsBuildExe();

	// Per-project scripts (EditorSuite_ProjectScripts.cpp): <project>/GameScripts/GameScripts.vcxproj builds
	// <project>/Library/Scripts/GameScripts.dll. Projects without it keep using the engine workspace scripts.
	/// <project>/GameScripts when the open project has its own scripts project, else empty
	std::filesystem::path ProjectScriptsDir() const;
	/// Folder with base/ScriptAPI.h: <install>/SDK/include in a packaged engine, <workspace>/RizealldayEngine in the source tree
	static std::filesystem::path ResolveEngineSdkDir();
	/// <install>/Templates in a packaged engine, <workspace>/Templates in the source tree
	static std::filesystem::path ResolveEngineTemplatesDir();
	/// Creates GameScripts/ (vcxproj, filters, dllmain.cpp, RizeEngine.props) and <Name>.sln in a project
	bool CreateProjectScripts(const std::filesystem::path& projectRoot, const std::string& projectName, std::string* error);
	/// (Re)writes GameScripts/RizeEngine.props with this PC's SDK path; true when it changed
	bool EnsureProjectScriptsProps();
	/// GameScripts.vcxproj (or .filters) text with every Scripts\*.cpp / *.h item replaced by one wildcard item, so a new
	/// script never edits the project file: no merge conflicts when two people add scripts, nothing to forget to commit
	static std::string UseScriptWildcards(const std::string& text, bool filters);
	/// Loads the DLL of the open project (or the workspace DLL) and builds it when it does not exist yet
	void SyncScriptModuleWithProject();
	/// True when there is no DLL yet, or a script source (Scripts/*.cpp, *.h) is newer than it (e.g. pulled from git
	/// while the editor was closed): the DLL does not hold those scripts.
	static bool ScriptsNeedRebuild(const std::filesystem::path& gameScriptsDir, const std::filesystem::path& dll);
	/// Adds Scripts\<name>.cpp / .h (the ones that exist) to the scripts vcxproj and .filters
	void AddScriptFilesToVcxproj(const std::vector<std::string>& classNames);
	/// Copies engine sample scripts (e.g. Survivors*) into a per-project scripts folder. True when they are there now.
	bool InstallSampleScripts(const std::string& prefix);

	// Engine update (EditorSuite_Update.cpp): Help > Install Engine Update... or a release zip dropped on the window
	/// Extracts the zip and opens the confirmation modal (false + log when it is not an engine package)
	bool BeginEngineUpdate(const std::filesystem::path& zip);
	void DrawEngineUpdateModal();
	void DrawAboutModal();
	void DrawHelpMenu();

	// Scene Management & Serialization (.scene.json)
	std::string SerializeSceneToString() const;
	bool DeserializeSceneFromString(const std::string& json);
	/// Sibling order of every object for the current Hierarchy order: the keys last loaded/saved where still in order (SiblingOrder.h)
	std::unordered_map<uint32_t, double> ComputeSiblingKeys() const;

	// Per-object / scene-settings JSON (shared by scene files and the undo system).
	// The void* parameters are SceneJson::Json* so this header does not depend on nlohmann/json.
	void WriteGameObjectJson(const GameObject& obj, void* outJson) const;
	void ReadGameObjectJson(const void* json, GameObject& obj);
	void WriteSceneSettingsJson(void* outJson) const;
	void ReadSceneSettingsJson(const void* json);
	bool SaveScene(const std::string& filePath);
	/// Hierarchy rename: renames the scene file (with its .meta) so Ctrl+S keeps the new name; an unsaved scene only changes where it will be saved
	bool RenameCurrentScene(const std::string& newName);
	bool LoadScene(const std::string& filePath);
	void NewScene();
	void DiscardUnsavedChanges();
	const std::string& GetCurrentSceneName() const { return currentSceneName_; }
	bool IsSceneDirty() const { return isSceneDirty_; }
	/// Inspector edits of an object that uses a .material.json go to the asset (every user follows). Edit mode only:
	/// values a script set during Play are not edits. writeNow = the widget was released.
	void SyncMaterialAsset(const PbrMaterialComponent& material, bool writeNow);
	void SetOnRequestTitleScene(std::function<void()> callback) { onRequestTitleScene_ = std::move(callback); }

	// Project Management & Native Folder Picker
	static std::string OpenNativeFolderDialog();
	// Asset import (EditorSuite_Import.cpp): copies files / folders into <project>/Assets without Explorer
	static std::vector<std::string> OpenNativeFilesDialog();
	/// Folder an imported file goes to: the Project panel folder when it is inside Assets/, else Assets/<Textures|Models|Audio|...>
	std::filesystem::path DefaultImportFolder(const std::filesystem::path& source) const;
	/// Copies `sources` (files or folders) into `targetDir` (empty = DefaultImportFolder per file), with companion files
	/// (.mtl + textures of .obj, .bin + images of .gltf, <name>.fbm of .fbx). Returns the imported project-relative paths.
	std::vector<std::string> ImportAssets(const std::vector<std::filesystem::path>& sources, const std::filesystem::path& targetDir = {});
	void ProcessPendingImports();
	/// Recent projects list (Project Hub, Open Project, File > Open Recent). True when a project was opened.
	bool DrawRecentProjectsList(float height);
	bool CreateNewProject(const std::string& parentFolder, const std::string& projectName);
	bool OpenProject(const std::string& folderPath);

	// Project-relative asset paths: stored relative to the project root (or the working directory
	// when no project is open) and resolved back to a loadable path when the asset is loaded
	std::string ToProjectRelativePath(const std::filesystem::path& path) const;
	std::string ResolveAssetPath(const std::string& path) const;
	std::filesystem::path GetScenesDirectory() const;
	std::string NormalizeScenePath(const std::string& input) const;
	void ResetEditorHistory();
	bool IsPathInsideProject(const std::filesystem::path& path) const;

	// Asset database (AssetDatabase.h, EditorSuite_AssetBrowser.cpp): GUIDs in .meta files keep references alive
	// across renames. AssetDb() follows currentProjectRoot_ (rescans when the project changes).
	AssetDatabase& AssetDb() const;
	/// Moves / renames an asset inside Assets/ and repoints every reference in the open scene
	bool MoveAssetAndUpdateReferences(const std::string& from, const std::string& to);
	bool DeleteAssetToRecycleBin(const std::string& path);
	/// Replaces `from` (file or folder prefix) with `to` in the asset paths of the open scene; returns the change count
	int RepointAssetReferences(const std::string& from, const std::string& to);

	// Project Hub (startup "create or open a project" popup) and recent-project list
	void DrawProjectHub();

	// Close confirmation: WinApp asks OnCloseRequested() on WM_CLOSE / File > Exit.
	// With unsaved scene changes it returns false and opens the Save / Don't Save / Cancel popup.
	bool OnCloseRequested();

	// Exported (standalone) games are recognised by the game_build.cfg the exporter writes next to the exe
	static constexpr const char* kExportedGameConfigFile = "game_build.cfg";
	static std::filesystem::path GetExecutableDirectory();
	static bool IsExportedGameFolder(const std::filesystem::path& dir);
	/// True when this process was started from an exported game folder (working dir or exe dir)
	static bool IsExportedGameLaunch();
	void DrawUnsavedChangesModal();
	bool showUnsavedCloseModal_ = false;
	/// Every editor action that replaces the open scene (New / Open Scene, Project double-click, open or create a project)
	/// goes through here: with unsaved changes it asks Save & Switch / Discard & Switch / Cancel first.
	/// Returns action()'s result when it ran now, true when it waits for the answer.
	bool RequestSceneSwitch(std::function<bool()> action);
	void DrawSceneSwitchModal();
	std::function<bool()> pendingSceneSwitch_;
	std::string sceneSwitchError_;
	std::string unsavedCloseError_;
	// Assets files made in this session are already on disk when the close popup asks; it lists them so
	// "Don't Save" can also send the checked ones to the recycle bin
	struct SessionFile { std::string path; bool remove = false; };
	std::vector<SessionFile> closeSessionFiles_;
	std::filesystem::path sessionAssetsRoot_;          // project whose start-of-session assets are remembered
	std::unordered_set<std::string> sessionStartGuids_; // GUIDs that existed then (moved files keep theirs)
	void NoteSessionStartAssets();
	std::vector<std::string> AssetsCreatedThisSession();
	void DiscardForClose(); // "Don't Save": recycle the checked session files and drop the auto-saved copy
	void LoadRecentProjects();
	void AddRecentProject(const std::filesystem::path& projectRoot);

	// Standalone Game Exporter & Preview Mode
	bool ExportStandaloneGame();
	/// Compiles the scripts (Release) for an export. False = failed; `outDll` stays empty when there is no scripts project.
	bool BuildScriptsForExport(std::filesystem::path& outDll);
	/// Folder with the Release exe + DLLs that exports are made from: <install>/Runtime, or bin/Release in the source tree
	std::filesystem::path ResolveRuntimeDir() const;
	bool IsStandaloneMode() const {
#ifdef USE_IMGUI
		return isStandaloneGameMode_ || isStandalonePreview_;
#else
		return true;
#endif
	}
	void SetStandaloneGameMode(bool enable) { isStandaloneGameMode_ = enable; }
	void ToggleStandalonePreview();

	// Undo / Redo (32-state in-memory ring buffer)
	/// Records what changed since the last recorded state as one undo command (call after every edit).
	void PushUndoSnapshot();
	void Undo();
	void Redo();
	/// Clears undo/redo and makes the current scene the new baseline (scene load, new scene, project switch).
	void ResetUndoHistory();

	// Built-in Playable 3D Tetris Template
	void LoadTetrisTemplate();
	void UpdateTetrisGame(float deltaTime, Input* input);
	void RestartTetrisGame();

#ifdef USE_IMGUI
	/// Headless self-tests (`--run-tests [filter]`, EditorSuite_Tests.cpp). Returns the number of failed tests.
	int RunSelfTests(const std::string& filter);
#endif
	/// Process exit code of a `--run-tests` run (0 = all passed, 1 = failures). Always 0 otherwise.
	static inline int sSelfTestExitCode = 0;

private:
	// Gives the self-tests (EditorSuite_Tests.cpp) access to private state
	friend struct EditorSuiteTestAccess;
	/// True while the self-tests run: nothing may touch the user's recent-project list
	bool isRunningTests_ = false;

	void UpdatePhysics(float deltaTime);
	bool BuildPhysicsBody(const GameObject& obj, Physics::BodyDesc& desc);
	std::shared_ptr<const Physics::TriangleMesh> LoadCollisionMesh(const GameObject& obj, const Vector3& scale);
	void SubmitPhysicsJoints();
	void SyncPhysicsForQueries();
	void RestoreSimulatedPoses();
	void ApplyRenderPoses(float alpha);
	void CalculateLightViewProjection();
	void RenderShadowPass(ID3D12GraphicsCommandList* cmdList, const Camera& camera);
	struct ShadowCascade {
		Matrix4x4 lightViewProjection{};
		float end = 0.0f;
		float depthScale = 1.0f;
		float normalScale = 1.0f;
	};
	int ComputeShadowCascades(const Camera& camera, ShadowCascade outCascades[4]);
	Model* ResolveMeshModel(const GameObject& obj);
	/// The Scene view object that owns the animation pose, created with its model when it does not exist yet
	/// (it used to appear only when the Scene view drew, so Initialize and the first frame had no bones). nullptr without a mesh.
	Object3d* EnsureEditObject3d(GameObject& obj);
	void RenderScene3D(ID3D12GraphicsCommandList* cmdList, Camera& camera, bool isEditView);
	/// Options > Theme: one of kEditorThemes (EditorTheme.h); unknown names get the first one
	void ApplyEditorTheme(const std::string& name);
	std::string editorTheme_;
	// Height of the Play/Build toolbar below the main menu bar; panels are laid out under it
	static constexpr float kTopBarHeight = 40.0f;
	static constexpr float kSceneTabsHeight = 28.0f; // scene tabs under the play bar (U7)
	void DrawMainMenuBar();
	void DrawTopPlayBar();
	void DrawHierarchyPanel();
	void DrawInspectorAndDetailsPanel();

	// Removable Inspector components (Transform and Scripts are handled separately)
	enum class ComponentKind { Mesh, BoxCollider, SphereCollider, Rigidbody, Camera, Light, AudioSource, Mapchip };
	// PasteComponent has no value list for these, so they cannot be copied
	static bool CanCopyComponentKind(ComponentKind kind) { return kind != ComponentKind::Mesh && kind != ComponentKind::Mapchip; }
	/// Component header with a close (x) button and a right-click "Remove Component" menu.
	/// A removal is only queued here and applied after the Inspector finished drawing.
	bool DrawComponentHeader(const char* label, ComponentKind kind, bool* enabled = nullptr);
	static const char* ComponentIcon(const ComponentInfo& info);
	void RemoveComponent(GameObject& obj, ComponentKind kind);
	int pendingComponentRemoval_ = -1; // ComponentKind queued by DrawComponentHeader, -1 = none
	std::string pendingDataComponentRemoval_; // data component name queued for removal, "" = none

	// Component registry glue (EditorSuite_Components.cpp) + built-in Inspector bodies (EditorSuite_InspectorComponents.cpp)
	static void RegisterBuiltinComponents();
	void DrawComponentInspectors(GameObject& obj);
	void DrawAddComponentMenuItems(GameObject& obj);
	void DrawDataComponentInspector(GameObject& obj, const ComponentInfo& info);
	void DrawMeshComponentInspector(GameObject& obj);
	void DrawBoxColliderComponentInspector(GameObject& obj);
	void DrawSphereColliderComponentInspector(GameObject& obj);
	void DrawRigidbodyComponentInspector(GameObject& obj);
	void DrawCameraComponentInspector(GameObject& obj);
	void DrawLightComponentInspector(GameObject& obj);
	void DrawAudioSourceComponentInspector(GameObject& obj);
public:
	// By registry name, built-in or data component. Add/Remove record undo like the Inspector does.
	bool HasComponentByName(const GameObject& obj, const std::string& name) const;
	bool AddComponentByName(GameObject& obj, const std::string& name);
	bool RemoveComponentByName(GameObject& obj, const std::string& name);
	bool CopyComponent(const GameObject& obj, const std::string& name);
	bool PasteComponent(GameObject& obj, const std::string& name);
	bool HasCopiedComponent(const std::string& name = "") const;
	// "components" object of a scene entry (Json* kept opaque like WriteGameObjectJson)
	void WriteDataComponentsJson(const GameObject& obj, void* outObjectJson) const;
	void ReadDataComponentsJson(const void* objectJson, GameObject& obj) const;
private:
	void DrawViewportsPanel();
	void DrawProjectAndConsolePanel();
	void DrawCppScriptGeneratorModal();
	void DrawNewProjectModal();
	void DrawOpenProjectModal();
	void DrawBuildSettingsModal();
	void DrawSaveSceneAsModal();
	void DrawOpenSceneModal();
	void DrawSkyboxSettingsUI();
	void DrawPostProcessSettingsUI();
	void RefreshAvailableCubemaps();
	void DrawTetrisHUD(const ImVec2& vpPos, const ImVec2& vpSize);
	void SelectAssetForPreview(const std::filesystem::path& assetPath);
	void ReleasePreviewResources();

	// Viewport Overlays and Gizmos
	void DrawSceneViewOverlays(const ImVec2& vpPos, const ImVec2& vpSize);
	void DrawInteractiveSceneImage(const ImVec2& size); // Scene image + camera controls + gizmos (Scene tab, Dual Split)
	void AcceptSceneViewDrop(const ImVec2& imgPos, const ImVec2& size);
	void HandleSceneViewMouse(const ImVec2& imgPos, const ImVec2& size, bool hovered);
	bool PickableInScene(const GameObject& obj, size_t index) const;
	struct ScenePress { bool active = false; bool boxing = false; float startX = 0.0f; float startY = 0.0f; };
	ScenePress scenePress_;
	float lastPickX_ = -1e9f; // where the last click selected (a second click there goes one object deeper)
	float lastPickY_ = -1e9f;
	float sceneCameraSpeed_ = 8.0f; // fly speed in m/s (scroll over the orientation widget)
	int gameAspectChoice_ = 0;      // ScenePicking::GameAspectValue: 0 = Free
	void DrawFloatingToolStrip(const ImVec2& vpPos, const ImVec2& vpSize);
	void DrawOrientationCompass(const ImVec2& vpPos, const ImVec2& vpSize);
	static ImVec2 OrientationWidgetCenter(const ImVec2& vpPos, const ImVec2& vpSize);
	void DrawFloatingBottomBar(const ImVec2& vpPos, const ImVec2& vpSize);
	void DrawTransformGizmo(const ImVec2& vpPos, const ImVec2& vpSize);
	void DrawColliderWireframes(const ImVec2& vpPos, const ImVec2& vpSize);
	void DrawCameraFrustum(const ImVec2& vpPos, const ImVec2& vpSize, const GameObject& camObj);
	void DrawLightGizmo(const ImVec2& vpPos, const ImVec2& vpSize, const GameObject& lightObj);
	void DrawParticleShapeGizmo(const ImVec2& vpPos, const ImVec2& vpSize, const GameObject& obj);

	// 3D Math Projection Helper
	bool WorldToScreen(const Vector3& worldPos, const Camera& cam, const ImVec2& vpPos, const ImVec2& vpSize, ImVec2& outScreenPos, float& outDepth);

	// Hazel-style Vec3 UI control with Reset buttons for X, Y, Z
	bool DrawVec3Control(const std::string& label, Vector3& values, float resetValue = 0.0f, float columnWidth = 85.0f, float displayScale = 1.0f, const char* overrideKey = nullptr);
	void DrawPrefabOverrideSideline(GameObject& obj, const char* overrideKey);

	// Hierarchy Popup Menu
	void DrawHierarchyCreationMenu();

	// Mapchip Editor inside Inspector / Details
	void DrawMapchipInspectorSection();
	bool SaveMapchipCSV(const std::string& filePath);
	bool LoadMapchipCSV(const std::string& filePath);
	/// CSV file of the Mapchip editor: the typed path (relative = inside the open project), or Assets/Levels/<scene>.csv
	std::filesystem::path MapchipCsvPath() const;
	/// Replaces the children Build made last time with one object per Wall / Spike / Spawn / Goal tile
	bool BuildMapchipObjects(uint32_t mapId);
	/// The default 15x10 grid with a floor row and the built-in tile set (new scenes and scenes saved without mapchip data)
	void ResetMapchip();
	/// New grid size (cols/rows 1..kMaxMapchipSide, layers 1..kMaxMapchipLayers, -1 = keep): cells that still fit keep
	/// their tile, new ones are Empty. One undo step.
	bool ResizeMapchip(int cols, int rows, int layers = -1);
	static constexpr int kMaxMapchipSide = 256;
	static constexpr int kMaxMapchipLayers = 64;
	/// Copies the edited layer onto the next one (adding a layer when it is the last) and edits that one
	bool CopyMapchipLayerToNext();
	void ClearMapchipLayer(); // empties the edited layer
	std::vector<std::vector<int>>& EditedMapchipLayer() { return mapLayers_[mapEditLayer_]; }
	/// True when the last Build made objects from the grid as it is now
	bool MapchipBuildIsCurrent() const { return mapBuiltRevision_ == mapGridRevision_; }
	void MarkMapchipChanged() { ++mapGridRevision_; }
	/// Tile set of the open scene: "Assets/..." path of a .tileset.json, empty = MapchipTileSet::Default()
	bool UseMapchipTileSet(const std::string& path); // false (built-in set, logged) when the file cannot be read
	bool CreateMapchipTileSet(const std::string& path); // writes the current set to a new file and uses it
	bool SaveMapchipTileSet();                          // writes the current set to its file
	/// Removes a tile kind and turns its cells into Empty (one undo step for the grid). Returns the cells cleared.
	int RemoveMapchipTileKind(int id);
	int CountMapchipTiles(int id) const;
	void DrawMapchipTileSetWindow();
	bool showTileSetWindow_ = false;
	int pendingTileRemoveId_ = 0;        // kind waiting for the "used in N cells" confirmation
	char newTileSetPathBuf_[256] = "";

	// Asset Browser File System helpers
	void RefreshAssetBrowser();
	/// Project panel: opens a folder and records it for Back / Forward
	void NavigateAssetFolder(const std::filesystem::path& dir);
	/// Double-click on a file in the Project panel (scene, shader, script, graph, prefab)
	void OpenAssetEntry(const std::filesystem::path& file);

	// C++ Class Generator I/O
	bool GenerateCppScriptFiles(const std::string& className, const std::string& folderPath, bool includeCollision);

	void LogMessage(const std::string& msg, int logType = 0); // 0: Info, 1: Warning, 2: Error

private:
	DirectXCommon* dxCommon_ = nullptr;
	Camera* gameCamera_ = nullptr;
	Camera editorCamera_{};
	LightGroup* lights_ = nullptr;
	Input* currentInput_ = nullptr;
	float currentDeltaTime_ = 0.016f;  // scaled by timeScale_ while the game runs
	float unscaledDeltaTime_ = 0.016f;
	// Game feel (EditorSuite_ScriptQueries.cpp): ShakeCamera / Hitstop from scripts
	float shakeStrength_ = 0.0f;
	float shakeDuration_ = 0.0f;
	float shakeLeft_ = 0.0f;
	float shakeTime_ = 0.0f;
	float hitstopLeft_ = 0.0f;
	ImpactPulse impactPulse_{};
	float impactLeft_ = 0.0f;
	float ImpactFade() const { return impactLeft_ > 0.0f && impactPulse_.seconds > 0.0f ? impactLeft_ / impactPulse_.seconds : 0.0f; }
	void UpdateImpactPulse(float realDeltaTime);
	// Screen effects go to the Game view's PostProcess and to the Scene view preview's
	/// `paramCount` < all: only the first values are given (scripts give 16); a graph keeps its defaults (or the slot's values) for the rest
	bool SetScreenEffectInViews(int slot, const std::wstring& shaderFile, const float params[PostProcess::kScreenEffectParams], std::string* error,
		int paramCount = PostProcess::kScreenEffectParams);
	void ClearScreenEffectInViews(int slot);
	// Slots that show a screen graph (.vfxscreen.json): an edit of the file shows at once, a graph that breaks clears the slot
	struct ScreenGraphSlot {
		std::string asset;  // "" = the slot shows a shader file (or nothing)
		uint64_t key = 0;   // the compiled version shown
		float params[PostProcess::kScreenEffectParams] = {};
		float intensity = 1.0f; // SetScreenEffectIntensity: kept when the slot is set again
	};
	ScreenGraphSlot screenGraphSlots_[PostProcess::kMaxScreenEffects];
	bool ApplyScreenGraphSlot(int slot, std::string* error);
	void RefreshScreenGraphSlots();
	void ClearAllScreenEffects();
	// The scene's own screen effects (Environment > Screen Effects): passes 0.. of both views, before the slots, saved in the scene
	std::vector<SceneScreenEffect> sceneScreenEffects_;
	std::vector<SceneScreenEffect> playModeSceneScreenEffects_;
	/// Pass `pass` of both views shows `file` (a screen graph or a shader file name); false (pass cleared) when it cannot
	bool ApplyScreenEffectPass(int pass, const std::string& file, const float params[PostProcess::kScreenEffectParams], float intensity, float wipe);
	/// Every frame: the scene's stack, the objects' Screen Effect components, then the Effect Studio's preview of an open screen graph
	void ApplySceneScreenEffects();
	/// Index of `file` in the scene's stack, -1 when it is not there
	int SceneScreenEffectIndex(const std::string& file) const;
	/// Adds `file` at the end of the scene's stack (a graph's parameters start at their defaults); -1 when the stack is full
	int AddScreenEffectToScene(const std::string& file);
	void RemoveScreenEffectFromScene(int index);
	void MoveScreenEffectInScene(int index, int delta);
	/// The project's screen graphs, then the engine's ScreenEffect shaders: what the stack and the component offer
	std::vector<std::string> ScreenEffectChoices();
	// Screen Effect components (EditorSuite_ScreenEffects.cpp): passes kFirstComponentPass.. by Priority, after the stack
	void ApplyComponentScreenEffects(const std::string& preview);
	/// How much of an object's Screen Effect shows now: Intensity (or the Timeline's) x its Effect Curves x its effect's
	/// timing x the Game camera's distance. 0 = not drawn.
	float ScreenEffectAmount(const GameObject& obj, const ScreenEffectComponent& c);
	std::vector<uint32_t> screenEffectComponentsDrawn_; // ids drawn this frame, in drawing order
	std::unordered_map<uint32_t, float> screenEffectIntensityOverrides_; // Timeline "Screen Intensity" (cleared with the scripts' state)
	// Scripts (API v19)
	bool SetScreenEffectSlotParameter(int slot, const std::string& name, const Vector4& value);
	bool SetScreenEffectSlotIntensity(int slot, float intensity);
	// Effect Studio: the open screen graph shows in the views, right of the Before / After line
	bool screenPreviewOn_ = true;
	float screenPreviewSplit_ = 0.5f;
	/// The screen graph the Effect Studio previews in the views, "" when none
	std::string ScreenPreviewAsset() const;
	double physicsAccumulator_ = 0.0; // leftover time for the next fixed physics step
	std::unique_ptr<Physics::PhysicsWorld> physicsWorld_; // created on first use
	bool physicsQueryDirty_ = true; // objects may have moved since the physics world last saw them
	std::unordered_map<std::string, std::shared_ptr<const Physics::TriangleMesh>> collisionMeshes_; // by model path + scale
	struct RenderPose {
		Vector3 previousPosition{};
		Quaternion previousRotation = Quaternion::Identity();
		Vector3 simPosition{};
		Quaternion simRotation = Quaternion::Identity();
		Vector3 shownPosition{}; // the blended pose written into the object: a later write (root motion, Timeline) is the difference
		Quaternion shownRotation = Quaternion::Identity();
	};
	std::unordered_map<uint32_t, RenderPose> renderPoses_; // rigidbodies; simulated pose kept while the blended one is shown
	bool renderPosesApplied_ = false;
	// Navigation mesh for FindPath, built from static colliders on first use (EditorSuite_ScriptQueries.cpp)
	NavMesh navMesh_;
	bool navMeshValid_ = false;
	bool navOpenField_ = false; // no static collider at all: every way is open
	float navCellSize_ = 0.5f;
	float navAgentRadius_ = 0.4f;
	// Input actions
	InputActions inputActions_ = InputActions::Defaults();
	std::filesystem::path inputActionsRoot_;
	bool showInputActionsWindow_ = false;
	std::optional<InputActions> inputWindowWorking_; // edited copy in Options > Input Actions
	std::filesystem::path inputWindowRoot_;
	std::string inputCaptureAction_; // waiting for a key to bind to this action
	bool inputWindowDirty_ = false;
	char inputNewActionBuf_[64] = "";
	float timeScale_ = 1.0f;           // set by scripts (SetTimeScale); reset when Play starts/stops
	double gameTime_ = 0.0;            // scaled seconds since Play started
	// Where the Game view image was drawn last frame (x, y, width, height in client pixels); 0 width = unknown
	float gameViewRect_[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	void RecordGameViewRect(float x, float y, float w, float h) {
		gameViewRect_[0] = x; gameViewRect_[1] = y; gameViewRect_[2] = w; gameViewRect_[3] = h;
		gameViewAspect_ = ViewAspect(w, h, gameViewAspect_);
	}
	// Width / height of the box each view was drawn in last frame: the cameras use it, so a view never looks
	// squashed when its box is not 16:9 (Dual Split, a resized panel). The targets stay 1920x1080.
	float sceneViewAspect_ = 16.0f / 9.0f;
	float gameViewAspect_ = 16.0f / 9.0f;
	/// Pure helper (tested): w / h, or `fallback` for an empty or degenerate box
	static float ViewAspect(float w, float h, float fallback) { return (w >= 1.0f && h >= 1.0f) ? w / h : fallback; }
	// Mouse position inside the Game view in pixels (0,0 = top-left); false if the mouse is outside or the view is hidden
	bool GetGameViewMousePosition(float& outX, float& outY, float& outW, float& outH) const;
	// Intersects the game camera's ray through the mouse with the horizontal plane y = planeY
	bool GetMouseWorldOnPlane(float planeY, Vector3& outPoint) const;
	bool ScreenPointToRay(const Vector2& canvasPos, Vector3& outOrigin, Vector3& outDirection) const;
	bool WorldToCanvas(const Vector3& worldPos, Vector2& outCanvasPos) const;
	// Cursor lock requested by a script; applied every frame while the window has focus (EditorSuite_ScriptQueries.cpp)
	bool cursorLocked_ = false;
	bool cursorHidden_ = false;
	bool MouseInputAllowed() const; // locked, or inside the game view
	void UpdateCursorLock();

	// Script callbacks. Editor builds turn a crash in a script into a stopped Play session; Release keeps the crash dump.
#ifdef USE_IMGUI
	static bool RunScriptGuarded(void (*fn)(void*), void* ctx, unsigned long& outCode);
	void OnScriptFault(ScriptBase* instance, uint32_t objectId, const char* callback, unsigned long code);
	void HandleScriptFault(); // at a safe point in Update: stop Play, restore the scene, reload the DLL
	bool scriptFaultPending_ = false;
	std::string scriptFaultMessage_;
	int scriptFaultCount_ = 0;
#endif
	template <typename F>
	void CallScript(ScriptBase* instance, uint32_t objectId, const char* callback, F&& fn)
	{
#ifdef USE_IMGUI
		if (scriptFaultPending_) return; // nothing else runs until the session is stopped
		using Fn = std::remove_reference_t<F>;
		unsigned long code = 0;
		if (!RunScriptGuarded([](void* ctx) { (*static_cast<Fn*>(ctx))(); }, &fn, code)) {
			OnScriptFault(instance, objectId, callback, code);
		}
		FlushScriptViewEdits();
#else
		(void)instance; (void)objectId; (void)callback;
		fn();
		FlushScriptViewEdits();
#endif
	}
public:
	/// Pure helpers (tested): the Material Icon a Hierarchy row / a Project panel file shows (EditorIcons.h)
	// Command palette (Ctrl+K, EditorSuite_CommandPalette.cpp)
	struct PaletteCommand {
		std::string label;    // English: the Tr key
		std::string shortcut;
		std::function<void()> run;
	};
	std::vector<PaletteCommand> PaletteCommands();
	void OpenCommandPalette();  // gathers commands, scenes, objects and assets
	void DrawCommandPalette();
	bool RunPaletteItem(const CommandPalette::Item& item, bool openAsset = false);
	bool commandPaletteOpen_ = false;
	bool commandPaletteJustOpened_ = false;
	char commandPaletteBuf_[128] = "";
	int commandPaletteSelection_ = 0;
	std::vector<CommandPalette::Item> commandPaletteItems_;
	std::vector<PaletteCommand> commandPaletteCommands_;
	static const char* HierarchyIcon(const GameObject& obj);
	/// Studio windows share one toolbar look (U6): a strip with [icon Title | asset (dot = unsaved)], then the
	/// window's own tools as icon buttons. End closes the strip.
	static void BeginStudioToolbar(const char* icon, const char* title, const std::string& asset, bool unsaved);
	static void EndStudioToolbar();
	static bool StudioToolButton(const char* icon, const char* id, const char* tooltip, bool enabled = true);
	/// Hierarchy type filter (U4): which objects a filter shows. The order is the filter menu's.
	enum class HierarchyFilter { All, Mesh, Prefab, Light, Camera, Vfx, UI, Count };
	static bool HierarchyFilterMatches(const GameObject& obj, HierarchyFilter filter);
	HierarchyFilter hierarchyFilter_ = HierarchyFilter::All;
	/// Multi-object editing (U4): what the Inspector does to the primary object between Begin and End also happens to
	/// every other selected object (per field / per axis, the prefab-override diff), recorded as one undo step.
	void BeginMultiEdit();
	void EndMultiEdit();
	/// Inspector: the value (key as in prefab overrides: "isStatic", "translation/0", "rotation/1") differs across the selection
	bool IsMixedInSelection(const std::string& key) const;
	/// A dash after the last item when the key differs across the selection (for widgets without a mixed state)
	void DrawMixedMark(const char* key);
	/// Drop target on the last item for a file dragged from the Project panel; true when one was dropped into path
	static bool AcceptAssetPathDrop(std::string& path);
	struct MultiEditState {
		bool active = false;
		uint32_t sourceId = 0;
		std::string before; // the primary's JSON when the Inspector started drawing
		std::vector<std::string> mixed;
	};
	MultiEditState multiEdit_;
	bool deferUndoPush_ = false;   // set while a multi-edit frame runs: the Inspector's PushUndoSnapshot waits for EndMultiEdit
	bool undoPushDeferred_ = false;
	/// One component card header: [arrow icon name ....... [x] enabled  more]. menu draws the card's menu items.
	/// Returns whether the card is open.
	bool DrawComponentCard(const char* label, const char* icon, bool* enabled, const std::function<void()>& menu);
	static const char* AssetIcon(const std::string& filename);
	/// Pure helper (tested): the window of an exported game whose client is clientWidth x clientHeight, centred in the work area.
	/// frame = AdjustWindowRect of an empty rect (borders). A client that does not fit shrinks with its aspect ratio kept.
	static RECT GameWindowRect(int clientWidth, int clientHeight, const RECT& frame, const RECT& workArea);
	// Pure helper (tested): ray through NDC (x right, y up) intersected with y = planeY
	static bool ScreenRayToPlaneY(const Matrix4x4& viewProjection, float ndcX, float ndcY, float planeY, Vector3& outPoint);
private:
	DXCManager dxc_{};

	RenderTexture editViewRT_{};
	RenderTexture gameViewRT_{};
	RenderTexture modelPreviewRT_{};
	// Every view renders linear HDR here; PostProcess resolves it into the 8-bit targets above (Release: the back buffer)
	RenderTexture editSceneRT_{};
	RenderTexture gameSceneRT_{};
	RenderTexture previewSceneRT_{};
	// Which views the last DrawEditorUI showed: RenderViewports skips the other one (self-tests render both)
	bool sceneViewShown_ = true;
	bool gameViewShown_ = true;
	bool sceneViewRenderedThisFrame_ = false; // the Game view can take skinned poses from the Scene view's objects
	uint32_t gameSceneSrvIndex_ = DirectXCommon::kInvalidSrvIndex;
	uint32_t gameDepthSrvIndex_ = DirectXCommon::kInvalidSrvIndex;
	void InitializeGameSceneTarget(uint32_t width, uint32_t height);
	void CaptureScreen();
	void ReleaseCapturedScreen();
	bool IsScreenCaptured() const;
	void ResetExposure();
	void ResetVolumetricFogHistory();
	void CollectFogVolumes(std::vector<FogVolumeGPU>& out) const;
	float GetCurrentExposure() const;
	void SetTimeOfDay(float hours);
	float GetTimeOfDay() const { return skybox_.GetProcedural().timeOfDay; }
	void SyncSunToTimeOfDay();
	bool NeedsReleaseSceneGbuffer() const;
	struct SceneSubsurfaceInfo {
		bool active = false;
		float strength = 0.0f;
		Vector3 color{ 1.0f, 0.35f, 0.2f };
	};
	SceneSubsurfaceInfo ScanSceneSubsurface() const;
	D3D12_GPU_DESCRIPTOR_HANDLE RenderCharacterDepthPrepass(ID3D12GraphicsCommandList* cmdList, const Camera& camera, RenderTexture& target, uint32_t viewIndex, bool evaluateBones);
	D3D12_GPU_DESCRIPTOR_HANDLE BindViewTextures(uint32_t viewIndex, const RenderTexture& target, bool includeOpaqueCopy = false, ID3D12Resource* historyRes = nullptr);
	ViewTextures viewTextures_{};
	D3D12_GPU_DESCRIPTOR_HANDLE lastViewTables_[ViewTextures::kMaxViews]{};
	bool viewHasCharacterDepth_[2]{};
	SceneGbuffer::ViewMode sceneViewMode_ = SceneGbuffer::ViewMode::Lit; // Edit only, not saved
	PostProcess postProcess_{};
	PostProcess scenePostProcess_{}; // Scene view preview of the game look (editor only)
	VolumetricFog volumetricFog_[2]{}; // 0 = Scene view, 1 = Game view (Ticket 24)
	uint32_t taaFrameIndex_[2]{};      // Halton(2, 3) 8-sample jitter index per view (Ticket 25)
	bool taaJitterApplied_[2]{};
	Vector3 lastTaaCamPos_[2]{};
	Vector3 lastTaaCamFwd_[2]{};
	bool hasLastTaaCam_[2]{};
	bool scenePostPreview_ = false;   // off by default: it costs a second post-process pass
	ImpactPulse impactPulseTest_{}; // Environment > Impact Pulse test values
	EnvironmentProbe environmentProbe_{};
	bool enableInstancing_ = true;
	struct MaterialAssetEntry {
		PbrMaterialComponent values;
		bool dirty = false;
		bool failed = false;
	};
	bool playModeStartDirty_ = false; // isSceneDirty_ when Play started: Stop gives it back
	std::unordered_map<std::string, MaterialAssetEntry> materialAssets_; // by asset path; every object using one follows it
	std::unordered_map<std::string, EffectMaterialEntry> graphCaches_[kGraphKindCount]; // by GraphKind, then asset path
	float graphShaderTime_ = 0.0f; // what graphs read as time this frame: Game time in Play, Wall clock in Edit
	// Script (and Timeline) values of graph parameters: object id -> component name -> parameter name -> value
	std::unordered_map<uint32_t, std::map<std::string, std::map<std::string, Vector4>>> effectParameterOverrides_;
	/// The script values for one component of an object, nullptr when there are none
	const std::map<std::string, Vector4>* GraphParameterOverrides(uint32_t objectId, const char* component) const;
	/// Reads a graph file when it changed since the last look; false = nothing new (entry keeps its state or says why)
	bool ReloadGraphFile(EffectMaterialEntry& entry, const std::string& assetPath, const char* label, NodeGraph& graph);
	/// The top-level HLSL of the shader files `graph` calls (FormatGraphPreamble); records them in entry.shaderFiles
	std::string GraphShaderPreamble(const NodeGraph& graph, EffectMaterialEntry& entry);
	std::unordered_map<std::string, uint32_t> materialTextures_;
	const PbrMaterialComponent* FindMaterialAsset(const std::string& assetPath);
	bool WriteMaterialAssetFile(const std::string& assetPath, const PbrMaterialComponent& values);
	void SaveMaterialAsset(GameObject& obj, PbrMaterialComponent& material);
	uint32_t LoadMaterialTexture(const char* assetPath, bool linear);
	bool ApplyPbrMaterial(GameObject& obj, Material& material, MaterialMaps& maps, uint32_t& albedoHandle);
	bool ApplyStylizedMaterial(GameObject& obj, Material& material, MaterialMaps& maps, const Camera& camera);
	PostProcessSettings postSettings_{}; // saved per scene
	PostProcessSettings playModePostSettings_{};
	float playModeTimeOfDay_ = 12.0f;
	Camera previewCamera_{};
	std::unique_ptr<LightGroup> previewLights_;
	std::unique_ptr<Model> previewModel_;
	std::unique_ptr<Object3d> previewObject3d_;
	std::string currentPreviewAssetPath_ = "";
	uint32_t currentPreviewTextureHandle_ = 0;
	uint32_t previewVertexCount_ = 0;
	uint32_t previewTriangleCount_ = 0;
	float previewModelScale_ = 1.0f;
	Vector3 previewModelOffset_ = { 0.0f, 0.0f, 0.0f };
	float previewRotationY_ = 0.0f;
	bool focusDetailsTab_ = false;
	Skybox skybox_{};
	bool showProfiler_ = false;
	void DrawProfilerWindow();
	int selectedCubemapIndex_ = 0;
	std::vector<std::string> availableCubemaps_;
	ShadowMap shadowMap_{};
	WorldTransform shadowWorldTransform_{};
	Matrix4x4 lightViewProjectionMatrix_{};

	EditorSceneState sceneState_ = EditorSceneState::Edit;

	// GameObjects
	std::vector<GameObject> gameObjects_;
	std::unordered_map<uint32_t, size_t> idIndexCache_; // see FindGameObjectIndexById
	int selectedObjectIndex_ = 0;
	std::vector<uint32_t> extraSelection_; // multi-select beyond the primary, by id (EditorSuite_Selection.cpp)
	uint32_t nextObjectId_ = 1;
	char hierarchySearchBuf_[128] = "";
	std::vector<int> pendingDeletes_;
	int pendingDuplicateIndex_ = -1;
	// Hierarchy cycle warning guard (one log per cycle set) and rigidbody-on-child warning guard
	bool hierarchyCycleWarned_ = false;
	std::unordered_set<uint32_t> childRigidbodyWarned_;
	std::unordered_set<uint32_t> mixedTriggerWarned_;

	// Objects instantiated by scripts are queued here and created at a safe point,
	// so gameObjects_ never reallocates while a script callback is running.
	struct PendingSpawn {
		uint32_t id = 0;
		std::string name;
		int primitiveType = 0;
		std::string prefabName;  // non-empty: instantiate this prefab instead of a primitive
		bool reusePooled = false; // id refers to an existing, despawned prefab instance
	};
	std::vector<PendingSpawn> pendingSpawns_;
	std::vector<std::pair<std::string, int>> pendingPrewarms_;

	// Prefabs (EditorSuite_Prefabs.cpp). Files: <project>/Assets/Prefabs/<Name>.prefab.json
public:
	struct PrefabCache; // parsed prefab JSON by name (defined in the .cpp)
private:
	std::shared_ptr<PrefabCache> prefabCache_;
	std::unordered_map<std::string, std::vector<uint32_t>> prefabPools_; // despawned root ids per prefab
	std::vector<uint32_t> pendingDespawns_;

	// Runtime scene switching (EditorSuite_Runtime.cpp)
	std::string pendingSceneLoad_;
	std::unordered_set<uint32_t> persistentIds_; // KeepAcrossScenes roots, cleared on Play / Stop
	bool runtimeSceneSwitched_ = false; // editor Play mode loaded another scene; Stop restores the origin
	std::string runtimeOriginScenePath_;
	std::string runtimeOriginSceneName_;
	std::string runtimeOriginSettings_;
	bool runtimeOriginDirty_ = false;

	// Save data (loaded lazily, written on change)
	void EnsureSaveDataLoaded();
	void WriteSaveData();
	std::string saveDataLoadedFrom_;
	std::map<std::string, double> saveNumbers_;
	std::map<std::string, std::string> saveStrings_;
	// Set while ProcessPendingSpawns() runs: skips undo snapshots, selection changes and per-object logs
	bool isSpawningFromScript_ = false;

	// Scene State & Serialization
	std::string currentSceneName_ = "SampleScene";
	std::string currentScenePath_ = "Assets/Scenes/SampleScene.scene.json";
	bool isSceneDirty_ = false;
	bool isEditingSceneName_ = false;
	bool focusSceneNameEdit_ = false; // the rename field takes the keyboard on its first frame
	char sceneNameEditBuf_[128] = "SampleScene";

	// Scene Modals
	bool showSaveSceneAsModal_ = false;
	char saveSceneAsPathBuf_[256] = "Assets/Scenes/SampleScene.scene.json";
	bool showOpenSceneModal_ = false;
	char openScenePathBuf_[256] = "Assets/Scenes/SampleScene.scene.json";
	std::function<void()> onRequestTitleScene_;

	// Undo / Redo System (32-state ring buffer storing JSON scene string)
	// ---- Command-based undo ----
	// A command stores only the GameObjects that were created / deleted / modified (as their scene JSON),
	// plus the scene settings (skybox, mapchip) when they changed. Undo/Redo patch just those objects.
	struct UndoObjectChange {
		uint32_t id = 0;
		int indexBefore = -1;   // position in gameObjects_ before the edit (-1: did not exist)
		int indexAfter = -1;    // position after the edit (-1: deleted)
		std::string before;     // JSON before (empty when created)
		std::string after;      // JSON after (empty when deleted)
	};
	struct UndoCommand {
		std::vector<UndoObjectChange> changes;
		std::string settingsBefore;  // empty when the scene settings did not change
		std::string settingsAfter;
		double timeSeconds = 0.0;    // when it was recorded (used to merge continuous drags)
	};
	struct UndoSceneState {
		std::vector<uint32_t> order;                          // object ids in gameObjects_ order
		std::unordered_map<uint32_t, std::string> objects;    // id -> object JSON
		std::string settings;                                 // skybox + mapchip JSON
	};
	UndoSceneState CaptureUndoState() const;
	void ApplyUndoCommand(const UndoCommand& cmd, bool undo);

	std::vector<UndoCommand> undoCommands_;
	std::vector<UndoCommand> redoCommands_;
	std::vector<UndoCommand> prefabModeUndo_; // the scene's history while a prefab is open
	std::vector<UndoCommand> prefabModeRedo_;
	UndoSceneState undoBaseline_;
	bool undoMergeAllowed_ = false; // false right after Undo/Redo/reset so the next edit starts a new command
	bool undoPushPending_ = false;  // an edit was made that PushUndoSnapshot() has not recorded yet
	static constexpr size_t kMaxUndoCommands = 200;
	// Edits of the same objects closer together than this are merged into one command (e.g. one slider drag)
	static constexpr double kUndoMergeWindowSeconds = 0.6;

	// Standalone Game Exporter & Preview Mode
	bool isStandaloneGameMode_ = false;
	bool isStandalonePreview_ = false;
	bool showBuildSettingsModal_ = false;
	char buildOutputDirBuf_[512] = "Build";
	std::filesystem::path exportRuntimeDirOverride_; // self-tests only
	// `--smoke-frames <N>`: run N frames, write smoke_result.txt, exit 0 / 1 (Tools/SmokeTestExport.ps1)
	static constexpr const char* kSmokeResultFile = "smoke_result.txt";
	int smokeFramesLeft_ = 0;
	std::string smokeError_;
	void FinishSmokeRun();
	void RecordSmokeFrame();
	std::string SmokeTimingReport() const;
	int smokeFrameIndex_ = 0;
	std::vector<float> smokeFrameMs_;
	std::map<std::string, double> smokeScopeMs_;
	uint32_t smokeDrawCalls_ = 0;
	char buildGameTitleBuf_[128] = "RizealldayGame";
	int buildResolutionIndex_ = 0; // 0: 1920x1080, 1: 1280x720, 2: 2560x1440
	bool buildFullscreen_ = false;
	char buildStartupSceneBuf_[256] = "Assets/Scenes/SampleScene.scene.json";

	// New / Open Project Wizard State
	bool showNewProjectModal_ = false;
	bool newProjectInitGit_ = true;        // New Project: git init + first commit
	std::string projectEngineWarning_;     // project.json names a newer engine than this editor
	/// A project saved by a newer engine is read-only: this editor would drop what it does not know when saving
	bool ProjectIsReadOnly() const { return !projectEngineWarning_.empty(); }
	/// Every write of a shared project file (scene, prefab, asset, project setting) goes here: refused in a read-only
	/// project, written through a temporary file so a crash or a full disk never leaves half a file for git
	bool WriteProjectFile(const std::filesystem::path& file, std::string_view data);
	std::filesystem::path readOnlyRefusedFile_;
	/// On project open in a git working tree: .gitattributes + .gitignore lines and the local git config of the scene merge driver
	void InstallMergeDriver();
	bool mergeDriverInstallInTests_ = false; // self-tests must never touch the git config of the repository they run in
	bool gitMissingLogged_ = false;
	bool mergeDriverChecked_ = false; ///< false while the project is not in a git working tree yet (git init after opening it)
	// Branch menu (EditorSuite_GitBranch.cpp)
	std::string gitBranch_;                 ///< label; empty = no button (no git, or not a working tree)
	std::filesystem::path gitHeadRoot_;     ///< project whose .git/HEAD time is gitHeadTime_
	std::filesystem::file_time_type gitHeadTime_{};
	GitBranches::List gitBranchList_;       ///< read when the menu opens
	std::string gitBranchError_;            ///< why the last switch / new branch failed ("" = it worked)
	std::string pendingBranchSwitch_;       ///< waits for the unsaved-changes choice
	bool showBranchSaveModal_ = false;
	bool showBranchErrorModal_ = false;
	bool gitBranchCanKeepAside_ = false;    ///< the last refusal was "local changes would be overwritten": offer the stash
	std::string changesAsideBranch_;        ///< current branch has changes kept aside: the restore modal is shown
	/// "stash@{n}" of the changes kept aside for `branch`, empty when there are none
	std::string FindChangesAside(const std::string& branch);
	void ReloadAfterCheckout(); ///< the open scene (or startup scene), assets and scripts after git changed the files
	bool showNewBranchModal_ = false;
	bool branchMenuOpen_ = false;
	char newBranchNameBuf_[128] = {};
	/// Polled with the open-file watcher: a switch made outside the editor (Visual Studio) changes .git/HEAD
	void PollGitHead();
	void DrawGitBranchMenu();
	void DrawGitBranchModals();
	// Merge Conflicts window (EditorSuite_MergeConflicts.cpp): the report the merge driver left next to the open file
	struct MergeConflictState {
		std::string reportPath; ///< empty = no report for the open scene / prefab
		std::vector<SceneMerge::Conflict> conflicts; ///< undecided only
		std::vector<uint8_t> showsTheirs; ///< per conflict: the open scene previews "theirs" (1) or shows "mine" (0)
		std::vector<SceneMerge::Note> notes;
		std::unordered_map<uint32_t, int> prefabNodeKeys; ///< Prefab Mode: file object id -> prefabNodeKey of the instance
		std::string fileHash; ///< MergeDriver::ContentHash of the scene text the report belongs to; empty = any
	};
	MergeConflictState mergeConflicts_;
	std::string mergeReportSeenPath_; ///< report the poll last looked at, and its time: a new or changed one is loaded
	std::filesystem::file_time_type mergeReportSeenTime_{};
	void PollMergeReport();
	/// SaveScene wrote `text` to `path`: the open report now belongs to that text
	void NoteSceneSavedForMergeReport(const std::string& path, const std::string& text);
	bool showMergeConflictsWindow_ = false;
	uint32_t hierarchyScrollToId_ = 0; ///< the Hierarchy opens the parents of this object and scrolls to it once
	/// Reads `<open file>.merge.json` (after LoadScene / OpenPrefabMode / ClosePrefabMode) and opens the window
	void LoadMergeReport();
	/// Shows mine or theirs of each conflict in the open scene without deciding: no undo step, no prefab override
	void PreviewMergeChoices(const std::vector<uint8_t>& showTheirs);
	void PreviewMergeChoice(size_t index, bool useTheirs);
	void DiscardMergePreviews(); ///< every row back to mine; the report stays
	/// Decides every conflict as previewed (one undo step from mine) and deletes the report
	void ApplyMergeChoices();
	/// Open-scene object id -> number of undecided conflicts on it (Hierarchy marks)
	std::unordered_map<uint32_t, int> MergeConflictCountsByObject();
	int MergeConflictObjectIndex(uint32_t reportObjectId); ///< index in gameObjects_ (Prefab Mode maps the file ids), -1 = gone
	/// Selects the object and makes the Hierarchy show it
	void FocusGameObjectInHierarchy(uint32_t id);
	static std::string MergeValueText(const std::string& json); ///< "1.000, 2.000, 3.000", On/Off, "(missing)"
	void DrawMergeConflictsWindow();
	bool ApplyMergeValue(const SceneMerge::Conflict& conflict, bool useTheirs);
	void WriteMergeReport(); ///< remaining entries back to the file; deleted when no conflict is left
	/// The open scene file moved from `oldScenePath` to currentScenePath_: its report follows it
	void FollowMovedSceneReport(const std::string& oldScenePath);
	/// After a merge decision or a merge into the open scene: hierarchy, scripts, dirty flag and one undo step
	void FinishMergeEdit();
	/// Where new object ids start after a scene is opened: random and clear of the scene's ids (see the .cpp)
	static uint32_t PickObjectIdBase(const std::unordered_set<uint32_t>& used);
	bool randomObjectIdsInTests_ = false; // self-tests keep sequential ids unless a test asks
	std::unordered_map<uint32_t, double> siblingKeys_; // sibling order of each object as the scene file was last loaded/saved
	bool lastLoadWasOldFormat_ = false; // set by DeserializeSceneFromString: no "formatVersion" (objects in Hierarchy order)
	bool sceneFileOldFormat_ = false;   // the open scene file is in the old order: its first save rewrites it once and says so
	// Engine update from a release zip (EditorSuite_Update.cpp)
	bool showEngineUpdateModal_ = false;
	bool showAboutModal_ = false;
	std::filesystem::path pendingUpdateRoot_;   // extracted package (holds engine.json)
	std::string pendingUpdateVersion_;
	int pendingUpdateScriptApi_ = 0;
	std::string engineUpdateError_;
	char projectNameBuf_[128] = "NewGameProject";
	char projectFolderBuf_[512] = "D:\\Projects";
	bool showOpenProjectModal_ = false;
	char openProjectFolderBuf_[512] = "D:\\Projects\\NewGameProject";
	std::filesystem::path currentProjectRoot_ = "";
	std::string projectModalError_;
	bool showProjectHub_ = false;
	std::vector<std::filesystem::path> recentProjects_;
	int selectedRecentProject_ = -1;
	// Project of this editor session; EditorSuite is re-created on Title <-> Editor transitions
	static inline std::filesystem::path sSessionProjectRoot_;
	mutable std::unordered_map<std::string, std::string> resolvedAssetCache_;
	mutable std::filesystem::path resolvedAssetRoot_;

	// Physics State & Play Mode Snapshots
	struct TransformSnapshot {
		uint32_t id = 0;
		Vector3 translation = { 0.0f, 0.0f, 0.0f };
		Vector3 rotation = { 0.0f, 0.0f, 0.0f };
		Vector3 scale = { 1.0f, 1.0f, 1.0f };
		Quaternion rotationQuat = Quaternion::Identity();
		Vector3 velocity = { 0.0f, 0.0f, 0.0f };
		bool isGrounded = false;
	};
	std::vector<TransformSnapshot> playModeSnapshots_;
	std::vector<GameObject> playModeObjectSnapshots_;
	bool simulatePhysicsInEditMode_ = false;
	bool stepSingleFrame_ = false;

	// Viewport & Gizmo State
	GizmoType currentGizmo_ = GizmoType::Move;
	GizmoAxis activeGizmoAxis_ = GizmoAxis::None;
	bool isDraggingGizmo_ = false;
	ImVec2 gizmoDragStartMouse_{};
	ImVec2 gizmoDragStartAxis_{}; // screen direction of the dragged axis when the drag began
	Quaternion gizmoStartRotationQuat_ = Quaternion::Identity();
	ImVec2 gizmoRotatePrevMouse_{};
	float gizmoRotateSweep_ = 0.0f; // radians swept around the centre since the rotate drag began
	Vector3 gizmoStartTranslation_{};
	Vector3 gizmoStartRotation_{};
	Vector3 gizmoStartScale_{};

	bool showGrid_ = true;
	bool showGizmos_ = true;
	bool showWireframe_ = false;
	bool enableLighting_ = true;
	bool enableFrustumCulling_ = true;
	int lastVisibleObjects_ = 0;
	int lastCulledObjects_ = 0;
	bool isEditingColliderBounds_ = false;

	// Navigation
	bool isFlightNavigating_ = false;
	ImVec2 prevMousePos_{};

	// Mapchip Data
	int mapRows_ = 10;
	int mapCols_ = 15;
	float mapTileSize_ = 1.0f;
	int selectedBrushTile_ = 1; // 0: Empty, 1: Wall, 2: Spike, 3: Spawn, 4: Goal
	// Layers of [row][column] tile ids, all mapRows_ x mapCols_: the third axis (+Z behind a side view, +Y above a top-down map)
	std::vector<std::vector<std::vector<int>>> mapLayers_;
	int mapEditLayer_ = 0; // editor only: the layer the Inspector grid paints
	char mapFilePathBuf_[256] = ""; // empty = MapchipCsvPath()'s default
	bool mapPlaneXZ_ = false;        // Build lays the grid on X/Z (top-down) instead of X/Y (side view); saved with the scene
	bool mapAutoBuild_ = false;      // editor only: Build after every finished paint stroke
	bool mapPainting_ = false;       // a paint stroke is in progress (mouse held over the grid)
	float mapCellPx_ = 18.0f;        // editor only: grid cell size in the Inspector
	int mapSizeEdit_[3] = { 15, 10, 1 }; // columns / rows / layers being typed, applied when the field is left
	bool mapSizeEditing_ = false;
	uint64_t mapGridRevision_ = 1;   // bumped on every grid change
	uint64_t mapBuiltRevision_ = 0;  // revision the last Build used
	MapchipTileSet mapTileSet_ = MapchipTileSet::Default();
	std::string mapTileSetPath_; // "Assets/..." or empty (built-in set)
	bool mapTileSetUnreadable_ = false; // the file could not be read: never written over with the built-in tiles shown meanwhile

	// C++ Script Generator & Hot Reload State
	ScriptModule scriptModule_{};
	EngineAPI engineApi_{};
	// Script views keyed by GameObject id. Heap-allocated so pointers handed to scripts stay valid
	// while gameObjects_ grows or shrinks. Views of deleted objects are retired (isActive = false)
	// instead of freed, and only released when no script can still hold them.
	std::unordered_map<uint32_t, std::unique_ptr<ScriptGameObjectView>> scriptObjectViews_;
	std::vector<std::unique_ptr<ScriptGameObjectView>> retiredScriptViews_;
	static constexpr size_t kMaxRetiredScriptViews = 4096;

	// Collision contacts (directed pair keys: (selfId << 32) | otherId), this frame and the previous one
	std::vector<uint64_t> frameContacts_;
	std::unordered_set<uint64_t> frameContactSet_;
	std::vector<uint64_t> previousContacts_;
	std::unordered_set<uint64_t> previousContactSet_;
	struct DelayedDespawn {
		uint32_t id = 0;
		float remaining = 0.0f;
	};
	std::vector<DelayedDespawn> delayedDespawns_;
	struct PendingReparent {
		uint32_t childId = 0;
		int parentId = -1;
		bool keepWorldTransform = true;
	};
	std::vector<PendingReparent> pendingReparents_;
	struct PendingParticleBurst {
		uint32_t id = 0;
		int count = 0;
	};
	std::vector<PendingParticleBurst> pendingParticleBursts_;
	// Pairs dispatched by the last DispatchCollisionEvents() (counted even when no script listens)
	struct CollisionEventCounts {
		int enter = 0;
		int stay = 0;
		int exit = 0;
	};
	CollisionEventCounts lastCollisionEvents_;
	uint32_t musicVoice_ = 0;
	std::string musicPath_;
	struct AudioFollower { uint32_t voice; uint32_t objectId; };
	std::vector<AudioFollower> audioFollowers_;
	/// Plays the object's Audio Source. preview = flat, for listening to the clip in the Inspector.
	bool StartAudioSource(GameObject& obj, bool preview = false);
	/// Once a frame after the camera sync: the game camera is the listener, 3D voices follow their objects
	void UpdateAudio(float deltaTime = 0.0f);
	/// A Static collider between the ears and the sound (the collider of the owner itself does not count)
	bool IsSoundOccluded(const Vector3& ears, const Vector3& source, uint32_t ownerId);

	bool showScriptGenModal_ = false;
	int scriptGenTargetObjectIndex_ = -1; // >= 0 when opened via [Add Component -> Script -> New Script...]
	char scriptClassNameBuf_[128] = "PlayerController";
	char scriptOutputDirBuf_[256] = "GameScripts/Scripts";
	bool scriptIncludeCollision_ = true;
	std::string scriptGenErrorMsg_ = "";

	bool autoBuildScripts_ = true;
	std::atomic<bool> isBuildingScripts_{ false };
	std::atomic<bool> queuedScriptRebuild_{ false };
	std::atomic<bool> queuedFullRebuild_{ false };
	bool apiRebuildTried_ = false; // one automatic full rebuild per API mismatch, so a broken SDK cannot loop
	std::atomic<int> lastScriptBuildStatus_{ 0 }; // 0: Idle/Ready, 1: Succeeded, 2: Failed
	std::thread scriptBuildThread_;
	std::mutex buildLogMutex_;
	struct PendingBuildLog {
		std::string line;
		int type = 0;
	};
	std::vector<PendingBuildLog> pendingBuildLogs_;
	char msbuildFallbackPathBuf_[512] = "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\MSBuild\\Current\\Bin\\MSBuild.exe";
	std::string resolvedMsBuildPath_ = "";

	// Source File Watcher State (GameScripts/Scripts/*.cpp|*.h)
	float scriptSourcePollTimer_ = 0.0f;
	float scriptSourceDebounceTimer_ = 0.0f;
	bool scriptSourceChangePending_ = false;
	bool scriptSourceWatcherInitialized_ = false;
	// Shader hot reload (EditorSuite_Shaders.cpp). Overrides are for the self-tests.
	std::filesystem::path shaderWatchDirOverride_;
	std::filesystem::path shaderDeployDirOverride_;
	std::map<std::string, std::filesystem::file_time_type> shaderStamps_;
	bool shaderWatcherInitialized_ = false;
	float shaderPollTimer_ = 0.0f;
	int shaderReloadCount_ = 0;
	ShaderHotReload::Registry shaderRegistry_;
	std::vector<std::string> lastReloadedShaderOwners_;
	std::map<std::string, std::filesystem::file_time_type> scriptSourceTimestamps_;

	// Asset Browser State
	std::filesystem::path currentDirectory_ = "Resources";
	std::filesystem::path selectedAssetPath_ = "";
	char assetSearchBuf_[128] = "";
	ProjectBrowser::History assetHistory_;
	ProjectBrowser::ListingCache assetListing_;
	std::unordered_map<std::string, ProjectBrowser::ListingCache> folderTreeCache_; // sub-folders of the folder tree's nodes
	unsigned assetListingGeneration_ = 0; // Refresh reads every folder again
	std::filesystem::path assetTreeReveal_; // the folder tree opens down to this folder once
	bool assetGridView_ = true;
	float assetTileSize_ = 72.0f;
	mutable AssetDatabase assetDatabase_;
	// Animator (EditorSuite_Animator.cpp / EditorSuite_AnimatorWindow.cpp)
	struct CachedAnimatorController {
		std::shared_ptr<AnimatorController> controller;
		std::filesystem::file_time_type stamp{};
		std::chrono::steady_clock::time_point checkedAt{};
	};
	std::unordered_map<std::string, CachedAnimatorController> animatorControllers_;
	bool showAnimatorWindow_ = false;
	bool showTimelineWindow_ = false;
	bool showEffectEditor_ = false;
	bool showMaterialGraph_ = false;
	// Effect Studio
	StudioLayout studioLayout_{};
	StudioLayout studioDragStart_{};
	bool studioLayoutLoaded_ = false;
	uint32_t studioLayerId_ = 0;     // the layer the middle area was set up for
	EffectParamTab studioParamTab_ = EffectParamTab::Common; // the parameter tab shown while no graph is open
	std::vector<const char*> studioParamTabs_; // this frame's parameter tabs (their tooltips); empty = none
	uint32_t studioAutoPreviewRoot_ = 0; // the effect whose preview the Studio started by itself
	std::string shaderEditorPath_;      // the shader file in the code tab ("" = none)
	std::string shaderEditorText_;      // as edited
	std::string shaderEditorSavedText_; // as on disk
	std::vector<ShaderFileError> shaderEditorErrors_;
	bool studioCodeActive_ = false;     // the middle shows the code tab
	bool studioGraphHidden_ = false;    // the Viewer tab is in front of the open graph (which stays open)
	bool effectShowFrames_ = false;  // the Studio shows times as frames (60 per second) and snaps lanes to them
	bool effectViewerGrid_ = true;   // the Viewer draws a ground grid under the effect
	Vector4 effectViewerBackground_ = { 0.14f, 0.15f, 0.18f, 1.0f };
	bool studioShowsEffect_ = false; // the window shows an effect this frame (its preview wins)
	std::vector<GraphError> materialProblems_; // the open graph's problems (canvas toolbar + details pane)
	StudioPrefabTexts studioPrefabs_;
	std::filesystem::path studioPrefabRoot_;
	bool studioPrefabsScanned_ = false;
	int studioPrefabGeneration_ = 0;
	double studioPrefabScanAt_ = -1.0;
	std::future<StudioPrefabTexts> studioPrefabScan_;
	std::shared_ptr<std::atomic<bool>> studioPrefabCancel_;
	std::string studioUsesPath_;     // the prefab uses below are for this graph and scan generation
	int studioUsesGeneration_ = -1;
	std::string studioUsesPrefabMode_; // ... and with this prefab open (its file is skipped, the scene behind it counted)
	std::vector<std::string> studioPrefabUsers_;
	// A window with its own Delete / Undo / Duplicate keys (graph editors) was focused last frame:
	// the scene's shortcuts stay quiet, or Delete in a graph would also delete the selected object
	bool shortcutWindowFocused_ = false;
	bool shortcutWindowFocusedNow_ = false;
	GraphEditorModel materialEditor_;
	std::string materialEditorPath_;
	Vector2 materialGraphPan_{ 300.0f, 200.0f };
	float materialGraphZoom_ = 1.0f;
	Vector2 materialCanvasSize_{ 800.0f, 600.0f };
	bool materialGraphFit_ = false;
	uint32_t materialFocusNode_ = 0;
	struct GraphLinkDrag {
		uint32_t node = 0;
		std::string pin;
		bool fromOutput = false;
		PinType type = PinType::Float;
		bool active = false;
	};
	GraphLinkDrag materialLink_;
	GraphLinkDrag materialPendingLink_; // a link dropped on empty space, waiting for the add-node menu
	bool materialNodeDrag_ = false;
	bool materialNodeMoved_ = false;
	bool materialAddFocus_ = false;
	uint32_t materialMenuLinkNode_ = 0;     // the link a right-click picked: its input end
	std::string materialMenuLinkPin_;
	std::string materialCanvasNotice_;      // shown on the canvas for a few seconds (e.g. why a node could not connect)
	double materialCanvasNoticeUntil_ = 0.0;
	bool materialValueEditing_ = false;
	bool materialSaveFailed_ = false; // the open file could not be written (read-only or held by another program)
	Vector2 materialAddAt_{ 0.0f, 0.0f };
	char materialPaletteSearch_[64] = {};
	char materialNewName_[64] = {}; // start page: name of a new graph ("" = the template's name)
	char materialAddSearch_[64] = {};
	uint64_t materialCodeRevision_ = ~0ull;
	uint64_t materialPreviewKey_ = 1; // material shown by the preview; a change restarts it with a burst
	bool materialPreviewStarted_ = false;
	double materialPreviewLast_ = -1.0;
	float materialPreviewCarry_ = 0.0f;
	uint32_t materialPreviewCapacity_ = 160;
	Camera materialPreviewCamera_{};
	GeneratedGraphCode materialCode_;
	uint32_t effectPreviewRoot_ = 0; // 0 = no preview
	bool effectPreviewPlaying_ = false;
	float effectPreviewSpeed_ = 1.0f;
	double effectPreviewClock_ = 0.0; // scaled editor time of the preview (trails, motion)
	float effectPreviewStep_ = 0.0f;  // the preview's time step of this frame: its particles simulate exactly this much
	float effectPreviewTarget_ = -1.0f; // a seek in progress: run fast to this time, then pause (< 0 = none)
	struct EffectLaneDrag {
		uint32_t layerId = 0;
		EffectLaneGrab grab = EffectLaneGrab::Body;
		EffectLaneTiming from;
		float shownDuration = 0.0f;
		float secondsPerPixel = 0.0f; // frozen while dragging: the time line's scale changes with the lanes
	} effectLaneDrag_;
	EffectPreviewMotion effectPreviewMotion_ = EffectPreviewMotion::None;
	float effectPreviewRadius_ = 2.0f;
	float effectPreviewCycles_ = 0.5f;
	std::unordered_set<uint32_t> effectMutedLayers_; // preview only
	uint32_t effectSoloLayer_ = 0;                   // preview only, 0 = none
	std::unordered_set<uint32_t> effectTreeFolded_;  // Node Tree: nodes whose children are hidden (this session)
	uint32_t effectRenamingNode_ = 0;                // Node Tree: the row typing a new name, 0 = none
	bool effectRenameFocus_ = false;                 // ... give its text field the keyboard on the next frame
	char effectRenameBuffer_[128] = {};
	// Effect Editor preview panel: a camera orbiting the previewed effect (drag = turn, wheel = closer / farther)
	OrbitView effectPanelView_{ 0.5f, 0.25f, 8.0f };
	OrbitView materialPreviewView_{}; // the graph window's preview, orbiting its preview emitter
	int meshPreviewShape_ = 0;        // mesh graphs: 0 sphere, 1 cube, 2 the selected object's model
	std::unique_ptr<Object3d> meshPreviewObject_;
	PreviewClaimant previewLastUsed_ = PreviewClaimant::None; // graph window or Effect Editor, whichever was focused last
	Camera effectPanelCamera_{};
	void AdvanceEffectRoot(GameObject& root, float deltaTime, bool inPlay);
	// Auto-save (EditorSuite_AutoSave.cpp)
	bool autoSaveEnabled_ = true;
	double autoSaveIntervalSeconds_ = 120.0;
	double lastAutoSaveTime_ = 0.0;
	bool autoSaveInTests_ = false;
	std::string pendingAutoSaveRestore_; // copy offered by the modal
	void UpdateAutoSave(double now);
	void DiscardAutoSave(const std::string& scenePath);
	void CheckForAutoSave(const std::string& scenePath);
	bool RestoreAutoSave();
	void DrawAutoSaveRestoreModal();
	std::unordered_map<std::string, std::shared_ptr<Timeline>> timelines_; // by asset path
	int timelineEventsFired_ = 0;
	float timelineCursor_ = 0.0f;
	bool timelinePreview_ = false;
	uint32_t timelinePreviewOwner_ = 0; // the object whose Timeline component the preview shows
	bool timelinePreviewPlaying_ = false;
	bool timelinePreviewLoop_ = true;
	int timelineSelectedTrack_ = -1;
	int timelineSelectedKey_ = -1;
	struct TimelineRestore { uint32_t id; Vector3 translation; Vector3 rotation; Vector3 scale; };
	std::vector<TimelineRestore> timelineRestore_;
	// Scene values the previewed timeline has tracks for (unset = not touched by the preview)
	std::optional<float> timelineRestoreTimeOfDay_;
	std::optional<std::pair<float, uint32_t>> timelineRestoreFocus_; // focusDistance, focusObject
	// Gizmo space & snapping + Inspector component search/clipboard
	bool gizmoLocalSpace_ = false;
	bool gizmoSnapEnabled_ = false;
	float gizmoMoveSnap_ = 0.5f;
	float gizmoRotateSnapDeg_ = 15.0f;
	float gizmoScaleSnap_ = 0.1f;
	char addComponentSearchBuf_[128] = "";
	std::string copiedComponentName_;
	std::string copiedComponentJson_;
	bool showSkeletonOverlay_ = false;
	bool showNavMeshOverlay_ = false;
	uint64_t navOverlaySignature_ = 0;  // static colliders the shown navigation mesh was built from
	double navOverlayCheckTime_ = -1.0;
	uint32_t animatorPreviewObject_ = 0; // Edit mode: object whose Animator previews animatorPreviewState_
	uint32_t animatorPreviewState_ = 0;
	// Animator window (canvas state and selection)
	std::string animatorWindowAsset_;     // controller being edited
	Vector2 animatorPan_{ 300.0f, 200.0f };
	float animatorZoom_ = 1.0f;
	uint32_t animatorSelectedState_ = 0;
	int animatorSelectedTransition_ = -1;
	bool animatorSelectedEntry_ = false;
	uint32_t animatorLinkFrom_ = 0;       // dragging a new transition from this state (or AnimTransition::kAnyState)
	bool animatorLinking_ = false;
	bool animatorDraggingNode_ = false;
	std::vector<std::string> animatorUndo_; // controller JSON snapshots (window-local undo)
	std::vector<std::string> animatorRedo_;
	std::string animatorCommittedJson_;   // JSON of the version on disk (undo baseline)
	std::optional<AnimatorController> animatorWorking_; // edited copy; saved by AnimatorCommit()
	std::string animatorWorkingAsset_;
	bool animatorDirty_ = false;
	std::vector<std::string> pendingImports_; // dropped from Explorer, imported in Update
	std::filesystem::path assetRenameTarget_;
	char assetRenameBuf_[260] = "";
	std::filesystem::path assetDeleteTarget_;
	bool openAssetRenamePopup_ = false;
	bool openAssetDeletePopup_ = false;

	// Console State
	struct LogEntry {
		std::string message;
		int type = 0; // 0: Info, 1: Warning, 2: Error
		std::string timestamp;
		std::string text;       // message without the time, what Search and Collapse compare
		std::string sourceFile; // a compiler message's file and line: clicking the row opens it there
		int sourceLine = 0;
	};
	void OpenLogSource(const LogEntry& log);
	unsigned consoleTypeMask_ = ProjectBrowser::kConsoleAll;
	char consoleSearchBuf_[128] = "";
	std::vector<LogEntry> consoleLogs_;
	int infoCount_ = 0;
	int warningCount_ = 0;
	int errorCount_ = 0;
	bool collapseLogs_ = false;

	// Right panel active tab
	int rightPanelTab_ = 0; // 0: Inspector, 1: Details, 2: Environment
	// Main window layout (EditorLayout.h): solved once per frame, read by every panel
	StudioLayout editorLayout_ = kEditorLayoutDefault;
	EditorAreas editorAreas_{};
	struct LayoutDrag {
		int divider = -1; // 0 Hierarchy | Viewport, 1 Viewport | Inspector, 2 top row | bottom panel
		StudioLayout start{};
		float startX = 0.0f, startY = 0.0f;
	} layoutDrag_;
	bool focusEnvironmentTab_ = false;
	bool focusConsoleTab_ = false;
	void SetEditorLayout(const StudioLayout& layout); // applies and remembers it
	// Scene tabs, All Scenes, New Scene from a template, Play from the startup scene (EditorSuite_SceneTabs.cpp)
	enum class SceneTemplate { Basic3D = 0, Empty = 1, UIMenu = 2 };
	SceneTabs sceneTabs_;
	std::filesystem::path sceneTabsRoot_; // the project sceneTabs_ belongs to (reloaded when it changes)
	bool sceneTabsFromHistory_ = false;    // the LoadScene running now was Back / Forward
	bool sceneTabsInTests_ = false;        // self-tests write editor_state.json only when a test asks
	std::vector<std::string> allScenesCache_;
	char allScenesSearch_[128] = "";
	char newSceneNameBuf_[128] = "New Scene";
	int newSceneTemplate_ = 0;
	std::string SceneAssetPath(const std::string& scenePath); // "" outside the project
	void EnsureSceneTabsLoaded();
	void SaveSceneTabs();
	void NoteSceneOpened(const std::string& scenePath);
	/// historyStep: 0 = a normal open, -1 / +1 = Back / Forward
	void OpenSceneTab(const std::string& assetPath, int historyStep = 0);
	void GoSceneHistory(int direction);
	std::string ProjectStartupScene() const; // asset path from project.json
	bool SetProjectStartupScene(const std::string& assetPath);
	std::vector<std::string> ProjectScenes(); // every .scene.json of the project, sorted
	std::string DuplicateSceneAsset(const std::string& assetPath); // the copy's asset path ("" = failed)
	bool CreateSceneFromTemplate(const std::string& name, SceneTemplate kind);
	void PlayFromStartupScene();
	void DrawSceneTabsBar();
	void DrawEditorLayoutDividers();
	void DrawStatusBar();
	/// A folded panel: a thin strip with one button that unfolds it. True when it was clicked.
	bool DrawFoldedPanelStrip(const char* id, float x, float y, float w, float h, const char* icon, const char* tooltip);
	int bottomPanelTab_ = 0; // 0: Project, 1: Console

	// Built-in Playable 3D Tetris Game Mode
	bool isTetrisActive_ = false;
	int tetrisBoard_[20][10] = {}; // 0 = empty, 1..7 = tetromino block type
	uint32_t tetrisBlockIds_[20][10] = {}; // GameObject ID per grid cell
	int currentTetrominoType_ = 0; // 0: I, 1: O, 2: T, 3: S, 4: Z, 5: J, 6: L
	int currentTetrominoRot_ = 0;  // 0, 1, 2, 3
	int currentTetrominoX_ = 4;
	int currentTetrominoY_ = 18;
	float tetrisFallTimer_ = 0.0f;
	float tetrisFallInterval_ = 0.7f;
	int tetrisScore_ = 0;
	int tetrisLinesCleared_ = 0;
	int tetrisLevel_ = 1;
	bool tetrisGameOver_ = false;
	std::vector<uint32_t> currentPieceCubeIds_;
};
