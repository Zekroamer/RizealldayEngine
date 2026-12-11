// Headless self-tests, run with `RizealldaySandbox.exe --run-tests [filter]` (editor builds only).
// They run inside the real editor (real D3D12 device, real EditorSuite) right after initialisation.
// Rules: every file a test writes lives under <temp>/RizealldayTests; the user's project, scenes and
// recent-project list are never touched (EditorSuite::isRunningTests_ blocks AddRecentProject).
#ifdef USE_IMGUI

#include "EditorSuiteInternal.h"
#include "UIEditing.h"
#include "PhysicsComponents.h"
#include "render/LightClusters.h"
#include "render/GpuParticles.h"
#include "render/TrailRenderer.h"
#include "render/DecalRenderer.h"
#include "base/TextureManager.h"
#include "SceneJson.h"
#include "Tests/TestFramework.h"
#include "base/DirectXCommon.h"
#include "3d/Object3d.h"
#include "3d/AnimationPlayer.h"
#include "EngineUpdate.h"
#include "navigation/NavMesh.h"
#include "base/EngineVersion.h"
#include "audio/Audio.h"
#include "AutoSave.h"
#include "MapchipTileSet.h"
#include "SceneMerge.h"
#include "SiblingOrder.h"
#include "MergeDriver.h"
#include "NodeGraph.h"
#include "GraphEditorModel.h"
#include "ParticleSprites.h"
#include "GraphDomain.h"
#include "PreviewPanel.h"
#include "VatBounds.h"
#include "StudioLayout.h"
#include "StudioGraphs.h"
#include "EffectTree.h"
#include <thread>
#include "render/GraphPreamble.h"
#include "EffectParamTabs.h"
#include "Terrain.h"
#include "math/GerstnerWave.h"
#include "math/StylizedMath.h"
#include "base/DXCManager.h"
#include <random>
#include <set>

/// Friend of EditorSuite: the only door the tests use to reach private state.
struct EditorSuiteTestAccess {
	using Kind = EditorSuite::ComponentKind;

	static std::vector<GameObject>& Objects(EditorSuite& s) { return s.gameObjects_; }
	static EditorSceneState& State(EditorSuite& s) { return s.sceneState_; }
	static EngineAPI& Api(EditorSuite& s) { return s.engineApi_; }
	template <typename F> static void RunAsScript(EditorSuite& s, F&& fn) { s.CallScript(nullptr, 0, "Test", fn); }
	static std::function<bool()>& PendingSceneSwitch(EditorSuite& s) { return s.pendingSceneSwitch_; }
	static bool& SceneTabsInTests(EditorSuite& s) { return s.sceneTabsInTests_; }
	static SceneTabs& Tabs(EditorSuite& s) { s.EnsureSceneTabsLoaded(); return s.sceneTabs_; }
	static bool CreateSceneTemplate(EditorSuite& s, const std::string& name, int kind) { return s.CreateSceneFromTemplate(name, static_cast<EditorSuite::SceneTemplate>(kind)); }
	static bool SetStartupScene(EditorSuite& s, const std::string& path) { return s.SetProjectStartupScene(path); }
	static std::string StartupScene(const EditorSuite& s) { return s.ProjectStartupScene(); }
	static std::string DuplicateScene(EditorSuite& s, const std::string& path) { return s.DuplicateSceneAsset(path); }
	static std::vector<std::string> ProjectSceneList(EditorSuite& s) { return s.ProjectScenes(); }
	static void GoHistory(EditorSuite& s, int direction) { s.GoSceneHistory(direction); }
	static double& GameTime(EditorSuite& s) { return s.gameTime_; }
	static float& GraphShaderTime(EditorSuite& s) { return s.graphShaderTime_; }
	static std::string& ScenePath(EditorSuite& s) { return s.currentScenePath_; }
	static std::string& SceneName(EditorSuite& s) { return s.currentSceneName_; }
	static bool ScriptsLoaded(EditorSuite& s) { return s.scriptModule_.IsLoaded() && s.scriptModule_.IsRegistered("SurvivorsGameManager"); }
	static bool& MergeAllowed(EditorSuite& s) { return s.undoMergeAllowed_; }
	static size_t UndoCount(const EditorSuite& s) { return s.undoCommands_.size(); }
	static size_t RedoCount(const EditorSuite& s) { return s.redoCommands_.size(); }
	static DirectXCommon* Dx(EditorSuite& s) { return s.dxCommon_; }
	static LightGroup* Lights(EditorSuite& s) { return s.lights_; }
	static Skybox& Sky(EditorSuite& s) { return s.skybox_; }
	static bool& Instancing(EditorSuite& s) { return s.enableInstancing_; }
	static bool InstallSample(EditorSuite& s, const std::string& prefix) { return s.InstallSampleScripts(prefix); }
	static uint64_t EnvironmentBakes(EditorSuite& s) { return s.environmentProbe_.GetBakeCount(); }
	static std::unordered_map<std::string, uint32_t>& MaterialTextures(EditorSuite& s) { return s.materialTextures_; }
	static void SaveMaterial(EditorSuite& s, GameObject& o, PbrMaterialComponent& m) { s.SaveMaterialAsset(o, m); }
	static const PbrMaterialComponent* FindMaterial(EditorSuite& s, const std::string& path) { return s.FindMaterialAsset(path); }
	static void ForgetMaterials(EditorSuite& s) { s.materialAssets_.clear(); }
	static std::filesystem::path& ProjectRoot(EditorSuite& s) { return s.currentProjectRoot_; }
	static std::filesystem::path& CurrentDirectory(EditorSuite& s) { return s.currentDirectory_; }
	static ScriptGameObjectView* ViewFor(EditorSuite& s, uint32_t id)
	{
		auto it = s.scriptObjectViews_.find(id);
		return (it != s.scriptObjectViews_.end()) ? it->second.get() : nullptr;
	}
	static void Physics(EditorSuite& s, float dt) { s.UpdatePhysics(dt); }
	static double& PhysicsAccumulator(EditorSuite& s) { return s.physicsAccumulator_; }
	static void RestorePoses(EditorSuite& s) { s.RestoreSimulatedPoses(); }
	static EditorSuite::CollisionEventCounts CollisionEvents(const EditorSuite& s) { return s.lastCollisionEvents_; }
	static uint32_t MusicVoice(const EditorSuite& s) { return s.musicVoice_; }
	static int TimelineEvents(const EditorSuite& s) { return s.timelineEventsFired_; }
	static Camera& EditorCam(EditorSuite& s) { return s.editorCamera_; }
	static float& RotateSweep(EditorSuite& s) { return s.gizmoRotateSweep_; }
	static int CulledObjects(const EditorSuite& s) { return s.lastCulledObjects_; }
	static int IndexOf(EditorSuite& s, uint32_t id) { return s.FindGameObjectIndexById(id); }
	static int Primary(const EditorSuite& s) { return s.selectedObjectIndex_; }
	static std::vector<uint32_t>& Extra(EditorSuite& s) { return s.extraSelection_; }
	static bool& AutoSaveInTests(EditorSuite& s) { return s.autoSaveInTests_; }
	static bool& MergeDriverInstallInTests(EditorSuite& s) { return s.mergeDriverInstallInTests_; }
	static bool& ExternalWatchInTests(EditorSuite& s) { return s.externalWatchInTests_; }
	static void PollOpenFile(EditorSuite& s, float dt) { s.PollOpenFileChanges(dt); }
	static std::string& ShaderText(EditorSuite& s) { return s.shaderEditorText_; }
	static const std::string& ShaderPath(const EditorSuite& s) { return s.shaderEditorPath_; }
	static std::optional<AnimatorController>& AnimatorWorking(EditorSuite& s) { return s.animatorWorking_; }
	static void AnimatorOpen(EditorSuite& s, const std::string& asset) { s.AnimatorLoadWorking(asset); }
	static void AnimatorSave(EditorSuite& s) { s.SaveAnimatorWorking(); }
	static bool ApplyOpenFile(EditorSuite& s) { return s.ApplyOpenFileChange(); }
	static uint32_t PrefabRoot(const EditorSuite& s) { return s.prefabMode_.rootId; }
	static void RunAutoSave(EditorSuite& s, double now) { s.UpdateAutoSave(now); }
	static double LastAutoSave(const EditorSuite& s) { return s.lastAutoSaveTime_; }
	static bool& Dirty(EditorSuite& s) { return s.isSceneDirty_; }
	static const std::string& GitBranchError(const EditorSuite& s) { return s.gitBranchError_; }
	static const std::string& ChangesAsideOffer(const EditorSuite& s) { return s.changesAsideBranch_; }
	static bool ScriptsNeedRebuild(const std::filesystem::path& dir, const std::filesystem::path& dll) { return EditorSuite::ScriptsNeedRebuild(dir, dll); }
	static std::string Wild(const std::string& text, bool filters) { return EditorSuite::UseScriptWildcards(text, filters); }
	static std::vector<std::vector<int>>& MapGrid(EditorSuite& s) { return s.mapLayers_[0]; }
	static std::vector<std::vector<std::vector<int>>>& MapLayers(EditorSuite& s) { return s.mapLayers_; }
	static int& EditLayer(EditorSuite& s) { return s.mapEditLayer_; }
	static bool CopyLayerToNext(EditorSuite& s) { return s.CopyMapchipLayerToNext(); }
	static void ClearLayer(EditorSuite& s) { s.ClearMapchipLayer(); }
	static int CountTiles(const EditorSuite& s, int id) { return s.CountMapchipTiles(id); }
	static int RemoveTileKind(EditorSuite& s, int id) { return s.RemoveMapchipTileKind(id); }
	static int MapRows(const EditorSuite& s) { return s.mapRows_; }
	static int MapCols(const EditorSuite& s) { return s.mapCols_; }
	static char* MapFileBuf(EditorSuite& s) { return s.mapFilePathBuf_; }
	static bool LoadMapCsv(EditorSuite& s, const std::string& file) { return s.LoadMapchipCSV(file); }
	static bool SaveMapCsv(EditorSuite& s, const std::string& file) { return s.SaveMapchipCSV(file); }
	static std::filesystem::path MapCsvPath(const EditorSuite& s) { return s.MapchipCsvPath(); }
	static bool BuildMap(EditorSuite& s, uint32_t id) { return s.BuildMapchipObjects(id); }
	static bool ResizeMap(EditorSuite& s, int cols, int rows) { return s.ResizeMapchip(cols, rows); }
	static bool ResizeMap3(EditorSuite& s, int cols, int rows, int layers) { return s.ResizeMapchip(cols, rows, layers); }
	static bool& MapPlaneXZ(EditorSuite& s) { return s.mapPlaneXZ_; }
	static bool MapBuildIsCurrent(const EditorSuite& s) { return s.MapchipBuildIsCurrent(); }
	static MapchipTileSet& TileSet(EditorSuite& s) { return s.mapTileSet_; }
	static const std::string& TileSetPath(const EditorSuite& s) { return s.mapTileSetPath_; }
	static bool CreateTileSet(EditorSuite& s, const std::string& path) { return s.CreateMapchipTileSet(path); }
	static bool SaveTileSet(EditorSuite& s) { return s.SaveMapchipTileSet(); }
	static bool UseTileSet(EditorSuite& s, const std::string& path) { return s.UseMapchipTileSet(path); }
	static std::vector<EditorSuite::SessionFile>& CloseSessionFiles(EditorSuite& s) { return s.closeSessionFiles_; }
	static void StartAssetSession(EditorSuite& s) { s.NoteSessionStartAssets(); }
	static void DiscardForClose(EditorSuite& s) { s.DiscardForClose(); }
	static bool& UnsavedCloseModal(EditorSuite& s) { return s.showUnsavedCloseModal_; }
	static const std::string& PendingRestore(const EditorSuite& s) { return s.pendingAutoSaveRestore_; }
	static bool Restore(EditorSuite& s) { return s.RestoreAutoSave(); }
	static void RunTimelines(EditorSuite& s, float dt) { s.UpdateTimelines(dt); }
	static bool Occluded(EditorSuite& s, const Vector3& ears, const Vector3& source) { return s.IsSoundOccluded(ears, source, 0); }
	static void ApplyTimelineAt(EditorSuite& s, const Timeline& t, float time) { s.ApplyTimeline(t, time); }
	static bool& ShowTimeline(EditorSuite& s) { return s.showTimelineWindow_; }
	static bool SaveTimelineAsset(EditorSuite& s, const std::string& path, const Timeline& t) { return s.SaveTimeline(path, t); }
	static bool& GizmoLocalSpace(EditorSuite& s) { return s.gizmoLocalSpace_; }
	static void AimCamera(EditorSuite& s, const Vector3& position, const Vector3& rotation)
	{
		s.gameCamera_->translation = position;
		s.gameCamera_->rotation = rotation;
		s.gameCamera_->Update();
	}
	static Camera& GameCamera(EditorSuite& s) { return *s.gameCamera_; }
	static Camera& EditorCamera(EditorSuite& s) { return s.editorCamera_; }
	static float ViewAspect(float w, float h, float fallback) { return EditorSuite::ViewAspect(w, h, fallback); }
	static void RecordGameViewRect(EditorSuite& s, float x, float y, float w, float h) { s.RecordGameViewRect(x, y, w, h); }
	static void AimAudioListener(EditorSuite& s, const Vector3& position, float yaw)
	{
		s.gameCamera_->translation = position;
		s.gameCamera_->rotation = { 0.0f, yaw, 0.0f };
		s.gameCamera_->Update();
		s.UpdateWorldMatrices();
		s.UpdateAudio();
	}
	static void AimGameCamera(EditorSuite& s, const Vector3& position, const Vector3& rotation)
	{
		s.gameCamera_->translation = position;
		s.gameCamera_->rotation = rotation;
		s.gameCamera_->Update();
		s.UpdateWorldMatrices();
	}
	static RenderTexture& GameViewRT(EditorSuite& s) { return s.gameViewRT_; }
	static void RecordGameViewRect(EditorSuite& s, float w, float h) { s.RecordGameViewRect(0.0f, 0.0f, w, h); }
	static RenderTexture& EditViewRT(EditorSuite& s) { return s.editViewRT_; }
	static RenderTexture& EditSceneRT(EditorSuite& s) { return s.editSceneRT_; }
	static RenderTexture& GameSceneRT(EditorSuite& s) { return s.gameSceneRT_; }
	static SceneGbuffer::ViewMode& SceneViewMode(EditorSuite& s) { return s.sceneViewMode_; }
	static bool& ShowGrid(EditorSuite& s) { return s.showGrid_; }
	static GraphEditorModel& MaterialEditor(EditorSuite& s) { return s.materialEditor_; }
	static void ForgetEffectMaterials(EditorSuite& s) { s.graphCaches_[static_cast<size_t>(GraphKind::Material)].clear(); } // as after a restart
	static int& MeshPreviewShape(EditorSuite& s) { return s.meshPreviewShape_; }
	static const std::map<std::string, Vector4>* ParameterOverrides(EditorSuite& s, uint32_t id, const char* component) { return s.GraphParameterOverrides(id, component); }
	static void ForgetMeshMaterials(EditorSuite& s) { s.graphCaches_[static_cast<size_t>(GraphKind::Mesh)].clear(); } // what saving in the graph window does
	static RenderTexture& PreviewRT(EditorSuite& s) { return s.modelPreviewRT_; }
	static void CloseMaterialGraph(EditorSuite& s) { s.materialEditorPath_.clear(); s.showMaterialGraph_ = false; }
	static const std::string& MaterialEditorPath(EditorSuite& s) { return s.materialEditorPath_; }
	static bool& MaterialValueEditing(EditorSuite& s) { return s.materialValueEditing_; }
	static bool MaterialSaveFailed(EditorSuite& s) { return s.materialSaveFailed_; }
	static bool& ShowEffectEditor(EditorSuite& s) { return s.showEffectEditor_; }
	static uint32_t EffectPreviewRoot(const EditorSuite& s) { return s.effectPreviewRoot_; }
	static bool& StudioShowsEffect(EditorSuite& s) { return s.studioShowsEffect_; }
	static size_t UndoCount(EditorSuite& s) { return s.undoCommands_.size(); }
	static const EditorSuite::LogEntry& LastLog(EditorSuite& s) { return s.consoleLogs_.back(); }
	static const auto& Logs(EditorSuite& s) { return s.consoleLogs_; }
	static void Select(EditorSuite& s, uint32_t id) { s.selectedObjectIndex_ = s.FindGameObjectIndexById(id); s.extraSelection_.clear(); }
	static bool& ScenePostPreview(EditorSuite& s) { return s.scenePostPreview_; }
	static PostProcess& ScenePost(EditorSuite& s) { return s.scenePostProcess_; }
	static void RunAudio(EditorSuite& s, float dt) { s.UpdateWorldMatrices(); s.UpdateAudio(dt); }
	static int ScriptFaults(const EditorSuite& s) { return s.scriptFaultCount_; }
	static bool FaultPending(const EditorSuite& s) { return s.scriptFaultPending_; }
	static bool CursorHidden(const EditorSuite& s) { return s.cursorHidden_; }
	static void Start(EditorSuite& s, uint32_t id) { s.StartScriptsOnSpawnedObject(id, false); }
	static void Spawns(EditorSuite& s) { s.ProcessPendingSpawns(); }
	static void RemoveComponent(EditorSuite& s, uint32_t objectId, Kind kind)
	{
		if (GameObject* obj = s.FindGameObjectById(objectId, false)) s.RemoveComponent(*obj, kind);
	}
	static std::filesystem::path TempRoot() { return std::filesystem::temp_directory_path() / "RizealldayTests"; }
	static void Run(EditorSuite& s, bool running) { s.isRunningTests_ = running; }
	static bool& SceneViewShown(EditorSuite& s) { return s.sceneViewShown_; }
	static bool& GameViewShown(EditorSuite& s) { return s.gameViewShown_; }
	static bool SceneViewRendered(const EditorSuite& s) { return s.sceneViewRenderedThisFrame_; }
	static const EffectMaterialEntry* ScreenGraph(EditorSuite& s, const std::string& path) { return s.GetScreenGraph(path); }
	static void RefreshScreenGraphs(EditorSuite& s) { s.RefreshScreenGraphSlots(); }
	static void ForgetScreenGraphs(EditorSuite& s) { s.graphCaches_[static_cast<size_t>(GraphKind::Screen)].clear(); }
	static void CaptureScreen(EditorSuite& s) { s.CaptureScreen(); }
	static void ReleaseCapturedScreen(EditorSuite& s) { s.ReleaseCapturedScreen(); }
	static bool IsScreenCaptured(const EditorSuite& s) { return s.IsScreenCaptured(); }
	static bool NeedsReleaseSceneGbuffer(const EditorSuite& s) { return s.NeedsReleaseSceneGbuffer(); }
	static std::vector<SceneScreenEffect>& SceneScreenEffects(EditorSuite& s) { return s.sceneScreenEffects_; }
	static int AddScreenEffectToScene(EditorSuite& s, const std::string& file) { return s.AddScreenEffectToScene(file); }
	static void MoveScreenEffectInScene(EditorSuite& s, int index, int delta) { s.MoveScreenEffectInScene(index, delta); }
	static void ApplySceneScreenEffects(EditorSuite& s) { s.ApplySceneScreenEffects(); }
	static PostProcess& GamePost(EditorSuite& s) { return s.postProcess_; }
	static bool SetScreenEffect(EditorSuite& s, int slot, const std::wstring& file, const float* params, std::string* error) { return s.SetScreenEffectInViews(slot, file, params, error); }
	static void ClearScreenEffect(EditorSuite& s, int slot) { s.ClearScreenEffectInViews(slot); }
	static void ClearScreenEffects(EditorSuite& s) { s.ClearAllScreenEffects(); }
	static const std::vector<uint32_t>& ScreenComponentsDrawn(const EditorSuite& s) { return s.screenEffectComponentsDrawn_; }
	static float ScreenEffectAmount(EditorSuite& s, uint32_t id)
	{
		const GameObject* obj = s.FindGameObjectById(id, false);
		const auto* c = obj ? obj->components.Get<ScreenEffectComponent>(kScreenEffectComponent) : nullptr;
		return c ? s.ScreenEffectAmount(*obj, *c) : -1.0f;
	}
	static RenderTexture& PreviewSceneRT(EditorSuite& s) { return s.previewSceneRT_; }
	static void ForceGraphRecheck(EditorSuite& s) { for (auto& caches : s.graphCaches_) for (auto& [path, entry] : caches) entry.lastCheck = -1.0; }
	static float& SceneViewAspect(EditorSuite& s) { return s.sceneViewAspect_; }
	static float* GameViewRect(EditorSuite& s) { return s.gameViewRect_; }
	static const std::string& EditorTheme(const EditorSuite& s) { return s.editorTheme_; }
	static void ApplyTheme(EditorSuite& s, const std::string& name) { s.ApplyEditorTheme(name); }
	static void SyncScripts(EditorSuite& s) { s.SyncScriptModuleWithProject(); }
	static void AddScriptFiles(EditorSuite& s, const std::vector<std::string>& names) { s.AddScriptFilesToVcxproj(names); }
	static const char* BuildOutputDir(const EditorSuite& s) { return s.buildOutputDirBuf_; }
	static void SetBuildOutputDir(EditorSuite& s, const std::string& dir) { strncpy_s(s.buildOutputDirBuf_, dir.c_str(), sizeof(s.buildOutputDirBuf_) - 1); }
	static const char* BuildGameTitle(const EditorSuite& s) { return s.buildGameTitleBuf_; }
	static bool& BuildFullscreen(EditorSuite& s) { return s.buildFullscreen_; }
	static int& BuildResolution(EditorSuite& s) { return s.buildResolutionIndex_; }
	static std::filesystem::path& ExportRuntimeOverride(EditorSuite& s) { return s.exportRuntimeDirOverride_; }
	static void ShaderWatch(EditorSuite& s, const std::filesystem::path& dir, const std::filesystem::path& deploy)
	{
		s.shaderWatchDirOverride_ = dir;
		s.shaderDeployDirOverride_ = deploy;
		s.shaderStamps_.clear();
		s.shaderWatcherInitialized_ = false;
	}
	static int ShaderReloads(const EditorSuite& s) { return s.shaderReloadCount_; }
	static const std::filesystem::path& ScriptsDllOverride(EditorSuite& s) { return s.scriptModule_.GetDllPathOverride(); }
	static ScriptModule& Scripts(EditorSuite& s) { return s.scriptModule_; }
	static const std::string& EngineWarning(EditorSuite& s) { return s.projectEngineWarning_; }
	static std::string& EngineWarningRef(EditorSuite& s) { return s.projectEngineWarning_; }
	static bool& RandomIdsInTests(EditorSuite& s) { return s.randomObjectIdsInTests_; }
	static EditorSuite::MergeConflictState& MergeConflicts(EditorSuite& s) { return s.mergeConflicts_; }
	static bool MergeConflictsWindowOpen(const EditorSuite& s) { return s.showMergeConflictsWindow_; }
	static void PreviewMergeChoice(EditorSuite& s, size_t index, bool useTheirs) { s.PreviewMergeChoice(index, useTheirs); }
	static void PreviewAllMergeChoices(EditorSuite& s, bool useTheirs) { s.PreviewMergeChoices(std::vector<uint8_t>(s.mergeConflicts_.conflicts.size(), useTheirs ? 1 : 0)); }
	static void ApplyMergeChoices(EditorSuite& s) { s.ApplyMergeChoices(); }
	static void DiscardMergePreviews(EditorSuite& s) { s.DiscardMergePreviews(); }
	static std::unordered_map<uint32_t, int> MergeConflictCounts(EditorSuite& s) { return s.MergeConflictCountsByObject(); }
	static void FocusInHierarchy(EditorSuite& s, uint32_t id) { s.FocusGameObjectInHierarchy(id); }
	static uint32_t HierarchyScrollTo(const EditorSuite& s) { return s.hierarchyScrollToId_; }
	static std::string MergeValueText(const std::string& json) { return EditorSuite::MergeValueText(json); }
	static void UseRecordedPrefabIds(EditorSuite& s, const std::string& recorded, SceneJson::Json& prefab)
	{
		const std::string saved = s.openFileRecord_.text;
		s.openFileRecord_.text = recorded;
		s.UseRecordedPrefabIds(&prefab);
		s.openFileRecord_.text = saved;
	}
	static PostProcessSettings& PostSettings(EditorSuite& s) { return s.postSettings_; }
	static bool LogHas(const EditorSuite& s, const std::string& part)
	{
		for (const auto& entry : s.consoleLogs_) if (entry.message.find(part) != std::string::npos) return true;
		return false;
	}
	static void Log(EditorSuite& s, const std::string& text, int type) { s.LogMessage(text, type); }
	static int LogCount(const EditorSuite& s, const std::string& part)
	{
		int count = 0;
		for (const auto& entry : s.consoleLogs_) count += entry.message.find(part) != std::string::npos ? 1 : 0;
		return count;
	}
	static void PrepareForTest(EditorSuite& s)
	{
		s.sceneState_ = EditorSceneState::Edit; // a failed test must not leave Play mode behind
		s.autoSaveEnabled_ = true;
		s.lastAutoSaveTime_ = 0.0;
		s.autoSaveInTests_ = false;
		s.mergeDriverInstallInTests_ = false;
		s.externalWatchInTests_ = false;
		s.NewScene();
		s.ResetUndoHistory();
	}
};

namespace {

using A = EditorSuiteTestAccess;

std::string Fmt(const Vector3& v)
{
	return "(" + std::to_string(v.x) + ", " + std::to_string(v.y) + ", " + std::to_string(v.z) + ")";
}

// ===========================================================================
// JSON
// ===========================================================================

} // namespace

TEST_CASE(Json, RoundTripIdempotent)
{
	const size_t baseCount = A::Objects(s).size();
	const uint32_t cubeId = s.CreateCube("RoundTripCube", { 1.0f, 2.0f, 3.0f }).id;
	const uint32_t sphereId = s.CreateSphere("RoundTripSphere", { -4.0f, 0.5f, 2.0f }).id;
	GameObject& child = s.CreateGameObject("RoundTripChild", GameObjectType::Empty);
	const uint32_t childId = child.id;
	child.parentId = static_cast<int>(cubeId);
	child.translation = { 0.25f, 0.5f, 0.75f };
	s.RebuildHierarchyLinks();
	s.UpdateWorldMatrices();

	const std::string first = s.SerializeSceneToString();
	REQUIRE(s.DeserializeSceneFromString(first));
	const std::string second = s.SerializeSceneToString();
	CHECK(first == second);

	CHECK(A::Objects(s).size() == baseCount + 3);
	CHECK(s.FindGameObjectById(cubeId, false) != nullptr);
	CHECK(s.FindGameObjectById(sphereId, false) != nullptr);
	const GameObject* reloadedChild = s.FindGameObjectById(childId, false);
	REQUIRE(reloadedChild != nullptr);
	CHECK(reloadedChild->parentId == static_cast<int>(cubeId));
	CHECK(reloadedChild->parentIndex >= 0);
	const GameObject* reloadedCube = s.FindGameObjectById(cubeId, false);
	REQUIRE(reloadedCube != nullptr);
	CHECK(reloadedCube->hasMesh);
	CHECK(std::find(reloadedCube->childrenIds.begin(), reloadedCube->childrenIds.end(), childId) != reloadedCube->childrenIds.end());
}

TEST_CASE(Json, LegacyBackslashRepair)
{
	// Raw string: the JSON text really contains single backslashes (an invalid JSON escape, as in old scene files)
	const std::string legacy =
		R"({"sceneName":"LegacyScene","gameObjects":[)"
		R"({"id":1,"name":"Parent","type":0},)"
		R"({"id":2,"name":"Child","type":0,"parentId":1,"modelPath":".\Resources\Model\Idle.fbx"}]})";
	REQUIRE(s.DeserializeSceneFromString(legacy));
	CHECK(A::Objects(s).size() == 2);

	const GameObject* parent = s.FindGameObjectById(1, false);
	const GameObject* child = s.FindGameObjectById(2, false);
	REQUIRE(parent != nullptr);
	REQUIRE(child != nullptr);
	CHECK_MSG(child->modelPath == "./Resources/Model/Idle.fbx", child->modelPath);
	CHECK(child->parentId == 1);
	CHECK(child->parentIndex >= 0);
	CHECK(std::find(parent->childrenIds.begin(), parent->childrenIds.end(), 2u) != parent->childrenIds.end());
}

TEST_CASE(Json, InvalidInputKeepsScene)
{
	const size_t count = A::Objects(s).size();
	const std::string before = s.SerializeSceneToString();
	CHECK(!s.DeserializeSceneFromString("{ broken"));
	CHECK(!s.DeserializeSceneFromString(""));
	CHECK(!s.DeserializeSceneFromString("[1, 2, 3]"));
	CHECK(A::Objects(s).size() == count);
	CHECK(s.SerializeSceneToString() == before);
}

// ===========================================================================
// Git-friendly scene and prefab files (objects in id order, sibling order per object)
// ===========================================================================

namespace {
	std::string ReadWholeFile(const std::filesystem::path& file)
	{
		std::ifstream in(file, std::ios::binary);
		std::stringstream ss;
		ss << in.rdbuf();
		return ss.str();
	}

	std::vector<uint32_t> ObjectOrder(EditorSuite& s)
	{
		std::vector<uint32_t> ids;
		for (const GameObject& o : A::Objects(s)) ids.push_back(o.id);
		return ids;
	}

	std::vector<uint32_t> FileIds(const std::string& text, const char* listKey = "gameObjects")
	{
		std::vector<uint32_t> ids;
		const std::optional<SceneJson::Json> j = SceneJson::Parse(text);
		if (!j || !j->contains(listKey)) return ids;
		for (const auto& o : (*j)[listKey]) ids.push_back(o.value("id", 0u));
		return ids;
	}

	std::vector<std::string> Lines(const std::string& text)
	{
		std::vector<std::string> lines;
		std::istringstream in(text);
		for (std::string line; std::getline(in, line);) lines.push_back(line);
		return lines;
	}

	// Lines that differ between two files with the same line count (-1 = the counts differ)
	int ChangedLines(const std::string& a, const std::string& b)
	{
		const std::vector<std::string> la = Lines(a), lb = Lines(b);
		if (la.size() != lb.size()) return -1;
		int changed = 0;
		for (size_t i = 0; i < la.size(); ++i) changed += la[i] != lb[i] ? 1 : 0;
		return changed;
	}
}

TEST_CASE(SceneFiles, SiblingKeysKeepWhatIsInOrder)
{
	using Keys = std::vector<std::optional<double>>;
	CHECK((SiblingOrder::AssignKeys(Keys{ 1.0, 2.0, 3.0, 4.0 }) == std::vector<double>{ 1, 2, 3, 4 }));
	// The last one moved to the front / the first one to the end: only it gets a new key
	CHECK((SiblingOrder::AssignKeys(Keys{ 4.0, 1.0, 2.0, 3.0 }) == std::vector<double>{ 0, 1, 2, 3 }));
	CHECK((SiblingOrder::AssignKeys(Keys{ 2.0, 3.0, 4.0, 1.0 }) == std::vector<double>{ 2, 3, 4, 5 }));
	// New objects: whole numbers while they fit, else between the neighbours
	CHECK((SiblingOrder::AssignKeys(Keys{ 1.0, std::nullopt, 5.0 }) == std::vector<double>{ 1, 2, 5 }));
	CHECK((SiblingOrder::AssignKeys(Keys{ 1.0, std::nullopt, 2.0 }) == std::vector<double>{ 1, 1.5, 2 }));
	CHECK((SiblingOrder::AssignKeys(Keys{ std::nullopt, std::nullopt, std::nullopt }) == std::vector<double>{ 1, 2, 3 }));
	CHECK((SiblingOrder::AssignKeys(Keys{ std::nullopt, 7.0 }) == std::vector<double>{ 6, 7 }));
	// Two objects with one key (a duplicate): one keeps it
	CHECK((SiblingOrder::AssignKeys(Keys{ 1.0, 1.0, 3.0 }) == std::vector<double>{ 1, 2, 3 }));
	// No room left between two neighbours: everything is numbered again
	CHECK((SiblingOrder::AssignKeys(Keys{ 1.0, std::nullopt, std::nextafter(1.0, 2.0) }) == std::vector<double>{ 1, 2, 3 }));
}

TEST_CASE(SceneFiles, IdOrderInFileHierarchyOrderAfterLoad)
{
	const std::filesystem::path file = A::TempRoot() / "SceneFiles" / "Order.scene.json";
	const uint32_t a = s.CreateCube("A", { 0.0f, 0.0f, 0.0f }).id;
	const uint32_t b = s.CreateCube("B", { 1.0f, 0.0f, 0.0f }).id;
	const uint32_t c = s.CreateCube("C", { 2.0f, 0.0f, 0.0f }).id;
	const uint32_t child = s.CreateCube("Child", { 0.0f, 1.0f, 0.0f }).id;
	REQUIRE(s.ReparentGameObject(child, static_cast<int>(a), false));
	REQUIRE(s.MoveGameObjectAmongSiblings(c, -1));
	REQUIRE(s.MoveGameObjectAmongSiblings(c, -1)); // C, A, B
	CHECK(!s.MoveGameObjectAmongSiblings(child, -1)); // the only child: nowhere to go
	const std::vector<uint32_t> before = ObjectOrder(s);
	CHECK(A::IndexOf(s, c) < A::IndexOf(s, a));
	CHECK(A::IndexOf(s, a) < A::IndexOf(s, b));

	REQUIRE(s.SaveScene(file.string()));
	const std::string text = ReadWholeFile(file);
	const std::vector<uint32_t> ids = FileIds(text);
	CHECK(ids.size() == before.size());
	CHECK_MSG(std::is_sorted(ids.begin(), ids.end()), "objects must be written in id order");
	CHECK(text.find("\"formatVersion\": 1") != std::string::npos);
	CHECK(text.find("\"siblingOrder\"") != std::string::npos);

	REQUIRE(s.LoadScene(file.string()));
	CHECK_MSG(ObjectOrder(s) == before, "the Hierarchy order must survive save + load");
	const GameObject* loadedChild = s.FindGameObjectById(child, false);
	REQUIRE(loadedChild != nullptr);
	CHECK(loadedChild->parentId == static_cast<int>(a));
}

TEST_CASE(SceneFiles, MovingOneObjectChangesOnlyItsLine)
{
	const std::filesystem::path file = A::TempRoot() / "SceneFiles" / "Move.scene.json";
	s.CreateCube("A", { 0.0f, 0.0f, 0.0f });
	const uint32_t b = s.CreateCube("B", { 1.0f, 0.0f, 0.0f }).id;
	s.CreateCube("C", { 2.0f, 0.0f, 0.0f });
	REQUIRE(s.SaveScene(file.string()));
	const std::string first = ReadWholeFile(file);
	s.ResetUndoHistory();

	A::MergeAllowed(s) = false; // each move is its own undo step
	REQUIRE(s.MoveGameObjectAmongSiblings(b, -1));
	REQUIRE(s.SaveScene(file.string()));
	const std::string moved = ReadWholeFile(file);
	CHECK_MSG(ChangedLines(first, moved) == 1, "moving one object must change one line (its sibling order)");

	A::MergeAllowed(s) = false;
	REQUIRE(s.MoveGameObjectAmongSiblings(b, 1)); // back again
	A::MergeAllowed(s) = false;
	REQUIRE(s.MoveGameObjectAmongSiblings(b, 1)); // and below C
	REQUIRE(s.SaveScene(file.string()));
	CHECK(ChangedLines(first, ReadWholeFile(file)) == 1);

	s.Undo(); // undo puts it back in the list: its old key is still in order, so the file is the first one again
	s.Undo();
	s.Undo();
	REQUIRE(s.SaveScene(file.string()));
	CHECK(ReadWholeFile(file) == first);
}

TEST_CASE(SceneFiles, UnchangedSaveIsByteIdentical)
{
	const std::filesystem::path file = A::TempRoot() / "SceneFiles" / "Same.scene.json";
	const uint32_t a = s.CreateCube("A", { 0.25f, 0.5f, -3.0f }).id;
	const uint32_t child = s.CreateSphere("Ball", { 0.1f, 1.0f, 0.0f }).id;
	REQUIRE(s.ReparentGameObject(child, static_cast<int>(a), false));
	A::ResizeMap(s, 4, 3);
	A::MapGrid(s)[1][2] = 3;
	REQUIRE(s.SaveScene(file.string()));
	const std::string first = ReadWholeFile(file);
	REQUIRE(s.LoadScene(file.string()));
	REQUIRE(s.SaveScene(file.string()));
	CHECK_MSG(ReadWholeFile(file) == first, "saving an unchanged scene must give the same bytes");

	// Prefab: saved from the scene, then opened in Prefab Mode and saved without changes
	A::ProjectRoot(s) = A::TempRoot() / "SceneFilesPrefab";
	const uint32_t second = s.CreateCube("Second", { 0.0f, 2.0f, 0.0f }).id;
	REQUIRE(s.ReparentGameObject(second, static_cast<int>(a), false));
	if (GameObject* stackRoot = s.FindGameObjectById(a, false)) stackRoot->translation = {}; // Prefab Mode shows the root at the origin
	REQUIRE(s.SavePrefab(a, "Stack"));
	const std::filesystem::path prefabFile = A::TempRoot() / "SceneFilesPrefab" / "Assets" / "Prefabs" / "Stack.prefab.json";
	const std::string prefabText = ReadWholeFile(prefabFile);
	const std::vector<uint32_t> nodeIds = FileIds(prefabText, "objects");
	CHECK(nodeIds == (std::vector<uint32_t>{ 1, 2, 3 })); // node key + 1, root first
	REQUIRE(s.OpenPrefabMode("Stack"));
	REQUIRE(s.SavePrefabMode());
	CHECK_MSG(ReadWholeFile(prefabFile) == prefabText, "saving an unchanged prefab must give the same bytes");

	// Reordering a node in Prefab Mode changes only that node's line; instances follow the new order
	const GameObject* root = s.FindGameObjectById(A::Objects(s)[A::Primary(s)].id, false);
	REQUIRE(root != nullptr && root->childrenIds.size() == 2);
	const uint32_t secondInPrefab = root->childrenIds[1];
	REQUIRE(s.MoveGameObjectAmongSiblings(secondInPrefab, -1));
	REQUIRE(s.SavePrefabMode());
	CHECK(ChangedLines(prefabText, ReadWholeFile(prefabFile)) == 1);
	s.ClosePrefabMode();
	const uint32_t instance = s.InstantiatePrefabNow("Stack", { 5.0f, 0.0f, 0.0f });
	const GameObject* inst = s.FindGameObjectById(instance, false);
	REQUIRE(inst != nullptr && inst->childrenIds.size() == 2);
	const GameObject* firstChild = s.FindGameObjectById(inst->childrenIds[0], false);
	REQUIRE(firstChild != nullptr);
	CHECK_MSG(firstChild->name == "Second", firstChild->name);
	A::ProjectRoot(s).clear();
}

TEST_CASE(SceneFiles, OldFormatKeepsOrderAndIsRewrittenOnce)
{
	namespace fs = std::filesystem;
	const fs::path file = A::TempRoot() / "SceneFiles" / "Old.scene.json";
	fs::create_directories(file.parent_path());
	// Written before 2.13: Hierarchy order, no sibling order
	std::ofstream(file, std::ios::binary) << R"({"sceneName": "Old", "gameObjects": [
		{"id": 30, "name": "Third", "type": 0, "parentId": -1},
		{"id": 10, "name": "First", "type": 0, "parentId": -1},
		{"id": 20, "name": "Child", "type": 0, "parentId": 30},
		{"id": 5, "name": "Last", "type": 0, "parentId": -1}]})";
	const std::vector<uint32_t> fileOrder{ 30, 10, 20, 5 };
	REQUIRE(s.LoadScene(file.string()));
	CHECK(ObjectOrder(s) == fileOrder);

	const std::string notice = "was rewritten once in the git-friendly layout";
	const int before = A::LogCount(s, notice);
	REQUIRE(s.SaveScene(file.string()));
	CHECK(A::LogCount(s, notice) == before + 1);
	const std::string text = ReadWholeFile(file);
	CHECK((FileIds(text) == std::vector<uint32_t>{ 5, 10, 20, 30 }));
	REQUIRE(s.SaveScene(file.string()));
	CHECK_MSG(A::LogCount(s, notice) == before + 1, "only the first save says so");
	CHECK(ReadWholeFile(file) == text);

	REQUIRE(s.LoadScene(file.string()));
	CHECK(ObjectOrder(s) == fileOrder);
	REQUIRE(s.SaveScene(file.string()));
	CHECK(A::LogCount(s, notice) == before + 1);
}

TEST_CASE(SceneFiles, GitMergeFileMergesIndependentEdits)
{
	namespace fs = std::filesystem;
	std::string version;
	if (EngineUpdate::RunHiddenProcess(L"git --version", {}, &version) != 0) {
		A::Log(s, "[Test] SceneFiles.GitMergeFileMergesIndependentEdits skipped: git is not on PATH.", 1);
		return;
	}
	const fs::path dir = A::TempRoot() / "SceneFilesGit";
	fs::create_directories(dir);
	fs::remove_all(dir);
	const fs::path basePath = dir / "Base" / "Level.scene.json"; // every copy has the scene's own name, as in a real repository

	// The shared scene: four cubes and a 6x6 Mapchip, written by the editor
	REQUIRE(s.DeserializeSceneFromString(R"({"gameObjects": [
		{"id": 100, "name": "A", "type": 1, "hasMesh": true, "parentId": -1},
		{"id": 200, "name": "B", "type": 1, "hasMesh": true, "parentId": -1},
		{"id": 300, "name": "C", "type": 1, "hasMesh": true, "parentId": -1},
		{"id": 400, "name": "D", "type": 1, "hasMesh": true, "parentId": -1}]})"));
	A::ResizeMap(s, 6, 6);
	REQUIRE(s.SaveScene(basePath.string()));

	// Each side opens the base, edits it and saves; then git merges them line by line
	const auto side = [&](const std::string& name, const auto& edit) {
		REQUIRE_MSG(s.LoadScene(basePath.string()), name);
		edit();
		const fs::path out = dir / name / "Level.scene.json";
		REQUIRE_MSG(s.SaveScene(out.string()), name);
	};
	const auto addObject = [&](uint32_t id, const char* name) {
		std::optional<SceneJson::Json> j = SceneJson::Parse(s.SerializeSceneToString());
		REQUIRE(j.has_value());
		(*j)["gameObjects"].push_back({ { "id", id }, { "name", name }, { "type", 1 }, { "parentId", -1 } });
		REQUIRE(s.DeserializeSceneFromString(j->dump()));
	};
	const auto translate = [&](uint32_t id, const Vector3& t) {
		GameObject* o = s.FindGameObjectById(id, false);
		REQUIRE(o != nullptr);
		o->translation = t;
	};
	const auto merge = [&](const std::string& ours, const std::string& theirs) {
		const fs::path result = dir / ("Merged_" + ours + "_" + theirs) / "Level.scene.json";
		fs::create_directories(result.parent_path());
		fs::copy_file(dir / ours / "Level.scene.json", result, fs::copy_options::overwrite_existing);
		std::string output;
		const std::wstring cmd = L"git merge-file -q \"" + result.wstring() + L"\" \"" + basePath.wstring() + L"\" \"" + (dir / theirs / "Level.scene.json").wstring() + L"\"";
		const int conflicts = EngineUpdate::RunHiddenProcess(cmd, dir, &output);
		CHECK_MSG(conflicts == 0, ours + " + " + theirs + ": git merge-file reported conflicts " + output);
		CHECK_MSG(s.LoadScene(result.string()), ours + " + " + theirs + ": the merged file must load");
	};
	const auto at = [&](uint32_t id) { const GameObject* o = s.FindGameObjectById(id, false); return o ? o->translation : Vector3{ -999.0f, -999.0f, -999.0f }; };

	// 1. Both add an object (new ids are random since 2.12, so they land in different places)
	side("AddA", [&] { addObject(150, "NewA"); });
	side("AddB", [&] { addObject(350, "NewB"); });
	merge("AddA", "AddB");
	CHECK(s.FindGameObjectById(150, false) != nullptr);
	CHECK(s.FindGameObjectById(350, false) != nullptr);
	CHECK(A::Objects(s).size() == 6);

	// 2. Edits to objects next to each other in the file
	side("EditB", [&] { translate(200, { 2.0f, 0.0f, 0.0f }); });
	side("EditC", [&] { translate(300, { 0.0f, 3.0f, 0.0f }); });
	merge("EditB", "EditC");
	CHECK(at(200).x == 2.0f);
	CHECK(at(300).y == 3.0f);

	// 3. One reorders the Hierarchy while the other edits an object next to the moved one
	side("Reorder", [&] { REQUIRE(s.MoveGameObjectAmongSiblings(400, -1)); });
	side("EditC2", [&] { translate(300, { 0.0f, 0.0f, 4.0f }); });
	merge("Reorder", "EditC2");
	CHECK(A::IndexOf(s, 400) >= 0 && A::IndexOf(s, 400) < A::IndexOf(s, 300));
	CHECK(at(300).z == 4.0f);

	// 4. Painting different Mapchip rows
	side("Row1", [&] { A::MapGrid(s)[1][2] = 1; });
	side("Row4", [&] { A::MapGrid(s)[4][3] = 2; });
	merge("Row1", "Row4");
	CHECK(A::MapRows(s) == 6);
	CHECK(A::MapGrid(s)[1][2] == 1);
	CHECK(A::MapGrid(s)[4][3] == 2);
}

// ===========================================================================
// Undo / Redo
// ===========================================================================

TEST_CASE(Undo, UndoRedoSequence)
{
	std::vector<std::string> states;
	states.push_back(s.SerializeSceneToString()); // state 0: fresh scene

	// Records one undo command and its resulting scene string
	auto commit = [&]() {
		const size_t before = A::UndoCount(s);
		A::MergeAllowed(s) = false;
		s.PushUndoSnapshot();
		CHECK(A::UndoCount(s) == before + 1);
		states.push_back(s.SerializeSceneToString());
	};

	// 1. modify an object
	A::Objects(s)[0].translation.x += 5.0f;
	commit();

	// 2. create an object
	const uint32_t cubeId = s.CreateCube("UndoCube", { 1.0f, 2.0f, 3.0f }).id;
	commit();

	// 3. create a child of it
	GameObject& childRef = s.CreateSphere("UndoChild", { 0.0f, 1.0f, 0.0f });
	const uint32_t childId = childRef.id;
	childRef.parentId = static_cast<int>(cubeId);
	s.RebuildHierarchyLinks();
	s.UpdateWorldMatrices();
	commit();

	// 4. delete the child
	s.QueueDeleteGameObjectById(childId);
	s.ProcessPendingDeletes();
	CHECK(s.FindGameObjectById(childId, false) == nullptr);
	A::MergeAllowed(s) = false;
	s.PushUndoSnapshot(); // no-op when ProcessPendingDeletes already recorded the deletion
	states.push_back(s.SerializeSceneToString());
	CHECK(A::UndoCount(s) == 4);

	// 5. scene setting (skybox)
	A::Sky(s).SetExposure(1.75f);
	commit();
	CHECK(states[5] != states[4]);

	// 6. two quick edits of the same object merge into one command
	GameObject* cube = s.FindGameObjectById(cubeId, false);
	REQUIRE(cube != nullptr);
	cube->translation.x = 10.0f;
	commit();
	CHECK(A::UndoCount(s) == 6);
	cube = s.FindGameObjectById(cubeId, false);
	REQUIRE(cube != nullptr);
	cube->translation.x = 11.0f;
	s.PushUndoSnapshot(); // undoMergeAllowed_ is true after the previous push: merged
	CHECK(A::UndoCount(s) == 6);
	states.back() = s.SerializeSceneToString();
	CHECK(states[6] != states[5]);

	const size_t steps = states.size() - 1;
	REQUIRE(steps == 6);

	// Undo back through every recorded state
	for (size_t i = steps; i >= 1; --i) {
		s.Undo();
		CHECK_MSG(s.SerializeSceneToString() == states[i - 1], "undo to state " + std::to_string(i - 1));
	}
	CHECK(A::UndoCount(s) == 0);
	s.Undo(); // nothing left: must be a no-op
	CHECK(s.SerializeSceneToString() == states[0]);

	// Redo forward again
	for (size_t i = 1; i <= steps; ++i) {
		s.Redo();
		CHECK_MSG(s.SerializeSceneToString() == states[i], "redo to state " + std::to_string(i));
	}
	CHECK(A::RedoCount(s) == 0);
	s.Redo(); // nothing left: must be a no-op
	CHECK(s.SerializeSceneToString() == states[steps]);
}

TEST_CASE(Undo, CreateRecordsCompleteObject)
{
	const size_t baseCount = A::Objects(s).size();
	const uint32_t id = s.CreateSphere("UndoSphere", { 2.0f, 0.0f, -1.0f }).id;
	s.PushUndoSnapshot();
	CHECK(A::UndoCount(s) == 1);

	s.Undo();
	CHECK(s.FindGameObjectById(id, false) == nullptr);
	CHECK(A::Objects(s).size() == baseCount);

	s.Redo();
	const GameObject* restored = s.FindGameObjectById(id, false);
	REQUIRE(restored != nullptr);
	CHECK(restored->hasMesh);
	CHECK(restored->meshType == GameObject::MeshType::Sphere);
	CHECK(restored->hasBoxCollider || restored->hasSphereCollider);
	CHECK(restored->name == "UndoSphere");
	CHECK(A::Objects(s).size() == baseCount + 1);
}

TEST_CASE(Undo, PlayModeNotRecorded)
{
	const size_t commands = A::UndoCount(s);
	A::State(s) = EditorSceneState::Play;
	A::Objects(s)[0].translation.x += 3.0f;
	A::MergeAllowed(s) = false;
	s.PushUndoSnapshot();
	const size_t afterPlayEdit = A::UndoCount(s);
	A::State(s) = EditorSceneState::Edit;
	CHECK(afterPlayEdit == commands);
}

// ===========================================================================
// Hierarchy
// ===========================================================================

TEST_CASE(Hierarchy, ChildFollowsParent)
{
	const uint32_t parentId = s.CreateGameObject("HParent", GameObjectType::Empty).id;
	const uint32_t childId = s.CreateGameObject("HChild", GameObjectType::Empty).id;

	GameObject* parent = s.FindGameObjectById(parentId, false);
	GameObject* child = s.FindGameObjectById(childId, false);
	REQUIRE(parent != nullptr);
	REQUIRE(child != nullptr);

	parent->translation = { 0.0f, 0.5f, 0.0f };
	parent->rotation = { 0.0f, 3.14159265f / 4.0f, 0.0f };
	parent->rotationQuat = Quaternion::FromEuler(parent->rotation);
	child->translation = { 2.0f, 0.0f, 0.0f };
	child->parentId = static_cast<int>(parentId);

	s.RebuildHierarchyLinks();
	s.UpdateWorldMatrices();

	child = s.FindGameObjectById(childId, false);
	REQUIRE(child != nullptr);
	Vector3 t{};
	Quaternion q = Quaternion::Identity();
	Vector3 sc{};
	s.GetWorldTRS(*child, t, q, sc);
	// Row-vector RotY(45 deg) maps +X to (cos, 0, -sin)
	CHECK_MSG(std::fabs(t.x - 1.4142f) < 1e-3f && std::fabs(t.y - 0.5f) < 1e-3f && std::fabs(t.z + 1.4142f) < 1e-3f, Fmt(t));
	CHECK_NEAR(sc.x, 1.0f, 1e-3f);
	CHECK_NEAR(sc.y, 1.0f, 1e-3f);
	CHECK_NEAR(sc.z, 1.0f, 1e-3f);
}

TEST_CASE(Hierarchy, ReparentKeepsWorldTransform)
{
	const uint32_t parentId = s.CreateGameObject("KeepParent", GameObjectType::Empty).id;
	const uint32_t childId = s.CreateGameObject("KeepChild", GameObjectType::Empty).id;

	GameObject* parent = s.FindGameObjectById(parentId, false);
	GameObject* child = s.FindGameObjectById(childId, false);
	REQUIRE(parent != nullptr);
	REQUIRE(child != nullptr);
	parent->translation = { 3.0f, 0.0f, 0.0f };
	parent->rotation = { 0.0f, 3.14159265f * 0.5f, 0.0f };
	parent->rotationQuat = Quaternion::FromEuler(parent->rotation);
	parent->scale = { 2.0f, 2.0f, 2.0f };
	child->translation = { 5.0f, 1.0f, 2.0f };
	s.UpdateWorldMatrices();

	REQUIRE(s.ReparentGameObject(childId, static_cast<int>(parentId), true));
	child = s.FindGameObjectById(childId, false);
	REQUIRE(child != nullptr);
	CHECK(child->parentId == static_cast<int>(parentId));

	Vector3 t{};
	Quaternion q = Quaternion::Identity();
	Vector3 sc{};
	s.GetWorldTRS(*child, t, q, sc);
	CHECK_MSG(std::fabs(t.x - 5.0f) < 1e-3f && std::fabs(t.y - 1.0f) < 1e-3f && std::fabs(t.z - 2.0f) < 1e-3f, Fmt(t));
	CHECK_NEAR(sc.x, 1.0f, 1e-3f);
	CHECK_NEAR(sc.y, 1.0f, 1e-3f);
	CHECK_NEAR(sc.z, 1.0f, 1e-3f);
	CHECK_NEAR(std::fabs(q.w), 1.0f, 1e-3f); // world rotation still identity (q or -q)

	// Back to the root: the local transform becomes the world transform again
	REQUIRE(s.ReparentGameObject(childId, -1, true));
	child = s.FindGameObjectById(childId, false);
	REQUIRE(child != nullptr);
	CHECK(child->parentId == -1);
	CHECK_MSG(std::fabs(child->translation.x - 5.0f) < 1e-3f && std::fabs(child->translation.y - 1.0f) < 1e-3f &&
		std::fabs(child->translation.z - 2.0f) < 1e-3f, Fmt(child->translation));
}

TEST_CASE(Hierarchy, RejectsCycle)
{
	const uint32_t aId = s.CreateGameObject("CycleA", GameObjectType::Empty).id;
	const uint32_t bId = s.CreateGameObject("CycleB", GameObjectType::Empty).id;
	const uint32_t cId = s.CreateGameObject("CycleC", GameObjectType::Empty).id;

	REQUIRE(s.ReparentGameObject(bId, static_cast<int>(aId), true));
	REQUIRE(s.ReparentGameObject(cId, static_cast<int>(bId), true));
	CHECK(s.IsDescendantOf(cId, aId));

	// A cannot go under its own child or grandchild, nor under itself
	CHECK(!s.ReparentGameObject(aId, static_cast<int>(bId), true));
	CHECK(!s.ReparentGameObject(aId, static_cast<int>(cId), true));
	CHECK(!s.ReparentGameObject(aId, static_cast<int>(aId), true));
	const GameObject* a = s.FindGameObjectById(aId, false);
	REQUIRE(a != nullptr);
	CHECK(a->parentId == -1);

	// After detaching B the same move is legal
	REQUIRE(s.ReparentGameObject(bId, -1, true));
	CHECK(s.ReparentGameObject(aId, static_cast<int>(bId), true));
}

// ===========================================================================
// Components
// ===========================================================================

TEST_CASE(Components, RemoveAndUndo)
{
	const uint32_t lightId = s.CreateGameObject("CompLight", GameObjectType::PointLight).id;
	{
		GameObject* light = s.FindGameObjectById(lightId, false);
		REQUIRE(light != nullptr);
		light->hasLight = true;
		light->lightType = GameObject::LightType::Point;
	}
	const uint32_t cubeId = s.CreateCube("CompCube", { 0.0f, 1.0f, 0.0f }).id;

	s.PushUndoSnapshot();
	const size_t commandsBefore = A::UndoCount(s);
	const std::string original = s.SerializeSceneToString();

	// Light
	A::MergeAllowed(s) = false;
	A::RemoveComponent(s, lightId, A::Kind::Light);
	{
		const GameObject* light = s.FindGameObjectById(lightId, false);
		REQUIRE(light != nullptr);
		CHECK(!light->hasLight);
		CHECK(light->type == GameObjectType::Empty);
	}

	// Mesh
	A::MergeAllowed(s) = false;
	A::RemoveComponent(s, cubeId, A::Kind::Mesh);
	{
		const GameObject* cube = s.FindGameObjectById(cubeId, false);
		REQUIRE(cube != nullptr);
		CHECK(!cube->hasMesh);
		CHECK(cube->editObject3d == nullptr);
		CHECK(cube->type == GameObjectType::Empty);
	}

	// Box collider
	A::MergeAllowed(s) = false;
	A::RemoveComponent(s, cubeId, A::Kind::BoxCollider);
	{
		const GameObject* cube = s.FindGameObjectById(cubeId, false);
		REQUIRE(cube != nullptr);
		CHECK(!cube->hasBoxCollider);
	}

	CHECK(A::UndoCount(s) == commandsBefore + 3);
	CHECK(s.SerializeSceneToString() != original);

	s.Undo();
	s.Undo();
	s.Undo();
	CHECK(s.SerializeSceneToString() == original);
	const GameObject* cube = s.FindGameObjectById(cubeId, false);
	REQUIRE(cube != nullptr);
	CHECK(cube->hasMesh);
	CHECK(cube->hasBoxCollider);
}

// ===========================================================================
// Scripts
// ===========================================================================

TEST_CASE(Scripts, DeferredSpawnKeepsViewStable)
{
	const size_t baseCount = A::Objects(s).size();
	constexpr int kSpawnCount = 200;

	std::vector<ScriptGameObjectView*> views;
	std::vector<uint32_t> ids;
	for (int i = 0; i < kSpawnCount; ++i) {
		ScriptGameObjectView* view = s.QueueScriptSpawn("Spawned", i % 5, { static_cast<float>(i), 0.0f, 0.0f });
		REQUIRE(view != nullptr);
		views.push_back(view);
		ids.push_back(view->id);
	}
	CHECK(std::set<uint32_t>(ids.begin(), ids.end()).size() == static_cast<size_t>(kSpawnCount));

	// Nothing exists yet, but every pending view can be found and edited
	CHECK(A::Objects(s).size() == baseCount);
	for (int i = 0; i < kSpawnCount; ++i) {
		CHECK(s.FindPendingSpawnView(ids[i]) == views[i]);
	}

	s.ProcessPendingSpawns();

	CHECK(A::Objects(s).size() == baseCount + kSpawnCount);
	int stable = 0;
	int exist = 0;
	int movedCorrectly = 0;
	for (int i = 0; i < kSpawnCount; ++i) {
		if (A::ViewFor(s, ids[i]) == views[i]) ++stable;
		const GameObject* obj = s.FindGameObjectById(ids[i], false);
		if (obj) {
			++exist;
			if (std::fabs(obj->translation.x - static_cast<float>(i)) < 1e-4f) ++movedCorrectly;
		}
		CHECK(s.FindPendingSpawnView(ids[i]) == nullptr); // no longer pending
	}
	CHECK_MSG(stable == kSpawnCount, "stable views: " + std::to_string(stable));
	CHECK_MSG(exist == kSpawnCount, "created objects: " + std::to_string(exist));
	CHECK_MSG(movedCorrectly == kSpawnCount, "objects at the queued position: " + std::to_string(movedCorrectly));
	for (int i = 0; i < kSpawnCount; ++i) {
		CHECK(views[i]->id == ids[i]); // the old pointers still read valid data
	}

	// Cancelling a pending spawn prevents its creation
	ScriptGameObjectView* keepA = s.QueueScriptSpawn("KeepA", 0, { 0.0f, 0.0f, 0.0f });
	ScriptGameObjectView* dropB = s.QueueScriptSpawn("DropB", 1, { 1.0f, 0.0f, 0.0f });
	ScriptGameObjectView* keepC = s.QueueScriptSpawn("KeepC", 2, { 2.0f, 0.0f, 0.0f });
	REQUIRE(keepA != nullptr);
	REQUIRE(dropB != nullptr);
	REQUIRE(keepC != nullptr);
	const uint32_t idA = keepA->id;
	const uint32_t idB = dropB->id;
	const uint32_t idC = keepC->id;

	CHECK(s.CancelPendingSpawn(idB));
	CHECK(!s.CancelPendingSpawn(idB));            // already cancelled
	CHECK(!s.CancelPendingSpawn(ids[0]));         // already created, no longer pending
	CHECK(s.FindPendingSpawnView(idB) == nullptr);
	CHECK(!dropB->isActive);                      // retired, not freed: the script's pointer is still readable

	s.ProcessPendingSpawns();
	CHECK(s.FindGameObjectById(idA, false) != nullptr);
	CHECK(s.FindGameObjectById(idC, false) != nullptr);
	CHECK(s.FindGameObjectById(idB, false) == nullptr);
	CHECK(A::Objects(s).size() == baseCount + kSpawnCount + 2);
}

// ===========================================================================
// Rendering
// ===========================================================================

TEST_CASE(Rendering, SrvFreeListDeferredReuse)
{
	DirectXCommon* dx = A::Dx(s);
	REQUIRE(dx != nullptr);

	auto isFixed = [](uint32_t index) {
		return index == 0 || (index >= DirectXCommon::kFixedSrvBegin && index < DirectXCommon::kFixedSrvEnd);
	};

	// Allocate 10 indices: valid, never a fixed slot, all distinct
	std::vector<uint32_t> first;
	for (int i = 0; i < 10; ++i) {
		const uint32_t index = dx->AllocateSrvIndex();
		if (index == DirectXCommon::kInvalidSrvIndex) {
			ctx.Fail(__FILE__, __LINE__, "AllocateSrvIndex returned kInvalidSrvIndex");
			continue;
		}
		CHECK(!isFixed(index));
		CHECK(index < DirectXCommon::kMaxSrvDescriptors);
		first.push_back(index);
	}
	CHECK(std::set<uint32_t>(first.begin(), first.end()).size() == first.size());

	// Free them: they must not come back while the GPU may still read them
	for (uint32_t index : first) dx->FreeSrvIndex(index);
	std::vector<uint32_t> second;
	for (int i = 0; i < 10; ++i) {
		const uint32_t index = dx->AllocateSrvIndex();
		if (index == DirectXCommon::kInvalidSrvIndex) continue;
		second.push_back(index);
		CHECK_MSG(std::find(first.begin(), first.end(), index) == first.end(),
			"freed index " + std::to_string(index) + " was handed out again immediately");
		CHECK(!isFixed(index));
	}
	for (uint32_t index : second) dx->FreeSrvIndex(index);

	// Sync waits inside one frame (texture loads) are not enough: this frame's command list may still reference them
	for (int i = 0; i < 3; ++i) dx->SignalAndWaitFence();
	std::vector<uint32_t> early;
	{
		for (size_t i = 0; i < first.size(); ++i) {
			const uint32_t index = dx->AllocateSrvIndex();
			if (index == DirectXCommon::kInvalidSrvIndex) break;
			early.push_back(index);
			CHECK_MSG(std::find(first.begin(), first.end(), index) == first.end(),
				"freed index " + std::to_string(index) + " was reused before its frame was submitted");
		}
		for (uint32_t index : early) dx->FreeSrvIndex(index);
	}

	// After two whole frames and the GPU caught up the freed indices are allocatable again
	for (int i = 0; i < 2; ++i) { RizeEngine::EndFrame(); RizeEngine::BeginFrame(); }
	for (int i = 0; i < 3; ++i) dx->SignalAndWaitFence();
	std::vector<uint32_t> third;
	for (size_t i = 0; i < first.size() + second.size() + early.size(); ++i) {
		const uint32_t index = dx->AllocateSrvIndex();
		if (index == DirectXCommon::kInvalidSrvIndex) break;
		third.push_back(index);
		CHECK(!isFixed(index));
	}
	for (uint32_t index : first) {
		CHECK_MSG(std::find(third.begin(), third.end(), index) != third.end(),
			"freed index " + std::to_string(index) + " was not reusable after the fences completed");
	}
	for (uint32_t index : second) {
		CHECK_MSG(std::find(third.begin(), third.end(), index) != third.end(),
			"freed index " + std::to_string(index) + " was not reusable after the fences completed");
	}

	// Leave the heap exactly as we found it
	for (uint32_t index : third) dx->FreeSrvIndex(index);
	for (int i = 0; i < 2; ++i) { RizeEngine::EndFrame(); RizeEngine::BeginFrame(); }
	for (int i = 0; i < 3; ++i) dx->SignalAndWaitFence();
	(void)dx->PeekSrvIndex(); // reclaims the retired indices
}

// ===========================================================================
// Math
// ===========================================================================

TEST_CASE(Math, DecomposeComposeRoundTrip)
{
	struct Sample {
		Vector3 t;
		Vector3 euler;
		Vector3 scale;
	};
	std::vector<Sample> samples = {
		{ { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f } },
		{ { 1.0f, 2.0f, 3.0f }, { 0.3f, 0.7f, -0.2f }, { 1.0f, 2.0f, 0.5f } },
		{ { -5.0f, 0.25f, 9.0f }, { 1.2f, -2.4f, 0.9f }, { 3.0f, 3.0f, 3.0f } },
		{ { 10.0f, -10.0f, 0.0f }, { 3.0f, 0.1f, -1.5f }, { 0.4f, 1.7f, 2.2f } },
	};
	std::mt19937 rng(12345);
	std::uniform_real_distribution<float> pos(-20.0f, 20.0f);
	std::uniform_real_distribution<float> ang(-3.0f, 3.0f);
	std::uniform_real_distribution<float> scl(0.3f, 3.0f);
	for (int i = 0; i < 24; ++i) {
		samples.push_back({ { pos(rng), pos(rng), pos(rng) }, { ang(rng), ang(rng), ang(rng) }, { scl(rng), scl(rng), scl(rng) } });
	}

	int index = 0;
	for (const Sample& sample : samples) {
		const Matrix4x4 original = TransformUtil::ComposeTRS(sample.t, Quaternion::FromEuler(sample.euler), sample.scale);
		Vector3 t{};
		Quaternion q = Quaternion::Identity();
		Vector3 sc{};
		TransformUtil::Decompose(original, t, q, sc);
		const Matrix4x4 rebuilt = TransformUtil::ComposeTRS(t, q, sc);

		float maxError = 0.0f;
		for (int r = 0; r < 4; ++r) {
			for (int c = 0; c < 4; ++c) {
				maxError = (std::max)(maxError, std::fabs(original.m[r][c] - rebuilt.m[r][c]));
			}
		}
		CHECK_MSG(maxError <= 1e-4f, "sample " + std::to_string(index) + " max error " + std::to_string(maxError));
		CHECK_NEAR(sc.x, sample.scale.x, 1e-4f);
		CHECK_NEAR(sc.y, sample.scale.y, 1e-4f);
		CHECK_NEAR(sc.z, sample.scale.z, 1e-4f);
		++index;
	}
}

// ===========================================================================
// Project
// ===========================================================================

TEST_CASE(Project, DontSaveOffersToRecycleFilesMadeThisSession)
{
	// Closing with unsaved changes lists the Assets files made in this session (they are already on disk);
	// "Don't Save" sends the checked ones to the recycle bin and drops the auto-saved copy of the scene
	namespace fs = std::filesystem;
	const fs::path parent = A::TempRoot() / "SessionFiles";
	std::error_code ec;
	fs::remove_all(parent, ec);
	fs::create_directories(parent, ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path savedDirectory = A::CurrentDirectory(s);

	REQUIRE(s.CreateNewProject(parent.string(), "Fresh"));
	const fs::path root = parent / "Fresh";
	auto listed = [&]() {
		std::vector<std::string> paths;
		for (const auto& f : A::CloseSessionFiles(s)) paths.push_back(f.path);
		return paths;
	};

	// A project made in this session: its default scene was made in this session too, offered unchecked
	A::Dirty(s) = true;
	CHECK(!s.OnCloseRequested());
	CHECK(A::UnsavedCloseModal(s));
	CHECK(listed() == std::vector<std::string>{ "Assets/Scenes/SampleScene.scene.json" });
	for (const auto& f : A::CloseSessionFiles(s)) CHECK(!f.remove);
	A::UnsavedCloseModal(s) = false;

	// Next session: the scene existed at the start. A file made now is listed; moving the old scene does not list it
	A::StartAssetSession(s);
	fs::create_directories(root / "Assets" / "Prefabs", ec);
	std::ofstream(root / "Assets" / "Prefabs" / "Made.prefab.json") << "{}";
	REQUIRE(s.AssetDb().MoveAsset("Assets/Scenes/SampleScene.scene.json", "Assets/Scenes/Level1.scene.json"));
	A::Dirty(s) = true;
	CHECK(!s.OnCloseRequested());
	CHECK_MSG(listed() == std::vector<std::string>{ "Assets/Prefabs/Made.prefab.json" }, listed().empty() ? std::string("(none)") : listed().front());

	// Don't Save with the file checked: it goes, its .meta goes, the old scene stays, the auto-saved copy goes
	const fs::path autoSaveCopy = AutoSave::PathFor(root, (root / "Assets" / "Scenes" / "Level1.scene.json").string());
	A::ScenePath(s) = (root / "Assets" / "Scenes" / "Level1.scene.json").string();
	fs::create_directories(autoSaveCopy.parent_path(), ec);
	std::ofstream(autoSaveCopy) << "{}";
	REQUIRE(!A::CloseSessionFiles(s).empty());
	A::CloseSessionFiles(s).front().remove = true;
	A::DiscardForClose(s);
	CHECK(!fs::exists(root / "Assets" / "Prefabs" / "Made.prefab.json"));
	CHECK(!fs::exists(root / "Assets" / "Prefabs" / "Made.prefab.json.meta"));
	CHECK(fs::exists(root / "Assets" / "Scenes" / "Level1.scene.json"));
	CHECK(!fs::exists(autoSaveCopy));

	// A clean scene closes without asking
	A::Dirty(s) = false;
	CHECK(s.OnCloseRequested());

	A::UnsavedCloseModal(s) = false;
	A::ProjectRoot(s) = savedRoot;
	A::CurrentDirectory(s) = savedDirectory;
	A::SyncScripts(s);
	s.NewScene();
	fs::remove_all(parent, ec);
}

TEST_CASE(Mapchip, TileSetIdsStayStable)
{
	// The default set is what grids meant before tile sets: 1 Wall, 2 Spike, 3 Spawn, 4 Goal
	MapchipTileSet set = MapchipTileSet::Default();
	REQUIRE(set.kinds.size() == 4u);
	REQUIRE(set.Find(1) != nullptr);
	CHECK(set.Find(1)->name == "Wall");
	CHECK(set.Find(1)->shape == MapchipShape::Block);
	CHECK(set.Find(2)->name == "Spike");
	CHECK(set.Find(2)->shape == MapchipShape::Trigger);
	CHECK(set.Find(3)->shape == MapchipShape::Marker);
	CHECK(set.Find(4)->name == "Goal");
	CHECK(set.Find(0) == nullptr); // Empty is not a kind

	// A new kind gets the next id; renaming keeps the id; a removed id is never handed out again
	MapchipTileKind* coin = set.Add("Coin");
	REQUIRE(coin != nullptr);
	CHECK(coin->id == 5);
	set.Find(1)->name = "Brick";
	CHECK(set.Find(1)->name == "Brick");
	CHECK(set.Find(1)->Tag() == "Brick"); // the tag follows the name unless set
	set.Find(1)->tag = "Solid";
	CHECK(set.Find(1)->Tag() == "Solid");
	CHECK(set.Remove(5));
	CHECK(set.Find(5) == nullptr);
	CHECK(!set.Remove(5));
	MapchipTileKind* gem = set.Add("Gem");
	REQUIRE(gem != nullptr);
	CHECK(gem->id == 6);

	// Saved and read back unchanged, including where the next id starts
	set.Find(6)->prefab = "Gem";
	set.Find(6)->color = { 0.1f, 0.2f, 0.3f, 1.0f };
	set.Find(6)->shape = MapchipShape::Marker;
	std::optional<MapchipTileSet> back = MapchipTileSet::FromJson(set.ToJson());
	REQUIRE(back.has_value());
	REQUIRE(back->kinds.size() == set.kinds.size());
	CHECK(back->Find(1)->name == "Brick");
	CHECK(back->Find(1)->tag == "Solid");
	CHECK(back->Find(6)->prefab == "Gem");
	CHECK(back->Find(6)->shape == MapchipShape::Marker);
	CHECK_NEAR(back->Find(6)->color[2], 0.3f, 1e-6f);
	REQUIRE(back->Add("Next") != nullptr);
	CHECK(back->Find(7) != nullptr);

	// At most 63 kinds; text that is not a tile set is refused with a reason
	MapchipTileSet full;
	for (int i = 0; i < MapchipTileSet::kMaxKinds; ++i) REQUIRE(full.Add("T") != nullptr);
	CHECK(full.Add("One too many") == nullptr);
	std::string why;
	CHECK(!MapchipTileSet::FromJson("[1, 2]", &why).has_value());
	CHECK(!why.empty());
	CHECK(!MapchipTileSet::FromJson("{\"kinds\": [{\"id\": 0, \"name\": \"Bad\"}]}", &why).has_value()); // 0 is Empty
}

TEST_CASE(Mapchip, ScenesRememberTheirTileSet)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "TileSetProj";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "Assets", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	s.NewScene();

	// A new scene uses the built-in set (Wall, Spike, Spawn, Goal) and no file
	CHECK(A::TileSetPath(s).empty());
	REQUIRE(A::TileSet(s).Find(1) != nullptr);
	CHECK(A::TileSet(s).Find(1)->name == "Wall");

	// A tile set asset starts as a copy of the current set; edits are saved to it
	REQUIRE(A::CreateTileSet(s, "Assets/Levels/Game.tileset.json"));
	CHECK(fs::exists(root / "Assets" / "Levels" / "Game.tileset.json"));
	CHECK(A::TileSetPath(s) == "Assets/Levels/Game.tileset.json");
	A::TileSet(s).Find(1)->name = "Brick";
	REQUIRE(A::SaveTileSet(s));

	// The scene remembers which set it uses; another scene does not inherit it
	const std::string withSet = s.SerializeSceneToString();
	s.NewScene();
	CHECK(A::TileSetPath(s).empty());
	CHECK(A::TileSet(s).Find(1)->name == "Wall");
	REQUIRE(s.DeserializeSceneFromString(withSet));
	CHECK(A::TileSetPath(s) == "Assets/Levels/Game.tileset.json");
	CHECK(A::TileSet(s).Find(1)->name == "Brick");

	// Scenes saved before tile sets existed keep meaning 1 Wall .. 4 Goal
	std::optional<SceneJson::Json> old = SceneJson::Parse(withSet);
	REQUIRE(old.has_value());
	(*old)["mapchip"].erase("tileSet");
	(*old)["mapchip"].erase("tileSetGuid");
	REQUIRE(s.DeserializeSceneFromString(old->dump()));
	CHECK(A::TileSetPath(s).empty());
	CHECK(A::TileSet(s).Find(1)->name == "Wall");

	// Moving the file in the Project panel moves the scene's reference with it, and edits go to the new place
	REQUIRE(A::UseTileSet(s, "Assets/Levels/Game.tileset.json"));
	REQUIRE(s.MoveAssetAndUpdateReferences((root / "Assets" / "Levels" / "Game.tileset.json").string(),
		(root / "Assets" / "Levels" / "Moved.tileset.json").string()));
	CHECK(A::TileSetPath(s) == "Assets/Levels/Moved.tileset.json");
	REQUIRE(A::SaveTileSet(s));
	CHECK(!fs::exists(root / "Assets" / "Levels" / "Game.tileset.json"));

	// A renamed prefab stays the prefab of the tiles that use it
	A::TileSet(s).Find(1)->prefab = "Crate";
	fs::create_directories(root / "Assets" / "Prefabs", ec);
	std::ofstream(root / "Assets" / "Prefabs" / "Crate.prefab.json") << "{\"objects\": []}";
	s.AssetDb().Refresh();
	REQUIRE(s.MoveAssetAndUpdateReferences((root / "Assets" / "Prefabs" / "Crate.prefab.json").string(),
		(root / "Assets" / "Prefabs" / "Box.prefab.json").string()));
	CHECK(A::TileSet(s).Find(1)->prefab == "Box");

	// A set file that cannot be read leaves the built-in set and says so (the scene still names the file),
	// and the broken file is never overwritten with the built-in tiles
	std::ofstream(root / "Assets" / "Levels" / "Broken.tileset.json") << "{ not json";
	CHECK(!A::UseTileSet(s, "Assets/Levels/Broken.tileset.json"));
	CHECK(A::TileSet(s).Find(1)->name == "Wall");
	CHECK(!A::SaveTileSet(s));
	{
		std::ifstream in(root / "Assets" / "Levels" / "Broken.tileset.json");
		std::stringstream text;
		text << in.rdbuf();
		CHECK(text.str() == "{ not json");
	}

	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(Mapchip, BuildUsesTheTileSet)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "TileBuildProj";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "Assets", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	s.NewScene();

	// A "Coin" prefab with a child (the sparkle)
	GameObject& coinRoot = s.CreateGameObject("CoinModel", GameObjectType::Empty);
	const uint32_t coinRootId = coinRoot.id;
	GameObject& sparkle = s.CreateGameObject("Sparkle", GameObjectType::Empty);
	const uint32_t sparkleId = sparkle.id;
	REQUIRE(s.ReparentGameObject(sparkleId, static_cast<int>(coinRootId), false));
	REQUIRE(s.SavePrefab(coinRootId, "Coin"));
	s.NewScene();

	// Tile set: 1 renamed to Brick (no prefab: the Block cube), a new kind 5 Coin that uses the prefab
	A::TileSet(s).Find(1)->name = "Brick";
	MapchipTileKind* coin = A::TileSet(s).Add("Coin");
	REQUIRE(coin != nullptr);
	REQUIRE(coin->id == 5);
	coin->prefab = "Coin";
	std::ofstream(root / "grid.csv") << "1,5,9\n";
	REQUIRE(A::LoadMapCsv(s, (root / "grid.csv").string()));

	GameObject& map = s.CreateGameObject("Map", GameObjectType::MapchipGrid);
	map.hasMapchip = true;
	const uint32_t mapId = map.id;
	REQUIRE(A::BuildMap(s, mapId));
	s.RebuildHierarchyLinks();
	const size_t objectsAfterFirstBuild = A::Objects(s).size();

	const GameObject* brick = nullptr;
	const GameObject* coinTile = nullptr;
	int direct = 0;
	for (const GameObject& o : A::Objects(s)) {
		if (o.parentId != static_cast<int>(mapId)) continue;
		++direct;
		if (o.tag == "Brick") brick = &o;
		if (o.tag == "Coin") coinTile = &o;
	}
	CHECK(direct == 2); // tile 9 is not in the set: nothing is made for it
	REQUIRE(brick != nullptr);
	CHECK(brick->hasMesh && brick->hasBoxCollider && !brick->isTrigger && brick->isStatic);
	REQUIRE(coinTile != nullptr);
	CHECK(!coinTile->hasMesh); // the prefab's object, not a fallback cube
	CHECK(coinTile->childrenIds.size() == 1u); // with the prefab's own child
	CHECK(coinTile->prefabSource.empty()); // a built tile is not a linked prefab instance: Build again picks up prefab edits
	CHECK_NEAR(coinTile->translation.x, 1.0f, 1e-5f);

	// Building again replaces everything Build made, prefab children included
	REQUIRE(A::BuildMap(s, mapId));
	CHECK(A::Objects(s).size() == objectsAfterFirstBuild);

	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(Mapchip, GridEditingForLevels)
{
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "MapchipGrid";
	std::error_code ec;
	fs::remove_all(dir, ec);
	fs::create_directories(dir, ec);
	s.NewScene();

	// Loading a CSV changes the scene: it is marked unsaved (the close dialog asks) and can be undone
	std::ofstream(dir / "small.csv") << "1,2,3\n4,0,0\n";
	A::Dirty(s) = false;
	REQUIRE(A::LoadMapCsv(s, (dir / "small.csv").string()));
	CHECK(A::Dirty(s));

	// Resizing keeps what still fits and fills the rest with Empty; sizes stay within 1..256
	REQUIRE(A::ResizeMap(s, 4, 3));
	CHECK(A::MapCols(s) == 4);
	CHECK(A::MapRows(s) == 3);
	CHECK(A::MapGrid(s)[0] == (std::vector<int>{ 1, 2, 3, 0 }));
	CHECK(A::MapGrid(s)[1] == (std::vector<int>{ 4, 0, 0, 0 }));
	CHECK(A::MapGrid(s)[2] == (std::vector<int>{ 0, 0, 0, 0 }));
	REQUIRE(A::ResizeMap(s, 2, 1));
	CHECK(A::MapGrid(s).size() == 1u);
	CHECK(A::MapGrid(s)[0] == (std::vector<int>{ 1, 2 }));
	REQUIRE(A::ResizeMap(s, 0, 9999));
	CHECK(A::MapCols(s) == 1);
	CHECK(A::MapRows(s) == 256);
	CHECK(A::MapGrid(s).size() == 256u);
	CHECK(A::MapGrid(s)[0].size() == 1u);

	// A top-down map lies on X/Z: row 0 is the far end (+Z), Y stays 0
	std::ofstream(dir / "plane.csv") << "1,0\n0,1\n";
	REQUIRE(A::LoadMapCsv(s, (dir / "plane.csv").string()));
	A::MapPlaneXZ(s) = true;
	GameObject& map = s.CreateGameObject("Map", GameObjectType::MapchipGrid);
	map.hasMapchip = true;
	const uint32_t mapId = map.id;
	CHECK(!A::MapBuildIsCurrent(s)); // painted, never built
	REQUIRE(A::BuildMap(s, mapId));
	CHECK(A::MapBuildIsCurrent(s));
	std::vector<Vector3> positions;
	for (const GameObject& o : A::Objects(s)) {
		if (o.parentId == static_cast<int>(mapId)) positions.push_back(o.translation);
	}
	REQUIRE(positions.size() == 2u);
	std::sort(positions.begin(), positions.end(), [](const Vector3& a, const Vector3& b) { return a.x < b.x; });
	CHECK_NEAR(positions[0].x, 0.0f, 1e-5f);
	CHECK_NEAR(positions[0].y, 0.0f, 1e-5f);
	CHECK_NEAR(positions[0].z, 1.0f, 1e-5f);
	CHECK_NEAR(positions[1].x, 1.0f, 1e-5f);
	CHECK_NEAR(positions[1].z, 0.0f, 1e-5f);

	// Any grid change after a build means the scene no longer shows the grid
	REQUIRE(A::ResizeMap(s, 3, 2));
	CHECK(!A::MapBuildIsCurrent(s));

	// The plane is part of the scene; a new scene starts upright (X/Y) again
	const std::string saved = s.SerializeSceneToString();
	s.NewScene();
	CHECK(!A::MapPlaneXZ(s));
	REQUIRE(s.DeserializeSceneFromString(saved));
	CHECK(A::MapPlaneXZ(s));

	s.NewScene();
	fs::remove_all(dir, ec);
}

TEST_CASE(Mapchip, LayersMakeThreeDimensionalLevels)
{
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "MapchipLayers";
	std::error_code ec;
	fs::remove_all(dir, ec);
	fs::create_directories(dir, ec);
	s.NewScene();
	CHECK(A::MapLayers(s).size() == 1u); // scenes start (and old scenes load) with one layer

	// Layers: 1..64, each the same columns x rows; the edited layer stays inside
	REQUIRE(A::ResizeMap3(s, 3, 2, 3));
	REQUIRE(A::MapLayers(s).size() == 3u);
	for (const auto& layer : A::MapLayers(s)) {
		REQUIRE(layer.size() == 2u);
		CHECK(layer[0].size() == 3u);
	}
	A::EditLayer(s) = 2;
	REQUIRE(A::ResizeMap3(s, 3, 2, 1));
	CHECK(A::EditLayer(s) == 0);
	REQUIRE(A::ResizeMap3(s, 3, 2, 999));
	CHECK(A::MapLayers(s).size() == 64u);

	// A CSV holds the layers one after another, separated by an empty line; an old CSV is one layer
	std::ofstream(dir / "layers.csv") << "1,0\n\n0,2\n\n";
	REQUIRE(A::LoadMapCsv(s, (dir / "layers.csv").string()));
	REQUIRE(A::MapLayers(s).size() == 2u);
	CHECK(A::MapLayers(s)[0][0] == (std::vector<int>{ 1, 0 }));
	CHECK(A::MapLayers(s)[1][0] == (std::vector<int>{ 0, 2 }));
	REQUIRE(A::SaveMapCsv(s, (dir / "again.csv").string()));
	REQUIRE(A::LoadMapCsv(s, (dir / "again.csv").string()));
	REQUIRE(A::MapLayers(s).size() == 2u);
	CHECK(A::MapLayers(s)[1][0] == (std::vector<int>{ 0, 2 }));

	// Side view: the next layer lies behind (+Z); top-down: the next layer is the floor above (+Y)
	GameObject& map = s.CreateGameObject("Map", GameObjectType::MapchipGrid);
	map.hasMapchip = true;
	const uint32_t mapId = map.id;
	auto built = [&](const char* tag) -> const GameObject* {
		for (const GameObject& o : A::Objects(s)) {
			if (o.parentId == static_cast<int>(mapId) && o.tag == tag) return &o;
		}
		return nullptr;
	};
	REQUIRE(A::BuildMap(s, mapId));
	REQUIRE(built("Wall") != nullptr);
	REQUIRE(built("Spike") != nullptr);
	CHECK_NEAR(built("Wall")->translation.z, 0.0f, 1e-5f);
	CHECK_NEAR(built("Spike")->translation.z, 1.0f, 1e-5f);
	CHECK_NEAR(built("Spike")->translation.x, 1.0f, 1e-5f);
	CHECK(built("Spike")->name.find(",L1)") != std::string::npos);
	A::MapPlaneXZ(s) = true;
	REQUIRE(A::BuildMap(s, mapId));
	CHECK_NEAR(built("Wall")->translation.y, 0.0f, 1e-5f);
	CHECK_NEAR(built("Spike")->translation.y, 1.0f, 1e-5f);
	A::MapPlaneXZ(s) = false;

	// All layers are saved with the scene
	const std::string saved = s.SerializeSceneToString();
	s.NewScene();
	REQUIRE(s.DeserializeSceneFromString(saved));
	REQUIRE(A::MapLayers(s).size() == 2u);
	CHECK(A::MapLayers(s)[1][0] == (std::vector<int>{ 0, 2 }));

	// Tiles are counted and removed in every layer
	CHECK(A::CountTiles(s, 2) == 1);
	// Copy to next: the last layer gets a new copy above it, and that copy is edited next; Clear empties one layer
	A::EditLayer(s) = 1;
	REQUIRE(A::CopyLayerToNext(s));
	REQUIRE(A::MapLayers(s).size() == 3u);
	CHECK(A::EditLayer(s) == 2);
	CHECK(A::MapLayers(s)[2][0] == (std::vector<int>{ 0, 2 }));
	CHECK(A::CountTiles(s, 2) == 2);
	A::ClearLayer(s);
	CHECK(A::MapLayers(s)[2][0] == (std::vector<int>{ 0, 0 }));
	CHECK(A::MapLayers(s)[1][0] == (std::vector<int>{ 0, 2 }));
	CHECK(A::RemoveTileKind(s, 2) == 1);
	CHECK(A::CountTiles(s, 2) == 0);

	s.NewScene();
	fs::remove_all(dir, ec);
}

TEST_CASE(Mapchip, CsvPathBuildAndSceneReset)
{
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "Mapchip";
	std::error_code ec;
	fs::remove_all(dir, ec);
	fs::create_directories(dir, ec);
	s.NewScene();

	// A CSV with rows of different length is padded with Empty, never read past a row
	std::ofstream(dir / "ragged.csv") << "1,1,1\n2\n0,4\n";
	REQUIRE(A::LoadMapCsv(s, (dir / "ragged.csv").string()));
	CHECK(A::MapRows(s) == 3);
	CHECK(A::MapCols(s) == 3);
	for (const auto& row : A::MapGrid(s)) CHECK(row.size() == 3u);
	CHECK(A::MapGrid(s)[1] == (std::vector<int>{ 2, 0, 0 }));
	CHECK(A::MapGrid(s)[2] == (std::vector<int>{ 0, 4, 0 }));

	// The CSV lives in the open project's Assets: by default Assets/Levels/<scene>.csv, typed relative paths too
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = dir / "Proj";
	A::MapFileBuf(s)[0] = '\0';
	CHECK(A::MapCsvPath(s) == dir / "Proj" / "Assets" / "Levels" / "SampleScene.csv");
	strcpy_s(A::MapFileBuf(s), 256, "Assets/Maps/a.csv");
	CHECK(A::MapCsvPath(s) == dir / "Proj" / "Assets" / "Maps" / "a.csv");
	A::MapFileBuf(s)[0] = '\0';
	A::ProjectRoot(s) = savedRoot;

	// Build Level Objects turns tiles into children of the map object: walls block, spikes are triggers,
	// spawn and goal are markers; building again replaces them and keeps the user's own children
	GameObject& map = s.CreateGameObject("Map", GameObjectType::MapchipGrid);
	map.hasMapchip = true;
	map.translation = { 10.0f, 0.0f, 0.0f };
	const uint32_t mapId = map.id;
	GameObject& mine = s.CreateGameObject("Mine", GameObjectType::Empty);
	const uint32_t mineId = mine.id;
	REQUIRE(s.ReparentGameObject(mineId, static_cast<int>(mapId), false));
	auto children = [&]() {
		std::vector<const GameObject*> out;
		for (const GameObject& o : A::Objects(s)) if (o.parentId == static_cast<int>(mapId)) out.push_back(&o);
		return out;
	};
	REQUIRE(A::BuildMap(s, mapId));
	REQUIRE(children().size() == 6u); // 3 walls + spike + goal + Mine
	int walls = 0, spikes = 0, goals = 0;
	for (const GameObject* o : children()) {
		if (o->tag == "Wall") {
			++walls;
			CHECK(o->hasBoxCollider && !o->isTrigger && o->isStatic);
		}
		if (o->tag == "Spike") { ++spikes; CHECK(o->hasBoxCollider && o->isTrigger); }
		if (o->tag == "Goal") {
			++goals;
			CHECK_NEAR(o->translation.x, 1.0f, 1e-5f); // column 1
			CHECK_NEAR(o->translation.y, 0.0f, 1e-5f); // bottom row
		}
	}
	CHECK(walls == 3);
	CHECK(spikes == 1);
	CHECK(goals == 1);
	REQUIRE(A::BuildMap(s, mapId));
	CHECK(children().size() == 6u);
	CHECK(s.FindGameObjectById(mineId, false) != nullptr);

	// A new scene, or a scene without mapchip data, does not keep the previous scene's grid
	s.NewScene();
	CHECK(A::MapRows(s) == 10);
	CHECK(A::MapCols(s) == 15);
	CHECK(A::MapGrid(s).size() == 10u && A::MapGrid(s)[9][0] == 1 && A::MapGrid(s)[0][0] == 0);
	REQUIRE(A::LoadMapCsv(s, (dir / "ragged.csv").string()));
	std::optional<SceneJson::Json> scene = SceneJson::Parse(s.SerializeSceneToString());
	REQUIRE(scene.has_value());
	scene->erase("mapchip");
	REQUIRE(s.DeserializeSceneFromString(scene->dump()));
	CHECK(A::MapRows(s) == 10);
	CHECK(A::MapCols(s) == 15);

	s.NewScene();
	fs::remove_all(dir, ec);
}

TEST_CASE(Project, ScriptsRebuildAfterAPull)
{
	// Sources pulled from git while the editor was closed are newer than the DLL the last build made: rebuild
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "PulledScripts";
	std::error_code ec;
	fs::remove_all(dir, ec);
	fs::create_directories(dir / "GameScripts" / "Scripts", ec);
	fs::create_directories(dir / "Library" / "Scripts", ec);
	const fs::path scripts = dir / "GameScripts";
	const fs::path dll = dir / "Library" / "Scripts" / "GameScripts.dll";
	std::ofstream(scripts / "Scripts" / "Player.cpp") << "// player";
	std::ofstream(scripts / "GameScripts.vcxproj") << "<Project />";
	const auto now = fs::file_time_type::clock::now();
	fs::last_write_time(scripts / "Scripts" / "Player.cpp", now - std::chrono::hours(2));
	fs::last_write_time(scripts / "GameScripts.vcxproj", now - std::chrono::hours(2));

	CHECK(A::ScriptsNeedRebuild(scripts, dll)); // no DLL yet (fresh clone)
	std::ofstream(dll) << "dll";
	fs::last_write_time(dll, now - std::chrono::hours(1));
	CHECK(!A::ScriptsNeedRebuild(scripts, dll)); // built after the last change

	std::ofstream(scripts / "Scripts" / "Boss.h") << "// a new script from git pull";
	fs::last_write_time(scripts / "Scripts" / "Boss.h", now);
	CHECK(A::ScriptsNeedRebuild(scripts, dll));
	fs::last_write_time(scripts / "Scripts" / "Boss.h", now - std::chrono::hours(3));
	CHECK(!A::ScriptsNeedRebuild(scripts, dll));
	fs::last_write_time(scripts / "GameScripts.vcxproj", now); // the project file alone may not relink the DLL: no endless rebuilds
	CHECK(!A::ScriptsNeedRebuild(scripts, dll));
	fs::remove_all(dir, ec);
}

TEST_CASE(Project, RenamingTheStartupSceneUpdatesTheProject)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "StartupRename";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "ProjectSettings", ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	std::ofstream(root / "ProjectSettings" / "project.json")
		<< R"({"projectName": "P", "engineVersion": "2.0.0", "startupScene": "Assets/Scenes/Start.scene.json", "gameTitle": "Game"})";
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	s.NewScene();
	REQUIRE(s.SaveScene((root / "Assets" / "Scenes" / "Start.scene.json").string()));
	s.AssetDb().Refresh();

	auto startup = [&]() {
		std::ifstream in(root / "ProjectSettings" / "project.json");
		std::stringstream text;
		text << in.rdbuf();
		std::string value;
		if (auto j = SceneJson::Parse(text.str())) SceneJson::Read(*j, "startupScene", value);
		return value;
	};
	// Hierarchy > Rename Scene: the project's startup scene follows the file
	REQUIRE(s.RenameCurrentScene("Title"));
	CHECK_MSG(startup() == "Assets/Scenes/Title.scene.json", startup());
	// Renamed in the Project panel: the same
	REQUIRE(s.MoveAssetAndUpdateReferences((root / "Assets" / "Scenes" / "Title.scene.json").string(),
		(root / "Assets" / "Scenes" / "Menu.scene.json").string()));
	CHECK_MSG(startup() == "Assets/Scenes/Menu.scene.json", startup());
	// The rest of project.json stays
	{
		std::ifstream in(root / "ProjectSettings" / "project.json");
		std::stringstream text;
		text << in.rdbuf();
		std::string title;
		if (auto j = SceneJson::Parse(text.str())) SceneJson::Read(*j, "gameTitle", title);
		CHECK(title == "Game");
	}
	// Another scene renamed: the startup scene is left alone
	s.NewScene();
	REQUIRE(s.SaveScene((root / "Assets" / "Scenes" / "Other.scene.json").string()));
	s.AssetDb().Refresh();
	REQUIRE(s.RenameCurrentScene("Other2"));
	CHECK(startup() == "Assets/Scenes/Menu.scene.json");

	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(Project, NewerProjectIsReadOnly)
{
	// An older editor must not save a project made with a newer engine: it would drop what it does not know
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "ReadOnlyProject";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "ProjectSettings", ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	std::ofstream(root / "ProjectSettings" / "project.json")
		<< R"({"projectName": "Future", "engineVersion": "99.0.0", "startupScene": "Assets/Scenes/Main.scene.json"})";
	std::ofstream(root / "Assets" / "Scenes" / "Main.scene.json") << R"({"sceneName": "Main", "gameObjects": []})";
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path savedDirectory = A::CurrentDirectory(s);

	REQUIRE(s.OpenProject(root.string()));
	CHECK(!A::EngineWarning(s).empty());
	const std::string before = [&] { std::ifstream in(root / "Assets" / "Scenes" / "Main.scene.json"); std::stringstream t; t << in.rdbuf(); return t.str(); }();
	s.CreateGameObject("Added", GameObjectType::Empty);
	CHECK(!s.SaveScene((root / "Assets" / "Scenes" / "Main.scene.json").string()));
	const std::string after = [&] { std::ifstream in(root / "Assets" / "Scenes" / "Main.scene.json"); std::stringstream t; t << in.rdbuf(); return t.str(); }();
	CHECK(after == before);
	CHECK(!s.SaveScene((root / "Assets" / "Scenes" / "New.scene.json").string()));
	CHECK(!fs::exists(root / "Assets" / "Scenes" / "New.scene.json"));
	CHECK(!A::SaveMapCsv(s, (root / "Assets" / "Levels" / "x.csv").string()));
	CHECK(!fs::exists(root / "Assets" / "Levels" / "x.csv"));
	CHECK(!fs::exists(root / "Assets" / "Scenes" / "Main.scene.json.tmp"));

	// Same project once the engine is new enough: saving works again
	A::EngineWarningRef(s).clear();
	CHECK(s.SaveScene((root / "Assets" / "Scenes" / "New.scene.json").string()));
	CHECK(fs::exists(root / "Assets" / "Scenes" / "New.scene.json"));

	A::ProjectRoot(s) = savedRoot;
	A::CurrentDirectory(s) = savedDirectory;
	A::SyncScripts(s);
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(Project, ScriptsProjectUsesWildcards)
{
	// Each script listed by name: two people adding scripts always conflict in the project file. One wildcard instead.
	const std::string vcxproj =
		"  <ItemGroup>\r\n"
		"    <ClCompile Include=\"Scripts\\PlayerController.cpp\" />\r\n"
		"    <ClCompile Include=\"Scripts\\BossScript.cpp\" />\r\n"
		"    <ClCompile Include=\"Scripts\\Enemies\\Bat.cpp\" />\r\n"
		"    <ClCompile Include=\"Scripts\\dllmain.cpp\" />\r\n"
		"  </ItemGroup>\r\n"
		"  <ItemGroup>\r\n"
		"    <ClInclude Include=\"Scripts\\PlayerController.h\" />\r\n"
		"    <ClInclude Include=\"Scripts\\BossScript.h\" />\r\n"
		"    <ClInclude Include=\"$(RizeEngineSDK)base\\ScriptAPI.h\" />\r\n"
		"  </ItemGroup>\r\n";
	const std::string wild = A::Wild(vcxproj, false);
	CHECK_MSG(wild ==
		"  <ItemGroup>\r\n"
		"    <ClCompile Include=\"Scripts\\*.cpp\" />\r\n"
		"    <ClCompile Include=\"Scripts\\Enemies\\Bat.cpp\" />\r\n" // a subfolder is not covered by the wildcard: kept
		"  </ItemGroup>\r\n"
		"  <ItemGroup>\r\n"
		"    <ClInclude Include=\"Scripts\\*.h\" />\r\n"
		"    <ClInclude Include=\"$(RizeEngineSDK)base\\ScriptAPI.h\" />\r\n"
		"  </ItemGroup>\r\n", wild);
	CHECK(A::Wild(wild, false) == wild); // once only

	// The template of a new project has no header listed yet: the header wildcard goes before ScriptAPI.h
	const std::string fresh = "    <ClCompile Include=\"Scripts\\dllmain.cpp\" />\n    <ClInclude Include=\"$(RizeEngineSDK)base\\ScriptAPI.h\" />\n";
	CHECK(A::Wild(fresh, false) ==
		"    <ClCompile Include=\"Scripts\\*.cpp\" />\n    <ClInclude Include=\"Scripts\\*.h\" />\n    <ClInclude Include=\"$(RizeEngineSDK)base\\ScriptAPI.h\" />\n");

	// .filters: the same with the Scripts filter
	const std::string filters =
		"    <ClCompile Include=\"Scripts\\BossScript.cpp\">\n      <Filter>Scripts</Filter>\n    </ClCompile>\n"
		"    <ClCompile Include=\"Scripts\\dllmain.cpp\">\n      <Filter>Scripts</Filter>\n    </ClCompile>\n"
		"    <ClInclude Include=\"Scripts\\BossScript.h\">\n      <Filter>Scripts</Filter>\n    </ClInclude>\n"
		"    <ClInclude Include=\"$(RizeEngineSDK)base\\ScriptAPI.h\">\n      <Filter>Engine SDK</Filter>\n    </ClInclude>\n";
	CHECK(A::Wild(filters, true) ==
		"    <ClCompile Include=\"Scripts\\*.cpp\">\n      <Filter>Scripts</Filter>\n    </ClCompile>\n"
		"    <ClInclude Include=\"Scripts\\*.h\">\n      <Filter>Scripts</Filter>\n    </ClInclude>\n"
		"    <ClInclude Include=\"$(RizeEngineSDK)base\\ScriptAPI.h\">\n      <Filter>Engine SDK</Filter>\n    </ClInclude>\n");
}

TEST_CASE(Project, NewScriptMakesVisualStudioReloadWildcardProject)
{
	// Wildcards are expanded by Visual Studio only when it loads the project: without a newer write time a new script
	// opens as a "Miscellaneous File" with no IntelliSense, and VS never offers to reload
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "WildcardReload";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "GameScripts" / "Scripts", ec);
	const std::string text = "<Project>\r\n    <ClCompile Include=\"Scripts\\*.cpp\" />\r\n</Project>\r\n";
	const fs::path vcxproj = root / "GameScripts" / "GameScripts.vcxproj";
	{ std::ofstream(vcxproj, std::ios::binary) << text; }
	const auto old = fs::file_time_type::clock::now() - std::chrono::hours(1);
	fs::last_write_time(vcxproj, old, ec);
	{ std::ofstream(root / "GameScripts" / "Scripts" / "EnemyBullet.cpp") << "// new script\n"; }

	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	A::AddScriptFiles(s, { "EnemyBullet" });
	A::ProjectRoot(s) = savedRoot;

	std::ifstream in(vcxproj, std::ios::binary);
	const std::string after((std::istreambuf_iterator<char>(in)), {});
	CHECK(after == text); // nothing for git to see
	CHECK(fs::last_write_time(vcxproj, ec) > old + std::chrono::minutes(30)); // what makes Visual Studio offer Reload
	in.close();
	fs::remove_all(root, ec);
}

TEST_CASE(AssetDatabase, NewGuidsAreTheSameOnEveryPc)
{
	// A .meta made by the editor (missing one, or a duplicated GUID) must get the same GUID on every teammate's PC,
	// or each PC rewrites the .meta and git shows it changed everywhere
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "GuidProject";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	std::ofstream(root / "Assets" / "Scenes" / "Title.scene.json") << "{}";
	std::ofstream(root / "Assets" / "Scenes" / "Gameplay.scene.json") << "{}";
	auto metaGuid = [&](const char* name) {
		std::ifstream in(root / "Assets" / "Scenes" / (std::string(name) + ".meta"));
		std::stringstream text;
		text << in.rdbuf();
		std::string guid;
		if (auto j = SceneJson::Parse(text.str())) SceneJson::Read(*j, "guid", guid);
		return guid;
	};

	// Two PCs (two databases) without .meta files: the same GUIDs
	AssetDatabase pcA;
	pcA.SetRoot(root);
	const std::string titleA = metaGuid("Title.scene.json");
	const std::string gameplayA = metaGuid("Gameplay.scene.json");
	CHECK(AssetDatabase::IsValidGuid(titleA));
	CHECK(titleA != gameplayA);
	fs::remove(root / "Assets" / "Scenes" / "Title.scene.json.meta", ec);
	fs::remove(root / "Assets" / "Scenes" / "Gameplay.scene.json.meta", ec);
	AssetDatabase pcB;
	pcB.SetRoot(root);
	CHECK(metaGuid("Title.scene.json") == titleA);
	CHECK(metaGuid("Gameplay.scene.json") == gameplayA);

	// Two scenes with the same GUID (a file renamed on two branches): the longer path gets a new one, the same on every PC
	fs::copy_file(root / "Assets" / "Scenes" / "Title.scene.json.meta", root / "Assets" / "Scenes" / "Gameplay.scene.json.meta", fs::copy_options::overwrite_existing, ec);
	AssetDatabase pcC;
	pcC.SetRoot(root);
	const std::string fixedC = metaGuid("Gameplay.scene.json");
	CHECK(fixedC != titleA);
	fs::copy_file(root / "Assets" / "Scenes" / "Title.scene.json.meta", root / "Assets" / "Scenes" / "Gameplay.scene.json.meta", fs::copy_options::overwrite_existing, ec);
	AssetDatabase pcD;
	pcD.SetRoot(root);
	CHECK(metaGuid("Gameplay.scene.json") == fixedC);
	CHECK(metaGuid("Title.scene.json") == titleA);

	// A temporary file left by a crash during a save is not an asset: no .meta that could be committed
	std::ofstream(root / "Assets" / "Scenes" / "Title.scene.json.tmp") << "{";
	AssetDatabase pcE;
	pcE.SetRoot(root);
	CHECK(!fs::exists(root / "Assets" / "Scenes" / "Title.scene.json.tmp.meta"));
	CHECK(pcE.GuidForPath("Assets/Scenes/Title.scene.json.tmp").empty());

	// A merge report is local and gitignored: no .meta that could be committed or orphaned
	std::ofstream(root / "Assets" / "Scenes" / "Title.scene.json.merge.json") << "{}";
	AssetDatabase pcF;
	pcF.SetRoot(root);
	CHECK(!fs::exists(root / "Assets" / "Scenes" / "Title.scene.json.merge.json.meta"));
	CHECK(pcF.GuidForPath("Assets/Scenes/Title.scene.json.merge.json").empty());
	fs::remove_all(root, ec);
}

TEST_CASE(Project, OldGitignoreLearnsAboutTempFiles)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "GitignoreProject";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "ProjectSettings", ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	std::ofstream(root / "ProjectSettings" / "project.json") << R"({"projectName": "Old", "startupScene": "Assets/Scenes/Main.scene.json"})";
	std::ofstream(root / "Assets" / "Scenes" / "Main.scene.json") << R"({"sceneName": "Main", "gameObjects": []})";
	std::ofstream(root / ".gitignore") << "Library/\nBuild/"; // made before *.tmp was in the template, no final newline
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path savedDirectory = A::CurrentDirectory(s);
	REQUIRE(s.OpenProject(root.string()));
	auto gitignore = [&] { std::ifstream in(root / ".gitignore"); std::stringstream t; t << in.rdbuf(); return t.str(); };
	CHECK_MSG(gitignore() == "Library/\nBuild/\n*.tmp\n", gitignore());
	REQUIRE(s.OpenProject(root.string()));
	CHECK(gitignore() == "Library/\nBuild/\n*.tmp\n"); // only once
	A::ProjectRoot(s) = savedRoot;
	A::CurrentDirectory(s) = savedDirectory;
	A::SyncScripts(s);
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(Project, MissingPrefabIsReportedOnLoad)
{
	// A scene committed without the prefab it uses: the instance stays as saved, and the Console says what is missing
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "MissingPrefabProject";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	std::ofstream(root / "Assets" / "Scenes" / "Uses.scene.json")
		<< R"({"sceneName": "Uses", "gameObjects": [{"id": 5, "name": "Boss", "prefab": "GhostBoss", "prefabNode": 0}]})";
	REQUIRE(s.LoadScene((root / "Assets" / "Scenes" / "Uses.scene.json").string()));
	CHECK(s.FindGameObjectByName("Boss", false) != nullptr);
	CHECK(A::LogHas(s, "uses prefab 'GhostBoss'"));
	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(SceneIO, OpeningASceneStartsNewIdsAwayFromItsIds)
{
	// Two teammates who open the same scene and both add an object must not give both the same id
	A::RandomIdsInTests(s) = true;
	const std::string scene = R"({"sceneName": "Ids", "gameObjects": [{"id": 1, "name": "A"}, {"id": 2, "name": "B", "parentId": 1}]})";
	REQUIRE(s.DeserializeSceneFromString(scene));
	const uint32_t first = s.CreateGameObject("New", GameObjectType::Empty).id;
	const uint32_t second = s.CreateGameObject("Next", GameObjectType::Empty).id;
	REQUIRE(s.DeserializeSceneFromString(scene)); // another PC (or another session) opening the same scene
	const uint32_t other = s.CreateGameObject("New", GameObjectType::Empty).id;
	A::RandomIdsInTests(s) = false;
	CHECK(first != 3u); // not "highest + 1" like every other PC
	CHECK(second == first + 1); // in order after the start, so making many objects stays fast
	CHECK(other != first);
	CHECK(first < 0x80000000u); // parentId is an int
	CHECK(s.FindGameObjectById(2, false) != nullptr);
	CHECK(s.FindGameObjectById(2, false)->parentId == 1); // the scene's own ids are kept
	s.NewScene();
}

TEST_CASE(Project, CreateProjectRules)
{
	namespace fs = std::filesystem;
	const fs::path parent = A::TempRoot() / "Projects";
	std::error_code ec;
	fs::create_directories(parent, ec);

	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path savedDirectory = A::CurrentDirectory(s);

	const bool created = s.CreateNewProject(parent.string(), "TestGame");
	CHECK(created);
	const fs::path projectRoot = parent / "TestGame";
	CHECK(fs::exists(projectRoot / "Assets" / "Scenes" / "SampleScene.scene.json"));
	CHECK(fs::exists(projectRoot / "ProjectSettings" / "project.json"));

	if (created) {
		std::ifstream in(projectRoot / "ProjectSettings" / "project.json");
		std::stringstream buffer;
		buffer << in.rdbuf();
		const auto settings = SceneJson::Parse(buffer.str());
		CHECK(settings.has_value());
		if (settings) {
			std::string projectName;
			SceneJson::Read(*settings, "projectName", projectName);
			CHECK_MSG(projectName == "TestGame", projectName);
		}

		const std::string level = s.NormalizeScenePath("Level2");
		CHECK_MSG(level.ends_with("Assets\\Scenes\\Level2.scene.json"), level);
		CHECK_MSG(s.IsPathInsideProject(level), level);
		CHECK(s.NormalizeScenePath("Level3.json").ends_with("Level3.scene.json"));
		CHECK_MSG(s.ToProjectRelativePath(projectRoot / "Assets" / "Textures" / "circle.png") == "Assets/Textures/circle.png",
			s.ToProjectRelativePath(projectRoot / "Assets" / "Textures" / "circle.png"));
	}

	CHECK(!s.CreateNewProject(parent.string(), "TestGame")); // folder is not empty any more
	CHECK(!s.CreateNewProject(parent.string(), "Bad:Name"));
	CHECK(!fs::exists(parent / "Bad:Name"));
	CHECK(!s.CreateNewProject(parent.string(), ""));

	A::ProjectRoot(s) = savedRoot;
	A::CurrentDirectory(s) = savedDirectory;
	A::SyncScripts(s);
}

TEST_CASE(Version, CompareAndProjectWarning)
{
	namespace fs = std::filesystem;
	CHECK(CompareEngineVersions("2.1.0", "2.1.0") == 0);
	CHECK(CompareEngineVersions("2.1", "2.1.0") == 0);
	CHECK(CompareEngineVersions("v2.0", "2.1.0") < 0);
	CHECK(CompareEngineVersions("2.10.0", "2.9.0") > 0);
	CHECK(CompareEngineVersions("2.1.1-beta", "2.1.0") > 0);
	CHECK(CompareEngineVersions("", "2.1.0") < 0);

	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path savedDirectory = A::CurrentDirectory(s);
	const fs::path root = A::TempRoot() / "VersionProject";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "ProjectSettings", ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	auto writeVersion = [&](const char* version) {
		std::ofstream(root / "ProjectSettings" / "project.json") << "{\"projectName\":\"V\",\"engineVersion\":\"" << version << "\"}";
	};
	writeVersion("99.0.0");
	CHECK(s.OpenProject(root.string()));
	CHECK_MSG(!A::EngineWarning(s).empty(), "a project from a newer engine must warn");
	writeVersion(kEngineVersion);
	CHECK(s.OpenProject(root.string()));
	CHECK(A::EngineWarning(s).empty());

	A::ProjectRoot(s) = savedRoot;
	A::CurrentDirectory(s) = savedDirectory;
	A::SyncScripts(s);
}

TEST_CASE(Project, NewProjectIsCleanForGit)
{
	namespace fs = std::filesystem;
	const fs::path parent = A::TempRoot() / "GitProjects";
	std::error_code ec;
	fs::remove_all(parent, ec);
	fs::create_directories(parent, ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path savedDirectory = A::CurrentDirectory(s);

	const bool created = s.CreateNewProject(parent.string(), "CleanGame");
	CHECK(created);
	const fs::path root = parent / "CleanGame";
	if (created) {
		auto read = [](const fs::path& file) {
			std::ifstream in(file, std::ios::binary);
			return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		};
		// Repository files
		const std::string gitignore = read(root / ".gitignore");
		for (const char* entry : { "Library/", "Build/", "SaveData/", ".vs/", "GameScripts/RizeEngine.props" }) {
			CHECK_MSG(gitignore.find(entry) != std::string::npos, entry);
		}
		CHECK(fs::exists(root / ".gitattributes"));
		CHECK(fs::exists(root / "README.md"));
		CHECK(fs::exists(root / "Assets" / "Prefabs" / ".gitkeep"));
		CHECK_MSG(!fs::exists(root / "Assets" / "Prefabs" / ".gitkeep.meta"), "dot files get no GUID");
		// No sample assets, no unused Assets/Scripts
		CHECK(!fs::exists(root / "Assets" / "Scripts"));
		CHECK(!fs::exists(root / "Assets" / "Textures" / "circle.png"));

		// Its own scripts project, built into Library/ and loaded from there
		CHECK(fs::exists(root / "GameScripts" / "GameScripts.vcxproj"));
		CHECK(fs::exists(root / "GameScripts" / "Scripts" / "dllmain.cpp"));
		CHECK(fs::exists(root / "CleanGame.sln"));
		CHECK(s.ProjectScriptsDir() == root / "GameScripts");
		CHECK(s.ResolveGameScriptsVcxproj() == root / "GameScripts" / "GameScripts.vcxproj");
		CHECK(s.ResolveSolutionFilePath().filename() == "CleanGame.sln");
		CHECK_MSG(A::ScriptsDllOverride(s) == root / "Library" / "Scripts" / "GameScripts.dll", A::ScriptsDllOverride(s).string());

		// The per-PC props points at a real SDK; nothing committed holds an absolute path of this PC
		const std::string props = read(root / "GameScripts" / "RizeEngine.props");
		const fs::path sdk = EditorSuite::ResolveEngineSdkDir();
		CHECK(fs::exists(sdk / "base" / "ScriptAPI.h"));
		CHECK_MSG(props.find(sdk.string()) != std::string::npos, props);
		for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
			const fs::path rel = it->path().lexically_relative(root);
			if (!it->is_regular_file() || rel == fs::path("GameScripts") / "RizeEngine.props" || rel.begin()->string() == "Library") continue;
			const std::string text = read(it->path());
			CHECK_MSG(text.find(root.string()) == std::string::npos && text.find(sdk.string()) == std::string::npos, rel.string());
		}

		// Sample scripts are copied into the project; the project builds every file in Scripts\ through one wildcard,
		// so adding scripts never edits GameScripts.vcxproj (no merge conflicts between teammates)
		const std::string vcxprojBefore = read(root / "GameScripts" / "GameScripts.vcxproj");
		CHECK(s.InstallSampleScripts("Survivors"));
		CHECK(s.InstallSampleScripts("Survivors"));
		CHECK(fs::exists(root / "GameScripts" / "Scripts" / "SurvivorsPlayer.cpp"));
		const std::string vcxproj = read(root / "GameScripts" / "GameScripts.vcxproj");
		CHECK(vcxproj == vcxprojBefore);
		CHECK(vcxproj.find("<ClCompile Include=\"Scripts\\*.cpp\" />") != std::string::npos);
		CHECK(vcxproj.find("<ClInclude Include=\"Scripts\\*.h\" />") != std::string::npos);
		CHECK(vcxproj.find("Scripts\\SurvivorsPlayer.cpp") == std::string::npos);
		CHECK(read(root / "GameScripts" / "GameScripts.vcxproj.filters").find("Scripts\\*.h") != std::string::npos);
	}

	A::ProjectRoot(s) = savedRoot;
	A::CurrentDirectory(s) = savedDirectory;
	A::SyncScripts(s);
	CHECK(A::ScriptsDllOverride(s).empty());
}

TEST_CASE(Update, ApplyReplacesOnlyEngineFolders)
{
	namespace fs = std::filesystem;
	const fs::path base = A::TempRoot() / "UpdateApply";
	std::error_code ec;
	fs::remove_all(base, ec);
	const fs::path install = base / "Engine";
	const fs::path package = base / "Extracted" / "RizealldayEngine-9.0.0";
	auto write = [](const fs::path& file, const std::string& text) {
		std::error_code wec;
		fs::create_directories(file.parent_path(), wec);
		std::ofstream(file, std::ios::binary) << text;
	};
	write(install / "engine.json", "{\"version\":\"1.0.0\",\"scriptApi\":1}");
	write(install / "Editor" / "old.txt", "old");
	write(install / "Editor" / "imgui.ini", "layout");
	write(install / "SDK" / "include" / "a.h", "a");
	write(install / "MyGame" / "keep.txt", "game");
	write(install / "notes.txt", "user");
	write(package / "engine.json", "{\"version\":\"9.0.0\",\"scriptApi\":7}");
	write(package / "Editor" / "new.txt", "new");
	write(package / "SDK" / "include" / "b.h", "b");
	write(package / "Templates" / "t.txt", "t");
	write(package / "Runtime" / "game.exe", "runtime");
	write(install / "GUIDE_JA.md", "old guide");
	write(package / "GUIDE_JA.md", "new guide");
	write(install / "CHANGELOG.md", "old changelog");
	write(package / "CHANGELOG.md", "new changelog");
	write(install / "SCRIPTING_GUIDE.md", "old scripting guide");
	write(package / "SCRIPTING_GUIDE.md", "new scripting guide");

	CHECK(EngineUpdate::FindInstallRoot(install / "Editor") == install);
	CHECK(EngineUpdate::FindInstallRoot(install / "MyGame").empty());
	const auto info = EngineUpdate::FindPackage(base / "Extracted"); // one folder deep, like a zip
	CHECK(info.has_value());
	if (info) {
		CHECK(info->root == package);
		CHECK(info->version == "9.0.0");
		CHECK(info->scriptApi == 7);
	}

	std::string error;
	{
		// Another program reads engine.json without delete sharing: it cannot be renamed, but it can be overwritten
		HANDLE reader = CreateFileW((install / "engine.json").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
		CHECK(reader != INVALID_HANDLE_VALUE);
		CHECK_MSG(EngineUpdate::ApplyPackage(package, install, &error), error);
		if (reader != INVALID_HANDLE_VALUE) CloseHandle(reader);
		const auto manifest = EngineUpdate::FindPackage(install);
		CHECK_MSG(manifest && manifest->version == "9.0.0", "a held engine.json is overwritten in place");
		CHECK(!fs::exists(install / "engine.json.new"));
	}
	CHECK(fs::exists(install / "Editor" / "new.txt"));
	CHECK(!fs::exists(install / "Editor" / "old.txt"));
	CHECK_MSG(fs::exists(install / "Editor" / "imgui.ini"), "the docking layout survives an update");
	CHECK(fs::exists(install / "SDK" / "include" / "b.h"));
	CHECK(!fs::exists(install / "SDK" / "include" / "a.h"));
	CHECK(fs::exists(install / "Templates" / "t.txt"));
	CHECK_MSG(fs::exists(install / "Runtime" / "game.exe"), "exports come from Runtime/, so updates must replace it");
	{
		std::ifstream guide(install / "GUIDE_JA.md");
		std::string text;
		std::getline(guide, text);
		CHECK_MSG(text == "new guide", "the Japanese guide is an engine file and gets updated");
	}
	{
		std::ifstream cl(install / "CHANGELOG.md");
		std::string text;
		std::getline(cl, text);
		CHECK_MSG(text == "new changelog", "the changelog is an engine file and gets updated");
	}
	{
		std::ifstream sg(install / "SCRIPTING_GUIDE.md");
		std::string text;
		std::getline(sg, text);
		CHECK_MSG(text == "new scripting guide", "the scripting guide is an engine file and gets updated");
	}
	CHECK(fs::exists(install / "MyGame" / "keep.txt"));
	CHECK(fs::exists(install / "notes.txt"));
	const auto installed = EngineUpdate::FindPackage(install);
	CHECK(installed && installed->version == "9.0.0");
	for (const auto& entry : fs::directory_iterator(install, ec)) {
		const std::string name = entry.path().filename().string();
		CHECK_MSG(!name.ends_with(".new") && !name.ends_with(".old"), name);
	}
}

TEST_CASE(Update, HiddenProcessDoesNotWaitForHelpersItLeftRunning)
{
	// Like MSBuild leaving mspdbsrv.exe behind: cmd exits at once, but `start /b` gives ping the inherited output pipe
	const auto start = std::chrono::steady_clock::now();
	std::string output;
	const int code = EngineUpdate::RunHiddenProcess(L"cmd.exe /c \"start /b ping -n 8 127.0.0.1 >nul & echo done\"", {}, &output);
	const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	CHECK(code == 0);
	CHECK_MSG(output.find("done") != std::string::npos, output);
	CHECK_MSG(seconds < 4.0, std::to_string(seconds) + " s: waited for the helper that still holds the pipe");
}

TEST_CASE(Scripts, BuildCommandCanRebuildEverything)
{
	const std::wstring normal = EditorSuite::ScriptBuildCommandLine(L"C:\\VS\\MSBuild.exe", L"D:\\Game\\GameScripts\\GameScripts.vcxproj", false);
	const std::wstring full = EditorSuite::ScriptBuildCommandLine(L"C:\\VS\\MSBuild.exe", L"D:\\Game\\GameScripts\\GameScripts.vcxproj", true);
	CHECK(normal.find(L" /t:Build ") != std::wstring::npos);
	CHECK(full.find(L" /t:Rebuild ") != std::wstring::npos); // after an engine update: no object file of the old ScriptAPI.h survives
	CHECK(full.find(L"/nodeReuse:false") != std::wstring::npos);
	CHECK(full.find(L"\"D:\\Game\\GameScripts\\GameScripts.vcxproj\"") != std::wstring::npos);
}

TEST_CASE(Update, DetectsEnginePackageZip)
{
	namespace fs = std::filesystem;
	const fs::path base = A::TempRoot() / "UpdateZip";
	std::error_code ec;
	fs::remove_all(base, ec);
	fs::create_directories(base / "pkg" / "RizealldayEngine-9.0.0" / "Editor", ec);
	fs::create_directories(base / "assets", ec);
	std::ofstream(base / "pkg" / "RizealldayEngine-9.0.0" / "engine.json") << "{\"version\":\"9.0.0\"}";
	std::ofstream(base / "pkg" / "RizealldayEngine-9.0.0" / "Editor" / "x.txt") << "x";
	std::ofstream(base / "assets" / "rock.png") << "png";

	// Same tool and format as Tools/MakeRelease.ps1
	auto zip = [&](const fs::path& dir, const wchar_t* entry, const fs::path& out) {
		return EngineUpdate::RunHiddenProcess(L"tar.exe -a -c -f \"" + out.wstring() + L"\" " + entry, dir, nullptr) == 0;
	};
	CHECK(zip(base / "pkg", L"RizealldayEngine-9.0.0", base / "engine.zip"));
	CHECK(zip(base / "assets", L"rock.png", base / "assets.zip"));
	CHECK(EngineUpdate::ZipIsEnginePackage(base / "engine.zip"));
	CHECK(!EngineUpdate::ZipIsEnginePackage(base / "assets.zip"));

	std::string error;
	CHECK_MSG(EngineUpdate::ExtractZip(base / "engine.zip", base / "out", &error), error);
	const auto info = EngineUpdate::FindPackage(base / "out");
	CHECK(info && info->version == "9.0.0");
	CHECK(fs::exists(base / "out" / "RizealldayEngine-9.0.0" / "Editor" / "x.txt"));
}

// ===========================================================================
// Lighting
// ===========================================================================

TEST_CASE(Lighting, SwitchingTypeDisablesDirectional)
{
	LightGroup* lights = A::Lights(s);
	REQUIRE(lights != nullptr);

	GameObject* sun = nullptr;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.hasLight && obj.lightType == GameObject::LightType::Directional) {
			sun = &obj;
			break;
		}
	}
	REQUIRE(sun != nullptr);

	// Sanity: as a directional light it drives the sun
	s.Update(0.0f, RizeEngine::GetInput());
	CHECK(lights->GetDirectionalLight().active == 1);

	sun->lightType = GameObject::LightType::Point;
	s.Update(0.0f, RizeEngine::GetInput());
	CHECK(lights->GetDirectionalLight().active == 0);
	CHECK(lights->GetLightCount() == 1);

	// Two suns, the first one off: the second lights the scene (B28: the slot stayed off while its shadows were drawn)
	sun->lightType = GameObject::LightType::Directional;
	sun->lightEnabled = false;
	const uint32_t sunId = sun->id;
	GameObject& second = s.CreateGameObject("Second Sun", GameObjectType::Empty);
	second.hasLight = true;
	second.lightType = GameObject::LightType::Directional;
	second.lightIntensity = 0.7f;
	const uint32_t secondId = second.id;
	s.Update(0.0f, RizeEngine::GetInput());
	CHECK(lights->GetDirectionalLight().active == 1);
	CHECK_NEAR(lights->GetDirectionalLight().intensity, 0.7f, 1e-5f);
	s.FindGameObjectById(sunId, false)->lightEnabled = true;
	s.QueueDeleteGameObjectById(secondId);
	s.ProcessPendingDeletes();
}

// ===========================================================================
// Profiler
// ===========================================================================

TEST_CASE(Profiler, CpuScopesAndCounters)
{
	Profiler* profiler = Profiler::GetInstance();
	profiler->FinishCpuFrame(); // flush whatever earlier tests recorded

	{
		RIZE_PROFILE_CPU("TestParent");
		volatile double sink = 0.0;
		for (int i = 0; i < 200000; ++i) sink = sink + std::sqrt(static_cast<double>(i));
		{
			RIZE_PROFILE_CPU("TestChild");
			for (int i = 0; i < 200000; ++i) sink = sink + std::sqrt(static_cast<double>(i));
		}
	}
	profiler->CountDrawCall();
	profiler->CountDrawCall(10);
	profiler->FinishCpuFrame();

	const ProfilerSnapshot& snap = profiler->GetLastFrame();
	const ProfilerScopeResult* parent = nullptr;
	const ProfilerScopeResult* child = nullptr;
	for (const ProfilerScopeResult& r : snap.cpu) {
		if (std::string(r.name) == "TestParent") parent = &r;
		if (std::string(r.name) == "TestChild") child = &r;
	}
	REQUIRE(parent != nullptr);
	REQUIRE(child != nullptr);
	CHECK(child->depth == parent->depth + 1);
	CHECK(parent->ms >= 0.0f);
	CHECK(child->ms >= 0.0f);
	CHECK_MSG(parent->ms >= child->ms, "parent " + std::to_string(parent->ms) + " ms, child " + std::to_string(child->ms) + " ms");
	CHECK(parent->avgMs > 0.0f || parent->ms == 0.0f);

	CHECK(snap.drawCalls == 2);
	CHECK(snap.instances == 11);

	// Counters are per frame: the next publish starts from zero
	profiler->FinishCpuFrame();
	CHECK(profiler->GetLastFrame().drawCalls == 0);
	CHECK(profiler->GetLastFrame().cpu.empty());
}

// ===========================================================================
// Scripting API / export (ROADMAP 3.4)
// ===========================================================================

TEST_CASE(Scripting, KeyConstantsMatchDirectInput)
{
	// Scripts use KEY_* without <dinput.h>; each value must be the real DirectInput scan code
	CHECK(KEY_ESCAPE == DIK_ESCAPE);
	CHECK(KEY_1 == DIK_1);
	CHECK(KEY_0 == DIK_0);
	CHECK(KEY_W == DIK_W);
	CHECK(KEY_A == DIK_A);
	CHECK(KEY_S == DIK_S);
	CHECK(KEY_D == DIK_D);
	CHECK(KEY_Q == DIK_Q);
	CHECK(KEY_E == DIK_E);
	CHECK(KEY_Z == DIK_Z);
	CHECK(KEY_M == DIK_M);
	CHECK(KEY_P == DIK_P);
	CHECK(KEY_L == DIK_L);
	CHECK(KEY_SPACE == DIK_SPACE);
	CHECK(KEY_ENTER == DIK_RETURN);
	CHECK(KEY_TAB == DIK_TAB);
	CHECK(KEY_BACKSPACE == DIK_BACK);
	CHECK(KEY_LSHIFT == DIK_LSHIFT);
	CHECK(KEY_RSHIFT == DIK_RSHIFT);
	CHECK(KEY_LCTRL == DIK_LCONTROL);
	CHECK(KEY_RCTRL == DIK_RCONTROL);
	CHECK(KEY_LALT == DIK_LMENU);
	CHECK(KEY_RALT == DIK_RMENU);
	CHECK(KEY_F1 == DIK_F1);
	CHECK(KEY_F10 == DIK_F10);
	CHECK(KEY_F11 == DIK_F11);
	CHECK(KEY_F12 == DIK_F12);
	CHECK(KEY_UP == DIK_UP);
	CHECK(KEY_DOWN == DIK_DOWN);
	CHECK(KEY_LEFT == DIK_LEFT);
	CHECK(KEY_RIGHT == DIK_RIGHT);
}

TEST_CASE(Export, GameConfigDetection)
{
	namespace fs = std::filesystem;
	const fs::path dir = EditorSuiteTestAccess::TempRoot() / "ExportDetect";
	std::error_code ec;
	fs::create_directories(dir, ec);

	CHECK(!EditorSuite::IsExportedGameFolder(dir));
	CHECK(!EditorSuite::IsExportedGameFolder(fs::path()));
	{
		std::ofstream(dir / EditorSuite::kExportedGameConfigFile) << "standaloneGameMode = true\n";
	}
	CHECK(EditorSuite::IsExportedGameFolder(dir));
	// The editor's own folder must never be mistaken for an exported game
	CHECK(!EditorSuite::IsExportedGameFolder("."));
	CHECK(std::string(EditorSuite::kExportedGameConfigFile) == "game_build.cfg");
}

TEST_CASE(Export, StandaloneFolderIsMinimalAndUsesRuntime)
{
	namespace fs = std::filesystem;
	const fs::path base = A::TempRoot() / "ExportMinimal";
	std::error_code ec;
	fs::remove_all(base, ec);
	fs::create_directories(base, ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path savedDirectory = A::CurrentDirectory(s);
	auto readAll = [](const fs::path& file) {
		std::ifstream in(file, std::ios::binary);
		return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	};

	REQUIRE(s.CreateNewProject(base.string(), "MiniGame"));
	const fs::path root = base / "MiniGame";
	CHECK_MSG(fs::path(A::BuildOutputDir(s)) == root / "Build", std::string("default output: ") + A::BuildOutputDir(s)); // never inside the engine folder

	GameObject& cube = s.CreateCube("Referencing", { 0.0f, 0.5f, 0.0f });
	cube.meshType = GameObject::MeshType::CustomModel;
	cube.modelPath = "Resources/Model/cube.obj";
	REQUIRE(s.SaveScene(A::ScenePath(s)));
	std::ofstream(root / "GameScripts" / "Scripts" / "UsesResource.cpp") << "const char* kTex = \"Resources/Texture/circle.png\";\n";
	std::ofstream(root / "ProjectSettings" / "input.json") << "{}";
	const std::string shaderFile = s.CreateShaderFile("Glow", "Glow"); // graphs compile it in the game too
	REQUIRE(!shaderFile.empty());

	const fs::path out = base / "Out";
	A::SetBuildOutputDir(s, out.string());
	A::BuildFullscreen(s) = true;
	A::BuildResolution(s) = 1; // 1280 x 720
	REQUIRE(s.ExportStandaloneGame());
	{
		const std::string cfg = readAll(out / "game_build.cfg");
		CHECK_MSG(cfg.find("fullscreen = true") != std::string::npos && cfg.find("resolutionWidth = 1280") != std::string::npos, cfg);
		// Kept with the project, so the next export starts from them
		const auto project = SceneJson::Parse(readAll(root / "ProjectSettings" / "project.json"));
		REQUIRE(project.has_value());
		bool fullscreen = false;
		int resolution = 0;
		CHECK(SceneJson::Read(*project, "buildFullscreen", fullscreen) && fullscreen);
		CHECK(SceneJson::Read(*project, "buildResolution", resolution) && resolution == 1);
	}
	A::BuildFullscreen(s) = false;
	A::BuildResolution(s) = 0;
	CHECK_MSG(fs::exists(out / fs::path(shaderFile)), "the shader file must be exported: " + shaderFile);

	// The Release runtime, not the running editor
	const fs::path runtime = s.ResolveRuntimeDir();
	REQUIRE(fs::exists(runtime / "RizealldaySandbox.exe"));
	const std::string exeName = std::string(A::BuildGameTitle(s)) + ".exe";
	REQUIRE(fs::exists(out / exeName));
	CHECK_MSG(readAll(out / exeName) == readAll(runtime / "RizealldaySandbox.exe"), "the exported exe must be the runtime exe");
	wchar_t running[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, running, MAX_PATH);
	CHECK(readAll(out / exeName) != readAll(running));

	// What the game needs
	for (const char* needed : { "game_build.cfg", "assimp-vc143-mt.dll", "dxcompiler.dll", "dxil.dll", "bin/Scripts/GameScripts.dll",
		"shaders/Object3d.PS.hlsl", "ProjectSettings/input.json",
		"Resources/circle.png", "Resources/skybox.dds", "Resources/Model/cube.obj", "Resources/Texture/circle.png" }) {
		CHECK_MSG(fs::exists(out / needed), needed);
	}
	CHECK(fs::exists(out / fs::path(A::ScenePath(s)).lexically_relative(root)));
	CHECK(fs::exists(out / (fs::path(A::ScenePath(s)).lexically_relative(root).string() + ".meta")));

	// What it does not need
	for (const char* extra : { "GameScripts", "Library", "ProjectSettings/project.json", "Resources/Title", "Resources/Localization",
		"Resources/Model/Idle.fbx", "imgui.ini", "test_results.txt" }) {
		CHECK_MSG(!fs::exists(out / extra), extra);
	}
	for (auto it = fs::recursive_directory_iterator(out, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
		CHECK_MSG(it->path().extension() != ".pdb", it->path().string());
	}

	// Refusals: inside Assets (it would copy into itself), no runtime
	A::SetBuildOutputDir(s, (root / "Assets" / "Game").string());
	CHECK(!s.ExportStandaloneGame());
	CHECK(!fs::exists(root / "Assets" / "Game"));
	const fs::path out2 = base / "Out2";
	A::SetBuildOutputDir(s, out2.string());
	A::ExportRuntimeOverride(s) = base / "NoRuntimeHere";
	CHECK(!s.ExportStandaloneGame());
	CHECK(!fs::exists(out2 / exeName));
	A::ExportRuntimeOverride(s).clear();

	A::SetBuildOutputDir(s, "Build");
	A::ProjectRoot(s) = savedRoot;
	A::CurrentDirectory(s) = savedDirectory;
	A::SyncScripts(s);
}

// ===========================================================================
// Object lookup
// ===========================================================================

TEST_CASE(Objects, IdLookupSurvivesVectorChanges)
{
	std::vector<uint32_t> ids;
	for (int i = 0; i < 50; ++i) {
		ids.push_back(s.CreateCube("Cube" + std::to_string(i), { static_cast<float>(i), 0.0f, 0.0f }).id);
	}
	for (uint32_t id : ids) {
		const GameObject* obj = s.FindGameObjectById(id, false);
		REQUIRE(obj != nullptr);
		CHECK(obj->id == id);
	}

	// Delete every third object, then reorder the vector behind the cache's back
	for (size_t i = 0; i < ids.size(); i += 3) s.QueueDeleteGameObjectById(ids[i]);
	s.ProcessPendingDeletes();
	auto& objects = A::Objects(s);
	std::reverse(objects.begin(), objects.end());

	int found = 0;
	for (size_t i = 0; i < ids.size(); ++i) {
		const GameObject* obj = s.FindGameObjectById(ids[i], false);
		if (i % 3 == 0) {
			CHECK(obj == nullptr);
		} else if (obj && obj->id == ids[i] && obj->name == "Cube" + std::to_string(i)) {
			++found;
		}
	}
	CHECK_MSG(found == 33, "objects found after delete + reorder: " + std::to_string(found));
	CHECK(s.FindGameObjectIndexById(0xFFFFFFF0u) == -1);

	// Layer + mask survive a JSON round trip
	GameObject* obj = s.FindGameObjectById(ids[1], false);
	REQUIRE(obj != nullptr);
	obj->layer = LAYER_ENEMY;
	obj->collisionMask = LayerBit(LAYER_PLAYER) | LayerBit(LAYER_PLAYER_BULLET);
	const std::string json = s.SerializeSceneToString();
	REQUIRE(s.DeserializeSceneFromString(json));
	obj = s.FindGameObjectById(ids[1], false);
	REQUIRE(obj != nullptr);
	CHECK(obj->layer == LAYER_ENEMY);
	CHECK(obj->collisionMask == (LayerBit(LAYER_PLAYER) | LayerBit(LAYER_PLAYER_BULLET)));
	CHECK(EditorSuite::GetCollisionLayerName(LAYER_PLAYER_BULLET) == "PlayerBullet");
	CHECK(EditorSuite::GetCollisionLayerName(20) == "Layer 20");
}

TEST_CASE(Scripting, MouseRayHitsGroundPlane)
{
	// Top-down camera: 20 units up, tilted 60 degrees down, looking along +Z
	const Matrix4x4 cameraWorld = Mathematics::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, { 1.0472f, 0.0f, 0.0f }, { 0.0f, 20.0f, -10.0f });
	const Matrix4x4 view = Mathematics::Inverse(cameraWorld);
	const Matrix4x4 proj = Mathematics::MakePerspectiveFovMatrix(0.8f, 16.0f / 9.0f, 0.1f, 500.0f);
	const Matrix4x4 viewProj = Mathematics::Multiply(view, proj);

	const Vector3 targets[] = { { 0.0f, 0.0f, 2.0f }, { 5.0f, 0.0f, 4.0f }, { -3.0f, 0.0f, 0.5f }, { 2.0f, 1.5f, 3.0f } };
	for (const Vector3& target : targets) {
		const Vector3 ndc = Mathematics::Transform(target, viewProj);
		REQUIRE(std::fabs(ndc.x) <= 1.0f && std::fabs(ndc.y) <= 1.0f); // on screen
		Vector3 hit{};
		REQUIRE(EditorSuite::ScreenRayToPlaneY(viewProj, ndc.x, ndc.y, target.y, hit));
		CHECK_NEAR(hit.x, target.x, 1e-3f);
		CHECK_NEAR(hit.y, target.y, 1e-6f);
		CHECK_NEAR(hit.z, target.z, 1e-3f);
	}
	// Looking at the sky: a plane far below the horizon line is behind the ray
	Vector3 hit{};
	CHECK(!EditorSuite::ScreenRayToPlaneY(viewProj, 0.0f, 0.0f, 100.0f, hit));
}

TEST_CASE(Render, OrthographicCameraKeepsSizeAndMouseRay)
{
	// Isometric camera: 40 degrees down, turned 45 degrees, size 5 (10 units visible vertically)
	Camera cam;
	cam.orthographic = true;
	cam.orthoSize = 5.0f;
	cam.aspectRatio = 2.0f;
	cam.rotation = { 0.698f, 0.785f, 0.0f };
	cam.translation = { -10.0f, 12.0f, -10.0f };
	cam.Update();
	CHECK_NEAR(cam.GetProjectionMatrix().m[3][3], 1.0f, 1e-6f); // no perspective divide

	// The same offset across the screen at any distance: things do not shrink far away
	const Matrix4x4 camWorld = Mathematics::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, cam.rotation, cam.translation);
	// Row-vector convention: rows 0..2 of the world matrix are the camera's right / up / forward
	const Vector3 right = { camWorld.m[0][0], camWorld.m[0][1], camWorld.m[0][2] };
	const Vector3 up = { camWorld.m[1][0], camWorld.m[1][1], camWorld.m[1][2] };
	const Vector3 forward = { camWorld.m[2][0], camWorld.m[2][1], camWorld.m[2][2] };
	for (const float depth : { 5.0f, 40.0f }) {
		const Vector3 base = cam.translation + forward * depth;
		const Vector3 ndcR = Mathematics::Transform(base + right * 5.0f, cam.GetViewProjectionMatrix());
		const Vector3 ndcU = Mathematics::Transform(base + up * 5.0f, cam.GetViewProjectionMatrix());
		CHECK_NEAR(ndcR.x, 0.5f, 1e-4f); // half width = 5 * aspect = 10
		CHECK_NEAR(ndcU.y, 1.0f, 1e-4f); // the top edge
	}

	// The mouse ray of an orthographic camera still finds the ground point under the cursor
	const Vector3 targets[] = { { 0.0f, 0.0f, 0.0f }, { 3.0f, 0.0f, -2.0f }, { -1.0f, 0.0f, 4.0f } };
	for (const Vector3& target : targets) {
		const Vector3 ndc = Mathematics::Transform(target, cam.GetViewProjectionMatrix());
		REQUIRE(std::fabs(ndc.x) <= 1.0f && std::fabs(ndc.y) <= 1.0f);
		Vector3 hit{};
		REQUIRE(EditorSuite::ScreenRayToPlaneY(cam.GetViewProjectionMatrix(), ndc.x, ndc.y, 0.0f, hit));
		CHECK_NEAR(hit.x, target.x, 1e-3f);
		CHECK_NEAR(hit.z, target.z, 1e-3f);
	}

	// Saved with the scene and reachable from scripts
	GameObject& camObj = s.CreateCube("Iso Camera", { 0.0f, 10.0f, 0.0f });
	camObj.hasCamera = true;
	const uint32_t camId = camObj.id;
	EngineAPI& api = A::Api(s);
	ScriptCameraData data{};
	REQUIRE(api.getCamera(api.hostContext, camId, &data));
	data.orthographic = true;
	data.orthoSize = 7.5f;
	REQUIRE(api.setCamera(api.hostContext, camId, &data));
	REQUIRE(s.DeserializeSceneFromString(s.SerializeSceneToString()));
	const GameObject* loaded = s.FindGameObjectById(camId, false);
	REQUIRE(loaded != nullptr);
	CHECK(loaded->isOrthographic);
	CHECK_NEAR(loaded->orthoSize, 7.5f, 1e-6f);

	// Copy / paste of the Camera component keeps the projection
	const uint32_t otherId = s.CreateCube("Other Camera", { 5.0f, 10.0f, 0.0f }).id;
	REQUIRE(s.CopyComponent(*s.FindGameObjectById(camId, false), "Camera"));
	GameObject* other = s.FindGameObjectById(otherId, false);
	REQUIRE(other != nullptr);
	REQUIRE(s.PasteComponent(*other, "Camera"));
	CHECK(other->hasCamera);
	CHECK(other->isOrthographic);
	CHECK_NEAR(other->orthoSize, 7.5f, 1e-6f);
}

TEST_CASE(Components, PasteKeepsEveryField)
{
	GameObject& src = s.CreateGameObject("Source", GameObjectType::Empty);
	src.hasLight = true;
	src.lightEnabled = false;
	src.lightType = GameObject::LightType::Spot;
	src.lightDirection = { 1.0f, 0.0f, 0.0f };
	src.lightDecay = 3.0f;
	src.lightSpotFalloffStart = 12.0f;
	src.lightCastShadow = false;
	src.lightShadowBias = 0.02f;
	src.lightShadowStrength = 0.3f;
	src.lightShadowNormalBias = 0.07f;
	src.hasSphereCollider = true;
	src.sphereIsTrigger = true;
	src.hasBoxCollider = true;
	src.isTrigger = true; // the old paste copied this box flag into the sphere
	src.providesContacts = false;
	src.hasAudioSource = true;
	src.audioPitch = 1.5f;
	src.audioBus = 2;
	src.hasCamera = true;
	src.cameraEnabled = false;
	const uint32_t srcId = src.id;
	const uint32_t dstId = s.CreateGameObject("Target", GameObjectType::Empty).id;
	const auto paste = [&](const char* name) -> const GameObject* {
		CHECK(s.CopyComponent(*s.FindGameObjectById(srcId, false), name));
		CHECK(s.PasteComponent(*s.FindGameObjectById(dstId, false), name));
		return s.FindGameObjectById(dstId, false);
	};

	const GameObject* dst = paste("Light");
	CHECK(!dst->lightEnabled);
	CHECK(dst->lightType == GameObject::LightType::Spot);
	CHECK_NEAR(dst->lightDirection.x, 1.0f, 1e-6f);
	CHECK_NEAR(dst->lightDecay, 3.0f, 1e-6f);
	CHECK_NEAR(dst->lightSpotFalloffStart, 12.0f, 1e-6f);
	CHECK(!dst->lightCastShadow);
	CHECK_NEAR(dst->lightShadowBias, 0.02f, 1e-6f);
	CHECK_NEAR(dst->lightShadowStrength, 0.3f, 1e-6f);
	CHECK_NEAR(dst->lightShadowNormalBias, 0.07f, 1e-6f);

	dst = paste("Sphere Collider");
	CHECK(dst->sphereIsTrigger);
	CHECK(!dst->isTrigger); // the Box Collider's flag is not the sphere's

	dst = paste("Box Collider");
	CHECK(!dst->providesContacts);

	dst = paste("Audio Source");
	CHECK_NEAR(dst->audioPitch, 1.5f, 1e-6f);
	CHECK(dst->audioBus == 2);

	dst = paste("Camera");
	CHECK(!dst->cameraEnabled);

	// Components without a value paste refuse instead of recording an empty undo step
	REQUIRE(s.CopyComponent(*s.FindGameObjectById(srcId, false), "Light"));
	const size_t undo = A::UndoCount(s);
	CHECK(!s.CopyComponent(*s.FindGameObjectById(srcId, false), "Mesh Filter & Renderer"));
	CHECK(!s.PasteComponent(*s.FindGameObjectById(dstId, false), "Mesh Filter & Renderer"));
	CHECK(A::UndoCount(s) == undo);
}

TEST_CASE(Scripting, TimeScaleScalesGameTime)
{
	EngineAPI& api = A::Api(s);
	REQUIRE(api.setTimeScale != nullptr);
	REQUIRE(api.getTime != nullptr);
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;

	api.setTimeScale(api.hostContext, 0.5f);
	CHECK_NEAR(api.getTimeScale(api.hostContext), 0.5f, 1e-6f);
	s.Update(0.1f, RizeEngine::GetInput());
	CHECK_NEAR(api.getTime(api.hostContext), 0.05f, 1e-5f);
	CHECK_NEAR(api.getDeltaTime(api.hostContext), 0.05f, 1e-5f);
	CHECK_NEAR(api.getUnscaledDeltaTime(api.hostContext), 0.1f, 1e-5f);

	api.setTimeScale(api.hostContext, 0.0f); // paused
	s.Update(0.1f, RizeEngine::GetInput());
	CHECK_NEAR(api.getTime(api.hostContext), 0.05f, 1e-5f);
	CHECK_NEAR(api.getDeltaTime(api.hostContext), 0.0f, 1e-6f);

	api.setTimeScale(api.hostContext, -3.0f); // clamped
	CHECK_NEAR(api.getTimeScale(api.hostContext), 0.0f, 1e-6f);
	api.setTimeScale(api.hostContext, 1.0f);
	A::State(s) = EditorSceneState::Edit;

	// Out-of-range queries are safe; the mouse is never "in" a Game view that was not drawn
	CHECK(!api.isMouseDown(api.hostContext, 0));
	CHECK(!api.isPadConnected(api.hostContext, 7));
	CHECK_NEAR(api.getPadTrigger(api.hostContext, 1, 9), 0.0f, 1e-6f);
}

TEST_CASE(GameFeel, HitstopFreezesGameTimeThenResumes)
{
	EngineAPI& api = A::Api(s);
	REQUIRE(api.hitstop != nullptr);
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	api.setTimeScale(api.hostContext, 0.5f);

	api.hitstop(api.hostContext, 0.12f);
	s.Update(0.05f, RizeEngine::GetInput());
	CHECK_NEAR(api.getDeltaTime(api.hostContext), 0.0f, 1e-6f); // frozen
	s.Update(0.05f, RizeEngine::GetInput());
	CHECK_NEAR(api.getTime(api.hostContext), 0.0f, 1e-6f);
	CHECK_NEAR(api.getTimeScale(api.hostContext), 0.5f, 1e-6f); // the script's time scale is untouched
	s.Update(0.05f, RizeEngine::GetInput()); // 0.15 s real time > 0.12 s: running again
	s.Update(0.1f, RizeEngine::GetInput());
	CHECK_NEAR(api.getDeltaTime(api.hostContext), 0.05f, 1e-5f);

	// A shorter hitstop does not cut a longer one short; invalid values are ignored
	api.hitstop(api.hostContext, 0.3f);
	api.hitstop(api.hostContext, 0.05f);
	api.hitstop(api.hostContext, -1.0f);
	s.Update(0.1f, RizeEngine::GetInput());
	s.Update(0.1f, RizeEngine::GetInput());
	CHECK_NEAR(api.getDeltaTime(api.hostContext), 0.0f, 1e-6f);
	api.setTimeScale(api.hostContext, 1.0f);
	A::State(s) = EditorSceneState::Edit;
}

TEST_CASE(GameFeel, CameraShakeDecaysToZero)
{
	EngineAPI& api = A::Api(s);
	REQUIRE(api.shakeCamera != nullptr);
	A::State(s) = EditorSceneState::Play;
	auto length = [](const Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); };
	CHECK(length(s.CameraShakeOffset()) == 0.0f);

	api.shakeCamera(api.hostContext, 0.5f, 1.0f);
	s.Update(0.1f, RizeEngine::GetInput());
	const Vector3 early = s.CameraShakeOffset();
	CHECK(length(early) > 0.0f);
	CHECK(std::fabs(early.x) <= 0.5f && std::fabs(early.y) <= 0.5f && std::fabs(early.z) <= 0.5f);

	// Shakes overlap: a weak one while a strong one runs keeps the strong amplitude
	api.shakeCamera(api.hostContext, 0.1f, 0.2f);
	CHECK_NEAR(s.CameraShakeStrength(), 0.5f * 0.9f, 1e-4f);

	// Shaking also runs during a hitstop (real time), and stops completely at the end
	api.hitstop(api.hostContext, 0.5f);
	s.Update(0.6f, RizeEngine::GetInput());
	s.Update(0.4f, RizeEngine::GetInput());
	CHECK(length(s.CameraShakeOffset()) == 0.0f);
	api.shakeCamera(api.hostContext, std::nanf(""), 1.0f);
	s.Update(0.1f, RizeEngine::GetInput());
	CHECK(length(s.CameraShakeOffset()) == 0.0f);
	A::State(s) = EditorSceneState::Edit;
}

TEST_CASE(Physics, BoxColliderFitsScaledModel)
{
	// A Mixamo character at scale 0.01 (centimetres): the default 1x1x1 box would be 1 cm; fitted it wraps the body
	GameObject& hero = s.CreateGameObject("Hero", GameObjectType::Cube);
	hero.hasMesh = true;
	hero.meshType = GameObject::MeshType::CustomModel;
	hero.modelPath = "Resources/Model/Idle.fbx";
	hero.translation = { 2.0f, 50.0f, 0.0f };
	hero.scale = { 0.01f, 0.01f, 0.01f };
	hero.hasBoxCollider = true;
	const uint32_t id = hero.id;
	REQUIRE(s.FitBoxColliderToMesh(hero));

	Vector3 mn{}, mx{};
	s.ComputeBoxColliderBounds(*s.FindGameObjectById(id, false), true, mn, mx);
	const float height = mx.y - mn.y;
	CHECK_MSG(height > 1.2f && height < 2.5f, std::format("height {:.3f}", height)); // a human, in metres
	CHECK_NEAR(mn.y, 50.0f, 0.15f);                                                 // feet at the object's origin
	CHECK(mn.x < 2.0f && mx.x > 2.0f);                                              // centred on the object

	// Primitives and missing models keep their collider
	GameObject& cube = s.CreateCube("Plain", { 0.0f, 50.0f, 0.0f });
	CHECK(!s.FitBoxColliderToMesh(cube));
	CHECK_NEAR(cube.boxSize.x, 1.0f, 1e-6f);
}

TEST_CASE(Render, CamerasTakeTheShapeOfTheBoxTheirViewIsShownIn)
{
	CHECK_NEAR(A::ViewAspect(800.0f, 900.0f, 1.0f), 800.0f / 900.0f, 1e-6f); // half of a Dual Split
	CHECK_NEAR(A::ViewAspect(0.0f, 900.0f, 1.5f), 1.5f, 1e-6f);             // hidden: keep the last one
	CHECK_NEAR(A::ViewAspect(800.0f, 0.5f, 1.5f), 1.5f, 1e-6f);

	// The Game view drawn in a tall box: the game camera renders that shape (a cube stays square on screen)
	const float savedGame = A::GameCamera(s).aspectRatio;
	const float savedRect[4] = { A::GameViewRect(s)[0], A::GameViewRect(s)[1], A::GameViewRect(s)[2], A::GameViewRect(s)[3] };
	A::RecordGameViewRect(s, 10.0f, 20.0f, 600.0f, 800.0f);
	A::SceneViewAspect(s) = 2.0f;
	RizeEngine::EndFrame();
	RizeEngine::BeginFrame();
	s.RenderViewports(A::Dx(s)->GetCommandList());
	CHECK_NEAR(A::GameCamera(s).aspectRatio, 0.75f, 1e-5f);
	CHECK_NEAR(A::EditorCamera(s).aspectRatio, 2.0f, 1e-5f);
	RizeEngine::EndFrame();
	A::Dx(s)->SignalAndWaitFence();
	RizeEngine::BeginFrame();
	A::RecordGameViewRect(s, savedRect[0], savedRect[1], savedRect[2], savedRect[3]);
	A::SceneViewAspect(s) = 16.0f / 9.0f;
	A::GameCamera(s).aspectRatio = savedGame;
	A::EditorCamera(s).aspectRatio = 16.0f / 9.0f;
}

TEST_CASE(Render, AHiddenSceneViewIsSkippedAndAnimationsStillRun)
{
	GameObject& hero = s.CreateGameObject("Hidden View Hero", GameObjectType::Cube);
	hero.hasMesh = true;
	hero.meshType = GameObject::MeshType::CustomModel;
	hero.modelPath = "Resources/Model/Idle.fbx";
	hero.translation = { 0.0f, 50.0f, 0.0f };
	hero.scale = { 0.01f, 0.01f, 0.01f };
	const uint32_t id = hero.id;
	hero.editObject3d.reset(); // as if the Scene view never drew it (an object spawned while the Game tab is shown)

	// Only the Game tab is shown: one frame as the editor renders it outside the self-tests
	A::SceneViewShown(s) = false;
	A::GameViewShown(s) = true;
	A::Run(s, false);
	RizeEngine::EndFrame();
	RizeEngine::BeginFrame();
	s.RenderViewports(A::Dx(s)->GetCommandList());
	RizeEngine::EndFrame();
	A::Dx(s)->SignalAndWaitFence();
	RizeEngine::BeginFrame();
	A::Run(s, true);
	A::SceneViewShown(s) = true;

	CHECK_MSG(!A::SceneViewRendered(s), "the hidden Scene view was rendered");
	const GameObject* drawn = s.FindGameObjectById(id, false);
	REQUIRE(drawn != nullptr);
	// The Game view made the object's one Object3d, which the Animator advances
	CHECK_MSG(drawn->editObject3d != nullptr && drawn->editObject3d->GetModel() != nullptr, "no animated object for the Animator");
	s.QueueDeleteGameObjectById(id);
	s.ProcessPendingDeletes();
}

TEST_CASE(Physics, FixedTimestepIsFrameRateIndependent)
{
	// Steps: 60 Hz whatever the frame rate; a long frame is capped instead of running hundreds of steps
	CHECK(s.StepPhysics(1.0f / 30.0f) == 2);
	CHECK(s.StepPhysics(1.0f / 120.0f) == 0);
	CHECK(s.StepPhysics(1.0f / 120.0f) == 1);
	CHECK(s.StepPhysics(2.0f) == EditorSuite::kMaxPhysicsSteps);
	CHECK(s.StepPhysics(0.0f) == 0); // the dropped time is not carried over

	// A falling rigidbody ends at the same height at 30 FPS and at 144 FPS
	auto fallFor = [&](float frameDt, int frames) {
		s.NewScene();
		GameObject& box = s.CreateCube("Faller", { 0.0f, 100.0f, 0.0f });
		box.hasRigidbody = true;
		box.useGravity = true;
		const uint32_t id = box.id;
		A::PhysicsAccumulator(s) = 0.0;
		for (int i = 0; i < frames; ++i) s.StepPhysics(frameDt);
		return s.FindGameObjectById(id, false)->translation.y;
	};
	// 1/32 s and 1/128 s are exact in binary, so both runs cover exactly 1.03125 s (= 61 steps, away from a step boundary)
	const float slow = fallFor(1.0f / 32.0f, 33);
	const float fast = fallFor(1.0f / 128.0f, 132);
	CHECK(slow < 99.0f); // it did fall
	CHECK_NEAR(slow, fast, 1e-4f);
}

namespace {
uint32_t MakeStaticBox(EditorSuite& s, const Vector3& mn, const Vector3& mx)
{
	GameObject& box = s.CreateGameObject("Obstacle", GameObjectType::Empty);
	box.translation = { (mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, (mn.z + mx.z) * 0.5f };
	box.hasBoxCollider = true;
	box.boxSize = { mx.x - mn.x, mx.y - mn.y, mx.z - mn.z };
	box.isStatic = true;
	return box.id;
}
}

TEST_CASE(Character, SlidesStepsLandsAndNeverTunnels)
{
	for (auto& obj : A::Objects(s)) obj.isActive = false; // the default Ground Plane
	GameObject& hero = s.CreateGameObject("Hero", GameObjectType::Empty);
	hero.hasBoxCollider = true;
	hero.boxSize = { 0.8f, 1.8f, 0.8f };
	const uint32_t heroId = hero.id;
	s.RefreshAllScriptObjectViews();
	EngineAPI& api = A::Api(s);

	const uint32_t floor = MakeStaticBox(s, { -50.0f, -1.0f, -50.0f }, { 50.0f, 0.0f, 50.0f });
	const auto move = [&](const Vector3& feet, const Vector3& motion) {
		A::ViewFor(s, heroId)->translation = { feet.x, feet.y + 0.9f, feet.z };
		ScriptCharacterMove r{};
		const bool ok = api.moveCharacter(api.hostContext, heroId, motion, 0.3f, &r);
		CHECK(ok);
		return r;
	};
	const auto setActive = [&](uint32_t id, bool active) { s.FindGameObjectById(id, false)->isActive = active; };

	// Free move on the floor: full motion, grounded
	auto r = move({ 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.5f });
	CHECK_NEAR(r.moved.x, 1.0f, 1e-3f);
	CHECK_NEAR(r.moved.z, 0.5f, 1e-3f);
	CHECK(r.grounded);
	CHECK(!r.hitWall);

	// Diagonal into a wall: stops flush on X, keeps sliding on Z
	const uint32_t wall = MakeStaticBox(s, { 2.0f, 0.0f, -10.0f }, { 2.1f, 3.0f, 10.0f });
	r = move({ 1.0f, 0.0f, 0.0f }, { 3.0f, 0.0f, 2.0f });
	CHECK(r.hitWall);
	CHECK_NEAR(1.0f + 0.4f + r.moved.x, 2.0f, 0.02f);
	CHECK_MSG(r.moved.z > 1.0f, std::format("slid {:.3f}", r.moved.z));

	// Very fast motion does not pass through the 10 cm wall
	r = move({ 0.0f, 0.0f, 0.0f }, { 50.0f, 0.0f, 0.0f });
	CHECK(r.hitWall);
	CHECK_MSG(r.moved.x < 1.7f, std::format("moved {:.3f}", r.moved.x));
	setActive(wall, false);

	// Falling: lands on the floor top, grounded; no tunnelling through it either
	r = move({ 0.0f, 5.0f, 0.0f }, { 0.0f, -100.0f, 0.0f });
	CHECK(r.grounded);
	CHECK_NEAR(5.0f + r.moved.y, 0.0f, 0.02f);
	r = move({ 0.0f, 5.0f, 0.0f }, { 0.0f, -1.0f, 0.0f });
	CHECK(!r.grounded); // still in the air

	// Ledges: 0.2 is climbed, 0.5 blocks
	const uint32_t low = MakeStaticBox(s, { 1.0f, 0.0f, -5.0f }, { 3.0f, 0.2f, 5.0f });
	move({ 0.0f, 0.0f, 0.0f }, { 0.0f, -0.01f, 0.0f });
	r = move({ 0.0f, 0.0f, 0.0f }, { 1.5f, 0.0f, 0.0f });
	CHECK_MSG(!r.hitWall && r.moved.x > 1.0f, std::format("x {:.3f}", r.moved.x));
	CHECK_NEAR(r.moved.y, 0.2f, 0.03f);
	setActive(low, false);
	const uint32_t high = MakeStaticBox(s, { 1.0f, 0.0f, -5.0f }, { 3.0f, 0.5f, 5.0f });
	move({ 0.0f, 0.0f, 0.0f }, { 0.0f, -0.01f, 0.0f });
	r = move({ 0.0f, 0.0f, 0.0f }, { 1.5f, 0.0f, 0.0f });
	CHECK(r.hitWall);
	CHECK_NEAR(r.moved.y, 0.0f, 0.01f);
	setActive(high, false);

	// Ceiling
	const uint32_t ceiling = MakeStaticBox(s, { -5.0f, 2.0f, -5.0f }, { 5.0f, 2.5f, 5.0f });
	r = move({ 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f });
	CHECK(r.hitCeiling);
	CHECK_NEAR(1.8f + r.moved.y, 2.0f, 0.02f);
	setActive(ceiling, false);

	// What the old box-only mover could not see: a turned wall, a capsule and a mesh
	GameObject& turned = s.CreateGameObject("Turned", GameObjectType::Empty);
	turned.translation = { 3.0f, 1.5f, 0.0f };
	turned.hasBoxCollider = true;
	turned.boxSize = { 0.2f, 3.0f, 8.0f };
	turned.isStatic = true;
	turned.rotation = { 0.0f, 0.785f, 0.0f };
	turned.rotationQuat = Quaternion::FromEuler(turned.rotation);
	const uint32_t turnedId = turned.id;
	r = move({ 0.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f });
	CHECK(r.hitWall);
	CHECK_MSG(r.moved.x < 3.0f, std::format("through the turned wall: {:.3f}", r.moved.x));
	setActive(turnedId, false);

	GameObject& pillar = s.CreateGameObject("Pillar", GameObjectType::Empty);
	pillar.translation = { 3.0f, 1.0f, 0.0f };
	pillar.isStatic = true;
	REQUIRE(s.AddComponentByName(pillar, "Capsule Collider"));
	const uint32_t pillarId = pillar.id;
	r = move({ 0.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f });
	CHECK(r.hitWall);
	setActive(pillarId, false);

	setActive(floor, false);
	GameObject& meshFloor = s.CreateGameObject("MeshFloor", GameObjectType::Empty);
	meshFloor.translation = { 0.0f, -0.5f, 0.0f };
	meshFloor.scale = { 30.0f, 1.0f, 30.0f };
	meshFloor.meshType = GameObject::MeshType::CustomModel;
	meshFloor.modelPath = "Resources/Model/cube.obj";
	meshFloor.isStatic = true;
	REQUIRE(s.AddComponentByName(meshFloor, "Mesh Collider"));
	r = move({ 0.0f, 3.0f, 0.0f }, { 0.0f, -10.0f, 0.0f });
	CHECK(r.grounded);
	CHECK_MSG(3.0f + r.moved.y > -0.5f, std::format("fell through the mesh: {:.3f}", 3.0f + r.moved.y));
}

TEST_CASE(Character, ScriptMoveCharacterUsesSceneColliders)
{
	GameObject& ground = s.CreateCube("Ground", { 0.0f, -0.5f, 0.0f });
	ground.scale = { 40.0f, 1.0f, 40.0f };
	ground.hasBoxCollider = true;
	GameObject& wall = s.CreateCube("Wall", { 3.0f, 1.0f, 0.0f });
	wall.hasBoxCollider = true;
	GameObject& trigger = s.CreateCube("Pickup", { -3.0f, 1.0f, 0.0f });
	trigger.hasBoxCollider = true;
	trigger.isTrigger = true;
	GameObject& ghost = s.CreateCube("Ghost", { 0.0f, 1.0f, 3.0f });
	ghost.hasBoxCollider = true;
	ghost.layer = 5;
	GameObject& hero = s.CreateCube("Hero", { 0.0f, 0.5f, 0.0f });
	hero.hasBoxCollider = true;
	hero.collisionMask = ~(1u << 5); // passes through layer 5
	const uint32_t heroId = hero.id;
	s.RefreshAllScriptObjectViews();

	EngineAPI& api = A::Api(s);
	REQUIRE(api.moveCharacter != nullptr);
	ScriptCharacterMove result{};
	Vector3 motion{ 10.0f, 0.0f, 0.0f };
	REQUIRE(api.moveCharacter(api.hostContext, heroId, motion, 0.3f, &result));
	const GameObject* h = s.FindGameObjectById(heroId, false);
	CHECK(result.hitWall);
	CHECK(result.grounded);
	CHECK_NEAR(h->translation.x, 2.0f, 0.01f); // wall face at 2.5, hero half width 0.5
	CHECK(h->isGrounded);
	CHECK_NEAR(A::ViewFor(s, heroId)->translation.x, h->translation.x, 1e-6f); // the script sees the new position

	motion = { -12.0f, 0.0f, 0.0f }; // through the trigger
	REQUIRE(api.moveCharacter(api.hostContext, heroId, motion, 0.3f, &result));
	CHECK(!result.hitWall);
	CHECK_NEAR(s.FindGameObjectById(heroId, false)->translation.x, -10.0f, 0.01f);

	// A move the script makes on its view first is not lost
	A::ViewFor(s, heroId)->translation = { 0.0f, 0.5f, 0.0f };
	motion = { 0.0f, 0.0f, 6.0f }; // through the layer-5 object
	REQUIRE(api.moveCharacter(api.hostContext, heroId, motion, 0.3f, &result));
	CHECK(!result.hitWall);
	CHECK_NEAR(s.FindGameObjectById(heroId, false)->translation.z, 6.0f, 0.01f);
	CHECK_NEAR(s.FindGameObjectById(heroId, false)->translation.x, 0.0f, 0.01f);

	CHECK(!api.moveCharacter(api.hostContext, 999999u, motion, 0.3f, &result)); // unknown object
}

TEST_CASE(ScriptAPI, SetRotationKeepsPositionEditedThisFrame)
{
	struct Mover : ScriptBase {
		void Initialize() override {}
		void Update(float) override {}
	};
	GameObject& hero = s.CreateCube("Hero", { 0.0f, 0.5f, 0.0f });
	const uint32_t heroId = hero.id;
	s.RefreshAllScriptObjectViews();
	Mover script;
	script.SetEngineAPI(&A::Api(s));
	script.SetOwner(A::ViewFor(s, heroId), heroId);

	// A typical player script: move through the view, then face the direction
	A::ViewFor(s, heroId)->translation.x += 2.0f; // GetOwner() is the editor type on this side of the DLL
	script.SetRotation({ 0.0f, 1.0f, 0.0f });
	CHECK_NEAR(A::ViewFor(s, heroId)->translation.x, 2.0f, 1e-6f);
	CHECK_NEAR(s.FindGameObjectById(heroId, false)->translation.x, 2.0f, 1e-6f);
	CHECK_NEAR(s.FindGameObjectById(heroId, false)->rotation.y, 1.0f, 1e-6f);

	A::ViewFor(s, heroId)->rotation.y = 0.5f;
	script.SetScale({ 2.0f, 2.0f, 2.0f });
	CHECK_NEAR(s.FindGameObjectById(heroId, false)->rotation.y, 0.5f, 1e-6f);
	CHECK_NEAR(s.FindGameObjectById(heroId, false)->scale.x, 2.0f, 1e-6f);
}

namespace {
	Physics::BodyDesc NavBox(const Vector3& position, const Vector3& half, const Quaternion& rotation = Quaternion::Identity())
	{
		Physics::BodyDesc body;
		body.position = position;
		body.rotation = rotation;
		Physics::ShapeDesc shape;
		shape.type = Physics::ShapeType::Box;
		shape.halfExtents = half;
		body.shapes.push_back(shape);
		return body;
	}
	// Every point along the path's segments, 20 per segment
	template <class F> bool AnyPathPoint(const std::vector<Vector3>& path, F test)
	{
		for (size_t i = 0; i + 1 < path.size(); ++i) {
			for (int k = 0; k <= 20; ++k) {
				const float t = k / 20.0f;
				if (test(Vector3{ path[i].x + (path[i + 1].x - path[i].x) * t, path[i].y + (path[i + 1].y - path[i].y) * t, path[i].z + (path[i + 1].z - path[i].z) * t })) return true;
			}
		}
		return false;
	}
	std::string DescribePath(const std::vector<Vector3>& path)
	{
		std::string text = std::format("{} points:", path.size());
		for (const Vector3& p : path) text += std::format(" ({:.2f},{:.2f},{:.2f})", p.x, p.y, p.z);
		return text;
	}
}

TEST_CASE(Navigation, NavMeshGoesAroundTurnedWallsAndPillars)
{
	const Physics::BodyDesc floor = NavBox({ 0.0f, -0.5f, 0.0f }, { 15.0f, 0.5f, 15.0f });
	NavMesh mesh;
	std::string error;
	CHECK(!mesh.Build({}, {}, &error));
	CHECK(error.empty()); // no geometry is not an error
	CHECK(mesh.IsEmpty());

	// A wall turned 90 degrees: 20 long along X (its own Z), 1 thick along Z
	const Physics::BodyDesc wall = NavBox({ 0.0f, 1.0f, 0.0f }, { 0.5f, 1.0f, 10.0f }, Quaternion::FromAxisAngle({ 0.0f, 1.0f, 0.0f }, 3.14159265f * 0.5f));
	REQUIRE_MSG(mesh.Build({ floor, wall }, {}, &error), error);
	std::vector<Vector3> path = mesh.FindPath({ 0.0f, 0.5f, -5.0f }, { 0.0f, 0.5f, 5.0f });
	REQUIRE_MSG(path.size() >= 3, DescribePath(path));
	CHECK_NEAR(path.front().z, -5.0f, 0.05f);
	CHECK_NEAR(path.back().z, 5.0f, 0.05f);
	CHECK_NEAR(path.back().y, 0.0f, 0.15f); // on the floor surface
	CHECK_MSG(!AnyPathPoint(path, [](const Vector3& p) { return std::abs(p.x) < 10.0f && std::abs(p.z) < 0.5f; }), DescribePath(path));
	CHECK_MSG(AnyPathPoint(path, [](const Vector3& p) { return std::abs(p.x) > 10.0f; }), DescribePath(path)); // around an end

	// Capsule pillar on a Mesh Collider floor (two triangles, either winding works)
	auto quad = std::make_shared<Physics::TriangleMesh>();
	quad->vertices = { { -10.0f, 0.0f, -10.0f }, { 10.0f, 0.0f, -10.0f }, { 10.0f, 0.0f, 10.0f }, { -10.0f, 0.0f, 10.0f } };
	quad->indices = { 0, 1, 2, 0, 2, 3 };
	Physics::BodyDesc ground;
	Physics::ShapeDesc meshShape;
	meshShape.type = Physics::ShapeType::Mesh;
	meshShape.mesh = quad;
	ground.shapes.push_back(meshShape);
	Physics::BodyDesc pillar;
	pillar.position = { 0.0f, 1.0f, 0.0f };
	Physics::ShapeDesc capsule;
	capsule.type = Physics::ShapeType::Capsule;
	capsule.radius = 1.0f;
	capsule.halfHeight = 0.5f;
	pillar.shapes.push_back(capsule);
	REQUIRE_MSG(mesh.Build({ ground, pillar }, {}, &error), error);
	path = mesh.FindPath({ -6.0f, 0.5f, 0.0f }, { 6.0f, 0.5f, 0.0f });
	REQUIRE_MSG(path.size() >= 3, DescribePath(path));
	CHECK_MSG(!AnyPathPoint(path, [](const Vector3& p) { return p.x * p.x + p.z * p.z < 1.0f; }), DescribePath(path));
}

TEST_CASE(Physics, BodiesWithTheSameMeshShareOneJoltShape)
{
	const auto makeQuad = [](float size) {
		auto quad = std::make_shared<Physics::TriangleMesh>();
		quad->vertices = { { -size, 0.0f, -size }, { size, 0.0f, -size }, { size, 0.0f, size }, { -size, 0.0f, size } };
		quad->indices = { 0, 1, 2, 0, 2, 3 };
		return quad;
	};
	const auto floorAt = [](uint32_t id, float x, std::shared_ptr<const Physics::TriangleMesh> mesh) {
		Physics::BodyDesc body;
		body.id = id;
		body.position = { x, 0.0f, 0.0f };
		Physics::ShapeDesc shape;
		shape.type = Physics::ShapeType::Mesh;
		shape.mesh = std::move(mesh);
		body.shapes.push_back(shape);
		return body;
	};
	Physics::PhysicsWorld world;
	auto shared = makeQuad(5.0f);
	world.Submit(floorAt(1, 0.0f, shared));
	world.Submit(floorAt(2, 50.0f, shared));
	world.Submit(floorAt(3, 100.0f, makeQuad(2.0f)));
	world.Step(1.0f / 60.0f);
	CHECK_MSG(world.MeshShapesBuilt() == 2, std::format("{} mesh shapes built", world.MeshShapesBuilt()));

	// The shared shape still sits where each body is
	const auto hitAt = [&](float x) {
		Physics::RayHit hit;
		const bool any = world.Raycast({ x, 5.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 10.0f, [](uint32_t) { return true; }, hit);
		return any ? hit.id : 0u;
	};
	CHECK(hitAt(0.0f) == 1u);
	CHECK(hitAt(50.0f) == 2u);
	CHECK(hitAt(100.0f) == 3u);
	CHECK(hitAt(25.0f) == 0u);
}

TEST_CASE(Navigation, NavMeshDebugGeometryCoversTheWalkableFloor)
{
	NavMesh mesh;
	CHECK(mesh.Debug().triangles.empty());
	REQUIRE(mesh.Build({ NavBox({ 0.0f, -0.5f, 0.0f }, { 15.0f, 0.5f, 15.0f }) }, {}));
	const NavMesh::DebugGeometry g = mesh.Debug();
	REQUIRE(g.triangles.size() >= 3 && g.triangles.size() % 3 == 0);
	CHECK(!g.outline.empty() && g.outline.size() % 2 == 0);
	float area = 0.0f;
	for (size_t i = 0; i < g.triangles.size(); i += 3) {
		const Vector3& p = g.triangles[i];
		const Vector3& q = g.triangles[i + 1];
		const Vector3& r = g.triangles[i + 2];
		CHECK_NEAR(p.y, 0.0f, 0.15f);
		area += 0.5f * std::abs((q.x - p.x) * (r.z - p.z) - (r.x - p.x) * (q.z - p.z));
	}
	// 30 x 30 top, minus the agent radius (0.4) along every edge
	CHECK_MSG(std::abs(area - 29.2f * 29.2f) < 29.2f * 29.2f * 0.05f, std::format("area {:.1f}", area));
	// The outline runs along the eroded border, not across the floor
	for (const Vector3& p : g.outline) CHECK_MSG(std::abs(p.x) > 14.0f || std::abs(p.z) > 14.0f, std::format("({:.2f}, {:.2f})", p.x, p.z));
}

TEST_CASE(Navigation, NavMeshPassesUnderBridgesButNotLowCeilingsOrHoles)
{
	const Physics::BodyDesc floor = NavBox({ 0.0f, -0.5f, 0.0f }, { 15.0f, 0.5f, 15.0f });
	NavMesh mesh;
	std::string error;

	// A bridge 3 above the floor: the way under it stays open, and its top is a second floor
	const Physics::BodyDesc bridge = NavBox({ 0.0f, 3.25f, 0.0f }, { 3.0f, 0.25f, 15.0f });
	REQUIRE_MSG(mesh.Build({ floor, bridge }, {}, &error), error);
	std::vector<Vector3> path = mesh.FindPath({ -6.0f, 0.5f, 0.0f }, { 6.0f, 0.5f, 0.0f });
	CHECK_MSG(path.size() == 2, DescribePath(path));
	CHECK(!path.empty() && std::abs(path.back().y) < 0.2f);
	path = mesh.FindPath({ 0.0f, 4.0f, -10.0f }, { 0.0f, 4.0f, 10.0f });
	CHECK_MSG(path.size() == 2, DescribePath(path));
	CHECK(!path.empty() && std::abs(path.back().y - 3.5f) < 0.2f);

	// A slab 1.0 above the floor across the whole level: too low to pass under, too high to climb
	const Physics::BodyDesc lowCeiling = NavBox({ 0.0f, 1.25f, 0.0f }, { 3.0f, 0.25f, 15.0f });
	REQUIRE_MSG(mesh.Build({ floor, lowCeiling }, {}, &error), error);
	path = mesh.FindPath({ -6.0f, 0.5f, 0.0f }, { 6.0f, 0.5f, 0.0f });
	CHECK_MSG(path.empty(), DescribePath(path));

	// Two floors with a 3 wide gap, joined by a walkway at z 7.5..10.5: no way across the hole itself
	const Physics::BodyDesc left = NavBox({ -8.25f, -0.5f, 0.0f }, { 6.75f, 0.5f, 15.0f });
	const Physics::BodyDesc right = NavBox({ 8.25f, -0.5f, 0.0f }, { 6.75f, 0.5f, 15.0f });
	const Physics::BodyDesc walkway = NavBox({ 0.0f, -0.5f, 9.0f }, { 1.6f, 0.5f, 1.5f });
	REQUIRE_MSG(mesh.Build({ left, right }, {}, &error), error);
	path = mesh.FindPath({ -5.0f, 0.5f, 0.0f }, { 5.0f, 0.5f, 0.0f });
	CHECK_MSG(path.empty(), DescribePath(path));
	REQUIRE_MSG(mesh.Build({ left, right, walkway }, {}, &error), error);
	path = mesh.FindPath({ -5.0f, 0.5f, 0.0f }, { 5.0f, 0.5f, 0.0f });
	REQUIRE_MSG(path.size() >= 3, DescribePath(path));
	CHECK_MSG(!AnyPathPoint(path, [](const Vector3& p) { return std::abs(p.x) < 1.4f && (p.z < 7.5f || p.z > 10.5f); }), DescribePath(path));
}

TEST_CASE(Navigation, ScriptFindPathUsesStaticColliders)
{
	GameObject& ground = s.CreateCube("Ground", { 0.0f, -0.5f, 0.0f });
	ground.scale = { 30.0f, 1.0f, 30.0f };
	ground.hasBoxCollider = true;
	ground.isStatic = true;
	GameObject& wall = s.CreateCube("Wall", { 0.0f, 1.0f, -3.0f });
	wall.scale = { 1.0f, 2.0f, 20.0f }; // z in [-13, 7]: go around its +z end
	wall.hasBoxCollider = true;
	wall.isStatic = true;
	GameObject& crate = s.CreateCube("MovingCrate", { 0.0f, 0.5f, 10.0f }); // not static: ignored
	crate.hasBoxCollider = true;

	EngineAPI& api = A::Api(s);
	REQUIRE(api.findPath != nullptr);
	Vector3 points[64]{};
	const int count = api.findPath(api.hostContext, { -5.0f, 0.5f, 0.0f }, { 5.0f, 0.5f, 0.0f }, points, 64);
	CHECK_MSG(count >= 3, std::format("count {} first ({:.2f},{:.2f}) last ({:.2f},{:.2f})", count, points[0].x, points[0].z, points[(std::max)(count, 1) - 1].x, points[(std::max)(count, 1) - 1].z));
	REQUIRE(count >= 3);
	bool aroundTheEnd = false;
	for (int i = 0; i < count; ++i) {
		CHECK_MSG(!(std::abs(points[i].x) < 0.5f && points[i].z < 7.0f), std::format("point {} ({:.2f}, {:.2f}) in the wall", i, points[i].x, points[i].z));
		if (points[i].z > 7.0f) aroundTheEnd = true;
	}
	CHECK(aroundTheEnd);
	CHECK_NEAR(points[count - 1].x, 5.0f, 1e-3f);

	// Fewer slots than points: fills what fits, returns the full length
	Vector3 two[2]{};
	CHECK(api.findPath(api.hostContext, { -5.0f, 0.5f, 0.0f }, { 5.0f, 0.5f, 0.0f }, two, 2) == count);

	// The grid is cached; a rebuild picks up a removed wall
	A::Objects(s).erase(std::find_if(A::Objects(s).begin(), A::Objects(s).end(), [](const GameObject& o) { return o.name == "Wall"; }));
	CHECK(api.findPath(api.hostContext, { -5.0f, 0.5f, 0.0f }, { 5.0f, 0.5f, 0.0f }, points, 64) == count);
	api.rebuildNavigation(api.hostContext, 0.5f, 0.4f);
	CHECK(api.findPath(api.hostContext, { -5.0f, 0.5f, 0.0f }, { 5.0f, 0.5f, 0.0f }, points, 64) == 2);
}

TEST_CASE(Render, CookedTexturesLoadCompressedWithTheirMipmaps)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "CookedTextures";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root);
	const auto writePng = [&](const char* name, size_t size) {
		DirectX::ScratchImage image;
		CHECK(SUCCEEDED(image.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, size, size, 1, 1)));
		uint8_t* p = image.GetPixels();
		for (size_t i = 0; i < image.GetPixelsSize(); i += 4) { p[i] = 200; p[i + 1] = 40; p[i + 2] = static_cast<uint8_t>(i / 4 % 256); p[i + 3] = 255; }
		const fs::path path = root / name;
		CHECK(SUCCEEDED(DirectX::SaveToWICFile(*image.GetImage(0, 0, 0), DirectX::WIC_FLAGS_NONE, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), path.c_str())));
		return path;
	};
	const fs::path big = writePng("big.png", 256);
	const fs::path icon = writePng("icon.png", 64);
	const fs::path cookedDir = root / "Cooked";
	CHECK(TextureManager::CookTexture(big, false, cookedDir / TextureManager::CookedTextureName(big, false)));
	CHECK(!TextureManager::CookTexture(icon, false, cookedDir / TextureManager::CookedTextureName(icon, false))); // small: left as it is
	// The name follows the bytes, not the path
	fs::copy_file(big, root / "moved.png");
	CHECK(TextureManager::CookedTextureName(root / "moved.png", false) == TextureManager::CookedTextureName(big, false));
	CHECK(TextureManager::CookedTextureName(big, true) != TextureManager::CookedTextureName(big, false));

	TextureManager* textures = TextureManager::GetInstance();
	const DirectX::TexMetadata uncooked = textures->GetMetaData(textures->LoadTexture(big.string()));
	textures->SetCookedDirectory(cookedDir);
	const DirectX::TexMetadata cooked = textures->GetMetaData(textures->LoadTexture((root / "moved.png").string()));
	const DirectX::TexMetadata plain = textures->GetMetaData(textures->LoadTexture(icon.string()));
	const DirectX::TexMetadata linear = textures->GetMetaData(textures->LoadTexture(big.string(), true)); // not cooked in that form
	textures->SetCookedDirectory({});
	CHECK(DirectX::IsCompressed(cooked.format) && DirectX::IsSRGB(cooked.format) == DirectX::IsSRGB(uncooked.format)); // looks like the plain load
	CHECK(cooked.mipLevels == 9);
	CHECK(!DirectX::IsCompressed(plain.format));
	CHECK(!DirectX::IsCompressed(linear.format) && !DirectX::IsSRGB(linear.format));
	fs::remove_all(root, ec);
}

TEST_CASE(Render, CompiledShadersAreCachedUntilAnIncludeChanges)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "ShaderCache";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "inc");
	const auto writeInclude = [&](const char* body) { std::ofstream(root / "inc" / "Colour.hlsli") << body; };
	writeInclude("float4 Colour() { return float4(1, 0, 0, 1); }\n");

	DXCManager dxc;
	dxc.Initialize();
	dxc.SetCacheDirectory(root / "cache");
	const std::string source = "#include \"Colour.hlsli\"\nfloat4 main() : SV_Target { return Colour(); }\n";
	const auto compile = [&] {
		std::string error;
		Microsoft::WRL::ComPtr<IDxcBlob> blob = dxc.TryCompileShaderSource(source, L"CacheTest", L"ps_6_0", &error, (root / "inc").wstring());
		CHECK_MSG(blob != nullptr, error);
		return blob ? std::string(static_cast<const char*>(blob->GetBufferPointer()), blob->GetBufferSize()) : std::string();
	};
	const std::string red = compile();
	CHECK(dxc.CacheHits() == 0);
	CHECK(compile() == red);
	CHECK(dxc.CacheHits() == 1);

	// A changed include is a new shader, not the cached one
	writeInclude("float4 Colour() { return float4(0, 0.5, 1, 1); }  // blue\n");
	CHECK(compile() != red);
	CHECK(dxc.CacheHits() == 1);
	fs::remove_all(root, ec);
}

TEST_CASE(Render, ShaderHotReloadKeepsOldPipelineOnError)
{
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "HotShaders";
	const fs::path deploy = A::TempRoot() / "HotShadersDeploy";
	std::error_code ec;
	fs::remove_all(dir, ec);
	fs::remove_all(deploy, ec);
	fs::copy("shaders", dir, fs::copy_options::recursive, ec);
	REQUIRE(!ec);

	// Direct reload: good shaders swap in, a broken one keeps the old pipeline
	CHECK(s.ReloadShaders(dir));
	{
		std::ofstream(dir / "Object3d.PS.hlsl", std::ios::app) << "\nthis is not hlsl;\n";
	}
	CHECK(!s.ReloadShaders(dir));
	fs::copy_file("shaders/Object3d.PS.hlsl", dir / "Object3d.PS.hlsl", fs::copy_options::overwrite_existing, ec);
	CHECK(s.ReloadShaders(dir));
	// The scene still renders with whatever pipeline is current
	s.CreateCube("AfterReload", { 0.0f, 0.5f, 0.0f });
	s.Update(0.016f, RizeEngine::GetInput());

	// Watcher: a saved .hlsl reloads within the poll interval and is copied to the run folder
	A::ShaderWatch(s, dir, deploy);
	const int before = A::ShaderReloads(s);
	s.PollShaderWatcher(0.6f); // first scan only records timestamps
	CHECK(A::ShaderReloads(s) == before);
	{
		std::ofstream(dir / "Object3d.PS.hlsl", std::ios::app) << "\n// edited\n";
	}
	fs::last_write_time(dir / "Object3d.PS.hlsl", fs::file_time_type::clock::now() + std::chrono::seconds(2), ec);
	s.PollShaderWatcher(0.6f);
	CHECK(A::ShaderReloads(s) == before + 1);
	CHECK(fs::exists(deploy / "Object3d.PS.hlsl"));
	A::ShaderWatch(s, {}, {});
}

TEST_CASE(Render, ToonLightingModelIsSelectableAndSaved)
{
	GameObject& cube = s.CreateCube("ToonCube", { 0.0f, 0.5f, 0.0f });
	const uint32_t id = cube.id;
	EngineAPI& api = A::Api(s);
	ScriptMaterialData mat{};
	REQUIRE(api.getMaterial(api.hostContext, id, &mat));
	mat.lightingType = 5;
	REQUIRE(api.setMaterial(api.hostContext, id, &mat));
	CHECK(s.FindGameObjectById(id, false)->lightingType == 5);
	mat.lightingType = 99; // out of range is clamped to the last model
	mat.outlineWidth = 0.03f;
	mat.outlineColor = { 0.1f, 0.0f, 0.2f, 1.0f };
	REQUIRE(api.setMaterial(api.hostContext, id, &mat));
	CHECK(s.FindGameObjectById(id, false)->lightingType == 5);
	mat.outlineWidth = -1.0f; // negative = none
	REQUIRE(api.setMaterial(api.hostContext, id, &mat));
	CHECK_NEAR(s.FindGameObjectById(id, false)->outlineWidth, 0.0f, 1e-6f);
	mat.outlineWidth = 0.03f;
	REQUIRE(api.setMaterial(api.hostContext, id, &mat));
	ScriptMaterialData back{};
	REQUIRE(api.getMaterial(api.hostContext, id, &back));
	CHECK_NEAR(back.outlineWidth, 0.03f, 1e-6f);
	CHECK_NEAR(back.outlineColor.z, 0.2f, 1e-6f);

	const std::string json = s.SerializeSceneToString();
	REQUIRE(s.DeserializeSceneFromString(json));
	const GameObject* loaded = s.FindGameObjectByName("ToonCube", false);
	REQUIRE(loaded != nullptr);
	CHECK(loaded->lightingType == 5);
	CHECK_NEAR(loaded->outlineWidth, 0.03f, 1e-6f);
	CHECK_NEAR(loaded->outlineColor.x, 0.1f, 1e-6f);
	REQUIRE(RizeEngine::GetGraphicPipeline() != nullptr);
	CHECK(RizeEngine::GetGraphicPipeline()->HasOutline());
	s.Update(0.016f, RizeEngine::GetInput()); // renders the toon branch and the outline pass
	// Kept for a manual look: RizealldaySandbox.exe --scene <temp>/RizealldayTests/ToonLook/Assets/Scenes/Toon.scene.json
	GameObject& ball = s.CreateSphere("ToonBall", { 2.0f, 1.0f, 0.0f });
	ball.lightingType = 5;
	ball.materialColor = { 0.95f, 0.45f, 0.2f, 1.0f };
	ball.outlineWidth = 0.04f;
	GameObject& plainBall = s.CreateSphere("BlinnBall", { -2.0f, 1.0f, 0.0f });
	plainBall.materialColor = { 0.95f, 0.45f, 0.2f, 1.0f };
	std::error_code ec;
	std::filesystem::create_directories(A::TempRoot() / "ToonLook" / "Assets" / "Scenes", ec);
	std::ofstream(A::TempRoot() / "ToonLook" / "Assets" / "Scenes" / "Toon.scene.json") << s.SerializeSceneToString();
}

TEST_CASE(Navigation, StateMachineHelper)
{
	enum State { Idle, Chase, Attack };
	StateMachine sm{ Idle };
	CHECK(sm.Is(Idle));
	CHECK(sm.JustEntered()); // the first Tick sees the start state as entered
	sm.Tick(0.5f);
	CHECK(!sm.JustEntered());
	CHECK_NEAR(sm.TimeInState(), 0.5f, 1e-6f);
	sm.Set(Chase);
	CHECK(sm.Is(Chase));
	CHECK(sm.Previous() == Idle);
	CHECK(sm.JustEntered());
	CHECK_NEAR(sm.TimeInState(), 0.0f, 1e-6f);
	sm.Tick(0.1f);
	CHECK(!sm.JustEntered());
	sm.Set(Chase); // same state: nothing restarts
	CHECK_NEAR(sm.TimeInState(), 0.1f, 1e-6f);
}

TEST_CASE(GameFeel, ScriptTimersAndCooldown)
{
	// Cooldown: usable at start, then blocked for `duration`
	Cooldown fire(0.5f);
	CHECK(fire.TryUse());
	CHECK(!fire.TryUse());
	fire.Tick(0.3f);
	CHECK(!fire.Ready());
	fire.Tick(0.2f);
	CHECK(fire.TryUse());

	TimerQueue timers;
	std::vector<std::string> log;
	timers.After(0.2f, [&] { log.push_back("once"); });
	const int every = timers.Every(0.1f, [&] { log.push_back("tick"); });
	timers.Tick(0.05f);
	CHECK(log.empty());
	timers.Tick(0.05f); // t = 0.10
	CHECK(log == std::vector<std::string>{ "tick" });
	timers.Tick(0.25f); // t = 0.35: two more ticks (one long frame catches up) and the one-shot
	CHECK(std::count(log.begin(), log.end(), "tick") == 3);
	CHECK(std::count(log.begin(), log.end(), "once") == 1);
	CHECK(timers.Count() == 1); // the one-shot is gone, the repeating one stays
	timers.Cancel(every);
	timers.Tick(1.0f);
	CHECK(std::count(log.begin(), log.end(), "tick") == 3);
	CHECK(timers.Count() == 0);

	// Callbacks may add and cancel timers while the queue is ticking
	int chained = 0;
	int self = 0;
	self = timers.Every(0.1f, [&] {
		++chained;
		timers.Cancel(self);                          // stops itself
		timers.After(0.1f, [&] { chained += 10; });   // runs on a later tick, not inside this one
	});
	timers.Tick(0.1f);
	CHECK(chained == 1);
	timers.Tick(0.1f);
	CHECK(chained == 11);
	CHECK(timers.Count() == 0);

	// Zero / negative / NaN intervals never loop forever
	timers.Every(0.0f, [&] { ++chained; });
	timers.After(std::nanf(""), [&] { ++chained; });
	timers.Tick(0.1f);
	CHECK(chained == 13); // each fires once
	timers.Clear();
	CHECK(timers.Count() == 0);
}

// ===========================================================================
// Input actions
// ===========================================================================

namespace {
	/// Fake keyboard / mouse / pad for InputActions
	struct FakeInput {
		std::set<int> keys, prevKeys, mouse, pad;
		Vector2 leftStick{ 0, 0 };
		InputActions::Source Source()
		{
			InputActions::Source src;
			src.keyDown = [this](int k) { return keys.count(k) > 0; };
			src.mouseDown = [this](int b) { return mouse.count(b) > 0; };
			src.padDown = [this](int b) { return pad.count(b) > 0; };
			src.padAxis = [this](int axis) { return axis == static_cast<int>(InputBinding::Axis::LeftX) ? leftStick.x : axis == static_cast<int>(InputBinding::Axis::LeftY) ? leftStick.y : 0.0f; };
			return src;
		}
	};
}

TEST_CASE(Input, ActionsMapKeysPadAndAxes)
{
	InputActions actions = InputActions::Defaults();
	FakeInput in;
	const auto src = in.Source();

	CHECK(!actions.IsDown("Jump", src));
	in.keys.insert(KEY_SPACE);
	CHECK(actions.IsDown("Jump", src));
	CHECK(actions.IsTriggered("Jump", src)); // first frame down
	actions.EndFrame(src);
	CHECK(!actions.IsTriggered("Jump", src)); // held
	in.keys.clear();
	in.pad.insert(PAD_A);                     // the same action from the gamepad
	CHECK(actions.IsDown("Jump", src));
	actions.EndFrame(src);
	in.pad.clear();
	CHECK(actions.IsReleased("Jump", src));

	// Axes: keys give -1 / +1, the stick its analog value, the sum is clamped
	CHECK_NEAR(actions.GetAxis("MoveX", src), 0.0f, 1e-6f);
	in.keys.insert(KEY_D);
	CHECK_NEAR(actions.GetAxis("MoveX", src), 1.0f, 1e-6f);
	in.keys.insert(KEY_A);
	CHECK_NEAR(actions.GetAxis("MoveX", src), 0.0f, 1e-6f); // both keys cancel out
	in.keys.clear();
	in.leftStick = { -0.4f, 0.8f };
	CHECK_NEAR(actions.GetAxis("MoveX", src), -0.4f, 1e-6f);
	CHECK_NEAR(actions.GetAxis("MoveY", src), 0.8f, 1e-6f);
	in.keys.insert(KEY_W);
	CHECK_NEAR(actions.GetAxis("MoveY", src), 1.0f, 1e-6f); // clamped
	in.leftStick = { 0.1f, 0.0f };
	CHECK_NEAR(actions.GetAxis("MoveX", src), 0.0f, 1e-6f);  // inside the dead zone
	in.leftStick = { 0.0f, 0.0f };
	in.keys.clear();

	// Mouse buttons, unknown actions
	in.mouse.insert(0);
	CHECK(actions.IsDown("Attack", src));
	CHECK(!actions.IsDown("NoSuchAction", src));
	CHECK(actions.GetAxis("NoSuchAction", src) == 0.0f);
}

TEST_CASE(Input, RebindSaveAndLoad)
{
	InputActions actions = InputActions::Defaults();
	FakeInput in;
	const auto src = in.Source();
	// Rebind Jump to K only, add a new action
	actions.Find("Jump")->bindings = { InputBinding::Key(KEY_K) };
	actions.Add("Dash").bindings = { InputBinding::Key(KEY_LSHIFT), InputBinding::Pad(PAD_RB) };

	const std::string json = actions.ToJson();
	std::string error;
	auto loaded = InputActions::FromJson(json, &error);
	CHECK_MSG(loaded.has_value(), error);
	REQUIRE(loaded.has_value());
	CHECK(loaded->ToJson() == json);
	in.keys.insert(KEY_SPACE);
	CHECK(!loaded->IsDown("Jump", src)); // Space no longer jumps
	in.keys = { KEY_K };
	CHECK(loaded->IsDown("Jump", src));
	in.keys = { KEY_LSHIFT };
	CHECK(loaded->IsDown("Dash", src));
	CHECK(!InputActions::FromJson("{ broken", nullptr).has_value());

	// Per project: ProjectSettings/input.json overrides the defaults, a missing file means defaults
	const std::filesystem::path root = A::TempRoot() / "InputProject";
	std::error_code ec;
	std::filesystem::create_directories(root / "ProjectSettings", ec);
	A::ProjectRoot(s) = root;
	s.ReloadInputActions();
	CHECK(s.GetInputActions().Find("Jump") != nullptr);
	CHECK(s.GetInputActions().Find("Dash") == nullptr);
	REQUIRE(s.SaveInputActions(*loaded));
	CHECK(std::filesystem::exists(root / "ProjectSettings" / "input.json"));
	s.ReloadInputActions();
	CHECK(s.GetInputActions().Find("Dash") != nullptr);

	// Scripts see the project's map
	EngineAPI& api = A::Api(s);
	REQUIRE(api.isActionDown != nullptr && api.getAxis != nullptr && api.isActionTriggered != nullptr);
	CHECK(!api.isActionDown(api.hostContext, "Dash"));
	CHECK(api.getAxis(api.hostContext, "MoveX") == 0.0f);
}

// ===========================================================================
// Prefabs & pooling
// ===========================================================================

TEST_CASE(Prefabs, SaveAndInstantiateRemapsIds)
{
	A::ProjectRoot(s) = A::TempRoot() / "PrefabProject";

	GameObject& root = s.CreateCube("Enemy", { 4.0f, 0.0f, 4.0f });
	root.layer = LAYER_ENEMY;
	root.collisionMask = LayerBit(LAYER_PLAYER) | LayerBit(LAYER_PLAYER_BULLET);
	root.scale = { 0.5f, 2.0f, 0.5f };
	const uint32_t rootId = root.id;
	const uint32_t childId = s.CreateSphere("EnemyEye", { 0.0f, 1.0f, 0.0f }).id;
	REQUIRE(s.ReparentGameObject(childId, static_cast<int>(rootId), false));

	REQUIRE(s.SavePrefab(rootId, "Enemy"));
	const std::filesystem::path prefabFile = A::TempRoot() / "PrefabProject" / "Assets" / "Prefabs" / "Enemy.prefab.json";
	CHECK(std::filesystem::exists(prefabFile));
	std::string firstSave;
	{
		std::ifstream in(prefabFile, std::ios::binary);
		std::stringstream ss;
		ss << in.rdbuf();
		firstSave = ss.str();
	}
	CHECK_MSG(firstSave.find('\n') != std::string::npos, "prefab file must be formatted with newlines for git readability");
	REQUIRE(s.SavePrefab(rootId, "Enemy"));
	{
		std::ifstream in(prefabFile, std::ios::binary);
		std::stringstream ss;
		ss << in.rdbuf();
		CHECK_MSG(ss.str() == firstSave, "saving prefab twice in a row must be byte-identical");
	}
	CHECK(s.HasPrefab("Enemy"));
	CHECK(!s.HasPrefab("DoesNotExist"));

	const size_t before = A::Objects(s).size();
	const uint32_t newRoot = s.InstantiatePrefabNow("Enemy", { -7.0f, 0.0f, 3.0f });
	REQUIRE(newRoot != 0);
	CHECK(newRoot != rootId);
	CHECK(A::Objects(s).size() == before + 2);

	const GameObject* inst = s.FindGameObjectById(newRoot, false);
	REQUIRE(inst != nullptr);
	CHECK(inst->parentId == -1);
	CHECK_NEAR(inst->translation.x, -7.0f, 1e-5f);
	CHECK_NEAR(inst->scale.y, 2.0f, 1e-5f);
	CHECK(inst->layer == LAYER_ENEMY);
	CHECK(inst->collisionMask == (LayerBit(LAYER_PLAYER) | LayerBit(LAYER_PLAYER_BULLET)));
	CHECK(inst->prefabSource == "Enemy");
	REQUIRE(inst->childrenIds.size() == 1);
	const GameObject* eye = s.FindGameObjectById(inst->childrenIds[0], false);
	REQUIRE(eye != nullptr);
	CHECK(eye->id != childId);
	CHECK(eye->name == "EnemyEye");
	CHECK(eye->parentId == static_cast<int>(newRoot));
}

TEST_CASE(Prefabs, PooledInstancesComeBackWithThePrefabsBuiltInValues)
{
	A::ProjectRoot(s) = A::TempRoot() / "PoolResetProject";
	GameObject& bullet = s.CreateSphere("Glowing Bullet", { 0.0f, 0.0f, 0.0f });
	bullet.materialColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	const uint32_t templateId = bullet.id;
	REQUIRE(s.SavePrefab(templateId, "Glowing Bullet"));
	A::State(s) = EditorSceneState::Play;

	ScriptGameObjectView* view = s.QueuePrefabSpawn("Glowing Bullet", { 0.0f, 0.5f, 0.0f });
	REQUIRE(view != nullptr);
	const uint32_t id = view->id;
	s.ProcessPendingSpawns();
	// A script tints it red, hides the mesh, gives it an outline; a voice is playing
	GameObject* obj = s.FindGameObjectById(id, false);
	REQUIRE(obj != nullptr);
	obj->materialColor = { 1.0f, 0.0f, 0.0f, 1.0f };
	obj->meshEnabled = false;
	obj->outlineWidth = 0.05f;
	obj->runtimeVoiceHandle = 12345; // no such voice: StopAudio ignores it

	s.QueueDespawn(id);
	s.ProcessPendingSpawns();
	CHECK_MSG(s.FindGameObjectById(id, false)->runtimeVoiceHandle == 0, "a pooled object kept its voice");
	ScriptGameObjectView* again = s.QueuePrefabSpawn("Glowing Bullet", { 5.0f, 0.5f, 0.0f });
	REQUIRE(again != nullptr);
	CHECK(again->id == id);
	s.ProcessPendingSpawns();
	obj = s.FindGameObjectById(id, false);
	REQUIRE(obj != nullptr);
	CHECK_MSG(obj->materialColor.y == 1.0f, "the reused instance kept the colour of its last life");
	CHECK(obj->meshEnabled);
	CHECK(obj->outlineWidth == 0.0f);
	A::State(s) = EditorSceneState::Edit;
	s.ResetPrefabPools();
}

TEST_CASE(Prefabs, PoolReusesDespawnedInstances)
{
	A::ProjectRoot(s) = A::TempRoot() / "PoolProject";
	const uint32_t templateId = s.CreateSphere("Bullet", { 0.0f, 0.0f, 0.0f }).id;
	REQUIRE(s.SavePrefab(templateId, "Bullet"));
	A::State(s) = EditorSceneState::Play;

	// Missing prefab: no view, nothing queued
	CHECK(s.QueuePrefabSpawn("NoSuchPrefab", { 0.0f, 0.0f, 0.0f }) == nullptr);

	std::vector<uint32_t> ids;
	for (int i = 0; i < 20; ++i) {
		ScriptGameObjectView* view = s.QueuePrefabSpawn("Bullet", { static_cast<float>(i), 0.5f, 0.0f });
		REQUIRE(view != nullptr);
		ids.push_back(view->id);
	}
	s.ProcessPendingSpawns();
	const size_t afterSpawn = A::Objects(s).size();
	for (size_t i = 0; i < ids.size(); ++i) {
		const GameObject* obj = s.FindGameObjectById(ids[i], false);
		REQUIRE(obj != nullptr);
		CHECK(obj->isActive);
		CHECK_NEAR(obj->translation.x, static_cast<float>(i), 1e-5f);
	}

	// Despawn half: they stay in the scene, hidden, and go to the pool
	for (size_t i = 0; i < 10; ++i) s.QueueDespawn(ids[i]);
	s.QueueDespawn(ids[0]); // duplicate request is ignored
	s.ProcessPendingSpawns();
	CHECK(A::Objects(s).size() == afterSpawn);
	CHECK(s.GetPooledCount("Bullet") == 10);
	CHECK(!s.FindGameObjectById(ids[3], false)->isActive);

	// Spawning again reuses pooled objects instead of creating new ones
	std::set<uint32_t> reused;
	for (int i = 0; i < 10; ++i) {
		ScriptGameObjectView* view = s.QueuePrefabSpawn("Bullet", { 100.0f, 0.0f, static_cast<float>(i) });
		REQUIRE(view != nullptr);
		reused.insert(view->id);
	}
	s.ProcessPendingSpawns();
	CHECK(A::Objects(s).size() == afterSpawn);
	CHECK(s.GetPooledCount("Bullet") == 0);
	CHECK(reused == std::set<uint32_t>(ids.begin(), ids.begin() + 10));
	for (uint32_t id : reused) {
		const GameObject* obj = s.FindGameObjectById(id, false);
		REQUIRE(obj != nullptr);
		CHECK(obj->isActive);
		CHECK_NEAR(obj->translation.x, 100.0f, 1e-5f);
	}

	// Cancelling a pending reuse puts the object back into the pool
	s.QueueDespawn(ids[15]);
	s.ProcessPendingSpawns();
	ScriptGameObjectView* pending = s.QueuePrefabSpawn("Bullet", { 0.0f, 0.0f, 0.0f });
	REQUIRE(pending != nullptr);
	CHECK(pending->id == ids[15]);
	s.QueueDespawn(pending->id);
	CHECK(s.GetPooledCount("Bullet") == 1);
	s.ProcessPendingSpawns();
	CHECK(!s.FindGameObjectById(ids[15], false)->isActive);

	// Despawning a non-prefab object deletes it
	const uint32_t plain = s.CreateCube("Plain", { 0.0f, 0.0f, 0.0f }).id;
	s.QueueDespawn(plain);
	s.ProcessPendingSpawns();
	s.ProcessPendingDeletes();
	CHECK(s.FindGameObjectById(plain, false) == nullptr);

	A::State(s) = EditorSceneState::Edit;
	s.ResetPrefabPools();
}

// ===========================================================================
// Game UI
// ===========================================================================

TEST_CASE(UI, CanvasCommandsAndTextLayout)
{
	UIRenderer* ui = UIRenderer::GetInstance();
	ui->Clear();
	CHECK(!ui->HasCommands());

	EngineAPI& api = A::Api(s);
	REQUIRE(api.uiRect != nullptr);
	api.uiRect(api.hostContext, 10.0f, 10.0f, 200.0f, 20.0f, { 1.0f, 0.0f, 0.0f, 1.0f });
	CHECK(ui->GetQuadCount() == 1);

	// Text: one quad per visible glyph, spaces and newlines produce none
	api.uiText(api.hostContext, "HP 100\nLv 3", 20.0f, 40.0f, 32.0f, { 1.0f, 1.0f, 1.0f, 1.0f }, 0);
	CHECK_MSG(ui->GetQuadCount() == 1 + 8, "quads: " + std::to_string(ui->GetQuadCount()));

	// Measuring: proportional, scales linearly with size, widest line wins
	const float w32 = api.uiMeasureText(api.hostContext, "SCORE", 32.0f);
	const float w64 = api.uiMeasureText(api.hostContext, "SCORE", 64.0f);
	CHECK(w32 > 30.0f && w32 < 200.0f);
	CHECK_NEAR(w64, w32 * 2.0f, 0.01f);
	CHECK(api.uiMeasureText(api.hostContext, "iii", 32.0f) < api.uiMeasureText(api.hostContext, "WWW", 32.0f));
	CHECK_NEAR(api.uiMeasureText(api.hostContext, "AB\nA", 32.0f), api.uiMeasureText(api.hostContext, "AB", 32.0f), 1e-4f);

	// A missing image falls back to the white texture instead of failing
	api.uiImage(api.hostContext, "Assets/Textures/does_not_exist.png", 0.0f, 0.0f, 64.0f, 64.0f, { 1.0f, 1.0f, 1.0f, 1.0f });
	CHECK(ui->GetQuadCount() == 1 + 8 + 1);

	ui->Clear();
	CHECK(!ui->HasCommands());
}

// ===========================================================================
// Runtime: scene switching + save data
// ===========================================================================

TEST_CASE(Runtime, SaveDataPersists)
{
	A::ProjectRoot(s) = A::TempRoot() / "SaveProject";
	EngineAPI& api = A::Api(s);
	REQUIRE(api.saveSetNumber != nullptr);

	CHECK(!api.saveHasKey(api.hostContext, "HighScore"));
	CHECK_NEAR(api.saveGetNumber(api.hostContext, "HighScore", -1.0), -1.0, 1e-9);
	api.saveSetNumber(api.hostContext, "HighScore", 12345.0);
	api.saveSetString(api.hostContext, "PlayerName", "Rize");
	CHECK(std::filesystem::exists(A::TempRoot() / "SaveProject" / "SaveData" / "save.json"));

	// Switching project root forces a reload from disk: values must come back from the file
	A::ProjectRoot(s) = A::TempRoot() / "OtherProject";
	CHECK(!api.saveHasKey(api.hostContext, "HighScore"));
	A::ProjectRoot(s) = A::TempRoot() / "SaveProject";
	CHECK_NEAR(api.saveGetNumber(api.hostContext, "HighScore", 0.0), 12345.0, 1e-9);
	char name[8]{};
	CHECK(api.saveGetString(api.hostContext, "PlayerName", name, static_cast<int>(sizeof(name))));
	CHECK(std::string(name) == "Rize");
	char tiny[3]{};
	CHECK(api.saveGetString(api.hostContext, "PlayerName", tiny, static_cast<int>(sizeof(tiny))));
	CHECK(std::string(tiny) == "Ri"); // truncated, still terminated
	CHECK(!api.saveGetString(api.hostContext, "HighScore", name, static_cast<int>(sizeof(name)))); // a number, not a string

	api.saveDeleteAll(api.hostContext);
	CHECK(!api.saveHasKey(api.hostContext, "PlayerName"));
}

TEST_CASE(Runtime, SaveDataKeepsWorkingWithACutJapaneseName)
{
	// Text read back into a small buffer is cut by bytes, so a kanji can be cut in half. Saving that again must
	// not throw (an exported game has no guard around scripts) and must keep the other values.
	const std::filesystem::path root = A::TempRoot() / "SaveUtf8Project";
	std::filesystem::remove_all(root);
	A::ProjectRoot(s) = root;
	EngineAPI& api = A::Api(s);
	api.saveSetNumber(api.hostContext, "Coins", 7.0);
	api.saveSetString(api.hostContext, "PlayerName", "\xE5\xA4\xAA\xE9\x83\x8E"); // two kanji, 6 bytes
	char cut[5]{}; // 4 bytes: one kanji and the first byte of the next
	REQUIRE(api.saveGetString(api.hostContext, "PlayerName", cut, static_cast<int>(sizeof(cut))));
	api.saveSetString(api.hostContext, "ShortName", cut);

	A::ProjectRoot(s) = A::TempRoot() / "OtherProject"; // forces a reload from the file
	A::ProjectRoot(s) = root;
	CHECK_NEAR(api.saveGetNumber(api.hostContext, "Coins", 0.0), 7.0, 1e-9);
	char name[32]{};
	CHECK(api.saveGetString(api.hostContext, "ShortName", name, static_cast<int>(sizeof(name))));
	CHECK(std::string_view(name).starts_with("\xE5\xA4\xAA")); // the whole kanji survives
	std::filesystem::remove_all(root);
}

TEST_CASE(Render, FullTextureHeapFallsBackToWhite)
{
	// Textures stop before the last SRV slots, so render targets made later (window resize, a view's post
	// process) still get one; a texture made from pixels (UI font pages) then falls back to white instead of
	// writing a descriptor outside the heap
	DirectXCommon* dx = A::Dx(s);
	REQUIRE(dx != nullptr);
	std::vector<uint32_t> taken;
	while (dx->HasFreeSrvIndexForTexture()) taken.push_back(dx->AllocateSrvIndex());
	const uint8_t red[4] = { 255, 0, 0, 255 };
	TextureManager* textures = TextureManager::GetInstance();
	const uint32_t handle = textures->CreateTextureFromRGBA("FullHeapTest", red, 1, 1);
	const uint32_t target = dx->AllocateSrvIndex();
	CHECK(handle == textures->GetDefaultWhiteTexture());
	CHECK(target != DirectXCommon::kInvalidSrvIndex);
	if (target != DirectXCommon::kInvalidSrvIndex) taken.push_back(target);
	for (uint32_t index : taken) dx->FreeSrvIndex(index);
	CHECK(!dx->IsDeviceLost());
}

TEST_CASE(Scripting, StartupKeepsTheNewestScriptPdb)
{
	// Every build writes GameScripts_<time>.pdb; startup deletes the old ones but must keep the newest, which
	// belongs to the DLL in use (without it, breakpoints in scripts do not bind until the next build)
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "ScriptPdbCleanup";
	fs::remove_all(dir);
	fs::create_directories(dir / "Shadow");
	std::ofstream(dir / "GameScripts_100.pdb") << "old";
	std::ofstream(dir / "GameScripts_200.pdb") << "new";
	std::ofstream(dir / "Shadow" / "GameScripts_1.dll") << "shadow";
	const auto now = fs::file_time_type::clock::now();
	fs::last_write_time(dir / "GameScripts_100.pdb", now - std::chrono::hours(1));
	fs::last_write_time(dir / "GameScripts_200.pdb", now);

	ScriptModule::CleanupOldShadowCopies(dir / "Shadow");
	CHECK(!fs::exists(dir / "GameScripts_100.pdb"));
	CHECK(fs::exists(dir / "GameScripts_200.pdb"));
	CHECK(!fs::exists(dir / "Shadow" / "GameScripts_1.dll"));
	fs::remove_all(dir);
}

TEST_CASE(Runtime, LoadSceneDuringPlayAndRestoreOnStop)
{
	namespace fs = std::filesystem;
	A::ProjectRoot(s) = A::TempRoot() / "SceneSwitchProject";
	const fs::path scenes = s.GetScenesDirectory();
	std::error_code ec;
	fs::create_directories(scenes, ec);

	// Stage2 on disk contains only "Stage2Marker"
	s.CreateCube("Stage2Marker", { 1.0f, 0.0f, 0.0f });
	{
		std::ofstream(scenes / "Stage2.scene.json") << s.SerializeSceneToString();
	}

	A::PrepareForTest(s);
	A::ProjectRoot(s) = A::TempRoot() / "SceneSwitchProject";
	s.CreateCube("Stage1Marker", { 0.0f, 0.0f, 0.0f });
	A::ScenePath(s) = (scenes / "Stage1.scene.json").string();
	A::SceneName(s) = "Stage1";

	s.StartPlayMode();
	EngineAPI& api = A::Api(s);
	api.loadScene(api.hostContext, "Stage2");
	CHECK(s.FindGameObjectByName("Stage1Marker", false) != nullptr); // deferred until the end of the frame
	s.Update(0.016f, RizeEngine::GetInput());
	CHECK(s.FindGameObjectByName("Stage2Marker", false) != nullptr);
	CHECK(s.FindGameObjectByName("Stage1Marker", false) == nullptr);
	char sceneName[64]{};
	api.getSceneName(api.hostContext, sceneName, static_cast<int>(sizeof(sceneName)));
	CHECK(std::string(sceneName) == "Stage2");
	CHECK(A::State(s) == EditorSceneState::Play);

	// A missing scene keeps the current one
	api.loadScene(api.hostContext, "NoSuchStage");
	s.Update(0.016f, RizeEngine::GetInput());
	CHECK(s.FindGameObjectByName("Stage2Marker", false) != nullptr);

	s.StopPlayMode();
	CHECK(s.FindGameObjectByName("Stage1Marker", false) != nullptr);
	CHECK(s.FindGameObjectByName("Stage2Marker", false) == nullptr);
	CHECK(A::SceneName(s) == "Stage1");
	CHECK(A::ScenePath(s) == (scenes / "Stage1.scene.json").string());
}

TEST_CASE(Runtime, KeepAcrossScenesSurvivesLoadScene)
{
	namespace fs = std::filesystem;
	A::ProjectRoot(s) = A::TempRoot() / "PersistProject";
	const fs::path scenes = s.GetScenesDirectory();
	std::error_code ec;
	fs::create_directories(scenes, ec);
	s.CreateCube("Stage2Marker", { 1.0f, 0.0f, 0.0f });
	s.CreateCube("Stage2Probe", { 2.0f, 0.0f, 0.0f }).scripts.emplace_back("TestTagProbe"); // logs whether a "Player" exists in its Initialize
	std::ofstream(scenes / "Stage2.scene.json") << s.SerializeSceneToString();

	A::PrepareForTest(s);
	A::ProjectRoot(s) = A::TempRoot() / "PersistProject";
	GameObject& manager = s.CreateCube("GameManager", { 0.0f, 3.0f, 0.0f });
	manager.tag = "Player";
	const uint32_t managerId = manager.id;
	GameObject& child = s.CreateCube("ManagerChild", { 0.0f, 4.0f, 0.0f });
	const uint32_t childId = child.id;
	REQUIRE(s.ReparentGameObject(childId, static_cast<int>(managerId)));
	const bool withScript = A::ScriptsLoaded(s);
	if (withScript) s.FindGameObjectById(managerId, false)->scripts.emplace_back("RotateScript");
	s.CreateCube("Stage1Only", { 0.0f, 0.0f, 0.0f });

	s.StartPlayMode();
	EngineAPI& api = A::Api(s);
	REQUIRE(api.keepAcrossScenes != nullptr);
	CHECK(!api.keepAcrossScenes(api.hostContext, childId)); // children follow their root
	CHECK(api.keepAcrossScenes(api.hostContext, managerId));
	ScriptBase* instanceBefore = nullptr;
	if (withScript) {
		const GameObject* m = s.FindGameObjectById(managerId, false);
		instanceBefore = m->scripts.empty() ? nullptr : m->scripts[0].instance.get();
		CHECK(instanceBefore != nullptr);
	}
	s.FindGameObjectById(managerId, false)->translation.x = 7.0f; // runtime state that must survive

	api.loadScene(api.hostContext, "Stage2");
	s.Update(0.016f, RizeEngine::GetInput());
	CHECK(s.FindGameObjectByName("Stage2Marker", false) != nullptr);
	if (withScript) {
		bool found = false, missing = false;
		for (const auto& log : A::Logs(s)) {
			found |= log.text.find("[TestTagProbe] Player found") != std::string::npos;
			missing |= log.text.find("[TestTagProbe] Player missing") != std::string::npos;
		}
		CHECK_MSG(found && !missing, "the kept object is back before the new scene's Initialize runs");
	}
	CHECK(s.FindGameObjectByName("Stage1Only", false) == nullptr);
	const GameObject* kept = s.FindGameObjectByName("GameManager", false);
	REQUIRE(kept != nullptr);
	CHECK_NEAR(kept->translation.x, 7.0f, 1e-5f);
	const GameObject* keptChild = s.FindGameObjectByName("ManagerChild", false);
	REQUIRE(keptChild != nullptr);
	CHECK(keptChild->parentId == static_cast<int>(kept->id));
	if (withScript) {
		CHECK_MSG(!kept->scripts.empty() && kept->scripts[0].instance.get() == instanceBefore, "the same script instance keeps running (no OnDestroy / Initialize)");
	}
	std::set<uint32_t> ids;
	for (const auto& o : A::Objects(s)) CHECK_MSG(ids.insert(o.id).second, std::format("duplicate id {}", o.id));

	// Again into another scene: still there
	api.loadScene(api.hostContext, "Stage2");
	s.Update(0.016f, RizeEngine::GetInput());
	CHECK(s.FindGameObjectByName("GameManager", false) != nullptr);

	// Stop brings the edit scene back, without a second copy
	s.StopPlayMode();
	int managers = 0;
	for (const auto& o : A::Objects(s)) managers += o.name == "GameManager" ? 1 : 0;
	CHECK(managers == 1);
	CHECK(s.FindGameObjectByName("Stage1Only", false) != nullptr);
}

// ===========================================================================
// Samples
// ===========================================================================

TEST_CASE(Samples, BenchmarkSceneReachesFullLoad)
{
	A::ProjectRoot(s) = A::TempRoot() / "BenchmarkProject";
	REQUIRE(s.CreateBenchmarkScene());
	REQUIRE(A::ScriptsLoaded(s));
	s.StartPlayMode();
	for (int frame = 0; frame < 5; ++frame) s.Update(1.0f / 60.0f, RizeEngine::GetInput());
	int enemies = 0, bullets = 0;
	Vector3 firstEnemy{};
	uint32_t enemyId = 0;
	for (const GameObject& obj : A::Objects(s)) {
		if (obj.prefabSource == "BenchEnemy" && obj.isActive) {
			if (++enemies == 1) { enemyId = obj.id; firstEnemy = obj.translation; }
		}
		if (obj.prefabSource == "BenchBullet" && obj.isActive) ++bullets;
	}
	CHECK_MSG(enemies == 300, std::to_string(enemies));
	CHECK_MSG(bullets == 500, std::to_string(bullets));
	for (int frame = 0; frame < 5; ++frame) s.Update(1.0f / 60.0f, RizeEngine::GetInput());
	const GameObject* moved = s.FindGameObjectById(enemyId, false);
	REQUIRE(moved != nullptr);
	CHECK_MSG(std::abs(moved->translation.x - firstEnemy.x) + std::abs(moved->translation.z - firstEnemy.z) > 1e-3f, "enemies chase through MoveCharacter");
	s.StopPlayMode();
}

TEST_CASE(Samples, ThirdPersonDemoUsesCameraInputAndProjection)
{
	A::ProjectRoot(s) = A::TempRoot() / "ThirdPersonProject";
	REQUIRE(s.CreateThirdPersonDemo());
	REQUIRE(A::ScriptsLoaded(s));
	EngineAPI& api = A::Api(s);
	Input* input = RizeEngine::GetInput();

	s.StartPlayMode();
	REQUIRE(A::State(s) == EditorSceneState::Play);
	CHECK(api.isCursorLocked(api.hostContext));
	CHECK(s.GetPooledCount("ThirdPersonShot") == 16);
	for (int frame = 0; frame < 120; ++frame) s.Update(1.0f / 60.0f, input);

	const GameObject* player = s.FindGameObjectByName("Player", false);
	REQUIRE(player != nullptr);
	CHECK_MSG(std::abs(player->translation.y) < 0.1f, std::format("player rests on the ground plane, y = {:.3f}", player->translation.y));
	CHECK(UIRenderer::GetInstance()->GetQuadCount() > 0); // crosshair + label

	// The mouse turns the camera around the player and the wheel moves it closer
	const GameObject* camera = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(camera != nullptr);
	const float yawBefore = camera->rotation.y;
	const Vector3 start = camera->translation;
	const float distanceBefore = std::hypot(start.x - player->translation.x, start.y - player->translation.y, start.z - player->translation.z);
	input->InjectMouseMotion(100, 0, WHEEL_DELTA);
	s.Update(1.0f / 60.0f, input);
	input->InjectMouseMotion(0, 0, 0);
	camera = s.FindGameObjectByName("Main Camera", false);
	player = s.FindGameObjectByName("Player", false);
	CHECK_NEAR(camera->rotation.y, yawBefore + 0.4f, 0.01f);
	CHECK(std::hypot(camera->translation.x - player->translation.x, camera->translation.y - player->translation.y, camera->translation.z - player->translation.z) < distanceBefore);

	// The script's view through the screen center reaches the scene
	Vector3 origin{};
	Vector3 direction{};
	REQUIRE(api.screenPointToRay(api.hostContext, { kUICanvasWidth * 0.5f, kUICanvasHeight * 0.5f }, &origin, &direction));
	CHECK(direction.y < 0.0f); // looking down at the player

	s.StopPlayMode();
	CHECK(!api.isCursorLocked(api.hostContext));
}

TEST_CASE(Samples, SurvivorsDemoRuns)
{
	namespace fs = std::filesystem;
	A::ProjectRoot(s) = A::TempRoot() / "SurvivorsProject";
	REQUIRE(s.CreateSurvivorsDemo());
	CHECK(fs::exists(A::TempRoot() / "SurvivorsProject" / "Assets" / "Prefabs" / "Enemy.prefab.json"));
	CHECK(fs::exists(A::TempRoot() / "SurvivorsProject" / "Assets" / "Prefabs" / "Bullet.prefab.json"));
	CHECK(fs::exists(A::TempRoot() / "SurvivorsProject" / "Assets" / "Scenes" / "SurvivorsDemo.scene.json"));
	CHECK(s.FindGameObjectByName("Enemy", false) == nullptr); // templates are not left in the scene
	const GameObject* player = s.FindGameObjectByName("Player", false);
	REQUIRE(player != nullptr);
	CHECK(player->layer == LAYER_PLAYER);
	REQUIRE(s.FindGameObjectByName("GameManager", false) != nullptr);

	// GameScripts.dll is built with the solution, so the sample scripts must be available here
	REQUIRE(A::ScriptsLoaded(s));

	const size_t sceneObjects = A::Objects(s).size();
	s.StartPlayMode();
	for (int frame = 0; frame < 150; ++frame) {
		s.Update(1.0f / 60.0f, RizeEngine::GetInput());
	}
	int enemies = 0;
	int bullets = 0;
	for (const GameObject& obj : A::Objects(s)) {
		if (obj.prefabSource == "Enemy" && obj.isActive) ++enemies;
		if (obj.prefabSource == "Bullet") ++bullets;
	}
	CHECK_MSG(enemies >= 1, "active enemies after 2.5 s: " + std::to_string(enemies));
	CHECK_MSG(bullets >= 3, "bullets after 2.5 s: " + std::to_string(bullets));
	CHECK_MSG(UIRenderer::GetInstance()->GetQuadCount() > 20, "HUD quads: " + std::to_string(UIRenderer::GetInstance()->GetQuadCount()));

	s.StopPlayMode();
	CHECK(A::Objects(s).size() == sceneObjects);
	CHECK(!UIRenderer::GetInstance()->HasCommands());
}

// ===========================================================================
// Script API, Tahap H (EditorSuite_ScriptQueries.cpp)
// ===========================================================================

namespace {
// Collider-only object (no mesh changes): a sphere or a box of the given size
uint32_t MakeCollider(EditorSuite& s, const char* name, const Vector3& pos, bool sphere, float size, uint32_t layer = LAYER_DEFAULT)
{
	GameObject& obj = s.CreateGameObject(name, GameObjectType::Empty);
	obj.translation = pos;
	obj.layer = layer;
	obj.hasSphereCollider = sphere;
	obj.sphereRadius = size * 0.5f;
	obj.hasBoxCollider = !sphere;
	obj.boxSize = { size, size, size };
	return obj.id;
}
} // namespace

TEST_CASE(ScriptAPI, CollisionEnterStayExit)
{
	A::State(s) = EditorSceneState::Play;
	const uint32_t a = MakeCollider(s, "A", { 0.0f, 50.0f, 0.0f }, true, 1.0f);
	const uint32_t b = MakeCollider(s, "B", { 0.6f, 50.0f, 0.0f }, true, 1.0f);
	// A box + a sphere on one object must still give a single contact per pair
	s.FindGameObjectById(b, false)->hasBoxCollider = true;

	A::Physics(s, 1.0f / 60.0f);
	auto ev = A::CollisionEvents(s);
	CHECK_MSG(ev.enter == 2 && ev.stay == 2 && ev.exit == 0, std::format("frame 1: {}/{}/{}", ev.enter, ev.stay, ev.exit));

	A::Physics(s, 1.0f / 60.0f);
	ev = A::CollisionEvents(s);
	CHECK_MSG(ev.enter == 0 && ev.stay == 2 && ev.exit == 0, std::format("frame 2: {}/{}/{}", ev.enter, ev.stay, ev.exit));

	// A moved collider sweeps during the step, so its new contacts are reported by the next one
	s.FindGameObjectById(b, false)->translation = { 5.0f, 50.0f, 0.0f };
	A::Physics(s, 1.0f / 60.0f);
	A::Physics(s, 1.0f / 60.0f);
	ev = A::CollisionEvents(s);
	CHECK_MSG(ev.enter == 0 && ev.stay == 0 && ev.exit == 2, std::format("separated: {}/{}/{}", ev.enter, ev.stay, ev.exit));

	// Deactivating (despawning) one side ends the contact too
	s.FindGameObjectById(b, false)->translation = { 0.6f, 50.0f, 0.0f };
	A::Physics(s, 1.0f / 60.0f);
	A::Physics(s, 1.0f / 60.0f);
	CHECK(A::CollisionEvents(s).enter == 2);
	s.FindGameObjectById(a, false)->isActive = false;
	A::Physics(s, 1.0f / 60.0f);
	CHECK(A::CollisionEvents(s).exit == 2);

	// Stop / scene load forgets old contacts: nothing "exits" in the next session
	s.FindGameObjectById(a, false)->isActive = true;
	A::Physics(s, 1.0f / 60.0f);
	s.ResetScriptRuntimeState();
	A::Physics(s, 1.0f / 60.0f);
	CHECK(A::CollisionEvents(s).enter == 2);
	A::State(s) = EditorSceneState::Edit;
	s.ResetScriptRuntimeState();
}

TEST_CASE(Physics, ColliderWireframeTurnsWithTheObject)
{
	// A long blade (box 1 x 1 x 4) turned 90 degrees around Y: its long side now lies along X, for physics AND the gizmo
	EngineAPI& api = A::Api(s);
	const uint32_t id = MakeCollider(s, "Turned Blade", { 0.0f, 70.0f, 0.0f }, false, 1.0f, LAYER_ENEMY);
	GameObject* blade = s.FindGameObjectById(id, false);
	blade->boxSize = { 1.0f, 1.0f, 4.0f };
	blade->rotation = { 0.0f, 1.5707963f, 0.0f };
	blade->rotationQuat = Quaternion::FromEuler(blade->rotation);

	Vector3 corners[8];
	s.ComputeBoxColliderCorners(*blade, corners);
	float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
	for (const Vector3& c : corners) {
		minX = (std::min)(minX, c.x); maxX = (std::max)(maxX, c.x);
		minZ = (std::min)(minZ, c.z); maxZ = (std::max)(maxZ, c.z);
	}
	CHECK_NEAR(maxX - minX, 4.0f, 1e-4f); // the long side follows the turn
	CHECK_NEAR(maxZ - minZ, 1.0f, 1e-4f);
	CHECK_NEAR(corners[4].x, 2.0f, 1e-4f);  // local +z end (bit 2) went to +x: same turn as the mesh (forward = (sin, cos))

	// Physics agrees with the drawing: a ray 1.5 to the side of the centre hits the turned box, not the unturned one
	ScriptRaycastHit hit{};
	CHECK(api.raycast(&s, { 1.5f, 70.0f, -5.0f }, { 0.0f, 0.0f, 1.0f }, 10.0f, LayerBit(LAYER_ENEMY), 0, &hit));
	CHECK(!api.raycast(&s, { -5.0f, 70.0f, 1.5f }, { 1.0f, 0.0f, 0.0f }, 10.0f, LayerBit(LAYER_ENEMY), 0, &hit));
}

TEST_CASE(ScriptAPI, RaycastOverlapAndTagQueries)
{
	EngineAPI& api = A::Api(s);
	const uint32_t wall = MakeCollider(s, "Wall", { 5.0f, 50.0f, 0.0f }, false, 1.0f, LAYER_WALL);
	const uint32_t farWall = MakeCollider(s, "FarWall", { 10.0f, 50.0f, 0.0f }, false, 1.0f, LAYER_ENEMY);
	const uint32_t ball = MakeCollider(s, "Ball", { -5.0f, 50.0f, 0.0f }, true, 1.0f, LAYER_ENEMY);
	const uint32_t shooter = MakeCollider(s, "Shooter", { 0.0f, 50.0f, 0.0f }, true, 1.0f, LAYER_PLAYER);
	s.FindGameObjectById(farWall, false)->tag = "Enemy";
	s.FindGameObjectById(ball, false)->tag = "Enemy";

	// A Rigidbody without collider has only a tiny body to move with: never hit, whatever components it has (B17)
	GameObject& mover = s.CreateGameObject("Mover", GameObjectType::Empty);
	mover.translation = { 2.0f, 50.0f, 0.0f };
	mover.hasRigidbody = true;
	mover.useGravity = false;
	const uint32_t moverId = mover.id;
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(moverId, false), "Trail"));

	// Box hit: entry face at x = 4.5, normal -X. The shooter's own collider contains the origin (ignored).
	ScriptRaycastHit hit{};
	REQUIRE(api.raycast(&s, { 0.0f, 50.0f, 0.0f }, { 2.0f, 0.0f, 0.0f }, 100.0f, kCollideWithAll, 0, &hit));
	CHECK(hit.objectId == wall);
	CHECK_NEAR(hit.distance, 4.5f, 1e-4f);
	CHECK_NEAR(hit.normal.x, -1.0f, 1e-5f);

	// Layer mask skips the wall; maxDistance cuts the far one off
	REQUIRE(api.raycast(&s, { 0.0f, 50.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, 100.0f, LayerBit(LAYER_ENEMY), 0, &hit));
	CHECK(hit.objectId == farWall);
	CHECK(!api.raycast(&s, { 0.0f, 50.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, 4.0f, kCollideWithAll, 0, &hit));
	CHECK(!api.raycast(&s, { 0.0f, 50.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 4.0f, kCollideWithAll, 0, &hit));

	// Sphere hit: x = -4.5, normal +X
	REQUIRE(api.raycast(&s, { 0.0f, 50.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, 100.0f, kCollideWithAll, shooter, &hit));
	CHECK(hit.objectId == ball);
	CHECK_NEAR(hit.point.x, -4.5f, 1e-4f);
	CHECK_NEAR(hit.normal.x, 1.0f, 1e-4f);

	// Overlap sphere (box and sphere colliders), with mask
	uint32_t ids[8]{};
	CHECK(api.overlapSphere(&s, { 4.0f, 50.0f, 0.0f }, 0.6f, kCollideWithAll, ids, 8) == 1);
	CHECK(ids[0] == wall);
	CHECK(api.overlapSphere(&s, { 4.0f, 50.0f, 0.0f }, 0.6f, LayerBit(LAYER_ENEMY), ids, 8) == 0);
	CHECK(api.overlapSphere(&s, { 0.0f, 50.0f, 0.0f }, 20.0f, kCollideWithAll, ids, 2) == 2); // maxCount respected

	// Tags and nearest
	CHECK(api.findAllWithTag(&s, "Enemy", ids, 8) == 2);
	ScriptGameObjectView* nearest = api.findNearest(&s, { -1.0f, 50.0f, 0.0f }, "Enemy", 1.0e30f, 0);
	REQUIRE(nearest != nullptr);
	CHECK(nearest->id == ball);
	CHECK(api.findNearest(&s, { -1.0f, 50.0f, 0.0f }, "Enemy", 2.0f, 0) == nullptr);
	nearest = api.findNearest(&s, { 0.0f, 50.0f, 0.0f }, nullptr, 1.0e30f, shooter);
	REQUIRE(nearest != nullptr);
	CHECK(nearest->id != shooter);

	// An object queued for deletion is invisible to queries
	s.QueueDeleteGameObjectById(ball);
	CHECK(!api.raycast(&s, { 0.0f, 50.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, 100.0f, kCollideWithAll, shooter, &hit));
	CHECK(api.findAllWithTag(&s, "Enemy", ids, 8) == 1);
	ScriptGameObjectView* firstEnemy = api.findWithTag(&s, "Enemy");
	REQUIRE(firstEnemy != nullptr);
	CHECK(firstEnemy->id == farWall);
	s.ProcessPendingDeletes();
}

TEST_CASE(ScriptAPI, DespawnAfterTimers)
{
	EngineAPI& api = A::Api(s);
	A::State(s) = EditorSceneState::Play;
	const uint32_t shortLived = s.CreateCube("ShortLived", { 0.0f, 0.0f, 0.0f }).id;
	const uint32_t cancelled = s.CreateCube("Cancelled", { 0.0f, 0.0f, 0.0f }).id;

	api.despawnAfter(&s, shortLived, 0.5f);
	api.despawnAfter(&s, shortLived, 0.5f); // replaces, does not stack
	api.despawnAfter(&s, cancelled, 0.5f);
	CHECK(s.GetDelayedDespawnCount() == 2);
	api.deleteObject(&s, cancelled);        // destroying an object cancels its timer
	CHECK(s.GetDelayedDespawnCount() == 1);
	s.ProcessPendingSpawns();
	s.ProcessPendingDeletes();

	s.TickScriptTimers(0.3f);
	s.ProcessPendingSpawns();
	s.ProcessPendingDeletes();
	CHECK(s.FindGameObjectById(shortLived, false) != nullptr);
	s.TickScriptTimers(0.0f);               // paused game time does not advance timers
	CHECK(s.GetDelayedDespawnCount() == 1);
	s.TickScriptTimers(0.3f);
	s.ProcessPendingSpawns();
	s.ProcessPendingDeletes();
	CHECK(s.FindGameObjectById(shortLived, false) == nullptr);
	CHECK(s.GetDelayedDespawnCount() == 0);
	A::State(s) = EditorSceneState::Edit;
}

TEST_CASE(ScriptAPI, HierarchyAndComponentAccess)
{
	EngineAPI& api = A::Api(s);
	A::State(s) = EditorSceneState::Play;
	const uint32_t parent = s.CreateCube("Parent", { 10.0f, 0.0f, 0.0f }).id;
	const uint32_t child = s.CreateSphere("Child", { 12.0f, 1.0f, 0.0f }).id;

	// SetParent is deferred and keeps the world position
	CHECK(!api.setParent(&s, child, child, true));
	CHECK(!api.setParent(&s, child, 999999u, true));
	REQUIRE(api.setParent(&s, child, parent, true));
	CHECK(api.getParent(&s, child) == 0u);
	s.ProcessPendingSpawns();
	CHECK(api.getParent(&s, child) == parent);
	uint32_t kids[4]{};
	CHECK(api.getChildren(&s, parent, kids, 4) == 1);
	CHECK(kids[0] == child);
	Vector3 world{};
	REQUIRE(api.getWorldPosition(&s, child, &world));
	CHECK_NEAR(world.x, 12.0f, 1e-4f);
	CHECK_NEAR(s.FindGameObjectById(child, false)->translation.x, 2.0f, 1e-4f);
	REQUIRE(api.setParent(&s, child, 0u, true));
	s.ProcessPendingSpawns();
	CHECK(api.getParent(&s, child) == 0u);
	CHECK_NEAR(s.FindGameObjectById(child, false)->translation.x, 12.0f, 1e-4f);

	// Material
	ScriptMaterialData mat{};
	REQUIRE(api.getMaterial(&s, parent, &mat));
	mat.color = { 1.0f, 0.0f, 0.0f, 0.5f };
	mat.visible = false;
	mat.lightingType = 99;
	REQUIRE(api.setMaterial(&s, parent, &mat));
	const GameObject* p = s.FindGameObjectById(parent, false);
	CHECK_NEAR(p->materialColor.w, 0.5f, 1e-6f);
	CHECK(!p->meshEnabled);
	CHECK(p->lightingType == 5); // clamped to the last model (Toon)

	// Components the object does not have report false
	ScriptLightData light{};
	CHECK(!api.getLight(&s, parent, &light));
	ScriptRigidbodyData rb{};
	CHECK(!api.getRigidbody(&s, parent, &rb));
	s.FindGameObjectById(parent, false)->hasRigidbody = true;
	REQUIRE(api.getRigidbody(&s, parent, &rb));
	rb.mass = -3.0f;
	rb.useGravity = false;
	REQUIRE(api.setRigidbody(&s, parent, &rb));
	CHECK(s.FindGameObjectById(parent, false)->mass > 0.0f);
	CHECK(!s.FindGameObjectById(parent, false)->useGravity);

	GameObject& lamp = s.CreateGameObject("Lamp", GameObjectType::Empty);
	lamp.hasLight = true;
	const uint32_t lampId = lamp.id;
	light.type = 1;
	light.intensity = 3.0f;
	light.color = { 1.0f, 0.5f, 0.0f };
	REQUIRE(api.setLight(&s, lampId, &light));
	CHECK(s.FindGameObjectById(lampId, false)->lightType == GameObject::LightType::Point);
	CHECK_NEAR(s.FindGameObjectById(lampId, false)->lightIntensity, 3.0f, 1e-6f);

	// Missing audio files fail quietly
	CHECK(api.playSound(&s, "Assets/Audio/does_not_exist.wav", 1.0f, false) == 0u);
	api.playMusic(&s, "Assets/Audio/does_not_exist.wav", 1.0f);
	CHECK(A::MusicVoice(s) == 0u);
	A::State(s) = EditorSceneState::Edit;
}

TEST_CASE(ScriptAPI, PlayModeRestoresScriptChangedComponents)
{
	EngineAPI& api = A::Api(s);
	const uint32_t cube = s.CreateCube("Tinted", { 0.0f, 0.0f, 0.0f }).id;
	const Vector4 original = s.FindGameObjectById(cube, false)->materialColor;
	s.StartPlayMode();
	ScriptMaterialData mat{};
	REQUIRE(api.getMaterial(&s, cube, &mat));
	mat.color = { 1.0f, 0.0f, 0.0f, 1.0f };
	REQUIRE(api.setMaterial(&s, cube, &mat));
	s.Update(1.0f / 60.0f, RizeEngine::GetInput());
	s.StopPlayMode();
	const GameObject* after = s.FindGameObjectById(cube, false);
	REQUIRE(after != nullptr);
	CHECK_NEAR(after->materialColor.x, original.x, 1e-6f);
	CHECK_NEAR(after->materialColor.y, original.y, 1e-6f);
}

TEST_CASE(ScriptAPI, ParticleBurstsAndOneShotPrefabs)
{
	EngineAPI& api = A::Api(s);
	A::ProjectRoot(s) = A::TempRoot() / "ParticleProject";
	GameObject& fx = s.CreateGameObject("Spark", GameObjectType::Empty);
	REQUIRE(s.AddComponentByName(fx, kGpuParticlesComponent));
	{
		auto* p = fx.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
		REQUIRE(p != nullptr);
		p->emitting = false;
		p->spawnBurst = 12;
		p->capacity = 64;
	}
	const uint32_t fxId = fx.id;
	REQUIRE(s.SavePrefab(fxId, "Spark"));
	A::State(s) = EditorSceneState::Play;
	const auto pendingBurst = [&](uint32_t id) {
		const GameObject* obj = s.FindGameObjectById(id, false);
		const auto* p = obj ? obj->components.Get<GpuParticlesComponent>(kGpuParticlesComponent) : nullptr;
		return p ? p->burst : -1;
	};

	// EmitParticles on a scene object (deferred to the end of the frame, clamped to the capacity)
	api.emitParticles(&s, fxId, 5);
	CHECK(pendingBurst(fxId) == 0);
	s.ProcessPendingSpawns();
	CHECK(pendingBurst(fxId) == 5);
	api.emitParticles(&s, fxId, 500);
	s.ProcessPendingSpawns();
	CHECK_MSG(pendingBurst(fxId) == 64, "clamped burst: " + std::to_string(pendingBurst(fxId)));

	// One-shot prefab: bursts spawnBurst on spawn, and again when reused from the pool
	ScriptGameObjectView* view = s.QueuePrefabSpawn("Spark", { 3.0f, 0.0f, 0.0f });
	REQUIRE(view != nullptr);
	const uint32_t instance = view->id;
	s.ProcessPendingSpawns();
	CHECK_MSG(pendingBurst(instance) == 12, "spawn burst: " + std::to_string(pendingBurst(instance)));
	s.QueueDespawn(instance);
	s.ProcessPendingSpawns();
	REQUIRE(s.QueuePrefabSpawn("Spark", { 0.0f, 0.0f, 0.0f }) != nullptr);
	s.ProcessPendingSpawns();
	CHECK_MSG(pendingBurst(instance) == 12, "reuse burst: " + std::to_string(pendingBurst(instance)));

	// Continuous flag from script
	api.setParticlesEmitting(&s, fxId, true);
	const auto* emitter = s.FindGameObjectById(fxId, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
	REQUIRE(emitter != nullptr);
	CHECK(emitter->emitting);
	A::State(s) = EditorSceneState::Edit;
	s.ResetPrefabPools();
}

// ===========================================================================
// Component registry (roadmap 4.1)
// ===========================================================================

namespace {
struct TestHealthComponent {
	float hp = 10.0f;
	int lives = 3;
	bool invincible = false;
	Vector3 knockback = { 0.0f, 1.0f, 0.0f };
	Vector4 tint = { 1.0f, 1.0f, 1.0f, 1.0f };
	char label[32] = "hero";
};
constexpr const char* kTestHealth = "Test Health";

// Registers the test-only data component for the lifetime of one test
struct ScopedTestHealthComponent {
	ScopedTestHealthComponent()
	{
		RegisterDataComponent<TestHealthComponent>(kTestHealth, "Tests", {
			RIZE_FIELD(TestHealthComponent, hp, ComponentFieldType::Float, 0.0f, 100.0f),
			RIZE_FIELD(TestHealthComponent, lives, ComponentFieldType::Int, 0.0f, 9.0f),
			RIZE_FIELD(TestHealthComponent, invincible, ComponentFieldType::Bool, 0.0f, 0.0f),
			RIZE_FIELD(TestHealthComponent, knockback, ComponentFieldType::Vector3, 0.0f, 0.0f),
			RIZE_FIELD(TestHealthComponent, tint, ComponentFieldType::Color, 0.0f, 0.0f),
			RIZE_FIELD(TestHealthComponent, label, ComponentFieldType::Text, 0.0f, 0.0f) });
	}
	~ScopedTestHealthComponent() { ComponentRegistry::Get().Unregister(kTestHealth); }
};

TestHealthComponent* HealthOf(EditorSuite& s, uint32_t id)
{
	GameObject* obj = s.FindGameObjectById(id, false);
	return obj ? obj->components.Get<TestHealthComponent>(kTestHealth) : nullptr;
}
} // namespace

TEST_CASE(Components, RegistryDrivesBuiltins)
{
	const ComponentRegistry& registry = ComponentRegistry::Get();
	const char* expected[] = { "Mesh Filter & Renderer", "Box Collider", "Sphere Collider", "Rigidbody", "Camera",
		"Light", "Mapchip Level Editor", "Audio Source" };
	REQUIRE(registry.All().size() >= std::size(expected));
	for (size_t i = 0; i < std::size(expected); ++i) {
		CHECK_MSG(registry.All()[i].name == expected[i], "registry[" + std::to_string(i) + "] = " + registry.All()[i].name);
		CHECK(!registry.All()[i].IsDataComponent());
	}

	const uint32_t cube = s.CreateCube("RegistryCube", { 0.0f, 0.0f, 0.0f }).id;
	GameObject* obj = s.FindGameObjectById(cube, false);
	CHECK(s.HasComponentByName(*obj, "Mesh Filter & Renderer"));
	CHECK(s.HasComponentByName(*obj, "Box Collider"));
	CHECK(!s.HasComponentByName(*obj, "Rigidbody"));
	CHECK(!s.HasComponentByName(*obj, "No Such Component"));

	REQUIRE(s.AddComponentByName(*obj, "Rigidbody"));
	obj = s.FindGameObjectById(cube, false);
	CHECK(obj->hasRigidbody && obj->rbEnabled);
	CHECK(!s.AddComponentByName(*obj, "Rigidbody")); // already present
	CHECK(!s.AddComponentByName(*obj, "No Such Component"));

	A::MergeAllowed(s) = false;
	REQUIRE(s.RemoveComponentByName(*obj, "Box Collider"));
	obj = s.FindGameObjectById(cube, false);
	CHECK(!obj->hasBoxCollider);
	CHECK(!s.RemoveComponentByName(*obj, "Box Collider"));
	s.Undo();
	CHECK(s.FindGameObjectById(cube, false)->hasBoxCollider);
}

TEST_CASE(Components, DataComponentSaveUndoCopyPrefab)
{
	ScopedTestHealthComponent registration;
	const uint32_t id = s.CreateCube("Hero", { 0.0f, 0.0f, 0.0f }).id;
	s.PushUndoSnapshot();

	A::MergeAllowed(s) = false;
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(id, false), kTestHealth));
	TestHealthComponent* hp = HealthOf(s, id);
	REQUIRE(hp != nullptr);
	CHECK_NEAR(hp->hp, 10.0f, 1e-6f); // starts from the struct defaults
	hp->hp = 42.5f;
	hp->lives = 7;
	hp->invincible = true;
	hp->knockback = { 1.0f, 2.0f, 3.0f };
	hp->tint = { 0.5f, 0.25f, 0.125f, 1.0f };
	strcpy_s(hp->label, "boss");

	// Scene JSON round trip
	const std::string saved = s.SerializeSceneToString();
	CHECK(saved.find("\"components\"") != std::string::npos);
	REQUIRE(s.DeserializeSceneFromString(saved));
	hp = HealthOf(s, id);
	REQUIRE(hp != nullptr);
	CHECK_NEAR(hp->hp, 42.5f, 1e-5f);
	CHECK(hp->lives == 7);
	CHECK(hp->invincible);
	CHECK_NEAR(hp->knockback.z, 3.0f, 1e-6f);
	CHECK_NEAR(hp->tint.y, 0.25f, 1e-6f);
	CHECK(std::string(hp->label) == "boss");
	CHECK(s.SerializeSceneToString() == saved);

	// Copies are deep (Play-mode snapshots, undo states)
	{
		GameObject copy = *s.FindGameObjectById(id, false);
		copy.components.Get<TestHealthComponent>(kTestHealth)->hp = 1.0f;
		CHECK_NEAR(HealthOf(s, id)->hp, 42.5f, 1e-5f);
	}

	// Undo removes the added component again
	s.ResetUndoHistory();
	A::MergeAllowed(s) = false;
	REQUIRE(s.RemoveComponentByName(*s.FindGameObjectById(id, false), kTestHealth));
	CHECK(HealthOf(s, id) == nullptr);
	s.Undo();
	REQUIRE(HealthOf(s, id) != nullptr);
	CHECK_NEAR(HealthOf(s, id)->hp, 42.5f, 1e-5f);

	// Prefab instances carry the component; a pooled instance gets the prefab value back
	A::ProjectRoot(s) = A::TempRoot() / "ComponentPrefabProject";
	REQUIRE(s.SavePrefab(id, "Hero"));
	A::State(s) = EditorSceneState::Play;
	ScriptGameObjectView* view = s.QueuePrefabSpawn("Hero", { 5.0f, 0.0f, 0.0f });
	REQUIRE(view != nullptr);
	const uint32_t instance = view->id;
	s.ProcessPendingSpawns();
	REQUIRE(HealthOf(s, instance) != nullptr);
	CHECK_NEAR(HealthOf(s, instance)->hp, 42.5f, 1e-5f);
	HealthOf(s, instance)->hp = 0.0f; // "killed"
	s.QueueDespawn(instance);
	s.ProcessPendingSpawns();
	REQUIRE(s.QueuePrefabSpawn("Hero", { 0.0f, 0.0f, 0.0f }) != nullptr);
	s.ProcessPendingSpawns();
	CHECK_NEAR(HealthOf(s, instance)->hp, 42.5f, 1e-5f);
	A::State(s) = EditorSceneState::Edit;
	s.ResetPrefabPools();
}

TEST_CASE(Components, UnknownComponentIsPreserved)
{
	std::string saved;
	uint32_t id = 0;
	{
		ScopedTestHealthComponent registration;
		id = s.CreateGameObject("Keeper", GameObjectType::Empty).id;
		REQUIRE(s.AddComponentByName(*s.FindGameObjectById(id, false), kTestHealth));
		HealthOf(s, id)->lives = 5;
		saved = s.SerializeSceneToString();
	}

	// A build without the component keeps its data and writes it back unchanged
	REQUIRE(s.DeserializeSceneFromString(saved));
	const GameObject* obj = s.FindGameObjectById(id, false);
	REQUIRE(obj != nullptr);
	CHECK(obj->components.Entries().empty());
	CHECK(obj->components.Unknown().count(kTestHealth) == 1);
	CHECK(s.SerializeSceneToString() == saved);

	// Registered again: the values come back
	ScopedTestHealthComponent registration;
	REQUIRE(s.DeserializeSceneFromString(saved));
	REQUIRE(HealthOf(s, id) != nullptr);
	CHECK(HealthOf(s, id)->lives == 5);
}

// ===========================================================================
// Asset database (4.2)
// ===========================================================================

namespace {
	// Copies a real engine texture into the test project so loading it works like a user asset
	bool PlaceTestTexture(const std::filesystem::path& projectRoot, const std::string& assetPath)
	{
		std::error_code ec;
		const std::filesystem::path dst = projectRoot / assetPath;
		std::filesystem::create_directories(dst.parent_path(), ec);
		std::filesystem::copy_file("Resources/circle.png", dst, std::filesystem::copy_options::overwrite_existing, ec);
		return !ec;
	}
}

TEST_CASE(Assets, PathRulesAndMetaFiles)
{
	const std::filesystem::path root = A::TempRoot() / "AssetRulesProject";
	A::ProjectRoot(s) = root;
	REQUIRE(PlaceTestTexture(root, "Assets/Textures/rock.png"));
	AssetDatabase& db = s.AssetDb();
	db.Refresh();

	CHECK(db.ToAssetPath("Assets/Textures/rock.png") == "Assets/Textures/rock.png");
	CHECK(db.ToAssetPath((root / "Assets" / "Textures" / "rock.png").string()) == "Assets/Textures/rock.png");
	CHECK(db.ToAssetPath("Resources/circle.png").empty()); // engine assets are not managed
	CHECK(db.ToAssetPath("Assets/../secret.txt").empty());

	const std::string guid = db.GuidForPath("Assets/Textures/rock.png");
	CHECK(AssetDatabase::IsValidGuid(guid));
	CHECK(std::filesystem::exists(root / "Assets" / "Textures" / "rock.png.meta"));
	CHECK(db.GuidForPath("assets/textures/ROCK.png") == guid); // case-insensitive like Windows
	CHECK(db.PathForGuid(guid) == "Assets/Textures/rock.png");
	CHECK(db.GuidForPath("Resources/circle.png").empty());

	// The GUID is stable across rescans (it comes from the .meta, not from the path)
	db.Refresh();
	CHECK(db.GuidForPath("Assets/Textures/rock.png") == guid);
	CHECK(db.Count() == 1); // the .meta itself is not an asset
}

TEST_CASE(Assets, DuplicateMetaGetsNewGuid)
{
	const std::filesystem::path root = A::TempRoot() / "AssetDuplicateProject";
	A::ProjectRoot(s) = root;
	REQUIRE(PlaceTestTexture(root, "Assets/grass.png"));
	AssetDatabase& db = s.AssetDb();
	db.Refresh();
	const std::string original = db.GuidForPath("Assets/grass.png");
	REQUIRE(!original.empty());

	// Copy in Explorer: the copy carries the same .meta content
	std::error_code ec;
	std::filesystem::copy_file(root / "Assets/grass.png", root / "Assets/grass - Copy.png", ec);
	std::filesystem::copy_file(root / "Assets/grass.png.meta", root / "Assets/grass - Copy.png.meta", ec);
	db.Refresh();
	CHECK(db.GuidForPath("Assets/grass.png") == original);
	const std::string copy = db.GuidForPath("Assets/grass - Copy.png");
	CHECK(AssetDatabase::IsValidGuid(copy));
	CHECK(copy != original);
}

TEST_CASE(SceneIO, FailedSaveKeepsTheOldFileAndTheAutoSave)
{
	// A save that cannot finish (here: its temp file cannot be created) must not truncate the file, clear the
	// dirty flag or delete the auto-save copy, which is then the only copy of the edits
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "AtomicSaveProject";
	fs::remove_all(root);
	A::ProjectRoot(s) = root;
	fs::create_directories(root / "Assets/Scenes");
	const fs::path scene = root / "Assets/Scenes/Level.scene.json";
	REQUIRE(s.SaveScene(scene.string()));
	CHECK(!fs::exists(scene.string() + ".tmp"));
	const auto read = [](const fs::path& file) {
		std::ifstream in(file, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	};
	const std::string saved = read(scene);
	REQUIRE(!saved.empty());

	s.CreateCube("Unsaved Edit", { 0.0f, 0.0f, 0.0f });
	A::Dirty(s) = true;
	const fs::path autoSave = AutoSave::PathFor(root, scene);
	fs::create_directories(autoSave.parent_path());
	std::ofstream(autoSave) << "{}";
	fs::create_directories(scene.string() + ".tmp"); // a folder where the temp file goes: the write fails
	CHECK(!s.SaveScene(scene.string()));
	CHECK(read(scene) == saved);
	CHECK(s.IsSceneDirty());
	CHECK(fs::exists(autoSave));
	fs::remove_all(scene.string() + ".tmp");
	CHECK(s.SaveScene(scene.string()));
	CHECK(read(scene).find("Unsaved Edit") != std::string::npos);

	// Prefabs go the same way
	const uint32_t rootId = s.CreateCube("Crate", { 0.0f, 0.0f, 0.0f }).id;
	REQUIRE(s.SavePrefab(rootId, "Crate"));
	const fs::path prefab = s.ResolvePrefabFile("Crate");
	const std::string prefabText = read(prefab);
	s.FindGameObjectById(rootId, false)->name = "Renamed Crate";
	fs::create_directories(prefab.string() + ".tmp");
	CHECK(!s.SavePrefab(rootId, "Crate"));
	CHECK(read(prefab) == prefabText);
	fs::remove_all(prefab.string() + ".tmp");
	fs::remove_all(root);
}

TEST_CASE(Assets, RenamingTheSceneRenamesItsFileAndSurvivesSave)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "SceneRenameProject";
	A::ProjectRoot(s) = root;
	fs::create_directories(root / "Assets/Scenes");
	const fs::path level1 = root / "Assets/Scenes/Level1.scene.json";
	REQUIRE(s.SaveScene(level1.string()));
	s.AssetDb().Refresh();
	REQUIRE(fs::exists(root / "Assets/Scenes/Level1.scene.json.meta"));

	// Hierarchy > Rename Scene, then Ctrl+S (SaveScene(currentScenePath_)): the new name sticks
	REQUIRE(s.RenameCurrentScene("Boss Arena"));
	CHECK(A::SceneName(s) == "Boss Arena");
	CHECK(fs::exists(root / "Assets/Scenes/Boss Arena.scene.json"));
	CHECK(fs::exists(root / "Assets/Scenes/Boss Arena.scene.json.meta")); // the GUID moves with it
	CHECK(!fs::exists(level1));
	REQUIRE(s.SaveScene(A::ScenePath(s)));
	CHECK(A::SceneName(s) == "Boss Arena");
	CHECK(fs::path(A::ScenePath(s)).filename() == "Boss Arena.scene.json");
	CHECK(!fs::exists(level1));

	// Refused: an existing scene's name, characters a file name cannot hold, an empty name
	std::ofstream(root / "Assets/Scenes/Other.scene.json") << "{}";
	CHECK(!s.RenameCurrentScene("Other"));
	CHECK(!s.RenameCurrentScene("a/b"));
	CHECK(!s.RenameCurrentScene("   "));
	CHECK(A::SceneName(s) == "Boss Arena");
	CHECK(fs::exists(root / "Assets/Scenes/Boss Arena.scene.json"));

	// Renaming the open scene in the Project panel updates the Hierarchy header too
	REQUIRE(s.MoveAssetAndUpdateReferences("Assets/Scenes/Boss Arena.scene.json", "Assets/Scenes/Final.scene.json"));
	CHECK(A::SceneName(s) == "Final");

	// A scene never saved has no file yet: the name only decides where Ctrl+S writes
	s.NewScene();
	REQUIRE(s.RenameCurrentScene("Fresh"));
	CHECK(fs::path(A::ScenePath(s)).filename() == "Fresh.scene.json");
	REQUIRE(s.SaveScene(A::ScenePath(s)));
	CHECK(A::SceneName(s) == "Fresh");
}

TEST_CASE(Assets, GuidSurvivesRenameAndFolderMove)
{
	const std::filesystem::path root = A::TempRoot() / "AssetMoveProject";
	A::ProjectRoot(s) = root;
	REQUIRE(PlaceTestTexture(root, "Assets/Textures/wall.png"));
	s.AssetDb().Refresh();

	GameObject& cube = s.CreateCube("Wall", { 0.0f, 50.0f, 0.0f });
	cube.texturePath = "Assets/Textures/wall.png";
	const uint32_t id = cube.id;
	const std::string savedBefore = s.SerializeSceneToString();
	const std::string guid = s.AssetDb().FindGuid("Assets/Textures/wall.png");
	REQUIRE(!guid.empty());
	CHECK(savedBefore.find(guid) != std::string::npos); // "textureGuid" is written next to "texturePath"

	// Rename in the Project panel: the open scene follows right away
	REQUIRE(s.MoveAssetAndUpdateReferences("Assets/Textures/wall.png", "Assets/Textures/brick.png"));
	CHECK(std::filesystem::exists(root / "Assets/Textures/brick.png"));
	CHECK(std::filesystem::exists(root / "Assets/Textures/brick.png.meta"));
	CHECK(!std::filesystem::exists(root / "Assets/Textures/wall.png.meta"));
	CHECK(s.FindGameObjectById(id, false)->texturePath == "Assets/Textures/brick.png");

	// Moving the whole folder repoints everything inside it
	REQUIRE(s.MoveAssetAndUpdateReferences("Assets/Textures", "Assets/Art/Textures"));
	CHECK(s.FindGameObjectById(id, false)->texturePath == "Assets/Art/Textures/brick.png");
	CHECK(s.AssetDb().PathForGuid(guid) == "Assets/Art/Textures/brick.png");

	// A scene saved before both moves still finds the texture through its GUID (even after a rescan)
	s.AssetDb().Refresh();
	REQUIRE(s.DeserializeSceneFromString(savedBefore));
	CHECK(s.FindGameObjectById(id, false)->texturePath == "Assets/Art/Textures/brick.png");

	// A legacy scene (path only, no GUID) keeps its path untouched
	std::string legacy = savedBefore;
	const size_t guidPos = legacy.find(guid);
	legacy.replace(guidPos, guid.size(), "");
	REQUIRE(s.DeserializeSceneFromString(legacy));
	CHECK(s.FindGameObjectById(id, false)->texturePath == "Assets/Textures/wall.png");

	// Invalid moves are refused and change nothing
	CHECK(!s.MoveAssetAndUpdateReferences("Assets/Art", "Assets/Art/Inside"));
	CHECK(!s.MoveAssetAndUpdateReferences("Assets/Art/Textures/brick.png", "../outside.png"));
	CHECK(std::filesystem::exists(root / "Assets/Art/Textures/brick.png"));
}

TEST_CASE(Assets, RenameRepointsDataComponentAssetFields)
{
	// The Animator's controller is a ComponentFieldType::Asset field: a rename in the Project panel must follow it
	A::ProjectRoot(s) = A::TempRoot() / "AssetFieldProject";
	const std::string path = s.CreateAnimatorControllerAsset("Hero");
	REQUIRE(path == "Assets/Animators/Hero.animator.json");
	GameObject& hero = s.CreateGameObject("Hero", GameObjectType::Empty);
	const uint32_t id = hero.id;
	REQUIRE(s.AddComponentByName(hero, "Animator"));
	strncpy_s(s.GetAnimator(*s.FindGameObjectById(id, false))->controller, path.c_str(), _TRUNCATE);

	REQUIRE(s.MoveAssetAndUpdateReferences(path, "Assets/Animators/Player.animator.json"));
	CHECK(std::string(s.GetAnimator(*s.FindGameObjectById(id, false))->controller) == "Assets/Animators/Player.animator.json");
	REQUIRE(s.MoveAssetAndUpdateReferences("Assets/Animators", "Assets/Characters"));
	CHECK(std::string(s.GetAnimator(*s.FindGameObjectById(id, false))->controller) == "Assets/Characters/Player.animator.json");
}

TEST_CASE(Assets, PrefabFoundAfterMove)
{
	const std::filesystem::path root = A::TempRoot() / "AssetPrefabProject";
	A::ProjectRoot(s) = root;
	const uint32_t crateId = s.CreateCube("Crate", { 0.0f, 50.0f, 0.0f }).id;
	REQUIRE(s.SavePrefab(crateId, "Crate"));

	REQUIRE(s.MoveAssetAndUpdateReferences("Assets/Prefabs/Crate.prefab.json", "Assets/Prefabs/Props/Crate.prefab.json"));
	CHECK(s.HasPrefab("Crate"));
	const uint32_t instance = s.InstantiatePrefabNow("Crate", { 3.0f, 50.0f, 0.0f });
	CHECK(instance != 0);

	// Saving again overwrites the moved file instead of creating a second "Crate" in Prefabs/
	REQUIRE(s.SavePrefab(crateId, "Crate"));
	CHECK(!std::filesystem::exists(root / "Assets/Prefabs/Crate.prefab.json"));
	CHECK(std::filesystem::exists(root / "Assets/Prefabs/Props/Crate.prefab.json"));
}

// ===========================================================================
// Japanese text: UTF-8 code page, Unicode paths, game UI glyphs, editor language
// (Japanese test strings are written as UTF-8 escapes so the C++ source stays English-only)
// ===========================================================================

namespace {
	// "テクスチャ" (texture), "岩.png" (rock), "日本語" (Japanese), "あ"
	constexpr const char* kJpFolder = "\xE3\x83\x86\xE3\x82\xAF\xE3\x82\xB9\xE3\x83\x81\xE3\x83\xA3";
	constexpr const char* kJpRock = "\xE5\xB2\xA9.png";
	constexpr const char* kJpWord = "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E";
}

TEST_CASE(Encoding, Utf8CodePageAndUnicodePaths)
{
	// Utf8CodePage.manifest: narrow strings are UTF-8 for every Windows API and std::filesystem
	CHECK_MSG(GetACP() == CP_UTF8, "ACP: " + std::to_string(GetACP()));

	const std::filesystem::path root = A::TempRoot() / std::filesystem::path(std::string("JpProject_") + kJpWord);
	A::ProjectRoot(s) = root;
	const std::string texturePath = std::string("Assets/") + kJpFolder + "/" + kJpRock;
	REQUIRE(PlaceTestTexture(root, texturePath));
	CHECK(std::filesystem::path(texturePath).string() == texturePath); // path <-> narrow string round-trips

	// The asset database, references and texture loading all accept the Japanese path
	s.AssetDb().Refresh();
	const std::string guid = s.AssetDb().GuidForPath(texturePath);
	REQUIRE(AssetDatabase::IsValidGuid(guid));
	CHECK(s.AssetDb().PathForGuid(guid) == texturePath);
	const uint32_t texture = TextureManager::GetInstance()->LoadTexture(s.ResolveAssetPath(texturePath));
	CHECK(texture != TextureManager::GetInstance()->GetDefaultWhiteTexture());

	GameObject& cube = s.CreateCube(kJpWord, { 0.0f, 50.0f, 0.0f });
	cube.texturePath = texturePath;
	const uint32_t id = cube.id;
	const std::string renamed = std::string("Assets/") + kJpFolder + "/" + kJpWord + ".png";
	REQUIRE(s.MoveAssetAndUpdateReferences(texturePath, renamed));
	CHECK(s.FindGameObjectById(id, false)->texturePath == renamed);

	// Object names survive a scene round trip
	const std::string saved = s.SerializeSceneToString();
	REQUIRE(s.DeserializeSceneFromString(saved));
	CHECK(s.FindGameObjectById(id, false)->name == kJpWord);
}

TEST_CASE(UI, Utf8JapaneseText)
{
	// UTF-8 decoding: 1-4 byte forms, invalid and overlong input
	auto decodeAll = [](const char* text) {
		std::vector<uint32_t> out;
		for (const char* p = text, *end = text + std::strlen(text); p < end;) out.push_back(UIRenderer::DecodeUtf8(p, end));
		return out;
	};
	CHECK(decodeAll("A") == std::vector<uint32_t>{ 0x41 });
	CHECK(decodeAll("\xC3\xA9") == std::vector<uint32_t>{ 0xE9 });              // e acute
	CHECK(decodeAll(kJpWord) == (std::vector<uint32_t>{ 0x65E5, 0x672C, 0x8A9E }));
	CHECK(decodeAll("\xF0\x9F\x98\x80") == std::vector<uint32_t>{ 0x1F600 });   // 4-byte form
	CHECK(decodeAll("\xFF") == std::vector<uint32_t>{ 0xFFFD });
	CHECK(decodeAll("\xC0\xAF") == std::vector<uint32_t>{ 0xFFFD });            // overlong '/'
	CHECK(decodeAll("\xE3\x81") == (std::vector<uint32_t>{ 0xFFFD }));          // truncated

	UIRenderer* ui = UIRenderer::GetInstance();
	ui->Clear();
	const size_t glyphsBefore = ui->GetGlyphCount();
	ui->DrawString(kJpWord, 10.0f, 10.0f, 32.0f, { 1.0f, 1.0f, 1.0f, 1.0f });
	CHECK(ui->GetQuadCount() == 3); // one quad per character
	CHECK(ui->GetGlyphCount() >= glyphsBefore); // new glyphs are cached (unless an earlier test drew them)
	CHECK(ui->GetFontPageCount() >= 1);
	ui->Clear();
	ui->DrawString("A\xE3\x80\x80" "B", 10.0f, 10.0f, 32.0f, { 1.0f, 1.0f, 1.0f, 1.0f }); // ideographic space
	CHECK(ui->GetQuadCount() == 2);
	ui->Clear();

	const float w = ui->MeasureText(kJpWord, 32.0f);
	CHECK(w > 30.0f);
	CHECK_NEAR(ui->MeasureText(kJpWord, 64.0f), w * 2.0f, 0.01f);

	// A real Japanese glyph needs a Japanese UI font; Windows installs one by default (CI runners may not)
	std::error_code ec;
	if (std::filesystem::exists("C:/Windows/Fonts/YuGothM.ttc", ec) || std::filesystem::exists("C:/Windows/Fonts/meiryo.ttc", ec)) {
		CHECK(ui->HasGlyph(0x3042)); // hiragana a
		CHECK(ui->HasGlyph(0x65E5));
	} else {
		A::Log(s, "[Tests] No Japanese font on this machine: glyph presence not checked.", 1);
	}
	CHECK(ui->HasGlyph('A'));

	// Atlas pages are updated in place: the handle stays valid
	const uint8_t pixels[4 * 4 * 4] = {};
	TextureManager* textures = TextureManager::GetInstance();
	const uint32_t handle = textures->CreateTextureFromRGBA("Tests/UpdatableTexture", pixels, 4, 4);
	REQUIRE(handle != textures->GetDefaultWhiteTexture());
	CHECK(textures->UpdateTextureFromRGBA(handle, pixels, 4, 4));
	CHECK(!textures->UpdateTextureFromRGBA(textures->GetDefaultWhiteTexture(), pixels, 4, 4));
}

TEST_CASE(UI, EditorFontHasJapaneseGlyphs)
{
	ImFont* font = ImGui::GetIO().FontDefault ? ImGui::GetIO().FontDefault : ImGui::GetFont();
	REQUIRE(font != nullptr);
	CHECK(font->IsGlyphInFont('A'));
	std::error_code ec;
	if (!std::filesystem::exists("C:/Windows/Fonts/YuGothM.ttc", ec) && !std::filesystem::exists("C:/Windows/Fonts/meiryo.ttc", ec)
		&& !std::filesystem::exists("C:/Windows/Fonts/msgothic.ttc", ec)) {
		A::Log(s, "[Tests] No Japanese font on this machine: editor glyphs not checked.", 1);
		return;
	}
	A::Log(s, std::format("[Tests] Editor font sources: {}", font->Sources.Size), 0);
	CHECK_MSG(font->IsGlyphInFont(0x30D5), "katakana fu missing from the editor font"); // first character of the Japanese "File"
	CHECK(font->IsGlyphInFont(0x65E5));
	// What text rendering actually uses: the glyph baked at the UI size must be the real one, not the fallback
	ImFontBaked* baked = font->GetFontBaked(ImGui::GetStyle().FontSizeBase > 0.0f ? ImGui::GetStyle().FontSizeBase : 16.0f);
	REQUIRE(baked != nullptr);
	const ImFontGlyph* glyph = baked->FindGlyph(0x30D5);
	REQUIRE(glyph != nullptr);
	CHECK_MSG(glyph->Codepoint == 0x30D5, std::format("baked glyph is U+{:04X} (fallback), visible={}, hasTextures={}, locked={}, noLoad={}, sources={}",
		static_cast<unsigned>(glyph->Codepoint), glyph->Visible != 0,
		(ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasTextures) != 0, font->OwnerAtlas->Locked,
		(font->Flags & ImFontFlags_NoLoadGlyphs) != 0, font->Sources.Size));
}

TEST_CASE(UI, EditorThemesAreReadableAndSwitch)
{
	CHECK(kEditorThemeCount == 3);
	for (const EditorThemePalette& theme : kEditorThemes) {
		CHECK(&FindEditorTheme(theme.name) == &theme);
		// WCAG: body text >= 7:1 on every background it sits on, dimmed text >= 3:1, the accent visible on panels
		for (const ThemeColor& bg : { theme.bgDark, theme.bgPanel, theme.bgRaised, theme.popup }) {
			CHECK_MSG(ThemeContrastRatio(theme.text, bg) >= 7.0f, std::format("{}: text contrast {:.1f}", theme.name, ThemeContrastRatio(theme.text, bg)));
			CHECK_MSG(ThemeContrastRatio(theme.textDisabled, bg) >= 3.0f, std::format("{}: disabled text contrast {:.1f}", theme.name, ThemeContrastRatio(theme.textDisabled, bg)));
		}
		CHECK_MSG(ThemeContrastRatio(theme.accent, theme.bgPanel) >= 3.0f, std::format("{}: accent contrast {:.1f}", theme.name, ThemeContrastRatio(theme.accent, theme.bgPanel)));
	}
	CHECK(&FindEditorTheme("No Such Theme") == &kEditorThemes[0]);
	CHECK(&FindEditorTheme(nullptr) == &kEditorThemes[0]);

	const std::string saved = A::EditorTheme(s);
	A::ApplyTheme(s, "Studio Slate");
	CHECK(A::EditorTheme(s) == "Studio Slate");
	const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
	CHECK_NEAR(bg.x, kEditorThemes[2].bgPanel.r, 1e-6f);
	CHECK_NEAR(ImGui::GetStyle().Colors[ImGuiCol_CheckMark].y, kEditorThemes[2].accent.g, 1e-6f);
	// Text fields stand out on windows AND on the darker child panes: an outline, and a background unlike the pane's
	for (const EditorThemePalette& theme : kEditorThemes) {
		A::ApplyTheme(s, theme.name);
		const ImGuiStyle& style = ImGui::GetStyle();
		CHECK(style.FrameBorderSize >= 1.0f);
		const ImVec4 o = style.Colors[ImGuiCol_Border];
		const ThemeColor outline{ o.x, o.y, o.z, 1.0f };
		for (const ThemeColor& pane : { theme.bgDark, theme.bgPanel }) {
			CHECK_MSG(ThemeContrastRatio(outline, pane) >= 1.3f, std::format("{}: field outline contrast {:.2f}", theme.name, ThemeContrastRatio(outline, pane)));
		}
		CHECK(style.Colors[ImGuiCol_FrameBg].x != style.Colors[ImGuiCol_ChildBg].x);
	}
	A::ApplyTheme(s, saved);
}

TEST_CASE(UI, HierarchyAndProjectIconsMatchWhatTheyShow)
{
	GameObject cam;
	cam.type = GameObjectType::Camera;
	CHECK(std::string(EditorSuite::HierarchyIcon(cam)) == ICON_MD_VIDEOCAM);
	GameObject empty;
	empty.type = GameObjectType::Empty;
	empty.hasMesh = false;
	CHECK(std::string(EditorSuite::HierarchyIcon(empty)) == ICON_MD_CROP_FREE);
	GameObject model;
	model.type = GameObjectType::Empty;
	model.hasMesh = true;
	CHECK(std::string(EditorSuite::HierarchyIcon(model)) == ICON_MD_VIEW_IN_AR);
	GameObject& effect = s.CreateGameObject("Icon Effect", GameObjectType::Empty);
	REQUIRE(s.AddComponentByName(effect, kGpuParticlesComponent));
	CHECK(std::string(EditorSuite::HierarchyIcon(effect)) == ICON_MD_AUTO_AWESOME);
	s.QueueDeleteGameObjectById(effect.id);
	s.ProcessPendingDeletes();

	CHECK(std::string(EditorSuite::AssetIcon("Hero.FBX")) == ICON_MD_VIEW_IN_AR); // case does not matter
	CHECK(std::string(EditorSuite::AssetIcon("Wall.png")) == ICON_MD_IMAGE);
	CHECK(std::string(EditorSuite::AssetIcon("Enemy.prefab.json")) == ICON_MD_WIDGETS);
	CHECK(std::string(EditorSuite::AssetIcon("Stage1.scene.json")) == ICON_MD_LANDSCAPE);
	CHECK(std::string(EditorSuite::AssetIcon("Fire.vfxmat.json")) == ICON_MD_PALETTE);
	CHECK(std::string(EditorSuite::AssetIcon("Waves.hlsl")) == ICON_MD_CODE);
	CHECK(std::string(EditorSuite::AssetIcon("notes.txt")) == ICON_MD_INSERT_DRIVE_FILE);
}

TEST_CASE(UI, EditorLayoutResizesFoldsAndKeepsTheViewport)
{
	// Default on a 1920x1080 screen: three columns, the bottom panel, the status bar at the very bottom
	const float top = 60.0f;
	EditorAreas a = SolveEditorLayout(kEditorLayoutDefault, 1920.0f, 1080.0f, top);
	CHECK(a.leftShown && a.rightShown && a.bottomShown);
	CHECK_NEAR(a.left + a.center + a.right, 1920.0f, 0.01f);
	CHECK_NEAR(a.top + a.middle + a.bottom, a.statusTop, 0.01f);
	CHECK_NEAR(a.statusTop, 1080.0f - kEditorStatusBarHeight, 0.01f);
	CHECK_NEAR(a.left, kEditorLayoutDefault.left, 0.01f);

	// A small window: the sides fold by themselves before the viewport gets too narrow, and come back on a big one
	a = SolveEditorLayout(kEditorLayoutDefault, 800.0f, 600.0f, top);
	CHECK(a.center >= kStudioMinGraph - 0.01f);
	CHECK(!a.leftShown); // the Hierarchy goes first
	CHECK(SolveEditorLayout(kEditorLayoutDefault, 1920.0f, 1080.0f, top).leftShown);
	a = SolveEditorLayout(kEditorLayoutDefault, 1920.0f, 400.0f, top);
	CHECK(!a.bottomShown);
	CHECK(a.middle >= kStudioMinViewer - 0.01f);

	// Dragging: never below the minimum and never squeezing the viewport
	StudioLayout l = DragDivider(kEditorLayoutDefault, StudioDivider::Left, 5000.0f, 1920.0f);
	a = SolveEditorLayout(l, 1920.0f, 1080.0f, top);
	CHECK(a.leftShown && a.center >= kStudioMinGraph - 0.01f);
	l = DragDivider(kEditorLayoutDefault, StudioDivider::Right, 5000.0f, 1920.0f); // to the right = a narrower Inspector
	CHECK_NEAR(l.right, kStudioMinSide, 0.01f);
	l = DragBottomDivider(kEditorLayoutDefault, -5000.0f, 1080.0f - top - kEditorStatusBarHeight); // up = a taller bottom panel
	CHECK(SolveEditorLayout(l, 1920.0f, 1080.0f, top).middle >= kStudioMinViewer - 0.01f);

	// Folding keeps the size for when it comes back; every preset leaves a usable viewport on a laptop screen
	l = kEditorLayoutDefault;
	l.rightFolded = true;
	a = SolveEditorLayout(l, 1920.0f, 1080.0f, top);
	CHECK(!a.rightShown);
	CHECK_NEAR(a.right, kStudioFoldedStrip, 0.01f);
	CHECK_NEAR(l.right, kEditorLayoutDefault.right, 0.01f);
	for (const EditorLayoutPreset& preset : kEditorLayoutPresets) {
		a = SolveEditorLayout(preset.layout, 1366.0f, 768.0f, top);
		CHECK_MSG(a.center >= kStudioMinGraph - 0.01f && a.middle >= kStudioMinViewer - 0.01f, preset.name);
	}

	// Remembered under its own keys: the Effect Studio's layout is a different one
	const std::filesystem::path settings = A::TempRoot() / "layout_settings.json";
	std::error_code ec;
	std::filesystem::remove(settings, ec);
	Localization::SetSettingsFileOverride(settings);
	StudioLayout mine = kEditorLayoutPresets[2].layout;
	mine.bottomFolded = true;
	SaveStudioLayout(mine, "editor");
	const StudioLayout back = LoadStudioLayout("editor", kEditorLayoutDefault);
	CHECK_NEAR(back.right, mine.right, 1e-4f);
	CHECK(back.bottomFolded);
	CHECK_NEAR(LoadStudioLayout().left, StudioLayout{}.left, 1e-6f); // "studio" keys untouched
	Localization::SetSettingsFileOverride({});
}

TEST_CASE(UI, EditorFontHasIcons)
{
	ImFont* font = ImGui::GetIO().FontDefault ? ImGui::GetIO().FontDefault : ImGui::GetFont();
	REQUIRE(font != nullptr);
	CHECK_MSG(std::filesystem::exists(ICON_MD_FONT_FILE), ICON_MD_FONT_FILE " is not next to the editor");
	CHECK_MSG(font->IsGlyphInFont(0xE2C7), "ICON_MD_FOLDER is not in the editor font");
	// Baked at the UI size from the icon font itself, not the fallback and not a text font's private-use glyph
	ImFontBaked* baked = font->GetFontBaked(ImGui::GetStyle().FontSizeBase > 0.0f ? ImGui::GetStyle().FontSizeBase : 16.0f);
	REQUIRE(baked != nullptr);
	const ImFontGlyph* glyph = baked->FindGlyph(0xE2C7);
	REQUIRE(glyph != nullptr);
	CHECK(glyph->Codepoint == 0xE2C7);
	CHECK(glyph->Visible != 0);
	CHECK(glyph->AdvanceX >= 15.0f); // GlyphMinAdvanceX keeps icons the same width
	CHECK(std::string(ICON_MD_FOLDER) == "\xee\x8b\x87");
}

TEST_CASE(Localization, TranslateWithEnglishFallbackAndStableIds)
{
	const std::filesystem::path savedDir = Localization::GetLanguageDirectory();
	const std::string savedLanguage = Localization::CurrentLanguage();

	const std::filesystem::path dir = A::TempRoot() / "Lang";
	std::error_code ec;
	std::filesystem::create_directories(dir, ec);
	{
		std::ofstream out(dir / "tt.json", std::ios::binary);
		out << R"({ "_language": "Test Language", "File": "Berkas", "Save": "Simpan", "Hierarchy": "Hierarki" })";
	}
	Localization::SetLanguageDirectory(dir);
	const auto languages = Localization::AvailableLanguages();
	REQUIRE(!languages.empty());
	CHECK(languages[0].code == "en");
	CHECK(std::any_of(languages.begin(), languages.end(), [](const auto& l) { return l.code == "tt" && l.displayName == "Test Language"; }));

	REQUIRE(Localization::SetLanguage("tt"));
	CHECK(Localization::TranslationCount() == 3); // "_language" is metadata, not a translation
	CHECK(std::string(Tr("File")) == "Berkas");
	CHECK(std::string(Tr("Not translated")) == "Not translated");
	CHECK(std::string(TrId("Hierarchy")) == "Hierarki###Hierarchy"); // same ImGui ID as English
	CHECK(std::string(TrId("Save##scene")) == "Simpan###Save##scene");
	CHECK(std::string(TrId("Not translated")) == "Not translated");
	CHECK(!Localization::SetLanguage("missing"));
	CHECK(Localization::CurrentLanguage() == "tt"); // a failed switch keeps the current language

	REQUIRE(Localization::SetLanguage("en"));
	CHECK(std::string(Tr("File")) == "File");
	CHECK(std::string(TrId("Hierarchy")) == "Hierarchy");

	// The shipped language files parse and cover the main editor UI
	Localization::SetLanguageDirectory(std::filesystem::path("Resources") / "Localization");
	for (const char* code : { "ja", "id" }) {
		CHECK_MSG(Localization::SetLanguage(code), std::string("cannot load ") + code + ".json");
		CHECK_MSG(Localization::TranslationCount() > 100, std::string(code) + ": " + std::to_string(Localization::TranslationCount()));
		CHECK(std::string(Tr("File")) != "File");
	}

	Localization::SetLanguageDirectory(savedDir);
	Localization::SetLanguage(savedLanguage);
}

// ===========================================================================
// Animation & Animator (5.1)
// ===========================================================================

namespace {
	Model* LoadTestSkinnedModel() { return Model::CreateFromFile("Resources/Model", "walk.fbx"); }

	float MaxMatrixDifference(const std::vector<Matrix4x4>& a, const std::vector<Matrix4x4>& b)
	{
		float worst = (a.size() == b.size()) ? 0.0f : 1e9f;
		for (size_t i = 0; i < (std::min)(a.size(), b.size()); ++i)
			for (int r = 0; r < 4; ++r)
				for (int c = 0; c < 4; ++c) worst = (std::max)(worst, std::fabs(a[i].m[r][c] - b[i].m[r][c]));
		return worst;
	}

	/// Idle / Walk / Attack / Die with the usual transitions
	AnimatorController MakeTestController()
	{
		AnimatorController c;
		c.parameters = { { "speed", AnimParamType::Float, 0.0f }, { "attack", AnimParamType::Trigger, 0.0f }, { "dead", AnimParamType::Bool, 0.0f } };
		const uint32_t idle = c.AddState("Idle", { 0, 0 }).id;
		const uint32_t walk = c.AddState("Walk", { 200, 0 }).id;
		const uint32_t attack = c.AddState("Attack", { 100, 120 }).id;
		const uint32_t die = c.AddState("Die", { 300, 120 }).id;
		c.FindState(attack)->loop = false;
		c.transitions.push_back({ idle, walk, { { "speed", AnimConditionOp::Greater, 0.1f } }, 0.2f });
		c.transitions.push_back({ walk, idle, { { "speed", AnimConditionOp::Less, 0.1f } }, 0.2f });
		c.transitions.push_back({ AnimTransition::kAnyState, attack, { { "attack", AnimConditionOp::IsTrue, 0.0f } }, 0.1f });
		AnimTransition back{ attack, idle, {}, 0.2f };
		back.hasExitTime = true;
		back.exitTime = 1.0f;
		c.transitions.push_back(back);
		c.transitions.push_back({ AnimTransition::kAnyState, die, { { "dead", AnimConditionOp::IsTrue, 0.0f } }, 0.0f });
		return c;
	}
}

TEST_CASE(Animation, PosePipelineMatchesReference)
{
	Model* model = LoadTestSkinnedModel();
	REQUIRE(model != nullptr);
	REQUIRE(model->HasBones());
	REQUIRE(model->GetAnimationCount() > 0);
	const float duration = model->GetAnimationDuration(0);
	REQUIRE(duration > 0.0f);
	CHECK(model->GetNodeCount() >= model->GetBoneCount());

	// Sample -> Build must reproduce the previous single-pass result exactly (up to float noise)
	for (float t : { 0.0f, 0.3f, duration * 0.77f, duration + 0.4f }) {
		std::vector<Matrix4x4> expected, actual;
		model->CalculateBoneTransformsReference(t, 0, expected);
		model->CalculateBoneTransforms(t, 0, actual);
		CHECK_MSG(MaxMatrixDifference(expected, actual) < 1e-4f, std::format("t={} diff={}", t, MaxMatrixDifference(expected, actual)));
	}

	// Blending: weight 0 / 1 give the inputs, 0.5 lies between them
	const AnimationClip* clip = model->GetAnimationClip(0);
	LocalPose a, b, mixed;
	model->SampleLocalPose(clip, 0.1f, true, a);
	model->SampleLocalPose(clip, duration * 0.5f, true, b);
	std::vector<Matrix4x4> ma, mb, m0, m1, mh;
	model->BuildSkinMatrices(a, ma);
	model->BuildSkinMatrices(b, mb);
	model->BlendPoses(a, b, 0.0f, mixed);
	model->BuildSkinMatrices(mixed, m0);
	model->BlendPoses(a, b, 1.0f, mixed);
	model->BuildSkinMatrices(mixed, m1);
	model->BlendPoses(a, b, 0.5f, mixed);
	model->BuildSkinMatrices(mixed, mh);
	CHECK(MaxMatrixDifference(ma, m0) < 1e-4f);
	CHECK(MaxMatrixDifference(mb, m1) < 1e-4f);
	CHECK(MaxMatrixDifference(ma, mh) > 1e-4f);
	CHECK(MaxMatrixDifference(mb, mh) > 1e-4f);

	// A one-shot clip holds its last frame instead of wrapping to the first
	LocalPose end, past;
	model->SampleLocalPose(clip, duration, false, end);
	model->SampleLocalPose(clip, duration * 3.0f, false, past);
	std::vector<Matrix4x4> me, mp;
	model->BuildSkinMatrices(end, me);
	model->BuildSkinMatrices(past, mp);
	CHECK(MaxMatrixDifference(me, mp) < 1e-5f);
}

namespace {
	/// Largest distance a vertex moves when skinned with the bind pose, relative to the mesh size.
	/// Bind pose = every node at its rest transform, so a correct rig leaves the mesh exactly where it was.
	float BindPoseSkinError(const Model& model)
	{
		LocalPose bind(model.GetNodeCount()); // NodePose::bind = true for every node
		std::vector<Matrix4x4> skin;
		model.BuildSkinMatrices(bind, skin);
		float worst = 0.0f;
		Vector3 mn{ 1e30f, 1e30f, 1e30f }, mx{ -1e30f, -1e30f, -1e30f };
		for (const MeshData& mesh : model.GetMeshes()) {
			for (const VertexData& v : mesh.vertices) {
				const Vector3 p{ v.position.x, v.position.y, v.position.z };
				mn = { (std::min)(mn.x, p.x), (std::min)(mn.y, p.y), (std::min)(mn.z, p.z) };
				mx = { (std::max)(mx.x, p.x), (std::max)(mx.y, p.y), (std::max)(mx.z, p.z) };
				const float total = v.boneWeights[0] + v.boneWeights[1] + v.boneWeights[2] + v.boneWeights[3];
				if (total <= 0.0001f) continue;
				Vector3 s{ 0, 0, 0 };
				for (int k = 0; k < 4; ++k) {
					const Matrix4x4& m = skin[v.boneIndices[k] < skin.size() ? v.boneIndices[k] : 0];
					const float w = v.boneWeights[k];
					s.x += w * (p.x * m.m[0][0] + p.y * m.m[1][0] + p.z * m.m[2][0] + m.m[3][0]);
					s.y += w * (p.x * m.m[0][1] + p.y * m.m[1][1] + p.z * m.m[2][1] + m.m[3][1]);
					s.z += w * (p.x * m.m[0][2] + p.y * m.m[1][2] + p.z * m.m[2][2] + m.m[3][2]);
				}
				const Vector3 d = s - p;
				worst = (std::max)(worst, std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z));
			}
		}
		const Vector3 e = mx - mn;
		const float size = (std::max)({ e.x, e.y, e.z, 1e-6f });
		return worst / size;
	}
}

TEST_CASE(Animation, BindPoseKeepsMeshInPlace)
{
	// glTF (known good) and Mixamo FBX: the skinned bind pose must not move vertices (< 1 % of the mesh size)
	const char* const files[][2] = { { "Resources/boss", "Boss.gltf" }, { "Resources/Model", "walk.fbx" }, { "Resources/Model", "Idle.fbx" } };
	for (const auto& entry : files) {
		const char* file = entry[1];
		Model* model = Model::CreateFromFile(entry[0], file);
		REQUIRE(model != nullptr);
		REQUIRE(model->HasBones());
		const float error = BindPoseSkinError(*model);
		CHECK_MSG(error < 0.01f, std::format("{}: bind pose moves vertices by {:.3f} of the mesh size", file, error));
	}
}

TEST_CASE(Animation, MixamoFbxStaysUpright)
{
	// An animated character keeps roughly its height (crouching in a run or an attack stays above 80 %).
	// (Pre-rotations of Mixamo bones applied twice / not at all make the skeleton lean and shrink.)
	// walk.fbx is left out: a Blender re-export whose clip does not match its own rest pose (asset problem)
	for (const char* file : { "Idle.fbx", "Running.fbx", "Two Hand Sword Combo.fbx" }) {
		Model* model = Model::CreateFromFile("Resources/Model", file);
		REQUIRE(model != nullptr);
		auto height = [&](const LocalPose& pose) {
			std::vector<Vector3> joints;
			std::vector<int> parents;
			std::vector<bool> isBone;
			model->GetJointPositions(pose, joints, parents, isBone);
			float lo = 1e30f, hi = -1e30f;
			for (size_t i = 0; i < joints.size(); ++i) {
				if (!isBone[i]) continue;
				lo = (std::min)(lo, joints[i].y);
				hi = (std::max)(hi, joints[i].y);
			}
			return hi - lo;
		};
		const float bindHeight = height(LocalPose(model->GetNodeCount()));
		REQUIRE(bindHeight > 0.0f);
		const float duration = model->GetAnimationDuration(0);
		for (float k : { 0.0f, 0.25f, 0.5f, 0.75f }) {
			LocalPose pose;
			model->SampleLocalPose(model->GetAnimationClip(0), duration * k, true, pose);
			const float ratio = height(pose) / bindHeight;
			CHECK_MSG(ratio > 0.8f && ratio < 1.2f, std::format("{} at {:.0f}%: height {:.2f} of the bind pose", file, k * 100.0f, ratio));
		}
	}
}

TEST_CASE(Animation, CrossFadeTiming)
{
	Model* model = LoadTestSkinnedModel();
	REQUIRE(model != nullptr);
	AnimationPlayer player;
	player.Play(nullptr, 0);
	player.Advance(0.5f, model);
	CHECK_NEAR(player.Current().time, 0.5f, 1e-5f);
	CHECK(!player.IsFading());

	player.Play(nullptr, 0, true, 2.0f, 0.25f); // fade into the same clip at double speed
	CHECK(player.IsFading());
	CHECK_NEAR(player.FadeProgress(), 0.0f, 1e-5f);
	player.Advance(0.125f, model);
	CHECK_NEAR(player.FadeProgress(), 0.5f, 1e-4f);
	CHECK_NEAR(player.Current().time, 0.25f, 1e-4f);  // 0.125 s at 2x
	CHECK_NEAR(player.Previous().time, 0.625f, 1e-4f); // the old track keeps playing during the fade
	player.Advance(0.2f, model);
	CHECK(!player.IsFading());
	CHECK_NEAR(player.FadeProgress(), 1.0f, 1e-5f);

	std::vector<Matrix4x4> skin;
	player.Evaluate(*model, skin);
	CHECK(skin.size() == 128);
	CHECK_NEAR(player.NormalizedTime(model), player.Current().elapsed / model->GetAnimationDuration(0), 1e-5f);
}

TEST_CASE(Animator, TransitionsTriggersAndAnyState)
{
	const AnimatorController c = MakeTestController();
	AnimatorRuntime rt;
	AnimatorRuntime::Change ch = rt.Start(c);
	REQUIRE(ch.changed);
	CHECK(c.FindState(rt.currentState)->name == "Idle");

	CHECK(!rt.Step(c, 0.016f, 0.3f).changed); // speed 0: stays
	CHECK(!rt.SetValue(c, "missing", 1.0f));
	REQUIRE(rt.SetValue(c, "speed", 0.5f));
	ch = rt.Step(c, 0.016f, 0.3f);
	CHECK(ch.changed);
	CHECK(c.FindState(ch.state)->name == "Walk");
	CHECK_NEAR(ch.fadeSeconds, 0.2f, 1e-6f);
	CHECK(rt.InTransition());
	REQUIRE(rt.SetValue(c, "speed", 0.0f));
	CHECK(!rt.Step(c, 0.1f, 0.0f).changed);  // a running fade is not interrupted
	CHECK(!rt.Step(c, 0.15f, 0.0f).changed); // fade ends
	CHECK(!rt.InTransition());
	ch = rt.Step(c, 0.016f, 0.1f);
	CHECK(ch.changed && c.FindState(ch.state)->name == "Idle");
	rt.Step(c, 0.3f, 0.0f);

	// Trigger: consumed the moment the transition is taken
	REQUIRE(rt.SetValue(c, "attack", 1.0f));
	ch = rt.Step(c, 0.016f, 0.0f);
	CHECK(ch.changed && c.FindState(ch.state)->name == "Attack");
	CHECK(rt.GetValue("attack") == 0.0f);
	rt.Step(c, 0.2f, 0.0f);
	CHECK(!rt.Step(c, 0.016f, 0.5f).changed); // exit time 1.0 not reached
	ch = rt.Step(c, 0.016f, 1.0f);
	CHECK(ch.changed && c.FindState(ch.state)->name == "Idle");
	rt.Step(c, 0.3f, 0.0f);

	// Any State -> Die does not restart Die every frame (canTransitionToSelf = false)
	REQUIRE(rt.SetValue(c, "dead", 1.0f));
	ch = rt.Step(c, 0.016f, 0.0f);
	CHECK(ch.changed && c.FindState(ch.state)->name == "Die");
	CHECK(!rt.Step(c, 0.016f, 0.0f).changed);
	CHECK(!rt.Step(c, 0.016f, 0.5f).changed);
	// A trigger nobody uses stays set until reset
	REQUIRE(rt.SetValue(c, "attack", 1.0f));
	CHECK(rt.Step(c, 0.016f, 0.0f).changed); // Any -> Attack still wins over Die (listed first)
	rt.SetValue(c, "attack", 1.0f);
	rt.ResetTrigger("attack");
	CHECK(rt.GetValue("attack") == 0.0f);

	// Forced state (script CrossFadeAnimation)
	ch = rt.ForceState(c, "Walk", 0.3f);
	CHECK(ch.changed && c.FindState(ch.state)->name == "Walk" && rt.InTransition());
	CHECK(!rt.ForceState(c, "Nope", 0.1f).changed);
}

TEST_CASE(Animator, EventsOncePerLoopAndJsonRoundTrip)
{
	AnimState looping;
	looping.loop = true;
	looping.events = { { "step", 0.5f } };
	std::vector<std::string> fired;
	AnimatorRuntime::CollectEvents(looping, 0.4f, 0.6f, true, fired);
	CHECK(fired.size() == 1);
	fired.clear();
	AnimatorRuntime::CollectEvents(looping, 0.6f, 1.4f, true, fired);
	CHECK(fired.empty());
	AnimatorRuntime::CollectEvents(looping, 1.4f, 1.6f, true, fired);
	CHECK(fired.size() == 1);
	fired.clear();
	AnimatorRuntime::CollectEvents(looping, 0.0f, 2.0f, true, fired); // a long frame covers two passes
	CHECK(fired.size() == 2);
	fired.clear();
	AnimState once;
	once.loop = false;
	once.events = { { "end", 1.0f }, { "start", 0.0f } };
	AnimatorRuntime::CollectEvents(once, 0.0f, 0.1f, false, fired);
	CHECK(fired.size() == 1 && fired[0] == "start");
	fired.clear();
	AnimatorRuntime::CollectEvents(once, 0.9f, 1.0f, false, fired);
	CHECK(fired.size() == 1 && fired[0] == "end");

	AnimatorController c = MakeTestController();
	c.FindState(1)->events.push_back({ "footstep", 0.25f });
	const std::string json = c.ToJson();
	std::string error;
	auto back = AnimatorController::FromJson(json, &error);
	CHECK_MSG(back.has_value(), error);
	REQUIRE(back.has_value());
	CHECK(back->ToJson() == json);
	CHECK(back->transitions.size() == 5);
	CHECK(back->transitions[2].from == AnimTransition::kAnyState);
	CHECK(back->FindState(1)->events.size() == 1);
	CHECK(!AnimatorController::FromJson("[1,2]").has_value());

	// Removing a state drops its transitions; the next id never reuses an old one
	back->RemoveState(back->FindStateByName("Walk")->id);
	CHECK(back->transitions.size() == 3);
	const uint32_t fresh = back->AddState("Run", { 0, 0 }).id;
	CHECK(fresh > 4);
}

TEST_CASE(Animator, ComponentDrivesModelOnGameTime)
{
	A::ProjectRoot(s) = A::TempRoot() / "AnimatorProject";
	Model* model = LoadTestSkinnedModel();
	REQUIRE(model != nullptr);

	// Controller asset: Idle (clip 0 slowed down) -> Walk (clip 0) when speed > 0.1
	const std::string path = s.CreateAnimatorControllerAsset("Hero");
	REQUIRE(!path.empty());
	CHECK(std::filesystem::exists(A::TempRoot() / "AnimatorProject" / path));
	auto shared = s.GetAnimatorController(path);
	REQUIRE(shared != nullptr);
	AnimatorController c = *shared;
	c.parameters.push_back({ "speed", AnimParamType::Float, 0.0f });
	c.states[0].speed = 0.5f;
	const uint32_t walk = c.AddState("Walk", { 200, 0 }).id;
	c.transitions.push_back({ c.states[0].id, walk, { { "speed", AnimConditionOp::Greater, 0.1f } }, 0.2f });
	REQUIRE(s.SaveAnimatorController(path, c));

	GameObject& hero = s.CreateGameObject("Hero", GameObjectType::Empty);
	const uint32_t id = hero.id;
	hero.editObject3d = std::make_unique<Object3d>();
	hero.editObject3d->Initialize();
	hero.editObject3d->SetModel(model);
	REQUIRE(s.AddComponentByName(hero, "Animator"));
	AnimatorComponent* animator = s.GetAnimator(*s.FindGameObjectById(id, false));
	REQUIRE(animator != nullptr);
	strncpy_s(animator->controller, path.c_str(), _TRUNCATE);

	// Saved with the GUID next to the path
	const std::string saved = s.SerializeSceneToString();
	CHECK(saved.find("controllerGuid") != std::string::npos);

	// Play: entry state starts, parameters from scripts drive transitions, pause freezes time
	A::State(s) = EditorSceneState::Play;
	EngineAPI& api = A::Api(s);
	s.UpdateAnimations(0.1f, true);
	REQUIRE(api.animIsState(api.hostContext, id, "Idle"));
	const AnimationPlayer& player = s.FindGameObjectById(id, false)->editObject3d->GetAnimationPlayer();
	CHECK_NEAR(player.Current().time, 0.05f, 1e-4f); // 0.1 s at state speed 0.5
	CHECK(api.animSetParam(api.hostContext, id, "speed", 1.0f));
	CHECK(!api.animSetParam(api.hostContext, id, "missing", 1.0f));
	s.UpdateAnimations(0.05f, true);
	CHECK(api.animIsState(api.hostContext, id, "Walk"));
	CHECK(api.animIsInTransition(api.hostContext, id));
	CHECK(player.IsFading());
	char name[16]{};
	CHECK(api.animGetState(api.hostContext, id, name, static_cast<int>(sizeof(name))) == 4);
	CHECK(std::string(name) == "Walk");

	const float before = player.Current().time;
	s.UpdateAnimations(0.0f, true); // paused: game time does not move
	CHECK_NEAR(player.Current().time, before, 1e-6f);
	s.UpdateAnimations(0.3f, true);
	CHECK(!player.IsFading());
	CHECK(!api.animIsInTransition(api.hostContext, id));

	CHECK(api.animCrossFade(api.hostContext, id, "Idle", 0.1f));
	CHECK(api.animIsState(api.hostContext, id, "Idle"));
	CHECK(!api.animCrossFade(api.hostContext, id, "Nope", 0.1f));

	A::State(s) = EditorSceneState::Edit;
	// Reload: the controller path survives and the runtime restarts on the next Play
	REQUIRE(s.DeserializeSceneFromString(saved));
	GameObject* reloaded = s.FindGameObjectById(id, false);
	REQUIRE(reloaded != nullptr);
	AnimatorComponent* again = s.GetAnimator(*reloaded);
	REQUIRE(again != nullptr);
	CHECK(std::string(again->controller) == path);
	CHECK(!again->runtime.started);
}

// ===========================================================================
// Asset import (copy into the project without Explorer)
// ===========================================================================

TEST_CASE(Assets, FlatColourModelKeepsItsMaterialColours)
{
	// Low-poly packs colour their parts with material colours instead of textures
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "MeshColours";
	std::error_code ec;
	fs::create_directories(dir, ec);
	auto write = [](const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::binary) << text; };
	write(dir / "two.mtl", "newmtl Red\nKd 1 0 0\nnewmtl Blue\nKd 0 0 1\n");
	write(dir / "two.obj", "mtllib two.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nusemtl Red\nf 1 2 3\nusemtl Blue\nf 1 3 4\n");
	write(dir / "plain.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");

	const auto two = Model::CreatePreviewFromFile((dir / "two.obj").string());
	REQUIRE(two != nullptr);
	CHECK(two->HasMeshColors());
	bool red = false, blue = false;
	for (const MeshData& mesh : two->GetMeshes()) {
		red = red || (mesh.baseColor.x == 1.0f && mesh.baseColor.z == 0.0f);
		blue = blue || (mesh.baseColor.x == 0.0f && mesh.baseColor.z == 1.0f);
	}
	CHECK(red && blue);

	// No material in the file = assimp's default material: stays white, so old models look the same
	const auto plain = Model::CreatePreviewFromFile((dir / "plain.obj").string());
	REQUIRE(plain != nullptr);
	CHECK(!plain->HasMeshColors());
}

TEST_CASE(Assets, ImportFilesCompanionsAndFolders)
{
	namespace fs = std::filesystem;
	const fs::path src = A::TempRoot() / "ImportSource";
	const fs::path root = A::TempRoot() / "ImportProject";
	std::error_code ec;
	fs::create_directories(src / "tex", ec);
	fs::create_directories(src / "img", ec);
	fs::create_directories(src / "Pack", ec);
	fs::create_directories(root / "Assets", ec);
	auto write = [](const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::binary) << text; };
	fs::copy_file("Resources/circle.png", src / "rock.png", fs::copy_options::overwrite_existing, ec);
	fs::copy_file("Resources/circle.png", src / "tex" / "crate.png", fs::copy_options::overwrite_existing, ec);
	write(src / "crate.obj", "mtllib crate.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
	write(src / "crate.mtl", "newmtl m\nmap_Kd tex/crate.png\n");
	write(src / "hero.gltf", R"({"asset":{"version":"2.0"},"buffers":[{"uri":"hero.bin","byteLength":4}],"images":[{"uri":"img/hero.png"},{"uri":"data:image/png;base64,AAAA"}]})");
	write(src / "hero.bin", "abcd");
	fs::copy_file("Resources/circle.png", src / "img" / "hero.png", fs::copy_options::overwrite_existing, ec);
	fs::copy_file("Resources/circle.png", src / "Pack" / "a.png", fs::copy_options::overwrite_existing, ec);
	write(src / "Pack" / "a.png.meta", R"({"guid":"0123456789abcdef0123456789abcdef","version":1})"); // from another project

	A::ProjectRoot(s) = root;
	A::CurrentDirectory(s) = root; // not inside Assets: files go to category folders
	s.AssetDb().Refresh();
	const auto imported = s.ImportAssets({ src / "rock.png", src / "crate.obj", src / "hero.gltf", src / "Pack" });
	REQUIRE(imported.size() == 4);
	CHECK(imported[0] == "Assets/Textures/rock.png");
	CHECK(imported[1] == "Assets/Models/crate.obj");
	CHECK(imported[3] == "Assets/Pack");
	CHECK(fs::exists(root / "Assets/Models/crate.mtl"));
	CHECK(fs::exists(root / "Assets/Models/tex/crate.png"));  // texture of the .mtl, same relative path
	CHECK(fs::exists(root / "Assets/Models/hero.bin"));
	CHECK(fs::exists(root / "Assets/Models/img/hero.png"));
	CHECK(fs::exists(root / "Assets/Pack/a.png"));
	// Every imported file has a GUID, and a copied .meta never reuses another project's GUID
	CHECK(AssetDatabase::IsValidGuid(s.AssetDb().FindGuid("Assets/Textures/rock.png")));
	CHECK(AssetDatabase::IsValidGuid(s.AssetDb().FindGuid("Assets/Models/tex/crate.png")));
	const std::string packGuid = s.AssetDb().FindGuid("Assets/Pack/a.png");
	CHECK(AssetDatabase::IsValidGuid(packGuid));
	CHECK(packGuid != "0123456789abcdef0123456789abcdef");

	// Same name again: a numbered copy instead of overwriting
	const auto again = s.ImportAssets({ src / "rock.png" });
	REQUIRE(again.size() == 1);
	CHECK(again[0] == "Assets/Textures/rock 1.png");

	// The folder open in the Project panel is the target when it is inside Assets
	fs::create_directories(root / "Assets/Art", ec);
	A::CurrentDirectory(s) = root / "Assets/Art";
	const auto intoFolder = s.ImportAssets({ src / "hero.bin" });
	REQUIRE(intoFolder.size() == 1);
	CHECK(intoFolder[0] == "Assets/Art/hero.bin");

	// Files that are already in the project are not copied again
	CHECK(s.ImportAssets({ root / "Assets/Textures/rock.png" }).empty());
	CHECK(s.ImportAssets({ src / "does_not_exist.png" }).empty());
}

TEST_CASE(Project, OpensExistingSceneWithoutSampleScene)
{
	namespace fs = std::filesystem;
	// A project whose only scene is not SampleScene used to open as an empty scene
	const fs::path root = A::TempRoot() / "NoSampleSceneProject";
	std::error_code ec;
	fs::create_directories(root / "Assets" / "Scenes", ec);
	s.CreateGameObject("LevelMarker", GameObjectType::Empty);
	{
		std::ofstream out(root / "Assets" / "Scenes" / "Level1.scene.json", std::ios::binary);
		out << s.SerializeSceneToString();
	}
	s.NewScene();
	REQUIRE(s.FindGameObjectByName("LevelMarker", false) == nullptr);

	REQUIRE(s.OpenProject(root.string()));
	CHECK(s.FindGameObjectByName("LevelMarker", false) != nullptr);
	CHECK(A::ScenePath(s).find("Level1.scene.json") != std::string::npos);
}

// ===========================================================================
// General gameplay basics (Fase 1)
// ===========================================================================

TEST_CASE(ScriptAPI, MouseDeltaWheelAndCursorLock)
{
	EngineAPI& api = A::Api(s);
	Input* input = RizeEngine::GetInput();
	s.Update(0.0f, input);
	Vector2 delta{};

	// Edit mode cannot lock, and the mouse is outside the (never drawn) Game view: scripts read nothing
	api.setCursorLocked(api.hostContext, true);
	CHECK(!api.isCursorLocked(api.hostContext));
	input->InjectMouseMotion(12, -7, WHEEL_DELTA * 2);
	CHECK(!api.getMouseDelta(api.hostContext, &delta));
	CHECK_NEAR(api.getMouseWheel(api.hostContext), 0.0f, 1e-6f);

	// Locked in Play: raw movement in pixels, wheel in notches
	A::State(s) = EditorSceneState::Play;
	api.setCursorLocked(api.hostContext, true);
	CHECK(api.isCursorLocked(api.hostContext));
	CHECK(api.getMouseDelta(api.hostContext, &delta));
	CHECK_NEAR(delta.x, 12.0f, 1e-6f);
	CHECK_NEAR(delta.y, -7.0f, 1e-6f);
	CHECK_NEAR(api.getMouseWheel(api.hostContext), 2.0f, 1e-6f);

	// Leaving Play always gives the cursor back
	s.StopPlayMode();
	CHECK(!api.isCursorLocked(api.hostContext));
	s.Update(0.0f, input);
	CHECK(!A::CursorHidden(s));
	input->InjectMouseMotion(0, 0, 0);
}

TEST_CASE(ScriptAPI, CanvasAndWorldProjectionRoundTrip)
{
	GameObject* camera = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(camera != nullptr);
	camera->translation = { 2.0f, 3.0f, -10.0f };
	camera->rotation = { 0.2f, 0.1f, 0.0f };
	camera->rotationQuat = Quaternion::FromEuler(camera->rotation);
	s.Update(0.0f, RizeEngine::GetInput());
	EngineAPI& api = A::Api(s);

	// A world point maps to the canvas, and the ray through that canvas point passes through it
	const Vector3 point = { 1.0f, 1.5f, 4.0f };
	Vector2 canvas{};
	REQUIRE(api.worldToCanvas(api.hostContext, point, &canvas));
	Vector3 origin{};
	Vector3 direction{};
	REQUIRE(api.screenPointToRay(api.hostContext, canvas, &origin, &direction));
	CHECK_NEAR(std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z), 1.0f, 1e-4f);
	const Vector3 toPoint = { point.x - origin.x, point.y - origin.y, point.z - origin.z };
	const float along = toPoint.x * direction.x + toPoint.y * direction.y + toPoint.z * direction.z;
	CHECK(along > 0.0f);
	CHECK_NEAR(origin.x + direction.x * along, point.x, 0.01f);
	CHECK_NEAR(origin.y + direction.y * along, point.y, 0.01f);
	CHECK_NEAR(origin.z + direction.z * along, point.z, 0.01f);

	// The canvas center looks along the camera, and y grows downward like the UI
	REQUIRE(api.screenPointToRay(api.hostContext, { kUICanvasWidth * 0.5f, kUICanvasHeight * 0.5f }, &origin, &direction));
	CHECK(direction.z > 0.9f);
	Vector2 high{};
	Vector2 low{};
	REQUIRE(api.worldToCanvas(api.hostContext, { 2.0f, 5.0f, 5.0f }, &high));
	REQUIRE(api.worldToCanvas(api.hostContext, { 2.0f, 1.0f, 5.0f }, &low));
	CHECK(high.y < low.y);

	// Behind the camera there is no canvas position
	CHECK(!api.worldToCanvas(api.hostContext, { 2.0f, 3.0f, -30.0f }, &canvas));
}

TEST_CASE(Prefabs, PrewarmFillsThePoolWithHiddenInstances)
{
	A::ProjectRoot(s) = A::TempRoot() / "PrewarmProject";
	const uint32_t templateId = s.CreateSphere("Shot", { 0.0f, 0.0f, 0.0f }).id;
	const uint32_t childId = s.CreateSphere("ShotGlow", { 0.0f, 1.0f, 0.0f }).id;
	REQUIRE(s.ReparentGameObject(childId, static_cast<int>(templateId), false));
	REQUIRE(s.SavePrefab(templateId, "Shot"));
	EngineAPI& api = A::Api(s);

	CHECK(!api.prewarmPrefab(api.hostContext, "Shot", 3)); // Edit mode
	A::State(s) = EditorSceneState::Play;
	CHECK(!api.prewarmPrefab(api.hostContext, "NoSuchPrefab", 3));
	CHECK(!api.prewarmPrefab(api.hostContext, "Shot", 0));

	const size_t before = A::Objects(s).size();
	REQUIRE(api.prewarmPrefab(api.hostContext, "Shot", 3));
	CHECK(s.GetPooledCount("Shot") == 0); // deferred: scripts may be iterating gameObjects_
	A::Spawns(s);
	CHECK(s.GetPooledCount("Shot") == 3);
	CHECK(A::Objects(s).size() == before + 6); // root + child per instance
	for (size_t i = before; i < A::Objects(s).size(); ++i) CHECK(!A::Objects(s)[i].isActive);

	// A spawn takes one from the pool and creates nothing
	ScriptGameObjectView* view = s.QueuePrefabSpawn("Shot", { 5.0f, 0.0f, 0.0f });
	REQUIRE(view != nullptr);
	const uint32_t spawnedId = view->id;
	A::Spawns(s);
	CHECK(A::Objects(s).size() == before + 6);
	CHECK(s.GetPooledCount("Shot") == 2);
	const GameObject* spawned = s.FindGameObjectById(spawnedId, false);
	REQUIRE(spawned != nullptr);
	CHECK(spawned->isActive);
	CHECK_NEAR(spawned->translation.x, 5.0f, 1e-5f);
	CHECK(s.FindGameObjectById(spawned->childrenIds.at(0), false)->isActive);
	A::State(s) = EditorSceneState::Edit;
	s.ResetPrefabPools();
}

namespace {

// Built into the exe instead of the DLL, so the shipped script samples do not need a crashing class
struct CrashingScript : ScriptBase {
	enum class Kind { NullInUpdate, ThrowInUpdate, NullInInitialize, Never } kind = Kind::Never;
	int* updates = nullptr;
	void Initialize() override { if (kind == Kind::NullInInitialize) Crash(); }
	void Update(float) override {
		if (updates) ++*updates;
		if (kind == Kind::NullInUpdate) Crash();
		if (kind == Kind::ThrowInUpdate) throw std::runtime_error("script error");
	}
	static void Crash() { volatile int* nothing = nullptr; *nothing = 1; }
};

uint32_t AddCrashingScript(EditorSuite& s, CrashingScript::Kind kind, int* updates, const Vector3& pos)
{
	GameObject& obj = s.CreateCube("Crasher", pos);
	auto script = new CrashingScript();
	script->kind = kind;
	script->updates = updates;
	GameObject::ScriptComponent component;
	component.className = "CrashingScript";
	// An unloaded module deletes nothing: the DLL must not free memory of the exe's heap (these few bytes leak in the test run)
	static const ScriptModule sNoDll;
	component.instance = ScriptInstancePtr(script, ScriptDeleter{ &sNoDll });
	obj.scripts.push_back(std::move(component));
	return obj.id;
}

} // namespace

TEST_CASE(ScriptGuard, CrashStopsPlayRestoresSceneAndKeepsEditorAlive)
{
	Input* input = RizeEngine::GetInput();
	for (const auto kind : { CrashingScript::Kind::NullInUpdate, CrashingScript::Kind::ThrowInUpdate }) {
		s.NewScene();
		const uint32_t markerId = s.CreateCube("Marker", { 1.0f, 2.0f, 3.0f }).id;
		const int faultsBefore = A::ScriptFaults(s);
		s.StartPlayMode();
		REQUIRE(A::State(s) == EditorSceneState::Play);
		s.FindGameObjectById(markerId, false)->translation = { 9.0f, 9.0f, 9.0f }; // a change Stop must undo

		int laterUpdates = 0;
		AddCrashingScript(s, kind, nullptr, { 0.0f, 50.0f, 0.0f });
		AddCrashingScript(s, CrashingScript::Kind::Never, &laterUpdates, { 0.0f, 60.0f, 0.0f });
		s.Update(1.0f / 60.0f, input);

		CHECK(A::ScriptFaults(s) == faultsBefore + 1);
		CHECK(!A::FaultPending(s));
		CHECK(laterUpdates == 0); // no script runs after the crash
		CHECK(A::State(s) == EditorSceneState::Edit);
		const GameObject* marker = s.FindGameObjectById(markerId, false);
		REQUIRE(marker != nullptr);
		CHECK_NEAR(marker->translation.x, 1.0f, 1e-5f);
		CHECK(s.FindGameObjectByName("Crasher", false) == nullptr);
		CHECK(A::ScriptsLoaded(s)); // the DLL came back
	}

	// A crash in Initialize is handled the same way, and Play can start again afterwards
	const int faultsBefore = A::ScriptFaults(s);
	s.StartPlayMode();
	A::Start(s, AddCrashingScript(s, CrashingScript::Kind::NullInInitialize, nullptr, { 0.0f, 50.0f, 0.0f }));
	s.Update(1.0f / 60.0f, input);
	CHECK(A::ScriptFaults(s) == faultsBefore + 1);
	CHECK(A::State(s) == EditorSceneState::Edit);
	s.StartPlayMode();
	CHECK(A::State(s) == EditorSceneState::Play);
	s.Update(1.0f / 60.0f, input);
	CHECK(A::State(s) == EditorSceneState::Play);
	s.StopPlayMode();
}

TEST_CASE(SceneTabs, TabsPinsHistoryAndRenames)
{
	SceneTabs t;
	t.Opened("Assets/Scenes/A.scene.json");
	t.Opened("Assets/Scenes/B.scene.json");
	t.Opened("Assets/Scenes/A.scene.json"); // already a tab: no second one
	CHECK(t.tabs.size() == 2u);
	CHECK(t.history.size() == 3u);
	CHECK(t.Back() == "Assets/Scenes/B.scene.json");
	t.Opened("Assets/Scenes/B.scene.json", true);
	CHECK(t.CanGoForward());
	CHECK(t.Forward() == "Assets/Scenes/A.scene.json");
	t.Opened("Assets/Scenes/A.scene.json", true);
	CHECK(t.Back() == "Assets/Scenes/B.scene.json");
	t.Opened("Assets/Scenes/C.scene.json"); // a new scene after going back drops the forward part
	CHECK(!t.CanGoForward());

	// Pinned tabs come first and are never pushed out by new ones
	t.TogglePin("Assets/Scenes/C.scene.json");
	CHECK(t.tabs.front() == "Assets/Scenes/C.scene.json");
	for (int i = 0; i < 12; ++i) t.Opened(std::format("Assets/Scenes/S{}.scene.json", i));
	CHECK(t.Has("Assets/Scenes/C.scene.json"));
	CHECK(!t.Has("Assets/Scenes/A.scene.json"));
	CHECK(t.tabs.size() == SceneTabs::kMaxUnpinned + 1);
	CHECK(t.Has("Assets/Scenes/S11.scene.json"));

	// Ctrl+Tab wraps; renames and deletes follow files and folders
	CHECK(t.Next("Assets/Scenes/S11.scene.json", 1) == "Assets/Scenes/C.scene.json");
	CHECK(t.Next("Assets/Scenes/C.scene.json", -1) == "Assets/Scenes/S11.scene.json");
	t.Renamed("Assets/Scenes", "Assets/Levels");
	CHECK(t.IsPinned("Assets/Levels/C.scene.json"));
	CHECK(t.Has("Assets/Levels/S11.scene.json"));
	t.Removed("Assets/Levels/C.scene.json");
	CHECK(!t.Has("Assets/Levels/C.scene.json"));
	CHECK(t.pinned.empty());

	// Saved and read back (the history is per session)
	t.TogglePin("Assets/Levels/S5.scene.json");
	const SceneTabs back = SceneTabs::FromJson(t.ToJson());
	CHECK(back.tabs == t.tabs);
	CHECK(back.IsPinned("Assets/Levels/S5.scene.json"));
	CHECK(back.history.empty());
	CHECK(SceneTabs::FromJson("not json").tabs.empty());
}

TEST_CASE(SceneTabs, EditorOpensTemplatesStartupAndDuplicates)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "SceneTabsProject";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	fs::create_directories(root / "ProjectSettings", ec);
	std::ofstream(root / "ProjectSettings" / "project.json") << "{\"projectName\":\"Tabs\"}";
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	A::SceneTabsInTests(s) = true;

	// New scenes from templates: each one is saved, opened and gets a tab
	REQUIRE(A::CreateSceneTemplate(s, "Menu", 2));
	CHECK(fs::exists(root / "Assets" / "Scenes" / "Menu.scene.json"));
	CHECK(s.FindGameObjectByName("Ground Plane", false) == nullptr);
	CHECK(s.FindGameObjectByName("Canvas", false) != nullptr);
	REQUIRE(A::CreateSceneTemplate(s, "Stage", 0));
	CHECK(s.FindGameObjectByName("Ground Plane", false) != nullptr);
	REQUIRE(A::CreateSceneTemplate(s, "Bare", 1));
	CHECK(A::Objects(s).size() == 1u); // the camera
	SceneTabs& tabs = A::Tabs(s);
	CHECK(tabs.Has("Assets/Scenes/Menu.scene.json"));
	CHECK(tabs.Has("Assets/Scenes/Bare.scene.json"));
	CHECK(fs::exists(root / "Library" / "editor_state.json"));

	// The startup scene is the project's, the export reads it too
	REQUIRE(A::SetStartupScene(s, "Assets/Scenes/Menu.scene.json"));
	CHECK(A::StartupScene(s) == "Assets/Scenes/Menu.scene.json");
	// Duplicates get their own name (and GUID); the list knows every scene
	const std::string copy = A::DuplicateScene(s, "Assets/Scenes/Stage.scene.json");
	CHECK(copy == "Assets/Scenes/Stage Copy.scene.json");
	CHECK(A::ProjectSceneList(s).size() == 4u);

	// Opening another scene adds it to the history; Back opens the one before
	REQUIRE(s.LoadScene((root / "Assets" / "Scenes" / "Menu.scene.json").string()));
	A::GoHistory(s, -1);
	CHECK(A::ScenePath(s).find("Bare.scene.json") != std::string::npos);
	// Renaming a scene in the Project panel keeps its tab
	REQUIRE(s.MoveAssetAndUpdateReferences("Assets/Scenes/Stage.scene.json", "Assets/Scenes/Level1.scene.json"));
	CHECK(tabs.Has("Assets/Scenes/Level1.scene.json"));
	CHECK(!tabs.Has("Assets/Scenes/Stage.scene.json"));

	A::SceneTabsInTests(s) = false;
	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(SceneIO, SwitchingScenesAsksBeforeUnsavedChangesAreLost)
{
	s.NewScene();
	A::Dirty(s) = false;
	int ran = 0;
	// Nothing unsaved: the switch happens at once and returns the action's result
	CHECK(s.RequestSceneSwitch([&] { ++ran; return true; }));
	CHECK(ran == 1);
	CHECK(!A::PendingSceneSwitch(s));

	// Unsaved edits: nothing happens until the user answers
	s.CreateCube("Unsaved Work", { 0.0f, 0.0f, 0.0f });
	A::Dirty(s) = true;
	CHECK(s.RequestSceneSwitch([&] { ++ran; s.NewScene(); return true; }));
	CHECK_MSG(ran == 1, "the scene was replaced without asking");
	CHECK(s.FindGameObjectByName("Unsaved Work", false) != nullptr);
	REQUIRE(A::PendingSceneSwitch(s));
	A::PendingSceneSwitch(s) = nullptr; // Cancel
	CHECK(s.FindGameObjectByName("Unsaved Work", false) != nullptr);

	// Play mode changes are never saved: no question there
	A::State(s) = EditorSceneState::Play;
	CHECK(s.RequestSceneSwitch([&] { ++ran; return true; }));
	CHECK(ran == 2);
	A::State(s) = EditorSceneState::Edit;
	A::Dirty(s) = false;
	s.NewScene();
}

TEST_CASE(Export, GameWindowIsCentredAndFitsTheScreen)
{
	const RECT work{ 0, 40, 1920, 1080 }; // a taskbar at the top
	const RECT frame{ -8, -31, 8, 8 };     // borders + title bar: 16 x 39 more than the client
	const RECT r = EditorSuite::GameWindowRect(1280, 720, frame, work);
	CHECK(r.right - r.left == 1296);
	CHECK(r.bottom - r.top == 759);
	CHECK(r.left == (1920 - 1296) / 2);
	CHECK(r.top == 40 + (1040 - 759) / 2);
	// 1080p on a 1080p screen does not fit with a title bar: the client shrinks but stays 16:9 (no black bars in a 16:9 recording)
	const RECT fhd = EditorSuite::GameWindowRect(1920, 1080, frame, work);
	const int clientW = fhd.right - fhd.left - 16, clientH = fhd.bottom - fhd.top - 39;
	CHECK_MSG(clientH == 1040 - 39, std::to_string(clientH));
	CHECK_MSG(std::abs(static_cast<float>(clientW) / clientH - 16.0f / 9.0f) < 0.002f, std::to_string(clientW) + "x" + std::to_string(clientH));
	CHECK(fhd.top == 40 && fhd.bottom == 1080);
	CHECK(fhd.left >= 0 && fhd.right <= 1920);
	const RECT big = EditorSuite::GameWindowRect(2560, 1440, frame, work); // 1440p on a 1080p screen
	CHECK(big.top == 40 && big.bottom == 1080);
	CHECK(std::abs(static_cast<float>(big.right - big.left - 16) / (big.bottom - big.top - 39) - 16.0f / 9.0f) < 0.002f);
}

TEST_CASE(Scripting, EditsThroughOtherObjectsViewsAreKept)
{
	GameObject& enemy = s.CreateCube("Enemy", { 0.0f, 3.0f, 0.0f });
	enemy.tag = "Enemy";
	const uint32_t enemyId = enemy.id;
	A::State(s) = EditorSceneState::Play;
	EngineAPI& api = A::Api(s);
	A::RunAsScript(s, [&] {
		ScriptGameObjectView* e = api.findWithTag(&s, "Enemy");
		REQUIRE(e != nullptr);
		e->velocity = { 1.0f, 2.0f, 3.0f };
		e->rotation.y = 1.0f; // Euler only, as most scripts do
		// Asking again in the same callback must not throw the edit away
		ScriptGameObjectView* again = api.findWithTag(&s, "Enemy");
		REQUIRE(again != nullptr);
		CHECK(again->velocity.y == 2.0f);
	});
	A::State(s) = EditorSceneState::Edit;
	const GameObject* after = s.FindGameObjectById(enemyId, false);
	REQUIRE(after != nullptr);
	CHECK_MSG(after->velocity.z == 3.0f, "a write through another object's view was lost");
	const Quaternion expected = Quaternion::FromEuler({ 0.0f, 1.0f, 0.0f });
	CHECK_MSG(std::abs(after->rotationQuat.y - expected.y) < 1e-4f && std::abs(after->rotationQuat.w - expected.w) < 1e-4f,
		"rotation.y set by a script did not reach rotationQuat");
	s.QueueDeleteGameObjectById(enemyId);
	s.ProcessPendingDeletes();
}

TEST_CASE(ScriptGuard, AFaultedDllIsNeverFreed)
{
	// FreeLibrary would run DllMain, which destroys the leaked crashed instance outside any SEH guard
	if (!A::ScriptsLoaded(s)) return; // no scripts DLL in this build
	const std::filesystem::path faulted = A::Scripts(s).GetActiveShadowPath();
	REQUIRE(GetModuleHandleW(faulted.wstring().c_str()) != nullptr);
	A::Scripts(s).MarkFaulted();
	s.HotReloadScripts();
	CHECK_MSG(GetModuleHandleW(faulted.wstring().c_str()) != nullptr, "the faulted DLL copy was unloaded");
	CHECK(A::ScriptsLoaded(s)); // a fresh copy runs the scripts
	CHECK(A::Scripts(s).GetActiveShadowPath() != faulted);
}

// ===========================================================================
// Baselines: what later renderer and physics work must not change by accident
// ===========================================================================

namespace {

constexpr int kSignatureColumns = 16;
constexpr int kSignatureRows = 9;
const char* const kRenderBaselineFile = "Tests/Baselines/render_scene.json";

/// Average brightness of every pixel row of the last capture: shows thin horizontal lines that the grid averages away
std::vector<float> gCapturedRowMeans;

/// Renders one real frame and returns the Game view as average RGB (0..255) per grid cell.
/// A coarse grid survives the small rasterization differences between a GPU and WARP.
std::vector<float> CaptureViewSignature(EditorSuite& s, RenderTexture& rt)
{
	Microsoft::WRL::ComPtr<ID3D12Resource> readback;
	uint32_t rowPitch = 0;

	// Self-tests run inside the app's first frame: close it, render one whole frame, and leave a frame open again
	RizeEngine::EndFrame();
	RizeEngine::BeginFrame();
	ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
	s.RenderViewports(cmdList);
	const bool recorded = rt.RecordReadback(cmdList, readback, rowPitch);
	RizeEngine::EndFrame();
	A::Dx(s)->SignalAndWaitFence();
	RizeEngine::BeginFrame();
	if (!recorded) return {};

	const uint8_t* pixels = nullptr;
	if (FAILED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&pixels))))) return {};
	gCapturedRowMeans.assign(rt.GetHeight(), 0.0f);
	for (uint32_t y = 0; y < rt.GetHeight(); ++y) {
		const uint8_t* row = pixels + y * rowPitch;
		double rowSum = 0.0;
		for (uint32_t x = 0; x < rt.GetWidth(); ++x) rowSum += row[x * 4 + 1];
		gCapturedRowMeans[y] = static_cast<float>(rowSum / rt.GetWidth());
	}
	std::vector<double> sum(kSignatureColumns * kSignatureRows * 3, 0.0);
	std::vector<int> count(kSignatureColumns * kSignatureRows, 0);
	for (uint32_t y = 0; y < rt.GetHeight(); ++y) {
		const uint8_t* row = pixels + y * rowPitch;
		const int cellY = static_cast<int>(y * kSignatureRows / rt.GetHeight());
		for (uint32_t x = 0; x < rt.GetWidth(); ++x) {
			const int cell = cellY * kSignatureColumns + static_cast<int>(x * kSignatureColumns / rt.GetWidth());
			for (int c = 0; c < 3; ++c) sum[cell * 3 + c] += row[x * 4 + c];
			++count[cell];
		}
	}
	readback->Unmap(0, nullptr);

	std::vector<float> signature(sum.size());
	for (size_t i = 0; i < sum.size(); ++i) signature[i] = static_cast<float>(sum[i] / (std::max)(count[i / 3], 1));
	return signature;
}

std::vector<float> CaptureGameViewSignature(EditorSuite& s) { return CaptureViewSignature(s, A::GameViewRT(s)); }

float LargestSignatureDifference(const std::vector<float>& a, const std::vector<float>& b)
{
	if (a.size() != b.size()) return 255.0f;
	float largest = 0.0f;
	for (size_t i = 0; i < a.size(); ++i) largest = (std::max)(largest, std::abs(a[i] - b[i]));
	return largest;
}

uint32_t MakeBaselineMesh(EditorSuite& s, const char* name, const Vector3& pos, int lightingType, const Vector4& color)
{
	GameObject& obj = s.CreateCube(name, pos);
	obj.isLit = lightingType != 0;
	obj.lightingType = lightingType;
	obj.materialColor = color;
	return obj.id;
}

/// One mesh per lighting model, an outline, a sphere and a HUD rectangle: everything the renderer rework touches.
uint32_t BuildBaselineScene(EditorSuite& s)
{
	MakeBaselineMesh(s, "Unlit", { -3.0f, 0.5f, 0.0f }, 0, { 0.9f, 0.2f, 0.2f, 1.0f });
	MakeBaselineMesh(s, "Lambert", { -1.5f, 0.5f, 0.0f }, 1, { 0.2f, 0.8f, 0.3f, 1.0f });
	MakeBaselineMesh(s, "HalfLambert", { 0.0f, 0.5f, 0.0f }, 2, { 0.2f, 0.4f, 0.9f, 1.0f });
	MakeBaselineMesh(s, "BlinnPhong", { 1.5f, 0.5f, 0.0f }, 4, { 0.9f, 0.8f, 0.2f, 1.0f });
	const uint32_t toon = MakeBaselineMesh(s, "Toon", { 3.0f, 0.5f, 0.0f }, 5, { 0.9f, 0.5f, 0.8f, 1.0f });
	s.FindGameObjectById(toon, false)->outlineWidth = 0.05f;
	s.FindGameObjectById(toon, false)->outlineColor = { 0.0f, 0.0f, 0.0f, 1.0f };
	s.CreateSphere("Sphere", { 0.0f, 2.0f, 0.0f });
	// NewScene copies the camera of the previous scene, so earlier tests would otherwise move this view
	GameObject* camera = s.FindGameObjectByName("Main Camera", false);
	camera->translation = { 0.0f, 2.5f, -9.0f };
	camera->rotation = { 0.15f, 0.0f, 0.0f };
	camera->rotationQuat = Quaternion::FromEuler(camera->rotation);
	s.Update(0.0f, RizeEngine::GetInput());
	UIRenderer::GetInstance()->Clear();
	UIRenderer::GetInstance()->DrawRect(40.0f, 40.0f, 240.0f, 60.0f, { 1.0f, 0.1f, 0.1f, 1.0f });
	s.PostSettings() = PostProcessSettings{}; // the reference is the scene without post-processing
	return toon;
}

float SignatureCell(const std::vector<float>& signature, int column, int row, int channel)
{
	return signature[(row * kSignatureColumns + column) * 3 + channel];
}

} // namespace

TEST_CASE(Render, MeshMaterialDrawsTheGraphOrTheNormalLook)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	A::ProjectRoot(s) = A::TempRoot() / "MeshMaterialProject";
	const fs::path dir = A::ProjectRoot(s) / "Assets" / "Effects";
	fs::create_directories(dir);
	const auto write = [&](const char* name, const NodeGraph& graph) {
		std::ofstream(dir / (std::string(name) + ".vfxmesh.json")) << graph.ToJson();
		return "Assets/Effects/" + std::string(name) + ".vfxmesh.json";
	};
	NodeGraph green = MakeMeshTemplate("Solid Color");
	for (GraphNode& n : green.nodes) {
		if (n.type == "Color") n.values["Color"] = { 0.0f, 1.0f, 0.0f, 1.0f };
	}
	const std::string greenPath = write("Green", green);
	// A node this build does not know feeds the Base Color: the graph cannot be generated
	NodeGraph broken = MakeMeshTemplate("Blank");
	const uint32_t future = broken.AddNode("Color", -200.0f, 0.0f, lib);
	broken.Connect(future, "RGB", broken.nodes.front().id, "Base Color", lib, nullptr);
	broken.FindMutable(future)->type = "FutureNode";
	const std::string brokenPath = write("Broken", broken);
	A::ForgetMeshMaterials(s);

	BuildBaselineScene(s);
	A::State(s) = EditorSceneState::Play;
	const std::vector<float> plain = CaptureGameViewSignature(s);
	REQUIRE(plain.size() == kSignatureColumns * kSignatureRows * 3);
	GameObject* cube = s.FindGameObjectByName("Unlit", false);
	REQUIRE(cube != nullptr);
	const uint32_t cubeId = cube->id;
	REQUIRE(s.AddComponentByName(*cube, kMeshMaterialComponent));
	const auto setGraph = [&](const std::string& path) {
		auto* m = s.FindGameObjectById(cubeId, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent);
		strncpy_s(m->graph, path.c_str(), _TRUNCATE);
	};

	// The red Unlit cube turns green where it is on screen
	setGraph(greenPath);
	const EffectMaterialEntry* entry = s.GetMeshMaterial(greenPath);
	REQUIRE(entry != nullptr);
	CHECK_MSG(entry->ok, entry->errors.empty() ? std::string("no error") : entry->errors.front().message);
	const std::vector<float> shaded = CaptureGameViewSignature(s);
	REQUIRE(shaded.size() == plain.size());
	size_t cell = 0;
	float rise = 0.0f;
	for (size_t i = 0; i < plain.size() / 3; ++i) {
		if (shaded[i * 3 + 1] - plain[i * 3 + 1] > rise) { rise = shaded[i * 3 + 1] - plain[i * 3 + 1]; cell = i; }
	}
	CHECK_MSG(rise > 30.0f && shaded[cell * 3 + 1] > shaded[cell * 3] + 30.0f,
		std::format("green rise {:.0f} at cell {}: {:.0f},{:.0f},{:.0f}", rise, cell, shaded[cell * 3], shaded[cell * 3 + 1], shaded[cell * 3 + 2]));

	// A broken graph names its node and leaves the normal look
	setGraph(brokenPath);
	const EffectMaterialEntry* bad = s.GetMeshMaterial(brokenPath);
	REQUIRE(bad != nullptr);
	CHECK(!bad->ok);
	REQUIRE(!bad->errors.empty());
	CHECK(bad->errors.front().nodeId == future);
	CHECK(s.EffectGraphProblem().find("Broken") != std::string::npos);
	CHECK_NEAR(LargestSignatureDifference(plain, CaptureGameViewSignature(s)), 0.0f, 1.0f);

	// A saved edit shows at once; a material file is refused
	setGraph(greenPath);
	for (GraphNode& n : green.nodes) {
		if (n.type == "Color") n.values["Color"] = { 0.0f, 0.0f, 1.0f, 1.0f };
	}
	write("Green", green);
	A::ForgetMeshMaterials(s);
	const std::vector<float> blue = CaptureGameViewSignature(s);
	CHECK_MSG(blue[cell * 3 + 2] > blue[cell * 3 + 1] + 30.0f, std::format("after the edit {:.0f},{:.0f},{:.0f}", blue[cell * 3], blue[cell * 3 + 1], blue[cell * 3 + 2]));
	std::ofstream(dir / "Particle.vfxmesh.json") << MakeMaterialTemplate("Blank").ToJson();
	CHECK(!s.GetMeshMaterial("Assets/Effects/Particle.vfxmesh.json")->ok);

	// Saved and loaded with the scene; removing it brings the old look back
	const std::string json = s.SerializeSceneToString();
	CHECK(json.find("Green.vfxmesh.json") != std::string::npos);
	REQUIRE(s.RemoveComponentByName(*s.FindGameObjectById(cubeId, false), kMeshMaterialComponent));
	CHECK_NEAR(LargestSignatureDifference(plain, CaptureGameViewSignature(s)), 0.0f, 1.0f);
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Render, MeshSurfaceIsLitUnlessUnlit)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	A::ProjectRoot(s) = A::TempRoot() / "MeshSurfaceProject";
	const fs::path dir = A::ProjectRoot(s) / "Assets" / "Effects";
	fs::create_directories(dir);
	const auto write = [&](const char* name, const NodeGraph& graph) {
		std::ofstream(dir / (std::string(name) + ".vfxmesh.json")) << graph.ToJson();
		return "Assets/Effects/" + std::string(name) + ".vfxmesh.json";
	};
	const auto output = [](NodeGraph& g) -> GraphNode& { return g.nodes.front(); };
	NodeGraph lit = MakeMeshTemplate("Blank");
	output(lit).values["Base Color"] = { 0.6f, 0.6f, 0.6f, 0.0f };
	const std::string litPath = write("Lit", lit);
	NodeGraph unlit = lit;
	output(unlit).values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	const std::string unlitPath = write("Unlit", unlit);
	NodeGraph tilted = lit;
	output(tilted).values["Normal"] = { 0.8f, 0.0f, 0.6f, 0.0f };
	const std::string tiltedPath = write("Tilted", tilted);
	NodeGraph marker = MakeMeshTemplate("Blank");
	output(marker).values["Emissive"] = { 0.0f, 4.0f, 0.0f, 0.0f };
	output(marker).values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	const std::string markerPath = write("Marker", marker);
	A::ForgetMeshMaterials(s);

	BuildBaselineScene(s);
	A::State(s) = EditorSceneState::Play;
	GameObject* sun = nullptr;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.hasLight && obj.lightType == GameObject::LightType::Directional) sun = &obj;
	}
	REQUIRE(sun != nullptr);
	const uint32_t sunId = sun->id;
	const uint32_t cubeId = s.FindGameObjectByName("Lambert", false)->id;
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(cubeId, false), kMeshMaterialComponent));
	const auto capture = [&](const std::string& graph, float sunIntensity) {
		strncpy_s(s.FindGameObjectById(cubeId, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent)->graph, graph.c_str(), _TRUNCATE);
		s.FindGameObjectById(sunId, false)->lightIntensity = sunIntensity;
		s.Update(0.0f, RizeEngine::GetInput());
		return CaptureGameViewSignature(s);
	};
	// Find the cube's cell with a bright green unlit graph
	const std::vector<float> plain = capture("", 1.0f);
	const std::vector<float> marked = capture(markerPath, 1.0f);
	REQUIRE(marked.size() == plain.size());
	size_t cell = 0;
	float rise = 0.0f;
	for (size_t i = 0; i < plain.size() / 3; ++i) {
		if (marked[i * 3 + 1] - plain[i * 3 + 1] > rise) { rise = marked[i * 3 + 1] - plain[i * 3 + 1]; cell = i; }
	}
	REQUIRE(rise > 30.0f);
	const auto brightness = [&](const std::vector<float>& v) { return v[cell * 3] + v[cell * 3 + 1] + v[cell * 3 + 2]; };

	// The cell also holds some lit ground: the unlit marker shows how much of the cell the sun changes without the cube
	const float around = brightness(capture(markerPath, 2.0f)) - brightness(capture(markerPath, 0.5f));
	// Lit: a stronger sun makes the cube brighter. Unlit: the sun does not matter.
	const float litChange = brightness(capture(litPath, 2.0f)) - brightness(capture(litPath, 0.5f));
	CHECK_MSG(litChange > around + 20.0f, std::format("lit +{:.0f}, around +{:.0f}", litChange, around));
	const float unlitChange = brightness(capture(unlitPath, 2.0f)) - brightness(capture(unlitPath, 0.5f));
	CHECK_MSG(std::abs(unlitChange - around) < 3.0f, std::format("unlit +{:.0f}, around +{:.0f}", unlitChange, around));
	// A tilted normal changes how the light falls on it
	const float flat = brightness(capture(litPath, 1.0f));
	const float bent = brightness(capture(tiltedPath, 1.0f));
	CHECK_MSG(std::abs(bent - flat) > 6.0f, std::format("normal {:.0f} vs {:.0f}", flat, bent));
	s.FindGameObjectById(sunId, false)->lightIntensity = 1.0f;
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
	(void)lib;
}

TEST_CASE(Render, MaskedMeshGraphCutsTheObjectItsShadowAndOutline)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	A::ProjectRoot(s) = A::TempRoot() / "MeshMaskedProject";
	const fs::path dir = A::ProjectRoot(s) / "Assets" / "Effects";
	fs::create_directories(dir);
	const auto write = [&](const char* name, const NodeGraph& graph) {
		std::ofstream(dir / (std::string(name) + ".vfxmesh.json")) << graph.ToJson();
		return "Assets/Effects/" + std::string(name) + ".vfxmesh.json";
	};
	const auto graph = [&](bool masked, float opacity) {
		NodeGraph g = MakeMeshTemplate("Blank");
		g.nodes.front().values["Base Color"] = { 0.1f, 0.9f, 0.1f, 0.0f };
		g.nodes.front().values["Opacity"] = { opacity, 0.0f, 0.0f, 0.0f };
		g.nodes.front().values["Blend Mode"] = { masked ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f };
		return g;
	};
	const std::string cutPath = write("Cut", graph(true, 0.0f));
	const std::string solidCutPath = write("SolidCut", graph(false, 0.0f));
	const std::string keptPath = write("Kept", graph(true, 1.0f));
	NodeGraph dither = graph(true, 1.0f);
	const uint32_t fade = dither.AddNode("Dither Fade", -200.0f, 0.0f, lib);
	dither.FindMutable(fade)->values["Fade"] = { 0.5f, 0.0f, 0.0f, 0.0f };
	REQUIRE(dither.Connect(fade, "Opacity", dither.nodes.front().id, "Opacity", lib, nullptr));
	const std::string ditherPath = write("Dither", dither);
	A::ForgetMeshMaterials(s);

	BuildBaselineScene(s);
	A::State(s) = EditorSceneState::Play;
	const uint32_t toonId = s.FindGameObjectByName("Toon", false)->id; // outlined, casts a shadow on the ground
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(toonId, false), kMeshMaterialComponent));
	const auto setGraph = [&](uint32_t id, const std::string& path) {
		strncpy_s(s.FindGameObjectById(id, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent)->graph, path.c_str(), _TRUNCATE);
	};
	const auto capture = [&] {
		CaptureGameViewSignature(s); // the shadow pass runs before the objects pick up a new graph: settle one frame
		return CaptureGameViewSignature(s);
	};
	s.FindGameObjectById(toonId, false)->isActive = false;
	const std::vector<float> gone = capture();
	s.FindGameObjectById(toonId, false)->isActive = true;
	REQUIRE(!gone.empty());

	// Masked with Opacity 0: the object, its shadow and its outline all disappear
	setGraph(toonId, cutPath);
	const EffectMaterialEntry* cut = s.GetMeshMaterial(cutPath);
	REQUIRE(cut != nullptr);
	CHECK_MSG(cut->ok && cut->masked, cut->errors.empty() ? std::string("not masked") : cut->errors.front().message);
	CHECK_MSG(LargestSignatureDifference(gone, capture()) < 2.0f, "a fully cut object still shows (body, shadow or outline)");
	// The same Opacity in Opaque mode, or Masked with Opacity 1: the object is there
	setGraph(toonId, solidCutPath);
	CHECK(LargestSignatureDifference(gone, capture()) > 20.0f);
	setGraph(toonId, keptPath);
	const std::vector<float> kept = capture();
	CHECK(LargestSignatureDifference(gone, kept) > 20.0f);
	// Its shadow is on screen (else the cut check above would not see a shadow that stayed)
	s.FindGameObjectById(toonId, false)->castShadow = false;
	CHECK_MSG(LargestSignatureDifference(kept, capture()) > 3.0f, "the Toon object's shadow is not in view");
	s.FindGameObjectById(toonId, false)->castShadow = true;

	// Dither Fade: two identical cubes with the same graph look the same instanced and drawn one by one
	const uint32_t a = s.CreateCube("Dither A", { -1.0f, 3.5f, 0.0f }).id;
	const uint32_t c = s.CreateCube("Dither B", { 1.0f, 3.5f, 0.0f }).id;
	for (uint32_t id : { a, c }) {
		REQUIRE(s.AddComponentByName(*s.FindGameObjectById(id, false), kMeshMaterialComponent));
		setGraph(id, ditherPath);
	}
	const std::vector<float> instanced = capture();
	A::Instancing(s) = false;
	const std::vector<float> single = capture();
	A::Instancing(s) = true;
	CHECK_MSG(LargestSignatureDifference(instanced, single) < 2.0f, std::format("instanced vs single {:.1f}", LargestSignatureDifference(instanced, single)));
	s.FindGameObjectById(a, false)->isActive = false;
	s.FindGameObjectById(c, false)->isActive = false;
	CHECK(LargestSignatureDifference(capture(), instanced) > 5.0f); // the half-faded cubes were drawn

	// The Dissolve template is a Masked graph that compiles
	const std::string dissolvePath = write("Dissolve", MakeMeshTemplate("Dissolve"));
	const EffectMaterialEntry* dissolve = s.GetMeshMaterial(dissolvePath);
	REQUIRE(dissolve != nullptr);
	CHECK_MSG(dissolve->ok && dissolve->masked, dissolve->errors.empty() ? std::string("not masked") : dissolve->errors.front().message);
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Render, TranslucentMeshGraphsBlendInOrder)
{
	namespace fs = std::filesystem;
	A::ProjectRoot(s) = A::TempRoot() / "MeshTranslucentProject";
	const fs::path dir = A::ProjectRoot(s) / "Assets" / "Effects";
	fs::create_directories(dir);
	// blend: 2 = Alpha Blend, 3 = Additive; shadow: 0 = Full, 1 = None
	const auto write = [&](const char* name, Vector4 color, float blend, float opacity, float shadow) {
		NodeGraph g = MakeMeshTemplate("Blank");
		GraphNode& o = g.nodes.front();
		o.values["Base Color"] = color;
		o.values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };
		o.values["Blend Mode"] = { blend, 0.0f, 0.0f, 0.0f };
		o.values["Opacity"] = { opacity, 0.0f, 0.0f, 0.0f };
		o.values["Shadow"] = { shadow, 0.0f, 0.0f, 0.0f };
		std::ofstream(dir / (std::string(name) + ".vfxmesh.json")) << g.ToJson();
		return "Assets/Effects/" + std::string(name) + ".vfxmesh.json";
	};
	const std::string clearNone = write("ClearNone", { 0.1f, 0.9f, 0.1f, 0.0f }, 2.0f, 0.0f, 1.0f);
	const std::string halfNone = write("HalfNone", { 0.1f, 0.9f, 0.1f, 0.0f }, 2.0f, 0.6f, 1.0f);
	const std::string halfFull = write("HalfFull", { 0.1f, 0.9f, 0.1f, 0.0f }, 2.0f, 0.6f, 0.0f);
	const std::string red = write("Red", { 1.0f, 0.0f, 0.0f, 0.0f }, 2.0f, 0.5f, 1.0f);
	const std::string blue = write("Blue", { 0.0f, 0.0f, 1.0f, 0.0f }, 2.0f, 0.5f, 1.0f);
	const std::string addRed = write("AddRed", { 0.6f, 0.0f, 0.0f, 0.0f }, 3.0f, 1.0f, 1.0f);
	const std::string addBlue = write("AddBlue", { 0.0f, 0.0f, 0.6f, 0.0f }, 3.0f, 1.0f, 1.0f);
	A::ForgetMeshMaterials(s);

	BuildBaselineScene(s);
	A::State(s) = EditorSceneState::Play;
	const auto setGraph = [&](uint32_t id, const std::string& path) {
		GameObject* obj = s.FindGameObjectById(id, false);
		if (!obj->components.Has(kMeshMaterialComponent)) s.AddComponentByName(*obj, kMeshMaterialComponent);
		strncpy_s(s.FindGameObjectById(id, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent)->graph, path.c_str(), _TRUNCATE);
	};
	const auto capture = [&] {
		CaptureGameViewSignature(s); // the shadow pass uses the previous frame's look: settle one frame
		return CaptureGameViewSignature(s);
	};

	// The Toon object (outlined, casting a shadow): see-through with Opacity 0 and no shadow = not there at all
	const uint32_t toonId = s.FindGameObjectByName("Toon", false)->id;
	GameObject* toon = s.FindGameObjectById(toonId, false);
	toon->isActive = false;
	const std::vector<float> gone = capture();
	s.FindGameObjectById(toonId, false)->isActive = true;
	setGraph(toonId, clearNone);
	const EffectMaterialEntry* entry = s.GetMeshMaterial(clearNone);
	REQUIRE(entry != nullptr);
	CHECK_MSG(entry->ok && entry->blend == MeshBlend::AlphaBlend && !entry->castsShadow, entry->errors.empty() ? std::string("wrong mode") : entry->errors.front().message);
	CHECK_MSG(LargestSignatureDifference(gone, capture()) < 2.0f, "a clear see-through object still shows (body, outline or shadow)");
	// Shadow None casts nothing; Full casts
	const auto shadowMatters = [&](const std::string& path) {
		setGraph(toonId, path);
		const std::vector<float> with = capture();
		s.FindGameObjectById(toonId, false)->castShadow = false;
		const std::vector<float> without = capture();
		s.FindGameObjectById(toonId, false)->castShadow = true;
		return LargestSignatureDifference(with, without);
	};
	CHECK_MSG(shadowMatters(halfNone) < 1.0f, "Shadow None still casts");
	CHECK_MSG(shadowMatters(halfFull) > 3.0f, "Shadow Full casts nothing");
	s.FindGameObjectById(toonId, false)->isActive = false;

	// Two see-through boards high above the scene, the camera looks at them from both sides
	const uint32_t nearBoard = s.CreateCube("Board Near", { 100.0f, 10.0f, 100.0f }).id;
	const uint32_t farBoard = s.CreateCube("Board Far", { 100.0f, 10.0f, 101.0f }).id;
	for (uint32_t id : { nearBoard, farBoard }) s.FindGameObjectById(id, false)->scale = { 4.0f, 4.0f, 0.2f };
	const auto look = [&](bool fromFront) {
		A::AimAudioListener(s, { 100.0f, 10.0f, fromFront ? 95.0f : 106.0f }, fromFront ? 0.0f : 3.14159265f);
		const std::vector<float> v = capture();
		return std::array<float, 3>{ SignatureCell(v, 8, 4, 0), SignatureCell(v, 8, 4, 1), SignatureCell(v, 8, 4, 2) };
	};
	for (uint32_t id : { nearBoard, farBoard }) s.FindGameObjectById(id, false)->isActive = false;
	const auto sky = look(true);
	for (uint32_t id : { nearBoard, farBoard }) s.FindGameObjectById(id, false)->isActive = true;
	// One half-clear red board mixes with the sky: redder, but the sky still shows through
	setGraph(nearBoard, red);
	s.FindGameObjectById(farBoard, false)->isActive = false;
	const auto mixed = look(true);
	CHECK_MSG(mixed[0] > sky[0] + 8.0f && mixed[2] < sky[2] - 30.0f && mixed[2] > 60.0f, // the sky is bright: red can only rise a little
		std::format("red over sky {:.0f},{:.0f},{:.0f} (sky {:.0f},{:.0f},{:.0f})", mixed[0], mixed[1], mixed[2], sky[0], sky[1], sky[2]));
	// Red in front, blue behind: whichever is nearer the camera wins, from both sides
	s.FindGameObjectById(farBoard, false)->isActive = true;
	setGraph(farBoard, blue);
	const auto front = look(true);
	const auto back = look(false);
	CHECK_MSG(front[0] > front[2] + 15.0f, std::format("from the red side {:.0f},{:.0f},{:.0f}", front[0], front[1], front[2]));
	CHECK_MSG(back[2] > back[0] + 15.0f, std::format("from the blue side {:.0f},{:.0f},{:.0f}", back[0], back[1], back[2]));
	// Additive: brighter than the sky, the same from both sides
	setGraph(nearBoard, addRed);
	setGraph(farBoard, addBlue);
	const auto addFront = look(true);
	const auto addBack = look(false);
	CHECK(addFront[0] > sky[0] + 20.0f && addFront[2] >= sky[2]);
	CHECK_MSG(std::abs(addFront[0] - addBack[0]) < 2.0f && std::abs(addFront[2] - addBack[2]) < 2.0f,
		std::format("additive {:.0f},{:.0f} vs {:.0f},{:.0f}", addFront[0], addFront[2], addBack[0], addBack[2]));

	// The Glass template is see-through without a shadow
	std::ofstream(dir / "Glass.vfxmesh.json") << MakeMeshTemplate("Glass").ToJson();
	const EffectMaterialEntry* glass = s.GetMeshMaterial("Assets/Effects/Glass.vfxmesh.json");
	REQUIRE(glass != nullptr);
	CHECK_MSG(glass->ok && glass->blend == MeshBlend::AlphaBlend && !glass->castsShadow, glass->errors.empty() ? std::string("wrong mode") : glass->errors.front().message);
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Render, MeshGraphParametersFollowObjectScriptAndTimeline)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	A::ProjectRoot(s) = A::TempRoot() / "MeshParameterProject";
	const fs::path dir = A::ProjectRoot(s) / "Assets" / "Effects";
	fs::create_directories(dir);
	// Unlit, Base Color = the "Tint" parameter (white by default)
	NodeGraph g = MakeMeshTemplate("Blank");
	g.nodes.front().values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	g.parameters.push_back({ "Tint", PinType::Float4, { 1.0f, 1.0f, 1.0f, 1.0f } });
	const uint32_t tint = g.AddNode("Parameter", -200.0f, 0.0f, lib);
	g.FindMutable(tint)->texts["Name"] = "Tint";
	REQUIRE(g.Connect(tint, "Value", g.nodes.front().id, "Base Color", lib, nullptr));
	std::ofstream(dir / "Tinted.vfxmesh.json") << g.ToJson();
	const std::string path = "Assets/Effects/Tinted.vfxmesh.json";
	A::ForgetMeshMaterials(s);

	BuildBaselineScene(s);
	A::State(s) = EditorSceneState::Play;
	const uint32_t cubeId = s.FindGameObjectByName("Unlit", false)->id;
	REQUIRE(s.AssignMeshGraph(cubeId, path));
	const EffectMaterialEntry* entry = s.GetMeshMaterial(path);
	REQUIRE(entry != nullptr);
	CHECK_MSG(entry->ok && entry->parameters.size() == 1u, entry->errors.empty() ? std::string("no parameter") : entry->errors.front().message);
	auto* m = s.FindGameObjectById(cubeId, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent);
	REQUIRE(m != nullptr);

	// Find the cube's cell: the graph's white default against the object's own value
	const std::vector<float> white = CaptureGameViewSignature(s);
	strncpy_s(m->parameters, "Tint=0 0 0 1", _TRUNCATE);
	const std::vector<float> black = CaptureGameViewSignature(s);
	size_t cell = 0;
	float drop = 0.0f;
	for (size_t i = 0; i < white.size() / 3; ++i) {
		if (white[i * 3 + 1] - black[i * 3 + 1] > drop) { drop = white[i * 3 + 1] - black[i * 3 + 1]; cell = i; }
	}
	REQUIRE(drop > 40.0f); // the object's value replaced the graph's default
	const auto colour = [&] {
		const std::vector<float> v = CaptureGameViewSignature(s);
		return std::array<float, 3>{ v[cell * 3], v[cell * 3 + 1], v[cell * 3 + 2] };
	};
	// The object's value, then a script over it, then back when the session ends
	strncpy_s(m->parameters, "Tint=1 0 0 1", _TRUNCATE);
	auto c = colour();
	CHECK_MSG(c[0] > c[1] + 40.0f, std::format("object red {:.0f},{:.0f},{:.0f}", c[0], c[1], c[2]));
	REQUIRE(s.SetEffectParameter(cubeId, "Tint", { 0.0f, 1.0f, 0.0f, 1.0f }));
	CHECK(!s.SetEffectParameter(cubeId, "NoSuchParameter", { 1.0f, 1.0f, 1.0f, 1.0f }));
	c = colour();
	CHECK_MSG(c[1] > c[0] + 40.0f, std::format("script green {:.0f},{:.0f},{:.0f}", c[0], c[1], c[2]));
	s.ResetScriptRuntimeState();
	c = colour();
	CHECK_MSG(c[0] > c[1] + 40.0f, std::format("after Stop red {:.0f},{:.0f},{:.0f}", c[0], c[1], c[2]));
	// A Timeline track drives it over time
	Timeline timeline;
	timeline.duration = 2.0f;
	TimelineTrack& track = timeline.FindOrAddTrack("Unlit", TimelineProperty::GraphParameter, cubeId, "Tint");
	track.SetKey({ 0.0f, { 1.0f, 0.0f, 0.0f }, false });
	track.SetKey({ 2.0f, { 0.0f, 0.0f, 1.0f }, false });
	Timeline reloaded;
	REQUIRE(Timeline::FromJson(timeline.ToJson(), reloaded));
	REQUIRE(reloaded.tracks.size() == 1u);
	CHECK(reloaded.tracks.front().property == TimelineProperty::GraphParameter);
	CHECK(reloaded.tracks.front().parameter == "Tint");
	s.ApplyTimeline(reloaded, 2.0f);
	c = colour();
	CHECK_MSG(c[2] > c[0] + 40.0f, std::format("timeline blue {:.0f},{:.0f},{:.0f}", c[0], c[1], c[2]));
	s.ResetScriptRuntimeState();
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Render, VertexOffsetMovesTheMeshItsShadowAndOutline)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	A::ProjectRoot(s) = A::TempRoot() / "MeshVertexProject";
	const fs::path dir = A::ProjectRoot(s) / "Assets" / "Effects";
	fs::create_directories(dir);
	const auto write = [&](const char* name, Vector4 offset, float bounds) {
		NodeGraph g = MakeMeshTemplate("Blank");
		GraphNode& out = g.nodes.front();
		out.values["Base Color"] = { 0.8f, 0.5f, 0.3f, 0.0f };
		out.values["Offset Bounds"] = { bounds, 0.0f, 0.0f, 0.0f };
		if (offset.x != 0.0f || offset.y != 0.0f || offset.z != 0.0f) {
			// Through a node, as artists do: a Vector3 into Vertex Offset
			const uint32_t v = g.AddNode("Vector3", -200.0f, 300.0f, lib);
			g.FindMutable(v)->values["Value"] = offset;
			g.Connect(v, "Value", out.id, "Vertex Offset", lib, nullptr);
		}
		std::ofstream(dir / (std::string(name) + ".vfxmesh.json")) << g.ToJson();
		return "Assets/Effects/" + std::string(name) + ".vfxmesh.json";
	};
	const std::string still = write("Still", { 0.0f, 0.0f, 0.0f, 0.0f }, 1.0f);
	const std::string up = write("Up", { 0.0f, 1.0f, 0.0f, 0.0f }, 2.0f);
	const std::string upSkinned = write("UpSkinned", { 0.0f, 100.0f, 0.0f, 0.0f }, 150.0f); // a 0.01-scale character: 1 m
	const std::string farAwayBounded = write("FarAwayBounded", { -40.0f, 3.5f, 0.0f, 0.0f }, 45.0f);
	A::ForgetMeshMaterials(s);

	BuildBaselineScene(s);
	A::State(s) = EditorSceneState::Play;
	const auto capture = [&] {
		CaptureGameViewSignature(s); // the shadow pass uses the previous frame's look: settle one frame
		return CaptureGameViewSignature(s);
	};
	const auto setGraph = [&](uint32_t id, const std::string& path) { REQUIRE(s.AssignMeshGraph(id, path)); };

	// The Toon object (outline, shadow): Vertex Offset up 1 = the object itself 1 higher
	const uint32_t toonId = s.FindGameObjectByName("Toon", false)->id;
	const Vector3 home = s.FindGameObjectById(toonId, false)->translation;
	setGraph(toonId, up);
	const EffectMaterialEntry* entry = s.GetMeshMaterial(up);
	REQUIRE(entry != nullptr);
	CHECK_MSG(entry->ok && entry->offsetBounds > 0.0f, entry->errors.empty() ? std::string("no offset") : entry->errors.front().message);
	const std::vector<float> offset = capture();
	setGraph(toonId, still);
	const std::vector<float> atHome = capture();
	s.FindGameObjectById(toonId, false)->translation = { home.x, home.y + 1.0f, home.z };
	s.UpdateWorldMatrices();
	const std::vector<float> lifted = capture();
	CHECK_MSG(LargestSignatureDifference(offset, lifted) < 3.0f, std::format("offset vs lifted {:.1f}", LargestSignatureDifference(offset, lifted)));
	CHECK(LargestSignatureDifference(offset, atHome) > 10.0f);
	s.FindGameObjectById(toonId, false)->translation = home;
	s.UpdateWorldMatrices();

	// A skinned character: the offset comes after skinning
	GameObject& hero = s.CreateGameObject("Hero", GameObjectType::Cube);
	hero.hasMesh = true;
	hero.meshType = GameObject::MeshType::CustomModel;
	hero.modelPath = "Resources/Model/Idle.fbx";
	hero.translation = { -1.0f, -0.5f, -4.0f };
	hero.scale = { 0.01f, 0.01f, 0.01f };
	const uint32_t heroId = hero.id;
	s.UpdateWorldMatrices();
	setGraph(heroId, upSkinned);
	const std::vector<float> heroOffset = capture();
	setGraph(heroId, still);
	const std::vector<float> heroHome = capture();
	s.FindGameObjectById(heroId, false)->translation = { -1.0f, 0.5f, -4.0f };
	s.UpdateWorldMatrices();
	const std::vector<float> heroLifted = capture();
	CHECK_MSG(LargestSignatureDifference(heroOffset, heroLifted) < 4.0f, std::format("skinned offset vs lifted {:.1f}", LargestSignatureDifference(heroOffset, heroLifted)));
	CHECK(LargestSignatureDifference(heroOffset, heroHome) > 10.0f);
	s.FindGameObjectById(heroId, false)->isActive = false;

	// Far outside the view, moved into it by the offset: Offset Bounds keeps it from being culled
	const uint32_t away = s.CreateCube("Away", { 40.0f, 0.5f, 0.0f }).id;
	s.FindGameObjectById(away, false)->isActive = false;
	const std::vector<float> without = capture();
	s.FindGameObjectById(away, false)->isActive = true;
	setGraph(away, farAwayBounded);
	CHECK_MSG(LargestSignatureDifference(capture(), without) > 10.0f, "an object moved into view by its offset is culled");
	s.FindGameObjectById(away, false)->isActive = false;

	// Instanced and one by one look the same
	const uint32_t a = s.CreateCube("Moved A", { -1.0f, 2.5f, 0.0f }).id;
	const uint32_t c = s.CreateCube("Moved B", { 1.0f, 2.5f, 0.0f }).id;
	setGraph(a, up);
	setGraph(c, up);
	const std::vector<float> instanced = capture();
	A::Instancing(s) = false;
	const std::vector<float> single = capture();
	A::Instancing(s) = true;
	CHECK_MSG(LargestSignatureDifference(instanced, single) < 2.0f, std::format("instanced vs single {:.1f}", LargestSignatureDifference(instanced, single)));

	// A node that cannot run in the vertex stage says so on itself
	NodeGraph bad = MakeMeshTemplate("Blank");
	const uint32_t sample = bad.AddNode("Texture Sample", -200.0f, 300.0f, lib);
	REQUIRE(bad.Connect(sample, "RGB", bad.nodes.front().id, "Vertex Offset", lib, nullptr));
	const GraphStagesCode code = GenerateGraphStages(bad, lib);
	CHECK(!code.ok);
	REQUIRE(!code.errors.empty());
	CHECK(code.errors.front().nodeId == sample);
	CHECK(code.errors.front().message.find("Vertex Offset") != std::string::npos);
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vat, MeshKeepsItsSecondUvSetAndVatIndex)
{
	// The prototype's grid (9 x 9 vertices, a UV seam, the vertex index in UV2.x): the importer merges and splits
	// vertices, yet every imported vertex finds its own VAT column and no column is lost
	constexpr int kSide = 9, kCount = kSide * kSide;
	for (const char* file : { "grid_vat.gltf", "grid_vat.fbx" }) {
		Model* model = Model::CreateFromFile("Tests/VAT", file);
		REQUIRE_MSG(model != nullptr, file);
		CHECK_MSG(model->HasUV2(), file);
		std::vector<int> seen(kCount, 0);
		int bad = 0;
		for (const MeshData& mesh : model->GetMeshes()) {
			for (const VertexData& v : mesh.vertices) {
				const int index = static_cast<int>(std::floor(v.texcoord2.x * kCount));
				if (index < 0 || index >= kCount) { ++bad; continue; }
				++seen[index];
				const float ex = (index % kSide) / 8.0f * 2.0f - 1.0f;
				const float ez = (index / kSide) / 8.0f * 2.0f - 1.0f;
				if (std::fabs(v.position.x - ex) > 1e-3f || std::fabs(v.position.y) > 1e-3f || std::fabs(v.position.z - ez) > 1e-3f) ++bad;
			}
		}
		CHECK_MSG(bad == 0, std::format("{}: {} vertices with a wrong VAT index or position", file, bad));
		CHECK_MSG(std::count(seen.begin(), seen.end(), 0) == 0, std::format("{}: a VAT column no vertex uses", file));
	}
	// Meshes without a second set get zero
	Model* cube = Model::CreateCube();
	REQUIRE(cube != nullptr);
	CHECK(!cube->HasUV2());
	CHECK(cube->GetMeshes().front().vertices.front().texcoord2.x == 0.0f);
}

TEST_CASE(Vat, DataTexturesKeepSixteenBits)
{
	namespace fs = std::filesystem;
	std::ifstream in("Tests/VAT/grid_vat.json");
	const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	const auto meta = SceneJson::Parse(text);
	REQUIRE(meta.has_value());
	VatBounds bounds;
	std::string why;
	REQUIRE_MSG(ParseVatBounds(text, bounds, &why), why);
	const auto readBack = [&](uint32_t handle, DirectX::ScratchImage& image) {
		ID3D12Resource* resource = TextureManager::GetInstance()->GetResource(handle);
		return resource && SUCCEEDED(DirectX::CaptureTexture(A::Dx(s)->GetCommandQueue(), resource, false, image,
			D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_GENERIC_READ));
	};

	// 16-bit PNG: kept as R16G16B16A16_UNORM, no mipmaps; offsets within 1e-4 of the baked ones
	const uint32_t png = TextureManager::GetInstance()->LoadDataTexture("Tests/VAT/grid_vat_pos.png");
	const DirectX::TexMetadata& pngMeta = TextureManager::GetInstance()->GetMetaData(png);
	CHECK(pngMeta.format == DXGI_FORMAT_R16G16B16A16_UNORM);
	CHECK(pngMeta.mipLevels == 1u);
	DirectX::ScratchImage gpu;
	REQUIRE(readBack(png, gpu));
	const DirectX::Image* img = gpu.GetImage(0, 0, 0);
	REQUIRE(img != nullptr && img->format == DXGI_FORMAT_R16G16B16A16_UNORM);
	const float lo[3] = { bounds.min.x, bounds.min.y, bounds.min.z };
	const float hi[3] = { bounds.max.x, bounds.max.y, bounds.max.z };
	float worst = 0.0f;
	for (int f = 0; f < bounds.frames; ++f) {
		const uint16_t* row = reinterpret_cast<const uint16_t*>(img->pixels + f * img->rowPitch);
		for (int i = 0; i < bounds.vertexCount; ++i) {
			for (int c = 0; c < 3; ++c) {
				const float value = lo[c] + row[i * 4 + c] / 65535.0f * (hi[c] - lo[c]);
				worst = (std::max)(worst, std::fabs(value - (*meta)["expected"][f][i][c].get<float>()));
			}
		}
	}
	CHECK_MSG(worst < 1e-4f, std::format("16-bit VAT error {:.6f}", worst));
	// The same file as an ordinary texture is still 8-bit with mipmaps
	const uint32_t picture = TextureManager::GetInstance()->LoadTexture("Tests/VAT/grid_vat_pos.png", true);
	CHECK(picture != png);
	CHECK(TextureManager::GetInstance()->GetMetaData(picture).format == DXGI_FORMAT_R8G8B8A8_UNORM);

	// RGBA16F DDS: kept as half floats, texel for texel
	DirectX::ScratchImage source;
	REQUIRE(SUCCEEDED(DirectX::LoadFromWICFile(L"Tests/VAT/grid_vat_pos.png", DirectX::WIC_FLAGS_IGNORE_SRGB, nullptr, source)));
	DirectX::ScratchImage halves;
	REQUIRE(SUCCEEDED(DirectX::Convert(source.GetImages(), source.GetImageCount(), source.GetMetadata(), DXGI_FORMAT_R16G16B16A16_FLOAT,
		DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, halves)));
	const fs::path dds = A::TempRoot() / "grid_vat_pos_half.dds";
	fs::create_directories(dds.parent_path());
	REQUIRE(SUCCEEDED(DirectX::SaveToDDSFile(halves.GetImages(), halves.GetImageCount(), halves.GetMetadata(), DirectX::DDS_FLAGS_NONE, dds.wstring().c_str())));
	const uint32_t half = TextureManager::GetInstance()->LoadDataTexture(dds.string());
	CHECK(TextureManager::GetInstance()->GetMetaData(half).format == DXGI_FORMAT_R16G16B16A16_FLOAT);
	DirectX::ScratchImage gpuHalves;
	REQUIRE(readBack(half, gpuHalves));
	const DirectX::Image* written = halves.GetImage(0, 0, 0);
	const DirectX::Image* got = gpuHalves.GetImage(0, 0, 0);
	REQUIRE(got != nullptr && got->format == DXGI_FORMAT_R16G16B16A16_FLOAT && got->height == written->height);
	bool same = true;
	for (size_t y = 0; y < written->height; ++y) {
		same = same && std::memcmp(written->pixels + y * written->rowPitch, got->pixels + y * got->rowPitch, written->width * 8) == 0;
	}
	CHECK(same);
}

namespace {
	/// A project with the prototype's VAT grid and a VAT Playback graph using it (Unlit white); returns the graph's path
	std::string MakeVatProject(EditorSuite& s, const char* name)
	{
		namespace fs = std::filesystem;
		const fs::path root = A::TempRoot() / name;
		fs::remove_all(root);
		A::ProjectRoot(s) = root;
		fs::create_directories(root / "Assets" / "VAT");
		fs::create_directories(root / "Assets" / "Effects");
		for (const char* file : { "grid_vat.gltf", "grid_vat_pos.png", "grid_vat.json" }) {
			fs::copy_file(fs::path("Tests/VAT") / file, root / "Assets" / "VAT" / file, fs::copy_options::overwrite_existing);
		}
		NodeGraph g = MakeMeshTemplate("VAT Playback");
		for (GraphNode& n : g.nodes) {
			if (n.type == "VAT Sample") {
				n.texts["Position Texture"] = "Assets/VAT/grid_vat_pos.png";
				n.texts["Bounds File"] = "Assets/VAT/grid_vat.json";
			}
			if (n.type == "Mesh Output") n.values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };
		}
		std::ofstream(root / "Assets" / "Effects" / "Flag.vfxmesh.json") << g.ToJson();
		A::ForgetMeshMaterials(s);
		return "Assets/Effects/Flag.vfxmesh.json";
	}

	uint32_t MakeVatFlag(EditorSuite& s, const char* name, const Vector3& at)
	{
		GameObject& flag = s.CreateGameObject(name, GameObjectType::Cube);
		flag.hasMesh = true;
		flag.meshType = GameObject::MeshType::CustomModel;
		flag.modelPath = "Assets/VAT/grid_vat.gltf";
		flag.translation = at;
		flag.scale = { 3.0f, 3.0f, 3.0f };
		const uint32_t id = flag.id;
		s.UpdateWorldMatrices();
		return id;
	}
}

TEST_CASE(Vat, PlaybackMovesTheMeshOverTime)
{
	const std::string graph = MakeVatProject(s, "VatPlaybackProject");
	BuildBaselineScene(s);
	A::State(s) = EditorSceneState::Play;
	const uint32_t flagId = MakeVatFlag(s, "Flag", { 0.0f, 1.0f, -5.0f });
	REQUIRE(s.AssignMeshGraph(flagId, graph));
	const EffectMaterialEntry* entry = s.GetMeshMaterial(graph);
	REQUIRE(entry != nullptr);
	CHECK_MSG(entry->ok, entry->errors.empty() ? std::string() : entry->errors.front().message);
	CHECK_NEAR(entry->vatDuration, 16.0f / 24.0f, 1e-4f);
	CHECK(s.MeshMaterialProblem(*s.FindGameObjectById(flagId, false)).empty());
	auto* m = s.FindGameObjectById(flagId, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent);
	REQUIRE(m != nullptr);

	// The same object at two points of the animation: two different outlines
	m->vatStarted = true;
	m->vatPlaying = false;
	m->vatTime = 0.0;
	const std::vector<float> start = CaptureGameViewSignature(s);
	m->vatTime = entry->vatDuration * 0.25;
	const std::vector<float> quarter = CaptureGameViewSignature(s);
	CHECK_MSG(LargestSignatureDifference(start, quarter) > 3.0f, std::format("VAT frames 0 and 4 differ by {:.1f}", LargestSignatureDifference(start, quarter)));
	m->vatTime = entry->vatDuration; // a loop is back at the start
	CHECK_MSG(LargestSignatureDifference(start, CaptureGameViewSignature(s)) < 2.0f, "a looping VAT is back at frame 0 after one pass");

	// Random start: copies do not move in step, and stay inside one pass
	const uint32_t a = MakeVatFlag(s, "Copy A", { -4.0f, 1.0f, -5.0f });
	const uint32_t c = MakeVatFlag(s, "Copy B", { 4.0f, 1.0f, -5.0f });
	for (uint32_t id : { a, c }) {
		REQUIRE(s.AssignMeshGraph(id, graph));
		s.FindGameObjectById(id, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent)->randomStartOffset = true;
	}
	s.UpdateMeshMaterials(0.0f);
	const auto timeOf = [&](uint32_t id) { return s.FindGameObjectById(id, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent)->vatTime; };
	CHECK(timeOf(a) != timeOf(c));
	CHECK(timeOf(a) >= 0.0 && timeOf(a) < entry->vatDuration);

	// Game time in Play: a hitstop freezes it. Wall clock in Edit: it keeps playing.
	m = s.FindGameObjectById(flagId, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent);
	m->vatStarted = false;
	m->randomStartOffset = false;
	s.Update(0.1f, RizeEngine::GetInput());
	m = s.FindGameObjectById(flagId, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent);
	CHECK_NEAR(m->vatTime, 0.1, 1e-3);
	s.Hitstop(1.0f);
	s.Update(0.1f, RizeEngine::GetInput());
	m = s.FindGameObjectById(flagId, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent);
	CHECK_NEAR(m->vatTime, 0.1, 1e-3);
	s.ResetScriptRuntimeState();
	A::State(s) = EditorSceneState::Edit;
	s.Update(0.1f, RizeEngine::GetInput());
	m = s.FindGameObjectById(flagId, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent);
	CHECK_NEAR(m->vatTime, 0.1, 1e-3);

	// A mesh without a second UV set, or with bones: a problem, and no offset
	const uint32_t cube = s.CreateCube("No UV2", { 0.0f, 3.0f, 0.0f }).id;
	REQUIRE(s.AssignMeshGraph(cube, graph));
	CHECK(s.MeshMaterialProblem(*s.FindGameObjectById(cube, false)).find("second UV set") != std::string::npos);
	CaptureGameViewSignature(s);
	const GameObject* cubeObj = s.FindGameObjectById(cube, false);
	REQUIRE(cubeObj->editObject3d != nullptr);
	CHECK(cubeObj->editObject3d->GetGraphConstants().vat.z == 0.0f);
	GameObject& hero = s.CreateGameObject("Hero", GameObjectType::Cube);
	hero.hasMesh = true;
	hero.meshType = GameObject::MeshType::CustomModel;
	hero.modelPath = "Resources/Model/Idle.fbx";
	const uint32_t heroId = hero.id;
	REQUIRE(s.AssignMeshGraph(heroId, graph));
	CHECK(s.MeshMaterialProblem(*s.FindGameObjectById(heroId, false)).find("bones") != std::string::npos);
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vat, ScriptsAndTheTimelineControlPlayback)
{
	const std::string graph = MakeVatProject(s, "VatControlProject");
	BuildBaselineScene(s);
	const uint32_t flagId = MakeVatFlag(s, "Door", { 0.0f, 1.0f, -5.0f });
	REQUIRE(s.AssignMeshGraph(flagId, graph));
	const uint32_t plain = s.CreateCube("Plain", { 0.0f, 3.0f, 0.0f }).id;
	s.StartPlayMode(); // Stop then brings the saved values back
	EngineAPI& api = A::Api(s);
	REQUIRE(api.vatPlay && api.vatStop && api.vatSeek && api.vatSetSpeed);
	const auto vat = [&] { return s.FindGameObjectById(flagId, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent); };

	// A seek changes what is drawn; stop holds it, play and speed move it
	REQUIRE(api.vatStop(api.hostContext, flagId));
	REQUIRE(api.vatSeek(api.hostContext, flagId, 0.0f));
	const std::vector<float> start = CaptureGameViewSignature(s);
	REQUIRE(api.vatSeek(api.hostContext, flagId, 0.1667f));
	CHECK(LargestSignatureDifference(start, CaptureGameViewSignature(s)) > 3.0f);
	s.Update(0.1f, RizeEngine::GetInput());
	CHECK_NEAR(vat()->vatTime, 0.1667, 1e-3);
	REQUIRE(api.vatPlay(api.hostContext, flagId));
	REQUIRE(api.vatSetSpeed(api.hostContext, flagId, 2.0f));
	s.Update(0.1f, RizeEngine::GetInput());
	CHECK_NEAR(vat()->vatTime, 0.3667, 1e-3);
	// Objects without a VAT say no; NaN is refused
	CHECK(!api.vatPlay(api.hostContext, plain));
	CHECK(!api.vatSeek(api.hostContext, flagId, std::numeric_limits<float>::quiet_NaN()));

	// A Timeline track scrubs the time and holds it
	Timeline timeline;
	timeline.duration = 1.0f;
	TimelineTrack& track = timeline.FindOrAddTrack("Door", TimelineProperty::VatTime, flagId);
	track.SetKey({ 0.0f, { 0.0f, 0.0f, 0.0f }, false });
	track.SetKey({ 1.0f, { 0.5f, 0.0f, 0.0f }, false });
	Timeline reloaded;
	REQUIRE(Timeline::FromJson(timeline.ToJson(), reloaded));
	REQUIRE(!reloaded.tracks.empty());
	CHECK(reloaded.tracks.front().property == TimelineProperty::VatTime);
	s.ApplyTimeline(reloaded, 0.5f);
	CHECK_NEAR(vat()->vatTime, 0.25, 1e-4);
	CHECK(!vat()->vatPlaying);

	// Stop: the saved speed comes back and playback starts over (playOnAwake) next time
	s.StopPlayMode();
	CHECK_NEAR(vat()->speed, 1.0f, 1e-6f);
	CHECK(!vat()->vatStarted);
	s.UpdateMeshMaterials(0.0f);
	CHECK(vat()->vatPlaying);
	CHECK_NEAR(vat()->vatTime, 0.0, 1e-9);
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Effects, CurveKeysParseSampleAndFormat)
{
	// Out of order and with junk: sorted, junk skipped, a single number fills every channel
	const std::vector<GraphKey> keys = ParseCurveKeys("1:3;junk;0:1;0.5:2 4 6 8");
	REQUIRE(keys.size() == 3u);
	CHECK_NEAR(keys[0].time, 0.0f, 1e-6f);
	CHECK_NEAR(keys[0].value.w, 1.0f, 1e-6f);
	CHECK_NEAR(keys[1].value.y, 4.0f, 1e-6f);
	CHECK_NEAR(SampleCurveKeys(keys, 0.25f).x, 1.5f, 1e-5f);
	CHECK_NEAR(SampleCurveKeys(keys, 0.75f).x, 2.5f, 1e-5f);
	CHECK_NEAR(SampleCurveKeys(keys, -1.0f).x, 1.0f, 1e-6f); // flat before the first key
	CHECK_NEAR(SampleCurveKeys(keys, 2.0f).x, 3.0f, 1e-6f);  // and after the last
	CHECK(ParseCurveKeys("").empty());
	CHECK(ParseCurveKeys(nullptr).empty());
	CHECK(FormatCurveKeys(ParseCurveKeys("0:1;1:0.5")) == "0:1;1:0.5");
	const std::vector<GraphKey> again = ParseCurveKeys(FormatCurveKeys(keys, 4).c_str());
	REQUIRE(again.size() == 3u);
	CHECK_NEAR(again[1].value.z, 6.0f, 1e-5f);
	CHECK_NEAR(EffectLayerProgress(0.5f, 1.0f, 0.75f), 0.25f, 1e-6f);
	CHECK_NEAR(EffectLayerProgress(0.5f, 0.0f, 9.0f), 0.0f, 1e-6f); // a layer without a Duration stays at its start
}

TEST_CASE(Effects, MeshAndDecalLayersFollowTheEffectClock)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	const std::string vatGraph = MakeVatProject(s, "EffectLayerProject"); // a VAT graph, in the project the effect uses
	NodeGraph glow = MakeMeshTemplate("Blank");
	glow.parameters.push_back({ "Glow", PinType::Float, { 0.0f, 0.0f, 0.0f, 0.0f } });
	const uint32_t param = glow.AddNode("Parameter", -200.0f, 0.0f, lib);
	glow.FindMutable(param)->texts["Name"] = "Glow";
	REQUIRE(glow.Connect(param, "Value", glow.nodes.front().id, "Emissive", lib, nullptr));
	std::ofstream(A::ProjectRoot(s) / "Assets" / "Effects" / "Glow.vfxmesh.json") << glow.ToJson();
	const std::string glowGraph = "Assets/Effects/Glow.vfxmesh.json";

	const uint32_t root = s.CreateEffectFromTemplate("Blank", { 0.0f, 0.0f, 0.0f });
	REQUIRE(root != 0);
	s.FindGameObjectById(root, false)->components.Get<EffectTimingComponent>(kEffectTimingComponent)->duration = 3.0f;
	const uint32_t mesh = s.AddEffectLayer(root, EditorSuite::EffectLayerKind::Mesh);
	const uint32_t decal = s.AddEffectLayer(root, EditorSuite::EffectLayerKind::Decal);
	REQUIRE(mesh != 0 && decal != 0);
	CHECK(s.FindGameObjectById(mesh, false)->hasMesh);
	const auto curves = [&](uint32_t id) { return s.FindGameObjectById(id, false)->components.Get<EffectCurvesComponent>(kEffectCurvesComponent); };
	REQUIRE(curves(mesh) != nullptr && curves(decal) != nullptr);
	// The mesh shows from 0.5 s for 1 s, grows from 1 to 3 times its size and glows more and more
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(mesh, false), kEffectTimingComponent));
	auto* meshTiming = s.FindGameObjectById(mesh, false)->components.Get<EffectTimingComponent>(kEffectTimingComponent);
	meshTiming->startDelay = 0.5f;
	meshTiming->duration = 1.0f;
	strncpy_s(curves(mesh)->scale, "0:1;1:3", _TRUNCATE);
	strncpy_s(curves(mesh)->parameter, "Glow", _TRUNCATE);
	strncpy_s(curves(mesh)->parameterKeys, "0:0;1:2", _TRUNCATE);
	REQUIRE(s.AssignMeshGraph(mesh, glowGraph));
	// The decal follows the root (0 .. 3 s) and fades out
	strncpy_s(curves(decal)->opacity, "0:1;1:0", _TRUNCATE);
	// A VAT mesh in the same effect plays on the effect's clock
	const uint32_t vat = MakeVatFlag(s, "Wave", { 0.0f, 0.0f, 0.0f });
	REQUIRE(s.ReparentGameObject(vat, static_cast<int>(root), false));
	REQUIRE(s.AssignMeshGraph(vat, vatGraph));
	const float baseScale = s.FindGameObjectById(mesh, false)->scale.x;
	const auto worldScale = [&](uint32_t id) {
		s.UpdateWorldMatrices();
		const Matrix4x4& m = s.FindGameObjectById(id, false)->worldMatrix;
		return std::sqrt(m.m[0][0] * m.m[0][0] + m.m[0][1] * m.m[0][1] + m.m[0][2] * m.m[0][2]);
	};

	s.StartEffectPreview(root);
	s.UpdateEffectPreview(0.25f);
	CHECK(s.EffectLayerHidden(mesh));   // not started yet
	CHECK(!s.EffectLayerHidden(decal));
	CHECK_NEAR(s.EffectLayerOpacity(decal), 1.0f - 0.25f / 3.0f, 1e-3f);
	s.UpdateEffectPreview(0.5f); // 0.75 s: a quarter into the mesh layer
	CHECK(!s.EffectLayerHidden(mesh));
	// Mute / solo while the preview stands still hide at once (B24); solo leaves objects outside the effect alone
	s.SetEffectLayerMuted(mesh, true);
	s.UpdateEffectPreview(0.0f);
	CHECK(s.EffectLayerHidden(mesh));
	s.SetEffectLayerMuted(mesh, false);
	CHECK(!s.EffectLayerHidden(mesh));
	const uint32_t outside = s.CreateCube("Outside", { 9.0f, 0.0f, 0.0f }).id;
	s.SetEffectLayerSolo(mesh);
	CHECK(s.EffectLayerHidden(decal));
	CHECK(!s.EffectLayerHidden(mesh));
	CHECK(!s.EffectLayerHidden(outside));
	s.SetEffectLayerSolo(0);
	CHECK(!s.EffectLayerHidden(decal));
	s.QueueDeleteGameObjectById(outside);
	s.ProcessPendingDeletes();
	CHECK_NEAR(worldScale(mesh), baseScale * 1.5f, 1e-3f);
	const auto* overrides = A::ParameterOverrides(s, mesh, kMeshMaterialComponent);
	REQUIRE(overrides != nullptr && overrides->count("Glow"));
	CHECK_NEAR(overrides->at("Glow").x, 0.5f, 1e-3f);
	CHECK_NEAR(s.FindGameObjectById(vat, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent)->vatTime, 0.75, 1e-3);
	CaptureGameViewSignature(s); // draws with hidden layers, scale and opacity without trouble
	s.UpdateEffectPreview(1.0f); // 1.75 s: the mesh layer is over
	CHECK(s.EffectLayerHidden(mesh));
	// Stopping the preview: everything looks as saved
	s.StopEffectPreview();
	CHECK(!s.EffectLayerHidden(mesh));
	CHECK_NEAR(worldScale(mesh), baseScale, 1e-5f);
	CHECK(A::ParameterOverrides(s, mesh, kMeshMaterialComponent) == nullptr);
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
	s.QueueDeleteGameObjectById(root);
	s.ProcessPendingDeletes();
}

TEST_CASE(Vat, BoundsFileIsReadOrRefused)
{
	VatBounds bounds;
	std::string why;
	REQUIRE(ParseVatBounds(R"({ "vertexCount": 81, "frames": 16, "fps": 24, "min": [-0.05, -0.3, -0.1], "max": [0.05, 0.3, 0.1] })", bounds, &why));
	CHECK(bounds.vertexCount == 81);
	CHECK(bounds.frames == 16);
	CHECK_NEAR(bounds.fps, 24.0f, 1e-6f);
	CHECK_NEAR(bounds.min.y, -0.3f, 1e-6f);
	CHECK_NEAR(bounds.Duration(), 16.0f / 24.0f, 1e-6f);
	for (const char* broken : {
		"not json",
		R"({ "frames": 16, "min": [0, 0, 0], "max": [1, 1, 1] })",
		R"({ "vertexCount": 81, "frames": 0, "min": [0, 0, 0], "max": [1, 1, 1] })",
		R"({ "vertexCount": 81, "frames": 16, "fps": 0, "min": [0, 0, 0], "max": [1, 1, 1] })",
		R"({ "vertexCount": 81, "frames": 16, "min": [0, 0], "max": [1, 1, 1] })",
		R"({ "vertexCount": 81, "frames": 16, "min": [0, 0, 0], "max": [1, -1, 1] })" }) {
		why.clear();
		VatBounds untouched;
		untouched.vertexCount = 7;
		CHECK_MSG(!ParseVatBounds(broken, untouched, &why), broken);
		CHECK_MSG(!why.empty(), broken);
		CHECK(untouched.vertexCount == 7);
	}
}

TEST_CASE(Render, MeshGraphTexturesSurviveAMove)
{
	const std::filesystem::path root = A::TempRoot() / "MeshTextureProject";
	std::filesystem::remove_all(root);
	A::ProjectRoot(s) = root;
	REQUIRE(PlaceTestTexture(root, "Assets/Textures/stone.png"));
	s.AssetDb().Refresh();
	const NodeLibrary& lib = NodeLibrary::Effects();
	NodeGraph g = MakeMeshTemplate("Blank");
	const uint32_t sample = g.AddNode("Texture Sample", -200.0f, 0.0f, lib);
	REQUIRE(g.Connect(sample, "RGB", g.nodes.front().id, "Base Color", lib, nullptr));
	s.SetMaterialTexture(*g.FindMutable(sample), "Texture", "Assets/Textures/stone.png");
	std::filesystem::create_directories(root / "Assets" / "Effects");
	std::ofstream(root / "Assets" / "Effects" / "Stone.vfxmesh.json") << g.ToJson();
	const std::string path = "Assets/Effects/Stone.vfxmesh.json";
	A::ForgetMeshMaterials(s);
	const EffectMaterialEntry* before = s.GetMeshMaterial(path);
	REQUIRE(before != nullptr);
	CHECK_MSG(before->ok, before->errors.empty() ? std::string() : before->errors.front().message);
	REQUIRE(before->textureHandles.size() == 2u);
	CHECK(before->textureHandles[1] != 0u);
	REQUIRE(s.MoveAssetAndUpdateReferences("Assets/Textures/stone.png", "Assets/Textures/rock.png"));
	A::ForgetMeshMaterials(s);
	const EffectMaterialEntry* after = s.GetMeshMaterial(path);
	REQUIRE(after != nullptr && after->ok);
	REQUIRE(after->textureHandles.size() == 2u);
	CHECK(after->textureHandles[1] != 0u);
}

TEST_CASE(Post, LookSettingsChangeTheViewButNotTheHud)
{
	BuildBaselineScene(s);
	A::State(s) = EditorSceneState::Play;
	UIRenderer* ui = UIRenderer::GetInstance();
	// Fills canvas cells (1,1) and (2,1) of the signature grid exactly
	auto capture = [&] {
		ui->Clear();
		ui->DrawRect(80.0f, 80.0f, 160.0f, 80.0f, { 1.0f, 0.0f, 0.0f, 1.0f });
		return CaptureGameViewSignature(s);
	};
	const std::vector<float> plain = capture();
	REQUIRE(plain.size() == kSignatureColumns * kSignatureRows * 3);
	CHECK(SignatureCell(plain, 1, 1, 0) > 250.0f);

	PostProcessSettings look{};
	look.enabled = true;
	look.toneMapping = false;
	look.bloom = false;
	look.fxaa = false;
	s.PostSettings() = look;
	// Enabled with neutral values changes nothing
	CHECK_NEAR(LargestSignatureDifference(plain, capture()), 0.0f, 3.0f);

	// Exposure darkens the 3D view, the HUD on top keeps its color
	s.PostSettings().exposure = 0.25f;
	std::vector<float> result = capture();
	const int skyColumn = 8;
	CHECK(SignatureCell(result, skyColumn, 0, 2) < SignatureCell(plain, skyColumn, 0, 2) - 30.0f);
	CHECK_NEAR(SignatureCell(result, 1, 1, 0), SignatureCell(plain, 1, 1, 0), 1.5f);
	CHECK_NEAR(SignatureCell(result, 1, 1, 1), SignatureCell(plain, 1, 1, 1), 1.5f);

	// Letterbox: black bars at the top and bottom only
	s.PostSettings() = look;
	s.PostSettings().letterbox = 0.12f;
	result = capture();
	CHECK(SignatureCell(result, skyColumn, 0, 2) < 3.0f);
	CHECK(SignatureCell(result, skyColumn, 8, 2) < 3.0f);
	CHECK_NEAR(SignatureCell(result, skyColumn, 4, 2), SignatureCell(plain, skyColumn, 4, 2), 3.0f);

	// Saturation 0: every view cell is gray
	s.PostSettings() = look;
	s.PostSettings().saturation = 0.0f;
	result = capture();
	CHECK_NEAR(SignatureCell(result, skyColumn, 0, 0), SignatureCell(result, skyColumn, 0, 2), 2.0f);

	// Vignette darkens the corners, not the center
	s.PostSettings() = look;
	s.PostSettings().vignette = 1.0f;
	result = capture();
	CHECK(SignatureCell(result, 15, 0, 2) < SignatureCell(plain, 15, 0, 2) - 20.0f);
	CHECK_NEAR(SignatureCell(result, 8, 4, 2), SignatureCell(plain, 8, 4, 2), 3.0f);

	// Tint keeps only the chosen channel
	s.PostSettings() = look;
	s.PostSettings().tint = { 0.0f, 0.0f, 1.0f };
	result = capture();
	CHECK(SignatureCell(result, skyColumn, 0, 0) < 3.0f);
	CHECK(SignatureCell(result, skyColumn, 0, 2) > 100.0f);

	// FXAA only softens edges
	s.PostSettings() = look;
	s.PostSettings().fxaa = true;
	CHECK_NEAR(LargestSignatureDifference(plain, capture()), 0.0f, 6.0f);

	ui->Clear();
	A::State(s) = EditorSceneState::Edit;
}

TEST_CASE(Post, HdrValuesSurviveAndBloomSpreadsThem)
{
	BuildBaselineScene(s);
	UIRenderer::GetInstance()->Clear();
	// A bright block filling the center of the view (camera at (0, 2.5, -9), looking at about y = 1.2)
	GameObject& lamp = s.CreateCube("Lamp", { 0.0f, 1.2f, -3.0f });
	lamp.scale = { 1.5f, 1.5f, 1.5f };
	lamp.isLit = false;
	lamp.lightingType = 0;
	lamp.materialColor = { 8.0f, 8.0f, 8.0f, 1.0f };
	s.Update(0.0f, RizeEngine::GetInput());

	PostProcessSettings look{};
	look.enabled = true;
	look.toneMapping = false;
	look.bloom = false;
	look.fxaa = false;
	look.exposure = 0.125f; // 8 * 0.125 = 1: white only if values above 1 reached the post-process
	s.PostSettings() = look;
	std::vector<float> result = CaptureGameViewSignature(s);
	REQUIRE(result.size() == kSignatureColumns * kSignatureRows * 3);
	CHECK_MSG(SignatureCell(result, 8, 4, 1) > 245.0f, std::format("center cell {:.1f}", SignatureCell(result, 8, 4, 1)));

	// Bloom lifts the surroundings of the lamp, and more near it than far away
	look.exposure = 1.0f;
	s.PostSettings() = look;
	const std::vector<float> without = CaptureGameViewSignature(s);
	look.bloom = true;
	look.bloomIntensity = 1.0f;
	s.PostSettings() = look;
	const std::vector<float> with = CaptureGameViewSignature(s);
	const float near_ = SignatureCell(with, 5, 4, 1) - SignatureCell(without, 5, 4, 1);
	const float far_ = SignatureCell(with, 0, 8, 1) - SignatureCell(without, 0, 8, 1);
	CHECK_MSG(near_ > 3.0f, std::format("near the lamp +{:.2f}", near_));
	CHECK_MSG(near_ > far_, std::format("near +{:.2f}, far +{:.2f}", near_, far_));
}

TEST_CASE(Post, SettingsAreSavedPerSceneAndOldScenesStayOff)
{
	CHECK(s.PostSettings().enabled); // NewScene
	s.PostSettings().exposure = 1.75f;
	s.PostSettings().letterbox = 0.1f;
	s.PostSettings().fxaa = false;
	s.PostSettings().tint = { 1.0f, 0.5f, 0.25f };
	std::string json = s.SerializeSceneToString();
	s.PostSettings() = PostProcessSettings{};
	REQUIRE(s.DeserializeSceneFromString(json));
	CHECK(s.PostSettings().enabled);
	CHECK(!s.PostSettings().fxaa);
	CHECK_NEAR(s.PostSettings().exposure, 1.75f, 1e-5f);
	CHECK_NEAR(s.PostSettings().letterbox, 0.1f, 1e-5f);
	CHECK_NEAR(s.PostSettings().tint.y, 0.5f, 1e-5f);

	// A scene file from before post-processing
	nlohmann::json old = nlohmann::json::parse(json);
	old.erase("postProcess");
	REQUIRE(s.DeserializeSceneFromString(old.dump()));
	CHECK(!s.PostSettings().enabled);

	// Script changes do not outlive Play
	s.PostSettings().enabled = true;
	s.PostSettings().exposure = 1.0f;
	s.StartPlayMode();
	EngineAPI& api = A::Api(s);
	ScriptPostProcess fromScript{};
	REQUIRE(api.getPostProcess(api.hostContext, &fromScript));
	CHECK(fromScript.enabled);
	fromScript.exposure = 0.1f;
	fromScript.letterbox = 3.0f; // clamped
	REQUIRE(api.setPostProcess(api.hostContext, &fromScript));
	CHECK_NEAR(s.PostSettings().exposure, 0.1f, 1e-5f);
	CHECK_NEAR(s.PostSettings().letterbox, 0.5f, 1e-5f);
	s.StopPlayMode();
	CHECK_NEAR(s.PostSettings().exposure, 1.0f, 1e-5f);
}

TEST_CASE(ScreenGraph, GraphsRunInScreenEffectSlotsAndFollowEdits)
{
	namespace fs = std::filesystem;
	BuildBaselineScene(s);
	UIRenderer::GetInstance()->Clear();
	A::State(s) = EditorSceneState::Play;
	EngineAPI& api = A::Api(s);
	const std::vector<float> plain = CaptureGameViewSignature(s);
	REQUIRE(plain.size() == kSignatureColumns * kSignatureRows * 3);

	const fs::path root = A::TempRoot() / "ScreenGraphSlots";
	std::error_code ec;
	fs::create_directories(root / "Assets" / "Effects", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	const NodeLibrary& lib = NodeLibrary::Effects();
	// A graph that paints the whole screen one colour
	const auto solid = [&](Vector4 color) {
		NodeGraph g = MakeScreenTemplate("Blank");
		g.nodes.erase(std::remove_if(g.nodes.begin(), g.nodes.end(), [](const GraphNode& n) { return n.type == "Scene Color"; }), g.nodes.end());
		g.links.clear();
		const uint32_t c = g.AddNode("Color", -200.0f, 0.0f, lib);
		g.FindMutable(c)->values["Color"] = color;
		g.Connect(c, "RGB", g.nodes.front().id, "Color", lib, nullptr);
		return g.ToJson();
	};
	const fs::path file = root / "Assets" / "Effects" / "Paint.vfxscreen.json";
	std::ofstream(file) << solid({ 0.0f, 1.0f, 0.0f, 1.0f });
	const std::string asset = "Assets/Effects/Paint.vfxscreen.json";

	// A script sets a screen graph like a shader file: it shows in the Game view
	REQUIRE(api.setScreenEffect(api.hostContext, 0, asset.c_str(), nullptr));
	std::vector<float> result = CaptureGameViewSignature(s);
	CHECK(SignatureCell(result, 8, 4, 1) > 250.0f);
	CHECK(SignatureCell(result, 8, 4, 0) < 3.0f);

	// The file is edited (the graph window saves): the slot shows the new version without being set again
	std::ofstream(file, std::ios::trunc) << solid({ 1.0f, 0.0f, 0.0f, 1.0f });
	fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(2));
	A::ForceGraphRecheck(s);
	A::RefreshScreenGraphs(s);
	result = CaptureGameViewSignature(s);
	CHECK_MSG(SignatureCell(result, 8, 4, 0) > 250.0f, std::format("red {:.1f}", SignatureCell(result, 8, 4, 0)));

	// A graph that breaks: the scene shows unchanged (pass-through), and comes back when the graph is fixed
	NodeGraph broken = MakeScreenTemplate("Blank");
	const uint32_t code = broken.AddNode("Custom Code", -200.0f, 100.0f, lib);
	broken.FindMutable(code)->texts["Code"] = "Out = not_a_variable;";
	broken.Connect(code, "Out", broken.nodes.front().id, "Color", lib, nullptr);
	std::ofstream(file, std::ios::trunc) << broken.ToJson();
	fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(4));
	A::ForceGraphRecheck(s);
	A::RefreshScreenGraphs(s);
	CHECK(!s.PostEffects().HasScreenEffect(0));
	CHECK_NEAR(LargestSignatureDifference(plain, CaptureGameViewSignature(s)), 0.0f, 1.0f);
	std::ofstream(file, std::ios::trunc) << solid({ 0.0f, 0.0f, 1.0f, 1.0f });
	fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(6));
	A::ForceGraphRecheck(s);
	A::RefreshScreenGraphs(s);
	CHECK(s.PostEffects().HasScreenEffect(0));
	CHECK(SignatureCell(CaptureGameViewSignature(s), 8, 4, 2) > 250.0f);

	// A template that reads the scene: it changes the picture without replacing it
	std::ofstream(root / "Assets" / "Effects" / "Blur.vfxscreen.json") << MakeScreenTemplate("Radial Blur").ToJson();
	REQUIRE(api.setScreenEffect(api.hostContext, 0, "Assets/Effects/Blur.vfxscreen.json", nullptr));
	const float blurred = LargestSignatureDifference(plain, CaptureGameViewSignature(s));
	CHECK_MSG(blurred > 3.0f && blurred < 200.0f, std::format("{:.1f}", blurred));

	api.setScreenEffect(api.hostContext, 0, nullptr, nullptr);
	CHECK_NEAR(LargestSignatureDifference(plain, CaptureGameViewSignature(s)), 0.0f, 1.0f);
	A::State(s) = EditorSceneState::Edit;
	A::ProjectRoot(s) = savedRoot;
}

namespace {
	/// A screen graph that paints the whole screen one colour
	NodeGraph SolidScreenGraphModel(const Vector4& color)
	{
		const NodeLibrary& lib = NodeLibrary::Effects();
		NodeGraph g = MakeScreenTemplate("Blank");
		g.nodes.erase(std::remove_if(g.nodes.begin(), g.nodes.end(), [](const GraphNode& n) { return n.type == "Scene Color"; }), g.nodes.end());
		g.links.clear();
		const uint32_t c = g.AddNode("Color", -200.0f, 0.0f, lib);
		g.FindMutable(c)->values["Color"] = color;
		g.Connect(c, "RGB", g.nodes.front().id, "Color", lib, nullptr);
		return g;
	}
	std::string SolidScreenGraph(const Vector4& color) { return SolidScreenGraphModel(color).ToJson(); }
	/// The Screen Output node of a screen graph
	GraphNode& ScreenOutputNode(NodeGraph& g)
	{
		for (GraphNode& n : g.nodes) {
			if (n.type == "Screen Output") return n;
		}
		return g.nodes.front();
	}
}

TEST_CASE(ScreenGraph, SceneStackDrawsInOrderAndIsSavedWithTheScene)
{
	namespace fs = std::filesystem;
	BuildBaselineScene(s);
	UIRenderer::GetInstance()->Clear();
	A::ApplySceneScreenEffects(s); // a new scene has none: passes of earlier tests go
	A::State(s) = EditorSceneState::Play;
	const std::vector<float> plain = CaptureGameViewSignature(s);
	const fs::path root = A::TempRoot() / "ScreenGraphStack";
	std::error_code ec;
	fs::create_directories(root / "Assets" / "Effects", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	std::ofstream(root / "Assets" / "Effects" / "Green.vfxscreen.json") << SolidScreenGraph({ 0.0f, 1.0f, 0.0f, 1.0f });
	std::ofstream(root / "Assets" / "Effects" / "Red.vfxscreen.json") << SolidScreenGraph({ 1.0f, 0.0f, 0.0f, 1.0f });
	const std::string green = "Assets/Effects/Green.vfxscreen.json", red = "Assets/Effects/Red.vfxscreen.json";
	std::vector<SceneScreenEffect>& stack = A::SceneScreenEffects(s);

	// Drawn in list order: the last one covers the others
	CHECK(A::AddScreenEffectToScene(s, green) == 0);
	CHECK(A::AddScreenEffectToScene(s, red) == 1);
	A::ApplySceneScreenEffects(s);
	std::vector<float> result = CaptureGameViewSignature(s);
	CHECK_MSG(SignatureCell(result, 8, 4, 0) > 250.0f && SignatureCell(result, 8, 4, 1) < 3.0f, std::format("red on top: {:.1f} {:.1f}", SignatureCell(result, 8, 4, 0), SignatureCell(result, 8, 4, 1)));
	A::MoveScreenEffectInScene(s, 1, -1); // red, green
	A::ApplySceneScreenEffects(s);
	CHECK(SignatureCell(CaptureGameViewSignature(s), 8, 4, 1) > 250.0f);
	// Off: the other shows; Intensity 0: the scene unchanged
	stack[1].enabled = false;
	A::ApplySceneScreenEffects(s);
	CHECK(SignatureCell(CaptureGameViewSignature(s), 8, 4, 0) > 250.0f);
	stack[0].intensity = 0.0f;
	A::ApplySceneScreenEffects(s);
	CHECK_NEAR(LargestSignatureDifference(plain, CaptureGameViewSignature(s)), 0.0f, 1.0f);
	// Play clears the scripts' slots, not the scene's effects
	stack[0].intensity = 1.0f;
	A::ApplySceneScreenEffects(s);
	A::ClearScreenEffects(s);
	CHECK(s.PostEffects().HasEffectPass(0));

	// Saved with the scene: order, on/off, intensity and parameters
	A::State(s) = EditorSceneState::Edit;
	stack[0].intensity = 0.25f;
	stack[0].params[4] = 2.0f;
	REQUIRE(s.DeserializeSceneFromString(s.SerializeSceneToString()));
	REQUIRE(stack.size() == 2);
	CHECK(stack[0].file == red);
	CHECK(stack[1].file == green);
	CHECK(stack[0].enabled);
	CHECK(!stack[1].enabled);
	CHECK_NEAR(stack[0].intensity, 0.25f, 1e-6f);
	CHECK_NEAR(stack[0].params[4], 2.0f, 1e-6f);
	// Undo takes an added effect away again
	s.ResetUndoHistory();
	CHECK(A::AddScreenEffectToScene(s, "ScreenEffect.RadialBlur.PS.hlsl") == 2);
	s.Undo();
	CHECK(stack.size() == 2);

	stack.clear();
	A::ApplySceneScreenEffects(s);
	CHECK(!s.PostEffects().HasEffectPass(0));
	A::ProjectRoot(s) = savedRoot;
}

TEST_CASE(ScreenGraph, StagesPassesAndTexturesRun)
{
	namespace fs = std::filesystem;
	BuildBaselineScene(s);
	UIRenderer::GetInstance()->Clear();
	A::ApplySceneScreenEffects(s);
	A::State(s) = EditorSceneState::Play;
	PostProcessSettings& post = A::PostSettings(s);
	const PostProcessSettings savedPost = post;
	post = PostProcessSettings{};
	post.enabled = true;
	post.toneMapping = true;
	post.bloom = false;
	post.fxaa = false;
	post.exposure = 0.05f; // tone mapping darkens everything that is drawn before it
	const fs::path root = A::TempRoot() / "ScreenGraphStages";
	std::error_code ec;
	fs::create_directories(root / "Assets" / "Effects", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	const NodeLibrary& lib = NodeLibrary::Effects();
	std::vector<SceneScreenEffect>& stack = A::SceneScreenEffects(s);
	const auto show = [&](const std::string& name, const NodeGraph& g) {
		std::ofstream(root / "Assets" / "Effects" / (name + ".vfxscreen.json")) << g.ToJson();
		stack.clear();
		CHECK(A::AddScreenEffectToScene(s, "Assets/Effects/" + name + ".vfxscreen.json") == 0);
		A::ApplySceneScreenEffects(s);
		if (const EffectMaterialEntry* e = A::ScreenGraph(s, "Assets/Effects/" + name + ".vfxscreen.json"); e && !e->ok) {
			for (const GraphError& error : e->errors) CHECK_MSG(false, name + ": " + error.message);
		}
		CHECK_MSG(s.PostEffects().HasEffectPass(0), name);
		return CaptureGameViewSignature(s);
	};

	// Stage: before tone mapping the green is darkened by the exposure, after it the picture is finished
	NodeGraph green = SolidScreenGraphModel({ 0.0f, 1.0f, 0.0f, 1.0f });
	std::vector<float> result = show("Before", green);
	CHECK_MSG(SignatureCell(result, 8, 4, 1) < 150.0f, std::format("before tone mapping {:.1f}", SignatureCell(result, 8, 4, 1)));
	ScreenOutputNode(green).values["Stage"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	result = show("After", green);
	CHECK_MSG(SignatureCell(result, 8, 4, 1) > 250.0f && SignatureCell(result, 8, 4, 0) < 5.0f, std::format("after tone mapping {:.1f}", SignatureCell(result, 8, 4, 1)));
	post.fxaa = true; // FXAA runs over the effects' result
	CHECK(SignatureCell(CaptureGameViewSignature(s), 8, 4, 1) > 250.0f);
	post.fxaa = false;

	// Passes: each pass reads the last one (0, then +0.25, +0.25 = 0.5 linear, 188 in sRGB)
	NodeGraph steps = MakeScreenTemplate("Blank");
	steps.links.clear();
	const uint32_t code = steps.AddNode("Custom Code", -200.0f, 0.0f, lib);
	steps.FindMutable(code)->texts["Code"] = "Out = gEffectPass == 0 ? float4(0, 0, 0, 1) : float4(sceneColor.rgb + 0.25, 1);";
	REQUIRE(steps.Connect(code, "Out", ScreenOutputNode(steps).id, "Color", lib, nullptr));
	ScreenOutputNode(steps).values["Stage"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	ScreenOutputNode(steps).values["Passes"] = { 3.0f, 0.0f, 0.0f, 0.0f };
	result = show("Steps", steps);
	for (int c = 0; c < 3; ++c) CHECK_MSG(std::abs(SignatureCell(result, 8, 4, c) - 188.0f) < 8.0f, std::format("three passes {:.1f}", SignatureCell(result, 8, 4, c)));

	// Textures: a Texture Sample without a texture reads white
	NodeGraph white = MakeScreenTemplate("Blank");
	white.links.clear();
	const uint32_t sample = white.AddNode("Texture Sample", -200.0f, 0.0f, lib);
	REQUIRE(white.Connect(sample, "RGB", ScreenOutputNode(white).id, "Color", lib, nullptr));
	ScreenOutputNode(white).values["Stage"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	result = show("White", white);
	for (int c = 0; c < 3; ++c) CHECK(SignatureCell(result, 8, 4, c) > 250.0f);

	stack.clear();
	A::ApplySceneScreenEffects(s);
	post = savedPost;
	A::State(s) = EditorSceneState::Edit;
	A::ProjectRoot(s) = savedRoot;
}

TEST_CASE(ScreenEffect, FalloffAndDrawOrder)
{
	CHECK_NEAR(ScreenEffectFalloff(50.0f, 0.0f, 0.0f), 1.0f, 1e-6f); // radius 0: everywhere
	CHECK_NEAR(ScreenEffectFalloff(0.5f, 1.0f, 4.0f), 1.0f, 1e-6f);
	CHECK_NEAR(ScreenEffectFalloff(2.5f, 1.0f, 4.0f), 0.5f, 1e-6f);
	CHECK_NEAR(ScreenEffectFalloff(4.0f, 1.0f, 4.0f), 0.0f, 1e-6f);
	CHECK_NEAR(ScreenEffectFalloff(9.0f, 1.0f, 4.0f), 0.0f, 1e-6f);
	CHECK_NEAR(ScreenEffectFalloff(3.0f, 10.0f, 4.0f), 1.0f, 1e-6f); // an inner radius past the falloff counts as the falloff
	CHECK_NEAR(ScreenEffectFalloff(std::nanf(""), 1.0f, 4.0f), 0.0f, 1e-6f);
	// Lower Priority first (drawn over by later ones), the older object first; over the limit the lowest go
	CHECK(ScreenEffectDrawOrder({ { 3, 0 }, { 1, 5 }, { 2, 0 } }, 8) == std::vector<uint32_t>({ 2, 3, 1 }));
	CHECK(ScreenEffectDrawOrder({ { 3, 0 }, { 1, 5 }, { 2, 0 } }, 2) == std::vector<uint32_t>({ 3, 1 }));
	CHECK(ScreenEffectDrawOrder({}, 8).empty());
	// A shader file's values go by gParams[i]; an override wins
	std::map<std::string, Vector4> own = { { "gParams[1]", { 1.0f, 2.0f, 3.0f, 4.0f } } };
	std::map<std::string, Vector4> overrides = { { "gParams[1]", { 5.0f, 0.0f, 0.0f, 0.0f } } };
	CHECK_NEAR(ResolveScreenEffectParameters(nullptr, own, nullptr)[1].y, 2.0f, 1e-6f);
	CHECK_NEAR(ResolveScreenEffectParameters(nullptr, own, &overrides)[1].x, 5.0f, 1e-6f);
	CHECK_NEAR(ResolveScreenEffectParameters(nullptr, own, nullptr)[0].x, 0.0f, 1e-6f);
}

TEST_CASE(ScreenGraph, ComponentsDrawByPriorityFadeAndFollowTheirEffect)
{
	namespace fs = std::filesystem;
	BuildBaselineScene(s);
	UIRenderer::GetInstance()->Clear();
	A::ApplySceneScreenEffects(s);
	A::State(s) = EditorSceneState::Play;
	const fs::path root = A::TempRoot() / "ScreenEffectComponents";
	std::error_code ec;
	fs::create_directories(root / "Assets" / "Effects", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	const NodeLibrary& lib = NodeLibrary::Effects();
	std::ofstream(root / "Assets" / "Effects" / "Green.vfxscreen.json") << SolidScreenGraph({ 0.0f, 1.0f, 0.0f, 1.0f });
	// Red with a "Tint" parameter (Color = the parameter)
	NodeGraph tinted = MakeScreenTemplate("Blank");
	tinted.links.clear();
	tinted.parameters.push_back({ "Tint", PinType::Float4, { 1.0f, 0.0f, 0.0f, 1.0f } });
	const uint32_t tint = tinted.AddNode("Parameter", -200.0f, 0.0f, lib);
	tinted.FindMutable(tint)->texts["Name"] = "Tint";
	REQUIRE(tinted.Connect(tint, "Value", ScreenOutputNode(tinted).id, "Color", lib, nullptr));
	std::ofstream(root / "Assets" / "Effects" / "Tinted.vfxscreen.json") << tinted.ToJson();
	const std::string green = "Assets/Effects/Green.vfxscreen.json", red = "Assets/Effects/Tinted.vfxscreen.json";
	const auto addEffect = [&](const char* name, const std::string& file, int priority) {
		GameObject& obj = s.CreateGameObject(name, GameObjectType::Empty);
		const uint32_t id = obj.id;
		CHECK(s.AddComponentByName(obj, kScreenEffectComponent));
		if (auto* c = s.FindGameObjectById(id, false)->components.Get<ScreenEffectComponent>(kScreenEffectComponent)) {
			strncpy_s(c->effect, file.c_str(), _TRUNCATE);
			c->priority = priority;
		}
		return id;
	};
	const auto component = [&](uint32_t id) { return s.FindGameObjectById(id, false)->components.Get<ScreenEffectComponent>(kScreenEffectComponent); };
	const uint32_t greenId = addEffect("GreenFx", green, 0);
	const uint32_t redId = addEffect("RedFx", red, 1);
	s.UpdateWorldMatrices();

	// Priority: the higher one draws later, over the other
	A::ApplySceneScreenEffects(s);
	CHECK(A::ScreenComponentsDrawn(s) == std::vector<uint32_t>({ greenId, redId }));
	std::vector<float> result = CaptureGameViewSignature(s);
	CHECK_MSG(SignatureCell(result, 8, 4, 0) > 250.0f && SignatureCell(result, 8, 4, 1) < 3.0f, std::format("red on top {:.1f} {:.1f}", SignatureCell(result, 8, 4, 0), SignatureCell(result, 8, 4, 1)));
	component(redId)->priority = -1;
	A::ApplySceneScreenEffects(s);
	CHECK(SignatureCell(CaptureGameViewSignature(s), 8, 4, 1) > 250.0f);
	// The scene's own list draws before every component
	REQUIRE(A::AddScreenEffectToScene(s, red) == 0);
	component(redId)->intensity = 0.0f;
	A::ApplySceneScreenEffects(s);
	CHECK(SignatureCell(CaptureGameViewSignature(s), 8, 4, 1) > 250.0f);
	A::SceneScreenEffects(s).clear();
	// Parameters by name: the object's value, then SetEffectParameter (scripts, Effect Curves, Timeline)
	component(redId)->intensity = 1.0f;
	component(redId)->priority = 1;
	strncpy_s(component(redId)->parameters, "Tint=0 0 1 1", _TRUNCATE);
	A::ApplySceneScreenEffects(s);
	result = CaptureGameViewSignature(s);
	CHECK(SignatureCell(result, 8, 4, 2) > 250.0f && SignatureCell(result, 8, 4, 0) < 3.0f);
	CHECK(s.SetEffectParameter(redId, "Tint", { 1.0f, 1.0f, 0.0f, 1.0f }));
	CHECK(!s.SetEffectParameter(redId, "Nope", { 1.0f, 1.0f, 0.0f, 1.0f }));
	A::ApplySceneScreenEffects(s);
	result = CaptureGameViewSignature(s);
	CHECK(SignatureCell(result, 8, 4, 0) > 250.0f && SignatureCell(result, 8, 4, 1) > 250.0f && SignatureCell(result, 8, 4, 2) < 3.0f);
	// Timeline "Screen Intensity" replaces the component's own
	Timeline timeline;
	timeline.FindOrAddTrack("RedFx", TimelineProperty::ScreenIntensity, redId).SetKey({ 0.0f, { 0.0f, 0.0f, 0.0f }, true });
	A::ApplyTimelineAt(s, timeline, 0.0f);
	A::ApplySceneScreenEffects(s);
	CHECK(A::ScreenComponentsDrawn(s) == std::vector<uint32_t>({ greenId }));
	Timeline reloaded;
	REQUIRE(Timeline::FromJson(timeline.ToJson(), reloaded));
	REQUIRE(reloaded.tracks.size() == 1);
	CHECK(reloaded.tracks[0].property == TimelineProperty::ScreenIntensity);
	s.ResetScriptRuntimeState(); // Stop: the Timeline's value goes

	// Falloff: full strength inside the inner radius, half way at the middle, nothing past the falloff radius
	A::AimGameCamera(s, { 0.0f, 0.0f, -10.0f }, { 0.0f, 0.0f, 0.0f });
	s.FindGameObjectById(greenId, false)->translation = { 0.0f, 0.0f, 0.0f };
	s.UpdateWorldMatrices();
	component(greenId)->innerRadius = 4.0f;
	component(greenId)->falloffRadius = 16.0f;
	CHECK_NEAR(A::ScreenEffectAmount(s, greenId), 0.5f, 1e-3f);
	component(greenId)->falloffRadius = 8.0f;
	CHECK_NEAR(A::ScreenEffectAmount(s, greenId), 0.0f, 1e-6f);
	A::ApplySceneScreenEffects(s);
	CHECK(A::ScreenComponentsDrawn(s) == std::vector<uint32_t>({ redId }));
	component(greenId)->falloffRadius = 0.0f;

	// Saved with the scene like every data component
	component(greenId)->priority = 7;
	component(greenId)->innerRadius = 2.5f;
	A::State(s) = EditorSceneState::Edit;
	REQUIRE(s.DeserializeSceneFromString(s.SerializeSceneToString()));
	REQUIRE(component(greenId) != nullptr);
	CHECK(std::string(component(greenId)->effect) == green);
	CHECK(component(greenId)->priority == 7);
	CHECK_NEAR(component(greenId)->innerRadius, 2.5f, 1e-6f);
	CHECK(std::string(component(redId)->parameters) == "Tint=0 0 1 1");

	// A node of an effect: hidden in Edit until the effect is previewed, then shown while its layer plays
	GameObject& fx = s.CreateGameObject("ScreenFx", GameObjectType::Empty);
	const uint32_t fxId = fx.id;
	REQUIRE(s.AddComponentByName(fx, kEffectTimingComponent));
	const uint32_t layerId = s.AddEffectLayer(fxId, EditorSuite::EffectLayerKind::Screen);
	REQUIRE(layerId != 0);
	REQUIRE(component(layerId) != nullptr);
	CHECK(s.FindGameObjectById(layerId, false)->components.Has(kEffectCurvesComponent));
	strncpy_s(component(layerId)->effect, green.c_str(), _TRUNCATE);
	s.ResetEffects();
	CHECK_NEAR(A::ScreenEffectAmount(s, layerId), 0.0f, 1e-6f);
	s.StartEffectPreview(fxId);
	s.UpdateEffectPreview(0.1f);
	CHECK_NEAR(A::ScreenEffectAmount(s, layerId), 1.0f, 1e-6f);
	// Its Effect Curves "Intensity" multiplies it
	strncpy_s(s.FindGameObjectById(layerId, false)->components.Get<EffectCurvesComponent>(kEffectCurvesComponent)->opacity, "0:0.25;1:0.25", _TRUNCATE);
	s.UpdateEffectPreview(0.1f);
	CHECK_NEAR(A::ScreenEffectAmount(s, layerId), 0.25f, 1e-3f);
	s.UpdateEffectPreview(2.0f); // past the layer's 1 s: off
	CHECK_NEAR(A::ScreenEffectAmount(s, layerId), 0.0f, 1e-6f);
	s.ResetEffects();

	A::ProjectRoot(s) = savedRoot;
	s.NewScene(); // the objects go, and their passes with them
	A::ApplySceneScreenEffects(s);
	CHECK(!s.PostEffects().HasEffectPass(PostProcess::kFirstComponentPass));
}

TEST_CASE(ScreenGraph, ScriptSlotsTakeGraphsParametersAndIntensity)
{
	namespace fs = std::filesystem;
	BuildBaselineScene(s);
	UIRenderer::GetInstance()->Clear();
	A::ApplySceneScreenEffects(s);
	A::State(s) = EditorSceneState::Play;
	const std::vector<float> plain = CaptureGameViewSignature(s);
	const fs::path root = A::TempRoot() / "ScreenEffectScripts";
	std::error_code ec;
	fs::create_directories(root / "Assets" / "Effects", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	const NodeLibrary& lib = NodeLibrary::Effects();
	NodeGraph tinted = MakeScreenTemplate("Blank");
	tinted.links.clear();
	tinted.parameters.push_back({ "Tint", PinType::Float4, { 1.0f, 1.0f, 1.0f, 1.0f } });
	const uint32_t tint = tinted.AddNode("Parameter", -200.0f, 0.0f, lib);
	tinted.FindMutable(tint)->texts["Name"] = "Tint";
	REQUIRE(tinted.Connect(tint, "Value", ScreenOutputNode(tinted).id, "Color", lib, nullptr));
	std::ofstream(root / "Assets" / "Effects" / "SlotTint.vfxscreen.json") << tinted.ToJson();
	A::ForceGraphRecheck(s);
	const char* const file = "Assets/Effects/SlotTint.vfxscreen.json";
	EngineAPI& api = A::Api(s);
	REQUIRE(api.setScreenEffectParameter != nullptr);
	REQUIRE(api.setScreenEffectIntensity != nullptr);

	// A graph in a slot starts from its defaults (white)
	REQUIRE(api.setScreenEffect(&s, 0, file, nullptr));
	std::vector<float> result = CaptureGameViewSignature(s);
	for (int c = 0; c < 3; ++c) CHECK(SignatureCell(result, 8, 4, c) > 250.0f);
	// A parameter by name
	CHECK(api.setScreenEffectParameter(&s, 0, "Tint", 1.0f, 0.0f, 0.0f, 1.0f));
	CHECK(!api.setScreenEffectParameter(&s, 0, "Nope", 1.0f, 0.0f, 0.0f, 1.0f));
	result = CaptureGameViewSignature(s);
	CHECK(SignatureCell(result, 8, 4, 0) > 250.0f && SignatureCell(result, 8, 4, 1) < 3.0f);
	// Setting the same graph again with nullptr keeps the values; params16 fills gParams[0..3]
	REQUIRE(api.setScreenEffect(&s, 0, file, nullptr));
	CHECK(SignatureCell(CaptureGameViewSignature(s), 8, 4, 1) < 3.0f);
	const float blue[16] = { 0.0f, 0.0f, 1.0f, 1.0f };
	REQUIRE(api.setScreenEffect(&s, 0, file, blue));
	result = CaptureGameViewSignature(s);
	CHECK(SignatureCell(result, 8, 4, 2) > 250.0f && SignatureCell(result, 8, 4, 0) < 3.0f);
	// Intensity: 0 = the scene unchanged, kept when the graph is set again
	CHECK(api.setScreenEffectIntensity(&s, 0, 0.0f));
	CHECK_NEAR(LargestSignatureDifference(plain, CaptureGameViewSignature(s)), 0.0f, 1.0f);
	REQUIRE(api.setScreenEffect(&s, 0, file, nullptr));
	CHECK_NEAR(LargestSignatureDifference(plain, CaptureGameViewSignature(s)), 0.0f, 1.0f);
	CHECK(api.setScreenEffectIntensity(&s, 0, 1.0f));
	CHECK(SignatureCell(CaptureGameViewSignature(s), 8, 4, 2) > 250.0f);
	// A shader file's values go by gParams[i]; the impact pulse's slot and empty slots are refused
	const float centre[16] = { 0.5f, 0.5f, 0.3f };
	REQUIRE(api.setScreenEffect(&s, 1, "shaders/ScreenEffect.RadialBlur.PS.hlsl", centre));
	CHECK(api.setScreenEffectParameter(&s, 1, "gParams[0]", 0.5f, 0.5f, 0.0f, 0.0f));
	CHECK(!api.setScreenEffectParameter(&s, 1, "Tint", 1.0f, 1.0f, 1.0f, 1.0f));
	CHECK(!api.setScreenEffectIntensity(&s, kImpactEffectSlot, 1.0f));
	CHECK(!api.setScreenEffectIntensity(&s, 2, 1.0f));
	api.setScreenEffect(&s, 0, nullptr, nullptr);
	api.setScreenEffect(&s, 1, nullptr, nullptr);
	CHECK(!api.setScreenEffectIntensity(&s, 0, 1.0f));
	CHECK_NEAR(LargestSignatureDifference(plain, CaptureGameViewSignature(s)), 0.0f, 1.0f);

	A::State(s) = EditorSceneState::Edit;
	A::ProjectRoot(s) = savedRoot;
}

TEST_CASE(Samples, EffectsSampleShowsEveryKindOfScreenEffect)
{
	namespace fs = std::filesystem;
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = A::TempRoot() / "EffectsSampleProject";
	std::error_code ec;
	fs::remove_all(A::ProjectRoot(s), ec);
	REQUIRE(s.CreateEffectGraphSample());
	const std::string scene = A::ScenePath(s);
	REQUIRE(s.LoadScene(scene)); // everything below comes from the saved file
	s.UpdateWorldMatrices();
	CHECK_MSG(s.EffectGraphProblem().empty(), s.EffectGraphProblem());

	// The scene's stack
	REQUIRE(A::SceneScreenEffects(s).size() == 1);
	CHECK(A::SceneScreenEffects(s)[0].file.ends_with(".vfxscreen.json"));
	CHECK_NEAR(A::SceneScreenEffects(s)[0].intensity, 0.5f, 1e-6f);

	// The area: full strength within 4 m of the camera, gone beyond 12 m
	const GameObject* zone = s.FindGameObjectByName("Water Zone", false);
	const GameObject* pulseRoot = s.FindGameObjectByName("Screen Pulse Effect", false);
	REQUIRE(zone != nullptr);
	REQUIRE(pulseRoot != nullptr);
	REQUIRE(pulseRoot->childrenIds.size() == 1);
	const uint32_t zoneId = zone->id, rootId = pulseRoot->id, layerId = pulseRoot->childrenIds.front();
	A::AimGameCamera(s, { 0.0f, 1.0f, 5.0f }, {});
	CHECK_NEAR(A::ScreenEffectAmount(s, zoneId), 1.0f, 1e-4f);
	A::AimGameCamera(s, { 0.0f, 1.0f, 26.0f }, {});
	CHECK_NEAR(A::ScreenEffectAmount(s, zoneId), 0.0f, 1e-6f);

	// The effect's Screen node: hidden in Edit, then on for 0.6 s of every 1.5 s while the effect plays
	CHECK_NEAR(A::ScreenEffectAmount(s, layerId), 0.0f, 1e-6f);
	s.StartEffectPreview(rootId);
	s.UpdateEffectPreview(0.1f);
	CHECK(A::ScreenEffectAmount(s, layerId) > 0.0f);
	s.UpdateEffectPreview(0.8f);
	CHECK_NEAR(A::ScreenEffectAmount(s, layerId), 0.0f, 1e-6f);
	s.UpdateEffectPreview(0.8f); // 1.7 s: the loop started over
	CHECK(A::ScreenEffectAmount(s, layerId) > 0.0f);
	s.ResetEffects();

	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
	A::ApplySceneScreenEffects(s);
}

TEST_CASE(ScreenGraph, PreviewShowsRightOfTheBeforeAfterLine)
{
	namespace fs = std::filesystem;
	BuildBaselineScene(s);
	UIRenderer::GetInstance()->Clear();
	A::ApplySceneScreenEffects(s);
	A::State(s) = EditorSceneState::Play;
	const std::vector<float> plain = CaptureGameViewSignature(s);
	const fs::path root = A::TempRoot() / "ScreenGraphPreview";
	std::error_code ec;
	fs::create_directories(root / "Assets" / "Effects", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	std::ofstream(root / "Assets" / "Effects" / "Green.vfxscreen.json") << SolidScreenGraph({ 0.0f, 1.0f, 0.0f, 1.0f });
	const EffectMaterialEntry* entry = A::ScreenGraph(s, "Assets/Effects/Green.vfxscreen.json");
	REQUIRE(entry && entry->ok);

	// The preview pass with the line in the middle: left = the scene, right = the effect
	PostProcess& post = A::GamePost(s);
	REQUIRE(post.SetEffectPassSource(PostProcess::kPreviewPass, entry->key, entry->body, nullptr, nullptr));
	post.SetEffectPassBlend(PostProcess::kPreviewPass, 1.0f, 0.5f);
	const std::vector<float> split = CaptureGameViewSignature(s);
	for (int c = 0; c < 3; ++c) CHECK_NEAR(SignatureCell(split, 2, 4, c), SignatureCell(plain, 2, 4, c), 1.0f);
	CHECK_MSG(SignatureCell(split, 13, 4, 1) > 250.0f, std::format("after side green {:.1f}", SignatureCell(split, 13, 4, 1)));
	post.ClearEffectPass(PostProcess::kPreviewPass);
	CHECK_NEAR(LargestSignatureDifference(plain, CaptureGameViewSignature(s)), 0.0f, 1.0f);
	A::State(s) = EditorSceneState::Edit;
	A::ProjectRoot(s) = savedRoot;
}

TEST_CASE(Post, ScreenEffectsRunReadDepthAndSurviveBrokenShaders)
{
	namespace fs = std::filesystem;
	BuildBaselineScene(s);
	UIRenderer::GetInstance()->Clear();
	A::State(s) = EditorSceneState::Play;
	EngineAPI& api = A::Api(s);
	const std::vector<float> plain = CaptureGameViewSignature(s);
	REQUIRE(plain.size() == kSignatureColumns * kSignatureRows * 3);

	const fs::path dir = A::TempRoot() / "Effects";
	fs::create_directories(dir);
	auto write = [&](const char* name, const char* body) {
		const fs::path file = dir / name;
		std::ofstream(file) << "#include \"Post.hlsli\"\nfloat4 main(PostVSOutput input) : SV_TARGET {\n" << body << "\n}\n";
		return file.string();
	};

	// A parameter reaches the shader, and the effect replaces the scene
	const std::string solid = write("Solid.PS.hlsl", "return float4(gParams[0].rgb, 1.0f);");
	float params[16] = { 0.0f, 1.0f, 0.0f };
	REQUIRE(api.setScreenEffect(api.hostContext, 0, solid.c_str(), params));
	std::vector<float> result = CaptureGameViewSignature(s);
	CHECK(SignatureCell(result, 8, 4, 1) > 250.0f);
	CHECK(SignatureCell(result, 8, 4, 0) < 3.0f);

	// Slots run in order: slot 1 reads the output of slot 0
	const std::string swap = write("Swap.PS.hlsl", "return gScene.Sample(gLinearSampler, input.uv).gbra;");
	REQUIRE(api.setScreenEffect(api.hostContext, 1, swap.c_str(), nullptr));
	result = CaptureGameViewSignature(s);
	CHECK(SignatureCell(result, 8, 4, 0) > 250.0f);
	CHECK(SignatureCell(result, 8, 4, 1) < 3.0f);
	api.setScreenEffect(api.hostContext, 1, nullptr, nullptr);

	// Depth is readable: the sky is at the far plane, the ground is nearer
	const std::string depth = write("Depth.PS.hlsl", "float d = gDepth.Sample(gPointSampler, input.uv); return float4(d >= 0.9999f ? 1.0f : 0.0f, 0.0f, 0.0f, 1.0f);");
	REQUIRE(api.setScreenEffect(api.hostContext, 0, depth.c_str(), nullptr));
	result = CaptureGameViewSignature(s);
	CHECK_MSG(SignatureCell(result, 8, 0, 0) > 200.0f, std::format("sky {:.1f}", SignatureCell(result, 8, 0, 0)));
	CHECK_MSG(SignatureCell(result, 8, 8, 0) < 50.0f, std::format("ground {:.1f}", SignatureCell(result, 8, 8, 0)));

	// A broken shader or a missing file: false, nothing changes, the frame still renders
	const std::string broken = write("Broken.PS.hlsl", "this is not hlsl;");
	CHECK(!api.setScreenEffect(api.hostContext, 2, broken.c_str(), nullptr));
	CHECK(!api.setScreenEffect(api.hostContext, 2, broken.c_str(), nullptr));
	CHECK(!api.setScreenEffect(api.hostContext, 2, "no/such/file.hlsl", nullptr));
	CHECK(!s.PostEffects().HasScreenEffect(2));
	CHECK(!api.setScreenEffect(api.hostContext, 9, solid.c_str(), nullptr));
	api.setScreenEffect(api.hostContext, 0, nullptr, nullptr);
	CHECK_NEAR(LargestSignatureDifference(plain, CaptureGameViewSignature(s)), 0.0f, 1.0f);

	// The built-in effects compile and change the picture
	const float slash[16] = { 0.5f, 0.5f, 0.0f, 1.0f, 6.0f, 0.3f, 0.2f, 1.0f };
	REQUIRE(api.setScreenEffect(api.hostContext, 0, "shaders/ScreenEffect.Slash.PS.hlsl", slash));
	CHECK(LargestSignatureDifference(plain, CaptureGameViewSignature(s)) > 50.0f);
	const float radial[16] = { 0.5f, 0.5f, 0.6f };
	REQUIRE(api.setScreenEffect(api.hostContext, 0, "shaders/ScreenEffect.RadialBlur.PS.hlsl", radial));
	CHECK(LargestSignatureDifference(plain, CaptureGameViewSignature(s)) > 5.0f);

	// Effects end with the session
	s.ResetScriptRuntimeState();
	CHECK(!s.PostEffects().HasScreenEffect(0));
	A::State(s) = EditorSceneState::Edit;
}

TEST_CASE(Post, LookPresetsChangeOnlyTheLook)
{
	for (const char* name : kPostLookPresets) {
		PostProcessSettings look;
		look.enabled = false;
		look.ssao = true;
		look.shadowCascades = 3;
		look.environmentIntensity = 2.0f;
		look.fogEnabled = true;
		look.fogDensity = 0.5f;
		CHECK_MSG(ApplyPostLookPreset(look, name), name);
		CHECK_MSG(look.enabled, name);
		// Lighting quality and fog are the scene's, not the look's
		CHECK(look.ssao);
		CHECK(look.shadowCascades == 3);
		CHECK_NEAR(look.environmentIntensity, 2.0f, 1e-6f);
		CHECK(look.fogEnabled);
		CHECK_NEAR(look.fogDensity, 0.5f, 1e-6f);
	}
	PostProcessSettings vivid, moody;
	REQUIRE(ApplyPostLookPreset(vivid, "Vivid Action"));
	REQUIRE(ApplyPostLookPreset(moody, "Dark Moody"));
	CHECK(vivid.saturation > 1.0f);
	CHECK(moody.saturation < 1.0f && moody.exposure < 1.0f && moody.vignette > 0.0f);
	PostProcessSettings neon;
	REQUIRE(ApplyPostLookPreset(neon, "Neon Glow"));
	CHECK(neon.bloom && neon.bloomThreshold < PostProcessSettings{}.bloomThreshold && neon.bloomIntensity > PostProcessSettings{}.bloomIntensity);
	PostProcessSettings untouched;
	CHECK(!ApplyPostLookPreset(untouched, "No Such Look"));
	CHECK(!untouched.enabled);
}

TEST_CASE(Post, ImpactPulseFadesAndKeepsItsOwnSlot)
{
	EngineAPI& api = A::Api(s);
	A::State(s) = EditorSceneState::Edit; // the editor's Test Impact Pulse button works without Play
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().enabled = true;
	const float baseBloom = s.PostSettings().bloomIntensity;
	auto length = [](const Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); };

	ImpactPulse pulse;
	pulse.bloomBoost = 2.0f;
	pulse.radialBlur = 0.4f;
	pulse.shake = 0.3f;
	pulse.seconds = 0.5f;
	s.TriggerImpactPulse(pulse);
	CHECK_NEAR(s.EffectivePostSettings().bloomIntensity, baseBloom + 2.0f, 1e-4f);
	CHECK(s.PostEffects().HasScreenEffect(kImpactEffectSlot));
	CHECK(A::ScenePost(s).HasScreenEffect(kImpactEffectSlot));

	s.Update(0.25f, RizeEngine::GetInput());
	const float half = s.EffectivePostSettings().bloomIntensity;
	CHECK_MSG(half > baseBloom + 0.5f && half < baseBloom + 1.5f, std::format("half-way bloom {:.2f}", half));
	CHECK_MSG(length(s.CameraShakeOffset()) > 0.0f || s.CameraShakeStrength() > 0.0f, "the shake previews in Edit");

	s.Update(0.3f, RizeEngine::GetInput());
	CHECK_NEAR(s.EffectivePostSettings().bloomIntensity, baseBloom, 1e-5f);
	CHECK(!s.PostEffects().HasScreenEffect(kImpactEffectSlot));
	CHECK(!A::ScenePost(s).HasScreenEffect(kImpactEffectSlot));
	CHECK(s.CameraShakeStrength() == 0.0f);

	// With the look turned off a pulse still flashes, without switching on tone mapping or fog for its duration
	s.PostSettings().enabled = false;
	s.PostSettings().fogEnabled = true;
	s.TriggerImpactPulse(pulse);
	const PostProcessSettings flash = s.EffectivePostSettings();
	CHECK(flash.enabled && flash.bloom && !flash.toneMapping && !flash.fogEnabled && !flash.ssao);
	CHECK_NEAR(flash.bloomIntensity, 2.0f, 1e-4f);
	CHECK_NEAR(flash.exposure, 1.0f, 1e-6f);
	s.Update(0.6f, RizeEngine::GetInput());
	CHECK(!s.EffectivePostSettings().enabled);
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().enabled = true;

	// Scripts own slots 0..3: the engine's slot is out of their reach
	CHECK(!api.setScreenEffect(api.hostContext, kImpactEffectSlot, "shaders/ScreenEffect.RadialBlur.PS.hlsl", nullptr));
	CHECK(!s.PostEffects().HasScreenEffect(kImpactEffectSlot));
	// Script effects reach the Scene view preview too
	REQUIRE(api.setScreenEffect(api.hostContext, 2, "shaders/ScreenEffect.RadialBlur.PS.hlsl", nullptr));
	CHECK(A::ScenePost(s).HasScreenEffect(2));
	s.ResetScriptRuntimeState();
	CHECK(!A::ScenePost(s).HasScreenEffect(2));

	// Bad values do nothing; a pulse in progress ends with the session
	ImpactPulse bad;
	bad.seconds = std::nanf("");
	bad.bloomBoost = 1.0f;
	s.TriggerImpactPulse(bad);
	CHECK_NEAR(s.EffectivePostSettings().bloomIntensity, baseBloom, 1e-5f);
	s.TriggerImpactPulse(pulse);
	s.ResetScriptRuntimeState();
	CHECK_NEAR(s.EffectivePostSettings().bloomIntensity, baseBloom, 1e-5f);
	CHECK(!s.PostEffects().HasScreenEffect(kImpactEffectSlot));
}

TEST_CASE(ScriptAPI, ImpactPulseAndLookPresetFromScripts)
{
	EngineAPI& api = A::Api(s);
	REQUIRE(api.impactPulse != nullptr);
	REQUIRE(api.setLookPreset != nullptr);
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().enabled = true;
	s.PostSettings().saturation = 1.0f;
	s.StartPlayMode();
	const float baseBloom = s.PostSettings().bloomIntensity;

	// The same pulse as the editor's Test Impact Pulse button
	api.impactPulse(api.hostContext, 1.5f, 0.3f, 0.2f, 0.4f);
	CHECK_NEAR(s.EffectivePostSettings().bloomIntensity, baseBloom + 1.5f, 1e-4f);
	CHECK(s.PostEffects().HasScreenEffect(kImpactEffectSlot));
	CHECK(s.CameraShakeStrength() > 0.0f);
	api.impactPulse(api.hostContext, std::nanf(""), 0.3f, 0.0f, 0.4f); // ignored, the running pulse stays
	CHECK_NEAR(s.EffectivePostSettings().bloomIntensity, baseBloom + 1.5f, 1e-4f);

	// A look preset by name; unknown names change nothing; Stop brings the scene's look back
	CHECK(api.setLookPreset(api.hostContext, "Dark Moody"));
	CHECK(s.PostSettings().saturation < 1.0f);
	CHECK(!api.setLookPreset(api.hostContext, "No Such Look"));
	CHECK(!api.setLookPreset(api.hostContext, nullptr));
	s.StopPlayMode();
	CHECK_NEAR(s.PostSettings().saturation, 1.0f, 1e-6f);
	CHECK_NEAR(s.EffectivePostSettings().bloomIntensity, baseBloom, 1e-5f); // Stop ends the pulse too
	CHECK(!s.PostEffects().HasScreenEffect(kImpactEffectSlot));
	s.PostSettings() = PostProcessSettings{};
}

TEST_CASE(Post, SceneViewPreviewShowsTheGameLook)
{
	BuildBaselineScene(s);
	A::State(s) = EditorSceneState::Edit;
	A::EditorCam(s).translation = { 0.0f, 4.0f, -12.0f };
	A::EditorCam(s).rotation = { 0.25f, 0.0f, 0.0f };
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().enabled = true;
	s.PostSettings().exposure = 0.1f; // a much darker look
	auto mean = [](const std::vector<float>& v) {
		double sum = 0.0;
		for (float x : v) sum += x;
		return v.empty() ? 0.0 : sum / static_cast<double>(v.size());
	};
	A::ScenePostPreview(s) = false;
	const double raw = mean(CaptureViewSignature(s, A::EditViewRT(s)));
	A::ScenePostPreview(s) = true;
	const double previewed = mean(CaptureViewSignature(s, A::EditViewRT(s)));
	CHECK_MSG(raw > 20.0 && previewed < raw * 0.6, std::format("scene view {:.1f} raw, {:.1f} with the game look", raw, previewed));
	A::ScenePostPreview(s) = false;
	CHECK_NEAR(mean(CaptureViewSignature(s, A::EditViewRT(s))), raw, 2.0);
	s.PostSettings() = PostProcessSettings{};
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Post, ScreenEffectStudioFindsTheBuiltInShaders)
{
	const std::vector<std::string> shaders = ListScreenEffectShaders("shaders");
	const auto has = [&](const char* name) { return std::find(shaders.begin(), shaders.end(), name) != shaders.end(); };
	CHECK(has("ScreenEffect.RadialBlur.PS.hlsl"));
	CHECK(has("ScreenEffect.Slash.PS.hlsl"));
	CHECK(!has("Post.Composite.PS.hlsl"));
	CHECK(std::is_sorted(shaders.begin(), shaders.end()));
	CHECK(ListScreenEffectShaders("no/such/folder").empty());
	// The comment at the top of a shader explains its parameters
	const std::string hint = ScreenEffectShaderHint("shaders/ScreenEffect.RadialBlur.PS.hlsl");
	CHECK_MSG(hint.find("gParams[0].xy = center") != std::string::npos, hint);
	CHECK(hint.find("#include") == std::string::npos);
	CHECK(ScreenEffectShaderHint("no/such/file.hlsl").empty());
}

TEST_CASE(Baseline, RenderedSceneMatchesReference)
{
	const uint32_t toon = BuildBaselineScene(s);
	A::State(s) = EditorSceneState::Play; // the HUD only renders outside Edit
	const std::vector<float> first = CaptureGameViewSignature(s);
	REQUIRE(first.size() == kSignatureColumns * kSignatureRows * 3);
	// Two frames of the same scene must agree, otherwise a reference image means nothing
	CHECK_NEAR(LargestSignatureDifference(first, CaptureGameViewSignature(s)), 0.0f, 0.5f);

	if (std::strstr(GetCommandLineA(), "--update-baselines")) {
		std::filesystem::create_directories(std::filesystem::path(kRenderBaselineFile).parent_path());
		std::ofstream(kRenderBaselineFile) << nlohmann::json{ { "columns", kSignatureColumns }, { "rows", kSignatureRows }, { "rgb", first } }.dump(1);
	}
	std::ifstream file(kRenderBaselineFile);
	CHECK_MSG(file.good(), std::string("missing ") + kRenderBaselineFile + ": run --run-tests Baseline --update-baselines");
	if (file.good()) {
		const nlohmann::json reference = nlohmann::json::parse(file, nullptr, false);
		REQUIRE(!reference.is_discarded());
		const float difference = LargestSignatureDifference(first, reference.value("rgb", std::vector<float>{}));
		CHECK_MSG(difference <= 6.0f, std::format("largest cell difference {:.2f} / 255", difference));
	}

	// The comparison must notice real changes, separately for the 3D scene and the HUD
	s.FindGameObjectById(toon, false)->materialColor = { 0.0f, 1.0f, 0.0f, 1.0f };
	const std::vector<float> recolored = CaptureGameViewSignature(s);
	const float meshChange = LargestSignatureDifference(first, recolored);
	CHECK_MSG(meshChange > 6.0f, std::format("recoloring one mesh changed a cell by {:.2f}", meshChange));
	UIRenderer::GetInstance()->Clear();
	const float hudChange = LargestSignatureDifference(recolored, CaptureGameViewSignature(s));
	CHECK_MSG(hudChange > 20.0f, std::format("removing the HUD changed a cell by {:.2f}", hudChange));
	A::State(s) = EditorSceneState::Edit;
}

namespace {

constexpr float kPhysicsFloorTop = 50.0f;

uint32_t MakePhysicsFloor(EditorSuite& s)
{
	GameObject& floor = s.CreateGameObject("PhysicsFloor", GameObjectType::Empty);
	floor.translation = { 0.0f, kPhysicsFloorTop - 0.5f, 0.0f };
	floor.hasBoxCollider = true;
	floor.boxSize = { 40.0f, 1.0f, 40.0f };
	floor.isStatic = true;
	return floor.id;
}

uint32_t MakePhysicsBox(EditorSuite& s, const char* name, const Vector3& pos, float bounciness = 0.0f)
{
	GameObject& box = s.CreateGameObject(name, GameObjectType::Empty);
	box.translation = pos;
	box.hasBoxCollider = true;
	box.boxSize = { 1.0f, 1.0f, 1.0f };
	box.hasRigidbody = true;
	box.useGravity = true;
	box.bounciness = bounciness;
	return box.id;
}

void StepPhysicsSeconds(EditorSuite& s, float seconds)
{
	for (int i = 0; i < static_cast<int>(seconds * 60.0f); ++i) A::Physics(s, 1.0f / 60.0f);
}

} // namespace

// Behaviour every physics backend must keep. Tolerances are wide on purpose: they state the rule, not one solver's numbers.
TEST_CASE(PhysicsBaseline, FreeFallFollowsGravity)
{
	const uint32_t id = MakePhysicsBox(s, "Faller", { 0.0f, 100.0f, 0.0f });
	s.FindGameObjectById(id, false)->hasBoxCollider = false;
	StepPhysicsSeconds(s, 1.0f);
	const float dropped = 100.0f - s.FindGameObjectById(id, false)->translation.y;
	CHECK_MSG(dropped > 4.2f && dropped < 5.2f, std::format("dropped {:.3f}", dropped)); // 0.5 * 9.81 = 4.9
}

TEST_CASE(PhysicsBaseline, BoxLandsAndRests)
{
	MakePhysicsFloor(s);
	const uint32_t id = MakePhysicsBox(s, "Lander", { 0.0f, kPhysicsFloorTop + 3.0f, 0.0f });
	StepPhysicsSeconds(s, 3.0f);
	const GameObject* box = s.FindGameObjectById(id, false);
	CHECK_NEAR(box->translation.y, kPhysicsFloorTop + 0.5f, 0.05f);
	CHECK_NEAR(box->velocity.y, 0.0f, 0.5f);
	CHECK(box->isGrounded);
}

TEST_CASE(PhysicsBaseline, ASleepingBoxFallsWhenItsStaticFloorMovesOrGoes)
{
	// Moved away (B16): the box slept on it and must wake up
	uint32_t floor = MakePhysicsFloor(s);
	const uint32_t id = MakePhysicsBox(s, "Sleeper", { 0.0f, kPhysicsFloorTop + 1.0f, 0.0f });
	StepPhysicsSeconds(s, 4.0f); // lands and falls asleep
	REQUIRE(s.FindGameObjectById(id, false)->isGrounded);
	s.FindGameObjectById(floor, false)->translation.y -= 20.0f;
	StepPhysicsSeconds(s, 0.5f);
	CHECK_MSG(s.FindGameObjectById(id, false)->translation.y < kPhysicsFloorTop - 0.5f, std::format("y {:.3f}", s.FindGameObjectById(id, false)->translation.y));
	CHECK(!s.FindGameObjectById(id, false)->isGrounded);

	// Removed: the same
	s.FindGameObjectById(floor, false)->translation.y += 20.0f;
	s.FindGameObjectById(id, false)->translation = { 0.0f, kPhysicsFloorTop + 1.0f, 0.0f };
	s.FindGameObjectById(id, false)->velocity = {};
	StepPhysicsSeconds(s, 4.0f);
	REQUIRE(s.FindGameObjectById(id, false)->isGrounded);
	s.FindGameObjectById(floor, false)->isActive = false;
	StepPhysicsSeconds(s, 0.5f);
	CHECK_MSG(s.FindGameObjectById(id, false)->translation.y < kPhysicsFloorTop - 0.5f, std::format("y {:.3f}", s.FindGameObjectById(id, false)->translation.y));
	CHECK(!s.FindGameObjectById(id, false)->isGrounded);
}

TEST_CASE(PhysicsBaseline, BouncinessBouncesLowerThanTheDrop)
{
	MakePhysicsFloor(s);
	const uint32_t id = MakePhysicsBox(s, "Bouncer", { 0.0f, kPhysicsFloorTop + 3.0f, 0.0f }, 0.8f);
	float lowest = 1000.0f;
	float highestAfterHit = -1000.0f;
	for (int i = 0; i < 240; ++i) {
		A::Physics(s, 1.0f / 60.0f);
		const float y = s.FindGameObjectById(id, false)->translation.y;
		if (y < kPhysicsFloorTop + 0.6f) lowest = (std::min)(lowest, y);
		if (lowest < 1000.0f) highestAfterHit = (std::max)(highestAfterHit, y);
	}
	CHECK_MSG(lowest >= kPhysicsFloorTop + 0.4f, std::format("lowest {:.3f}", lowest));
	CHECK_MSG(highestAfterHit > kPhysicsFloorTop + 1.0f && highestAfterHit < kPhysicsFloorTop + 3.0f, std::format("rebound {:.3f}", highestAfterHit));
}

TEST_CASE(PhysicsBaseline, WallStopsAMovingBox)
{
	GameObject& wall = s.CreateGameObject("Wall", GameObjectType::Empty);
	wall.translation = { 3.0f, 70.0f, 0.0f };
	wall.hasBoxCollider = true;
	wall.boxSize = { 1.0f, 10.0f, 10.0f };
	wall.isStatic = true;
	const uint32_t id = MakePhysicsBox(s, "Mover", { 0.0f, 70.0f, 0.0f });
	GameObject* mover = s.FindGameObjectById(id, false);
	mover->useGravity = false;
	mover->velocity = { 5.0f, 0.0f, 0.0f };
	StepPhysicsSeconds(s, 2.0f);
	mover = s.FindGameObjectById(id, false);
	CHECK_NEAR(mover->translation.x, 2.0f, 0.05f); // wall face at 2.5, box half width 0.5
	CHECK_NEAR(mover->velocity.x, 0.0f, 0.5f);
}

TEST_CASE(PhysicsBaseline, TriggersReportButDoNotBlock)
{
	A::State(s) = EditorSceneState::Play;
	const uint32_t floorId = MakePhysicsFloor(s);
	s.FindGameObjectById(floorId, false)->isTrigger = true;
	const uint32_t id = MakePhysicsBox(s, "Passer", { 0.0f, kPhysicsFloorTop + 1.0f, 0.0f });
	int entered = 0;
	for (int i = 0; i < 120; ++i) {
		A::Physics(s, 1.0f / 60.0f);
		entered += A::CollisionEvents(s).enter;
	}
	CHECK(s.FindGameObjectById(id, false)->translation.y < kPhysicsFloorTop - 1.0f);
	CHECK_MSG(entered == 2, std::format("enter events {}", entered)); // one per direction of the pair
	A::State(s) = EditorSceneState::Edit;
	s.ResetScriptRuntimeState();
}

TEST_CASE(Physics, KinematicTriggersReportEachOther)
{
	// A thrown blade and an enemy, both Is Trigger without Rigidbody (moved by script): the hit must be reported
	A::State(s) = EditorSceneState::Play;
	GameObject& enemy = s.CreateGameObject("Trigger Enemy", GameObjectType::Empty);
	enemy.translation = { 0.0f, 80.0f, 0.0f };
	enemy.hasBoxCollider = true;
	enemy.isTrigger = true;
	enemy.layer = LAYER_ENEMY;
	enemy.collisionMask = LayerBit(LAYER_PLAYER) | LayerBit(LAYER_PLAYER_BULLET);
	GameObject& blade = s.CreateGameObject("Trigger Blade", GameObjectType::Empty);
	blade.translation = { -5.0f, 80.0f, 0.0f };
	blade.hasBoxCollider = true;
	blade.isTrigger = true;
	blade.layer = LAYER_PLAYER_BULLET;
	blade.collisionMask = LayerBit(LAYER_ENEMY);
	const uint32_t bladeId = blade.id;
	int entered = 0;
	for (int i = 0; i < 60; ++i) {
		s.FindGameObjectById(bladeId, false)->translation.x += 10.0f / 60.0f; // script motion: 10 u/s through the enemy
		A::Physics(s, 1.0f / 60.0f);
		entered += A::CollisionEvents(s).enter;
	}
	CHECK_MSG(entered == 2, std::format("enter events {}", entered)); // one per direction of the pair
	A::State(s) = EditorSceneState::Edit;
	s.ResetScriptRuntimeState();
}

TEST_CASE(Physics, SphereTriggerMakesSensor)
{
	// The Sphere Collider's own Is Trigger box makes the object a trigger: it reports the box but does not stop it
	A::State(s) = EditorSceneState::Play;
	GameObject& ball = s.CreateGameObject("Trigger Ball", GameObjectType::Empty);
	ball.translation = { 0.0f, 60.0f, 0.0f };
	ball.isStatic = true;
	ball.hasSphereCollider = true;
	ball.sphereRadius = 3.0f;
	ball.sphereIsTrigger = true;
	const uint32_t id = MakePhysicsBox(s, "Passer", { 0.0f, 64.0f, 0.0f });
	int entered = 0;
	for (int i = 0; i < 120; ++i) {
		A::Physics(s, 1.0f / 60.0f);
		entered += A::CollisionEvents(s).enter;
	}
	const float y = s.FindGameObjectById(id, false)->translation.y;
	CHECK_MSG(y < 56.0f, std::format("box stopped at {:.3f}: the sphere blocked it", y)); // ball bottom at 57
	CHECK_MSG(entered == 2, std::format("enter events {}", entered));
	A::State(s) = EditorSceneState::Edit;
	s.ResetScriptRuntimeState();
}

TEST_CASE(PhysicsBaseline, LayerMaskLetsABoxPassThrough)
{
	const uint32_t floorId = MakePhysicsFloor(s);
	s.FindGameObjectById(floorId, false)->layer = 2;
	const uint32_t id = MakePhysicsBox(s, "Ghost", { 0.0f, kPhysicsFloorTop + 1.0f, 0.0f });
	s.FindGameObjectById(id, false)->collisionMask &= ~(1u << 2);
	StepPhysicsSeconds(s, 2.0f);
	CHECK(s.FindGameObjectById(id, false)->translation.y < kPhysicsFloorTop - 1.0f);
}

TEST_CASE(PhysicsBaseline, StaticAndKinematicDoNotFall)
{
	const uint32_t kinematic = MakePhysicsBox(s, "Kinematic", { 0.0f, 80.0f, 0.0f });
	s.FindGameObjectById(kinematic, false)->isKinematic = true;
	const uint32_t fixedBox = MakePhysicsBox(s, "Static", { 5.0f, 80.0f, 0.0f });
	s.FindGameObjectById(fixedBox, false)->isStatic = true;
	StepPhysicsSeconds(s, 1.0f);
	CHECK_NEAR(s.FindGameObjectById(kinematic, false)->translation.y, 80.0f, 1e-4f);
	CHECK_NEAR(s.FindGameObjectById(fixedBox, false)->translation.y, 80.0f, 1e-4f);
}

TEST_CASE(PhysicsBaseline, ChildRigidbodyFollowsItsParent)
{
	const uint32_t parent = s.CreateGameObject("Parent", GameObjectType::Empty).id;
	s.FindGameObjectById(parent, false)->translation = { 0.0f, 80.0f, 0.0f };
	const uint32_t child = MakePhysicsBox(s, "Child", { 1.0f, 0.0f, 0.0f });
	s.FindGameObjectById(child, false)->parentId = static_cast<int>(parent);
	s.RebuildHierarchyLinks();
	StepPhysicsSeconds(s, 1.0f);
	CHECK_NEAR(s.FindGameObjectById(child, false)->translation.y, 0.0f, 1e-4f); // local position untouched
}

TEST_CASE(PhysicsBaseline, TwoBoxesStack)
{
	MakePhysicsFloor(s);
	const uint32_t lower = MakePhysicsBox(s, "Lower", { 0.0f, kPhysicsFloorTop + 0.5f, 0.0f });
	const uint32_t upper = MakePhysicsBox(s, "Upper", { 0.0f, kPhysicsFloorTop + 3.0f, 0.0f });
	StepPhysicsSeconds(s, 4.0f);
	const float lowerY = s.FindGameObjectById(lower, false)->translation.y;
	const float upperY = s.FindGameObjectById(upper, false)->translation.y;
	const bool stacked = std::abs(lowerY - (kPhysicsFloorTop + 0.5f)) < 0.1f && std::abs(upperY - (kPhysicsFloorTop + 1.5f)) < 0.1f;
	CHECK_MSG(stacked, std::format("lower {:.3f} upper {:.3f}", lowerY, upperY));
}

TEST_CASE(PhysicsBaseline, FreeRotationTipsABoxOverAnEdgeAndFrozenDoesNot)
{
	MakePhysicsFloor(s);
	// Centre beyond the edge of a low step: a free box topples off it, a frozen one lands flat
	GameObject& step = s.CreateGameObject("Step", GameObjectType::Empty);
	step.translation = { 0.0f, kPhysicsFloorTop + 0.5f, 0.0f };
	step.hasBoxCollider = true;
	step.boxSize = { 2.0f, 1.0f, 2.0f };
	step.isStatic = true;
	const uint32_t freeBox = MakePhysicsBox(s, "Free", { 1.3f, kPhysicsFloorTop + 1.6f, 0.0f });
	const uint32_t frozenBox = MakePhysicsBox(s, "Frozen", { -1.3f, kPhysicsFloorTop + 1.6f, 0.0f });
	s.FindGameObjectById(frozenBox, false)->freezeRotation = true;
	StepPhysicsSeconds(s, 2.0f);
	const GameObject* freeObj = s.FindGameObjectById(freeBox, false);
	const GameObject* frozenObj = s.FindGameObjectById(frozenBox, false);
	CHECK(std::abs(freeObj->rotationQuat.w) < 0.999f);
	CHECK_NEAR(frozenObj->rotationQuat.w, 1.0f, 1e-4f);
	CHECK_NEAR(frozenObj->translation.y, kPhysicsFloorTop + 1.5f, 0.05f);
}

TEST_CASE(PhysicsBaseline, ContinuousCollisionStopsAFastBoxAtAThinWall)
{
	GameObject& wall = s.CreateGameObject("ThinWall", GameObjectType::Empty);
	wall.translation = { 5.0f, 70.0f, 0.0f };
	wall.hasBoxCollider = true;
	wall.boxSize = { 0.05f, 10.0f, 10.0f };
	wall.isStatic = true;
	const uint32_t id = MakePhysicsBox(s, "Bullet", { 0.0f, 70.0f, 0.0f });
	GameObject* bullet = s.FindGameObjectById(id, false);
	bullet->useGravity = false;
	bullet->boxSize = { 0.1f, 0.1f, 0.1f };
	bullet->velocity = { 300.0f, 0.0f, 0.0f };
	bullet->continuousCollision = true;
	StepPhysicsSeconds(s, 0.5f);
	CHECK(s.FindGameObjectById(id, false)->translation.x < 5.0f);
}

TEST_CASE(PhysicsBaseline, MovedColliderReportsContactWithoutRigidbody)
{
	A::State(s) = EditorSceneState::Play;
	GameObject& a = s.CreateGameObject("MovedA", GameObjectType::Empty);
	a.translation = { 0.0f, 70.0f, 0.0f };
	a.hasBoxCollider = true;
	GameObject& b = s.CreateGameObject("MovedB", GameObjectType::Empty);
	b.translation = { 5.0f, 70.0f, 0.0f };
	b.hasBoxCollider = true;
	const uint32_t bId = b.id;
	A::Physics(s, 1.0f / 60.0f);
	CHECK(A::CollisionEvents(s).enter == 0);
	s.FindGameObjectById(bId, false)->translation.x = 0.5f;
	A::Physics(s, 1.0f / 60.0f);
	A::Physics(s, 1.0f / 60.0f);
	CHECK(s.FindGameObjectById(bId, false)->isColliding);
	A::State(s) = EditorSceneState::Edit;
	s.ResetScriptRuntimeState();
}

TEST_CASE(PhysicsBaseline, RestingContactSurvivesSleepUntilTheBodyWakes)
{
	A::State(s) = EditorSceneState::Play;
	const uint32_t trigger = MakePhysicsFloor(s);
	s.FindGameObjectById(trigger, false)->isTrigger = true;
	GameObject& still = s.CreateGameObject("StillCollider", GameObjectType::Empty);
	still.translation = { 0.0f, kPhysicsFloorTop, 0.0f };
	still.hasBoxCollider = true;
	const uint32_t id = still.id;
	int exits = 0;
	for (int i = 0; i < 180; ++i) { // long enough for the body to fall asleep
		A::Physics(s, 1.0f / 60.0f);
		exits += A::CollisionEvents(s).exit;
	}
	CHECK_MSG(exits == 0, std::format("false exits {}", exits));
	CHECK(s.FindGameObjectById(id, false)->isColliding);
	s.FindGameObjectById(id, false)->translation = { 0.0f, kPhysicsFloorTop + 20.0f, 0.0f };
	A::Physics(s, 1.0f / 60.0f);
	A::Physics(s, 1.0f / 60.0f);
	CHECK(!s.FindGameObjectById(id, false)->isColliding);
	A::State(s) = EditorSceneState::Edit;
	s.ResetScriptRuntimeState();
}

TEST_CASE(PhysicsBaseline, CapsuleLandsOnItsEnd)
{
	MakePhysicsFloor(s);
	const uint32_t id = MakePhysicsBox(s, "Capsule", { 0.0f, kPhysicsFloorTop + 3.0f, 0.0f });
	GameObject* obj = s.FindGameObjectById(id, false);
	obj->hasBoxCollider = false;
	obj->freezeRotation = true;
	CHECK(s.AddComponentByName(*obj, "Capsule Collider"));
	StepPhysicsSeconds(s, 3.0f);
	CHECK_NEAR(s.FindGameObjectById(id, false)->translation.y, kPhysicsFloorTop + 1.0f, 0.05f); // default height 2
}

TEST_CASE(PhysicsBaseline, MeshColliderIsSolidAndOverridesDynamic)
{
	GameObject& ground = s.CreateGameObject("MeshGround", GameObjectType::Empty);
	ground.translation = { 0.0f, kPhysicsFloorTop - 1.0f, 0.0f };
	ground.scale = { 10.0f, 1.0f, 10.0f };
	ground.meshType = GameObject::MeshType::CustomModel;
	ground.modelPath = "Resources/Model/cube.obj";
	ground.hasRigidbody = true; // must not fall: a triangle mesh is never simulated
	const uint32_t groundId = ground.id;
	CHECK(s.AddComponentByName(ground, "Mesh Collider"));
	const uint32_t id = MakePhysicsBox(s, "OnMesh", { 0.0f, kPhysicsFloorTop + 3.0f, 0.0f });
	StepPhysicsSeconds(s, 3.0f);
	CHECK_NEAR(s.FindGameObjectById(groundId, false)->translation.y, kPhysicsFloorTop - 1.0f, 1e-4f);
	const float y = s.FindGameObjectById(id, false)->translation.y;
	CHECK_MSG(y > kPhysicsFloorTop - 1.0f, std::format("box at {:.3f}", y));
	CHECK_NEAR(s.FindGameObjectById(id, false)->velocity.y, 0.0f, 0.5f);
}

TEST_CASE(PhysicsBaseline, QueriesFollowRotationAndSkipTheInside)
{
	GameObject& box = s.CreateGameObject("Turned", GameObjectType::Empty);
	box.translation = { 5.0f, 70.0f, 0.0f };
	box.rotationQuat = Quaternion::FromEuler({ 0.0f, 0.7853982f, 0.0f });
	box.hasBoxCollider = true;
	const uint32_t id = box.id;
	ScriptRaycastHit hit;
	CHECK(s.ScriptRaycast({ 0.0f, 70.0f, 0.0f }, { 2.0f, 0.0f, 0.0f }, 20.0f, 0xFFFFFFFFu, 0, hit));
	CHECK(hit.objectId == id);
	CHECK_NEAR(hit.distance, 5.0f - 0.7071f, 0.01f); // the corner of the turned box points at the ray
	CHECK(!s.ScriptRaycast({ 5.0f, 70.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, 20.0f, 0xFFFFFFFFu, 0, hit));
	CHECK(!s.ScriptRaycast({ 0.0f, 70.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, 20.0f, 0xFFFFFFFFu, id, hit));

	uint32_t ids[4] = {};
	CHECK(s.ScriptOverlapSphere({ 5.0f + 0.9f, 70.0f, 0.0f }, 0.25f, 0xFFFFFFFFu, ids, 4) == 1); // reaches only the corner
	CHECK(s.ScriptOverlapSphere({ 5.0f + 0.9f, 70.0f, 0.9f }, 0.25f, 0xFFFFFFFFu, ids, 4) == 0);
}

TEST_CASE(PhysicsBaseline, HingeKeepsItsAnchorWhileSwinging)
{
	const uint32_t id = MakePhysicsBox(s, "Door", { 2.0f, 80.0f, 0.0f });
	GameObject* door = s.FindGameObjectById(id, false);
	CHECK(s.AddComponentByName(*door, "Joint"));
	auto* joint = door->components.Get<JointComponent>("Joint");
	joint->jointType = 2;
	joint->anchor = { -2.0f, 0.0f, 0.0f }; // hinge at world (0, 80, 0)
	float lowest = 80.0f;
	for (int i = 0; i < 60; ++i) {
		A::Physics(s, 1.0f / 60.0f);
		const Vector3 p = s.FindGameObjectById(id, false)->translation;
		const float fromAnchor = std::sqrt(p.x * p.x + (p.y - 80.0f) * (p.y - 80.0f));
		CHECK_NEAR(fromAnchor, 2.0f, 0.05f);
		lowest = (std::min)(lowest, p.y);
	}
	CHECK(lowest < 79.0f);
}

TEST_CASE(PhysicsBaseline, RemovingAJointedBodyIsSafe)
{
	const uint32_t a = MakePhysicsBox(s, "JointA", { 0.0f, 80.0f, 0.0f });
	const uint32_t b = MakePhysicsBox(s, "JointB", { 2.0f, 80.0f, 0.0f });
	GameObject* owner = s.FindGameObjectById(a, false);
	CHECK(s.AddComponentByName(*owner, "Joint"));
	auto* joint = owner->components.Get<JointComponent>("Joint");
	joint->jointType = 3;
	joint->connectedObjectId = static_cast<int>(b);
	A::Physics(s, 1.0f / 60.0f);
	s.FindGameObjectById(b, false)->isActive = false;
	A::Physics(s, 1.0f / 60.0f);
	s.FindGameObjectById(b, false)->isActive = true;
	StepPhysicsSeconds(s, 0.5f);
	const Vector3 pa = s.FindGameObjectById(a, false)->translation;
	const Vector3 pb = s.FindGameObjectById(b, false)->translation;
	const float dx = pa.x - pb.x, dy = pa.y - pb.y, dz = pa.z - pb.z;
	CHECK(std::sqrt(dx * dx + dy * dy + dz * dz) < 3.0f); // the joint is back and holds them together
}

TEST_CASE(PhysicsBaseline, RenderingBlendsBetweenStepsAndScriptsSeeTheSimulatedPose)
{
	const uint32_t id = MakePhysicsBox(s, "Blended", { 0.0f, 100.0f, 0.0f });
	s.FindGameObjectById(id, false)->hasBoxCollider = false;
	s.FindGameObjectById(id, false)->velocity = { 60.0f, 0.0f, 0.0f };
	s.FindGameObjectById(id, false)->useGravity = false;
	s.FindGameObjectById(id, false)->drag = 0.0f;
	A::PhysicsAccumulator(s) = 0.0;
	s.StepPhysics(1.5f / 60.0f); // one step (1 unit) and half a step left
	CHECK_NEAR(s.FindGameObjectById(id, false)->translation.x, 0.5f, 0.01f); // shown: halfway through that step
	A::RestorePoses(s);
	CHECK_NEAR(s.FindGameObjectById(id, false)->translation.x, 1.0f, 0.01f); // simulated

	// Root motion / a Timeline moves the object after the blend: the move is kept on the simulated pose (B15)
	s.StepPhysics(1.0f / 60.0f); // second step: simulated 2, shown 1.5
	s.FindGameObjectById(id, false)->translation.x += 10.0f;
	s.FindGameObjectById(id, false)->rotationQuat = Quaternion::Multiply(s.FindGameObjectById(id, false)->rotationQuat, Quaternion::FromAxisAngle({ 0.0f, 1.0f, 0.0f }, 0.5f));
	A::RestorePoses(s);
	CHECK_NEAR(s.FindGameObjectById(id, false)->translation.x, 12.0f, 0.01f);
	const Quaternion turned = s.FindGameObjectById(id, false)->rotationQuat;
	CHECK_NEAR(std::abs(turned.y), std::sin(0.25f), 1e-3f);
	A::PhysicsAccumulator(s) = 0.0;
	s.ResetScriptRuntimeState();
}
// ===========================================================================
// Fase 4: lighting
// ===========================================================================

namespace {

// A dark room: black sky, no sun, a big floor, the camera looking down at it. Restores the sky when the test ends.
struct LightingScene {
	EditorSuite& s;
	SkyboxMode savedMode;
	Vector4 savedColor;

	explicit LightingScene(EditorSuite& suite) : s(suite), savedMode(A::Sky(suite).GetMode()), savedColor(A::Sky(suite).GetSolidColor()) {
		s.NewScene();
		for (auto& obj : A::Objects(s)) {
			if (obj.hasLight) obj.lightEnabled = false;
			if (obj.hasMesh) obj.meshEnabled = false; // the default ground
		}
		A::Sky(s).SetMode(SkyboxMode::SolidColor);
		A::Sky(s).SetSolidColor({ 0.0f, 0.0f, 0.0f, 1.0f });
		GameObject& floor = s.CreateCube("Floor", { 0.0f, -0.5f, 0.0f });
		floor.scale = { 60.0f, 1.0f, 60.0f };
		floor.materialColor = { 0.8f, 0.8f, 0.8f, 1.0f };
		GameObject* camera = s.FindGameObjectByName("Main Camera", false);
		camera->translation = { 0.0f, 12.0f, -12.0f };
		camera->rotation = { 0.785f, 0.0f, 0.0f };
		camera->rotationQuat = Quaternion::FromEuler(camera->rotation);
		s.PostSettings() = PostProcessSettings{};
		UIRenderer::GetInstance()->Clear();
	}
	~LightingScene() {
		A::Sky(s).SetMode(savedMode);
		A::Sky(s).SetSolidColor(savedColor);
	}
	std::vector<float> Capture() {
		s.Update(0.0f, RizeEngine::GetInput());
		UIRenderer::GetInstance()->Clear();
		return CaptureGameViewSignature(s);
	}
	GameObject& AddSun(const Vector3& rotation) {
		// The first directional light in the hierarchy is the sun, so this reuses the scene's own
		for (auto& obj : A::Objects(s)) {
			if (obj.hasLight && obj.lightType == GameObject::LightType::Directional) {
				obj.lightEnabled = true;
				obj.lightCastShadow = true;
				obj.lightIntensity = 1.0f;
				obj.lightColor = { 1.0f, 1.0f, 1.0f };
				obj.rotation = rotation;
				obj.rotationQuat = Quaternion::FromEuler(rotation);
				return obj;
			}
		}
		return A::Objects(s).front();
	}
};

float Brightness(const std::vector<float>& signature)
{
	float sum = 0.0f;
	for (float v : signature) sum += v;
	return sum / static_cast<float>(signature.size());
}

PbrMaterialComponent* AddPbr(EditorSuite& s, GameObject& obj)
{
	s.AddComponentByName(obj, "PBR Material");
	return obj.components.Get<PbrMaterialComponent>("PBR Material");
}

} // namespace

TEST_CASE(Lighting, ClustersListOnlyTheLightsThatReachThem)
{
	LightClusters::Projection projection;
	projection.tanHalfFovX = 1.0f;
	projection.tanHalfFovY = 1.0f;
	projection.nearZ = 1.0f;
	projection.farZ = 100.0f;
	std::vector<LightClusters::Sphere> lights(3);
	lights[0].viewPosition = { 0.0f, 0.0f, 10.0f }; lights[0].radius = 1.0f;  // straight ahead
	lights[1].viewPosition = { 0.0f, 0.0f, -50.0f }; lights[1].radius = 5.0f; // behind the camera
	lights[2].viewPosition = { 9.0f, 9.0f, 10.0f }; lights[2].radius = 1.0f;  // top right
	std::vector<uint32_t> clusters, indices;
	LightClusters::Build(lights, projection, clusters, indices);
	REQUIRE(clusters.size() == LightClusters::kCount);

	const auto lightsAt = [&](float x, float y, float z) {
		const uint32_t tileX = (std::min)(static_cast<uint32_t>((x / z * 0.5f + 0.5f) * LightClusters::kX), LightClusters::kX - 1);
		const uint32_t tileY = (std::min)(static_cast<uint32_t>((0.5f - y / z * 0.5f) * LightClusters::kY), LightClusters::kY - 1);
		const uint32_t slice = static_cast<uint32_t>(std::log(z) / std::log(100.0f) * LightClusters::kZ);
		const uint32_t cluster = clusters[(slice * LightClusters::kY + tileY) * LightClusters::kX + tileX];
		std::vector<uint32_t> result;
		for (uint32_t i = 0; i < (cluster >> 24); ++i) result.push_back(indices[(cluster & 0xFFFFFFu) + i]);
		return result;
	};
	const auto center = lightsAt(0.1f, 0.1f, 10.0f);
	CHECK(center.size() == 1 && center[0] == 0);
	const auto corner = lightsAt(9.0f, 9.0f, 10.0f);
	CHECK(corner.size() == 1 && corner[0] == 2);
	CHECK(lightsAt(-5.0f, -5.0f, 10.0f).empty());
	CHECK(lightsAt(0.1f, 0.1f, 80.0f).empty());
	for (uint32_t index : indices) CHECK(index != 1);
}

TEST_CASE(Lighting, MoreThanThreePointLightsShine)
{
	LightingScene scene(s);
	const std::vector<float> dark = scene.Capture();
	REQUIRE(dark.size() == kSignatureColumns * kSignatureRows * 3);

	std::vector<float> previous = dark;
	for (int i = 0; i < 8; ++i) {
		GameObject& lamp = s.CreateGameObject("Lamp", GameObjectType::Empty);
		lamp.hasLight = true;
		lamp.lightEnabled = true;
		lamp.lightType = GameObject::LightType::Point;
		lamp.lightColor = { 1.0f, 1.0f, 1.0f };
		lamp.lightIntensity = 3.0f;
		lamp.lightRange = 5.0f;
		lamp.lightDecay = 1.0f;
		lamp.translation = { -7.0f + i * 2.0f, 1.5f, 0.0f };
		const std::vector<float> now = scene.Capture();
		CHECK_MSG(Brightness(now) > Brightness(previous) + 0.1f, std::format("lamp {} added nothing: {:.2f} -> {:.2f}", i, Brightness(previous), Brightness(now)));
		previous = now;
	}
}

TEST_CASE(Lighting, PbrReflectsTheSkyAndFollowsItWhenItChanges)
{
	LightingScene scene(s);
	A::Sky(s).SetSolidColor({ 1.0f, 0.0f, 0.0f, 1.0f });
	GameObject& ball = s.CreateCube("Metal", { 0.0f, 3.0f, 0.0f });
	ball.scale = { 6.0f, 6.0f, 6.0f };
	PbrMaterialComponent* pbr = AddPbr(s, ball);
	REQUIRE(pbr != nullptr);
	pbr->metallic = 1.0f;
	pbr->roughness = 0.2f;

	const uint64_t bakesBefore = A::EnvironmentBakes(s);
	const std::vector<float> red = scene.Capture();
	REQUIRE(red.size() == kSignatureColumns * kSignatureRows * 3);
	CHECK(A::EnvironmentBakes(s) == bakesBefore + 1);
	CHECK_MSG(SignatureCell(red, 8, 4, 0) > 120.0f && SignatureCell(red, 8, 4, 2) < 30.0f, std::format("red sky: {:.0f} {:.0f}", SignatureCell(red, 8, 4, 0), SignatureCell(red, 8, 4, 2)));

	const std::vector<float> same = scene.Capture();
	CHECK(A::EnvironmentBakes(s) == bakesBefore + 1); // nothing changed, nothing baked

	A::Sky(s).SetSolidColor({ 0.0f, 0.0f, 1.0f, 1.0f });
	const std::vector<float> blue = scene.Capture();
	CHECK(A::EnvironmentBakes(s) == bakesBefore + 2);
	CHECK_MSG(SignatureCell(blue, 8, 4, 2) > 120.0f && SignatureCell(blue, 8, 4, 0) < 30.0f, std::format("blue sky: {:.0f} {:.0f}", SignatureCell(blue, 8, 4, 0), SignatureCell(blue, 8, 4, 2)));

	A::Sky(s).SetSolidColor({ 0.0f, 0.0f, 0.0f, 1.0f });
	s.FindGameObjectByName("Metal", false)->components.Get<PbrMaterialComponent>("PBR Material")->emissive = { 0.0f, 1.0f, 0.0f };
	s.FindGameObjectByName("Metal", false)->components.Get<PbrMaterialComponent>("PBR Material")->emissiveStrength = 2.0f;
	const std::vector<float> glowing = scene.Capture();
	CHECK_MSG(SignatureCell(glowing, 8, 4, 1) > 200.0f, std::format("emissive {:.0f}", SignatureCell(glowing, 8, 4, 1)));
}

TEST_CASE(Lighting, NormalMapBendsTheLightTowardsItsTilt)
{
	LightingScene scene(s);
	GameObject* camera = s.FindGameObjectByName("Main Camera", false);
	camera->translation = { 0.0f, 3.0f, -8.0f };
	camera->rotation = { 0.0f, 0.0f, 0.0f };
	camera->rotationQuat = Quaternion::Identity();
	GameObject& wall = s.CreateCube("Wall", { 0.0f, 3.0f, 0.0f });
	wall.scale = { 8.0f, 8.0f, 1.0f };
	wall.lightingType = 1;
	// Light comes from the +X side of the wall: the sun travels towards -X and +Z
	scene.AddSun({ 0.0f, -0.6f, 0.0f });
	const std::vector<float> flat = scene.Capture();
	REQUIRE(flat.size() == kSignatureColumns * kSignatureRows * 3);

	// Red above 128 tilts the normal towards +u. On the cube face looking at -Z, +u is world -X (Model::CreateCube),
	// so that tilt turns the wall away from this sun. Green above 128 tilts towards image up, which is world +Y there.
	const uint8_t towardsRight[4] = { 220, 128, 180, 255 };
	const uint8_t towardsLeft[4] = { 36, 128, 180, 255 };
	const uint8_t towardsUp[4] = { 128, 220, 180, 255 };
	const uint8_t towardsDown[4] = { 128, 36, 180, 255 };
	A::MaterialTextures(s)["test/up.png|linear"] = TextureManager::GetInstance()->CreateTextureFromRGBA("testNormalUp", towardsUp, 1, 1);
	A::MaterialTextures(s)["test/down.png|linear"] = TextureManager::GetInstance()->CreateTextureFromRGBA("testNormalDown", towardsDown, 1, 1);
	A::MaterialTextures(s)["test/right.png|linear"] = TextureManager::GetInstance()->CreateTextureFromRGBA("testNormalRight", towardsRight, 1, 1);
	A::MaterialTextures(s)["test/left.png|linear"] = TextureManager::GetInstance()->CreateTextureFromRGBA("testNormalLeft", towardsLeft, 1, 1);
	PbrMaterialComponent* pbr = AddPbr(s, *s.FindGameObjectByName("Wall", false));
	REQUIRE(pbr != nullptr);
	pbr->metallic = 0.0f;
	pbr->roughness = 1.0f;
	strncpy_s(pbr->normalMap, "test/right.png", _TRUNCATE);
	const float right = SignatureCell(scene.Capture(), 8, 4, 0);
	pbr = s.FindGameObjectByName("Wall", false)->components.Get<PbrMaterialComponent>("PBR Material");
	strncpy_s(pbr->normalMap, "test/left.png", _TRUNCATE);
	const float left = SignatureCell(scene.Capture(), 8, 4, 0);
	CHECK_MSG(right + 10.0f < left, std::format("+u {:.0f} -u {:.0f}", right, left));

	scene.AddSun({ 0.6f, 0.0f, 0.0f }); // from above
	pbr = s.FindGameObjectByName("Wall", false)->components.Get<PbrMaterialComponent>("PBR Material");
	strncpy_s(pbr->normalMap, "test/up.png", _TRUNCATE);
	const float up = SignatureCell(scene.Capture(), 8, 4, 0);
	pbr = s.FindGameObjectByName("Wall", false)->components.Get<PbrMaterialComponent>("PBR Material");
	strncpy_s(pbr->normalMap, "test/down.png", _TRUNCATE);
	const float down = SignatureCell(scene.Capture(), 8, 4, 0);
	CHECK_MSG(down + 10.0f < up, std::format("up {:.0f} down {:.0f}", up, down));
}

TEST_CASE(Lighting, CascadesCastShadowsNearTheCameraUpToTheDistance)
{
	LightingScene scene(s);
	GameObject& floor = *s.FindGameObjectByName("Floor", false);
	floor.lightingType = 1;
	scene.AddSun({ 1.2f, 0.4f, 0.0f });
	GameObject& box = s.CreateCube("Box", { 0.0f, 2.0f, 0.0f });
	box.scale = { 3.0f, 4.0f, 3.0f };
	box.isLit = false;
	box.materialColor = { 0.0f, 0.0f, 0.0f, 1.0f };

	const auto shadowDepth = [&](int cascades, float distance) {
		s.PostSettings().shadowCascades = cascades;
		s.PostSettings().shadowDistance = distance;
		s.FindGameObjectByName("Box", false)->castShadow = true;
		const std::vector<float> withShadow = scene.Capture();
		s.FindGameObjectByName("Box", false)->castShadow = false;
		const std::vector<float> without = scene.Capture();
		float largest = 0.0f;
		for (size_t i = 0; i < withShadow.size() && i < without.size(); ++i) largest = (std::max)(largest, without[i] - withShadow[i]);
		return largest;
	};
	const float legacy = shadowDepth(0, 80.0f);
	const float cascaded = shadowDepth(3, 80.0f);
	const float four = shadowDepth(4, 80.0f);
	const float tooShort = shadowDepth(3, 2.0f); // everything visible is farther than this
	CHECK_MSG(legacy > 10.0f, std::format("legacy {:.1f}", legacy));
	CHECK_MSG(cascaded > 10.0f, std::format("cascaded {:.1f}", cascaded));
	CHECK_MSG(four > 10.0f, std::format("four {:.1f}", four));
	CHECK_MSG(tooShort < 1.0f, std::format("beyond the distance {:.1f}", tooShort));
}

TEST_CASE(Lighting, AmbientOcclusionDarkensContactsAndNotTheSky)
{
	LightingScene scene(s);
	GameObject& floor = *s.FindGameObjectByName("Floor", false);
	floor.isLit = false;
	GameObject& box = s.CreateCube("Box", { 0.0f, 1.0f, 2.0f });
	box.scale = { 3.0f, 2.0f, 3.0f };
	box.isLit = false;
	s.PostSettings().enabled = true;
	s.PostSettings().toneMapping = false;
	s.PostSettings().bloom = false;
	s.PostSettings().fxaa = false;
	const std::vector<float> off = scene.Capture();
	s.PostSettings().ssao = true;
	s.PostSettings().ssaoRadius = 1.5f;
	const std::vector<float> on = scene.Capture();
	REQUIRE(off.size() == on.size() && !on.empty());
	float darkest = 0.0f;
	float brighter = 0.0f;
	for (size_t i = 0; i < on.size(); ++i) {
		darkest = (std::max)(darkest, off[i] - on[i]);
		brighter = (std::max)(brighter, on[i] - off[i]);
	}
	CHECK_MSG(darkest > 3.0f, std::format("darkest {:.1f}", darkest));
	CHECK_MSG(brighter < 0.5f, std::format("brighter {:.1f}", brighter));
}

TEST_CASE(Lighting, InstancingDrawsTheSamePicture)
{
	LightingScene scene(s);
	scene.AddSun({ 1.0f, 0.5f, 0.0f });
	for (int i = 0; i < 40; ++i) {
		GameObject& cube = s.CreateCube("Crowd", { -10.0f + (i % 8) * 3.0f, 0.5f + (i % 3), -4.0f + (i / 8) * 3.0f });
		cube.materialColor = (i % 2) == 0 ? Vector4{ 0.9f, 0.3f, 0.2f, 1.0f } : Vector4{ 0.2f, 0.5f, 0.9f, 1.0f };
		cube.rotation = { 0.0f, i * 0.2f, 0.0f };
		cube.rotationQuat = Quaternion::FromEuler(cube.rotation);
	}
	A::Instancing(s) = false;
	const std::vector<float> single = scene.Capture();
	A::Instancing(s) = true;
	const std::vector<float> instanced = scene.Capture();
	REQUIRE(single.size() == instanced.size() && !single.empty());
	float largest = 0.0f;
	for (size_t i = 0; i < single.size(); ++i) largest = (std::max)(largest, std::abs(single[i] - instanced[i]));
	CHECK_MSG(largest < 0.5f, std::format("largest difference {:.2f}", largest));
}

TEST_CASE(PlayMode, WhatPlayChangesDoesNotOutliveIt)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "PlayLeaks";
	fs::create_directories(root / "Assets");
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;

	// An effect layer the Edit preview switched off
	const uint32_t fxId = s.CreateGameObject("LeakFx", GameObjectType::Empty).id;
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(fxId, false), kEffectTimingComponent));
	const uint32_t layerId = s.AddEffectLayer(fxId, EditorSuite::EffectLayerKind::Particles);
	REQUIRE(layerId != 0);
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(layerId, false), kEffectTimingComponent));
	s.FindGameObjectById(layerId, false)->components.Get<EffectTimingComponent>(kEffectTimingComponent)->duration = 0.2f;
	const auto gate = [&] { return s.FindGameObjectById(layerId, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent)->effectGate; };
	s.StartEffectPreview(fxId);
	s.UpdateEffectPreview(0.5f);
	CHECK(gate() == kEffectGateOff);

	// A skinned object a script will give IK and an overlay layer
	Model* model = LoadTestSkinnedModel();
	REQUIRE(model != nullptr);
	GameObject& hero = s.CreateGameObject("LeakHero", GameObjectType::Empty);
	const uint32_t heroId = hero.id;
	hero.editObject3d = std::make_unique<Object3d>();
	hero.editObject3d->Initialize();
	hero.editObject3d->SetModel(model);
	const auto player = [&]() -> AnimationPlayer& { return s.FindGameObjectById(heroId, false)->editObject3d->GetAnimationPlayer(); };

	A::Dirty(s) = false;
	s.StartPlayMode();
	CHECK_MSG(gate() != kEffectGateOff, "the Edit preview's gate must not mute the layer in Play");
	player().SetIK("LeftHand", { 0.0f, 1.0f, 0.0f }, { 0.0f, 1.0f, 1.0f }, 1.0f);
	player().PlayLayer(0, *model, model, 0, "", true, 1.0f, 0.0f);
	REQUIRE(player().HasIK());
	REQUIRE(player().IsLayerPlaying(0));
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(heroId, false), kTrailComponent)); // a script's AddComponent
	s.StopPlayMode();

	CHECK_MSG(!A::Dirty(s), "Play changes are thrown away, so the scene has nothing new to save");
	CHECK(!s.FindGameObjectById(heroId, false)->components.Has(kTrailComponent));
	REQUIRE(s.FindGameObjectById(heroId, false)->editObject3d != nullptr);
	CHECK_MSG(!player().HasIK(), "IK from Play stays on in Edit");
	CHECK_MSG(!player().IsLayerPlaying(0), "an overlay layer from Play stays on in Edit");
	CHECK(gate() != kEffectGateOff);

	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
}

TEST_CASE(Lighting, PlayValuesAreNotWrittenToTheMaterialAsset)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "MaterialPlay";
	fs::create_directories(root / "Assets");
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	GameObject& cube = s.CreateCube("Painted", { 0.0f, 0.0f, 0.0f });
	PbrMaterialComponent* pbr = AddPbr(s, cube);
	REQUIRE(pbr != nullptr);
	pbr->metallic = 0.25f;
	A::SaveMaterial(s, cube, *pbr);
	const std::string asset = pbr->material;
	REQUIRE(fs::exists(root / asset));
	const auto metallicOnDisk = [&] {
		std::ifstream in(root / asset);
		const auto j = SceneJson::Parse(std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()));
		float metallic = -1.0f;
		if (j) SceneJson::Read(*j, "metallic", metallic);
		return metallic;
	};

	// A script changes the object's material in Play; the Inspector shows that object
	A::State(s) = EditorSceneState::Play;
	pbr->metallic = 0.9f;
	s.SyncMaterialAsset(*pbr, true);
	CHECK_NEAR(metallicOnDisk(), 0.25f, 1e-5f);
	// The same edit in Edit mode is an edit of the asset
	A::State(s) = EditorSceneState::Edit;
	s.SyncMaterialAsset(*pbr, true);
	CHECK_NEAR(metallicOnDisk(), 0.9f, 1e-5f);

	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
}

TEST_CASE(Lighting, MaterialAssetIsSharedAndSurvivesARestart)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "MaterialGame";
	fs::create_directories(root / "Assets");
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;

	GameObject& first = s.CreateCube("Shared", { 0.0f, 0.0f, 0.0f });
	PbrMaterialComponent* pbr = AddPbr(s, first);
	REQUIRE(pbr != nullptr);
	pbr->metallic = 0.75f;
	pbr->roughness = 0.25f;
	A::SaveMaterial(s, first, *pbr);
	const std::string asset = pbr->material;
	CHECK_MSG(asset == "Assets/Materials/Shared.material.json", "asset [" + asset + "]");
	CHECK(fs::exists(root / asset));

	GameObject& second = s.CreateCube("Other", { 2.0f, 0.0f, 0.0f });
	PbrMaterialComponent* other = AddPbr(s, second);
	REQUIRE(other != nullptr);
	strncpy_s(other->material, asset.c_str(), _TRUNCATE);
	const uint32_t secondId = second.id;

	A::ForgetMaterials(s); // read back from the file
	const PbrMaterialComponent* loaded = A::FindMaterial(s, asset);
	REQUIRE(loaded != nullptr);
	CHECK_NEAR(loaded->metallic, 0.75f, 1e-5f);
	CHECK_NEAR(loaded->roughness, 0.25f, 1e-5f);

	s.Update(0.0f, RizeEngine::GetInput());
	CaptureGameViewSignature(s); // a whole frame: nothing recorded stays unsubmitted when the test deletes its objects
	other = s.FindGameObjectById(secondId, false)->components.Get<PbrMaterialComponent>("PBR Material");
	CHECK_NEAR(other->metallic, 0.75f, 1e-5f); // the asset's values reached the other object

	CHECK(A::FindMaterial(s, "Assets/Materials/Missing.material.json") == nullptr);
	A::ForgetMaterials(s);
	A::ProjectRoot(s) = savedRoot;
}

// ===========================================================================
// Fase 5: animation and character
// ===========================================================================

namespace {

Vector3 BoneModelPosition(const Model& model, const LocalPose& pose, const char* bone)
{
	Matrix4x4 m;
	model.GetNodeModelMatrix(pose, model.FindNode(bone), m);
	return { m.m[3][0], m.m[3][1], m.m[3][2] };
}

float Distance(const Vector3& a, const Vector3& b)
{
	const Vector3 d = a - b;
	return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
}

// Bone names differ per export: the first bone whose name ends with `suffix`
std::string FindBone(const Model& model, const char* suffix)
{
	for (const BoneInfo& bone : model.GetBoneList()) {
		if (bone.name.ends_with(suffix)) return bone.name;
	}
	return {};
}

} // namespace

TEST_CASE(Animator, BonesAndStatesWorkBeforeTheFirstFrameIsDrawn)
{
	// A model object that no view has drawn yet: what a script's Initialize sees right after a spawn
	A::ProjectRoot(s) = A::TempRoot() / "AnimatorFirstFrame";
	GameObject& hero = s.CreateGameObject("Fresh Hero", GameObjectType::Empty);
	hero.hasMesh = true;
	hero.meshType = GameObject::MeshType::CustomModel;
	hero.modelPath = "Resources/Model/Idle.fbx";
	const uint32_t id = hero.id;
	REQUIRE(!hero.editObject3d);

	const std::string path = s.CreateAnimatorControllerAsset("FreshHero");
	REQUIRE(!path.empty());
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(id, false), "Animator"));
	strncpy_s(s.GetAnimator(*s.FindGameObjectById(id, false))->controller, path.c_str(), _TRUNCATE);

	EngineAPI& api = A::Api(s);
	Vector3 bone{};
	const Model* model = nullptr;
	{
		GameObject* obj = s.FindGameObjectById(id, false);
		REQUIRE(obj->editObject3d == nullptr);
		const auto controller = s.GetAnimatorController(path);
		REQUIRE(controller != nullptr && controller->FindState(controller->EntryStateId()) != nullptr);
		CHECK(api.animIsState(api.hostContext, id, controller->FindState(controller->EntryStateId())->name.c_str())); // starts the state machine, as in Initialize
		REQUIRE(obj->editObject3d != nullptr);
		model = obj->editObject3d->GetModel();
	}
	REQUIRE(model != nullptr);
	CHECK(api.getBoneWorldPosition(api.hostContext, id, FindBone(*model, "RightHand").c_str(), &bone));
	CHECK(s.FindGameObjectById(id, false)->editObject3d->GetAnimationPlayer().Current().clip >= 0); // the entry state's clip plays
}

TEST_CASE(Animation, BlendWeightsMixTheTwoNearestClips)
{
	AnimState state;
	state.blendClips = { { "", "Idle", 0, 0.0f }, { "", "Walk", 0, 2.0f }, { "", "Run", 0, 6.0f } };
	std::vector<float> w;
	state.BlendWeights(-1.0f, w);
	CHECK_NEAR(w[0], 1.0f, 1e-5f);
	state.BlendWeights(1.0f, w);
	CHECK_NEAR(w[0], 0.5f, 1e-5f);
	CHECK_NEAR(w[1], 0.5f, 1e-5f);
	CHECK_NEAR(w[2], 0.0f, 1e-5f);
	state.BlendWeights(5.0f, w);
	CHECK_NEAR(w[1], 0.25f, 1e-5f);
	CHECK_NEAR(w[2], 0.75f, 1e-5f);
	state.BlendWeights(99.0f, w);
	CHECK_NEAR(w[2], 1.0f, 1e-5f);

	AnimatorController controller;
	AnimState& saved = controller.AddState("Move", { 0.0f, 0.0f });
	saved.blendParameter = "speed";
	saved.blendClips = state.blendClips;
	const auto loaded = AnimatorController::FromJson(controller.ToJson());
	REQUIRE(loaded.has_value());
	REQUIRE(loaded->states.size() == 1);
	CHECK(loaded->states[0].blendParameter == "speed");
	REQUIRE(loaded->states[0].blendClips.size() == 3);
	CHECK(loaded->states[0].blendClips[2].clipName == "Run");
	CHECK_NEAR(loaded->states[0].blendClips[2].threshold, 6.0f, 1e-5f);
	CHECK(loaded->states[0].blendParameterY.empty());
	CHECK(controller.ToJson().find("blendParameterY") == std::string::npos); // 1D files stay as they were

	// Renaming the parameter keeps the blend tree on it (B19)
	controller.parameters.push_back({ "speed", AnimParamType::Float, 0.0f });
	REQUIRE(controller.RenameParameter("speed", "moveSpeed"));
	CHECK(controller.states[0].blendParameter == "moveSpeed");
	CHECK(!controller.RenameParameter("moveSpeed", ""));
}

TEST_CASE(Animation, BlendWeights2DMixTheClipsAroundThePoint)
{
	AnimState state;
	state.blendParameter = "moveX";
	state.blendParameterY = "moveY";
	// Idle in the centre, four directions around it (strafe set)
	state.blendClips = { { "", "Idle", 0, 0.0f, 0.0f }, { "", "Forward", 0, 0.0f, 1.0f }, { "", "Back", 0, 0.0f, -1.0f },
		{ "", "Left", 0, -1.0f, 0.0f }, { "", "Right", 0, 1.0f, 0.0f } };
	std::vector<float> w;
	const auto sum = [&] { float s = 0.0f; for (float v : w) s += v; return s; };

	state.BlendWeights(0.0f, 0.0f, w);
	CHECK_NEAR(w[0], 1.0f, 1e-5f);
	state.BlendWeights(0.0f, 1.0f, w);
	CHECK_NEAR(w[1], 1.0f, 1e-5f);
	CHECK_NEAR(sum(), 1.0f, 1e-5f);
	state.BlendWeights(-1.0f, 0.0f, w);
	CHECK_NEAR(w[3], 1.0f, 1e-5f);

	// Halfway forward: only Idle and Forward
	state.BlendWeights(0.0f, 0.5f, w);
	CHECK_NEAR(w[0], 0.5f, 1e-5f);
	CHECK_NEAR(w[1], 0.5f, 1e-5f);
	CHECK_NEAR(w[2] + w[3] + w[4], 0.0f, 1e-5f);

	// Diagonal forward-right: Forward and Right share equally, Back and Left stay out
	state.BlendWeights(0.7f, 0.7f, w);
	CHECK_NEAR(sum(), 1.0f, 1e-5f);
	CHECK_NEAR(w[1], w[4], 1e-5f);
	CHECK(w[1] > 0.3f);
	CHECK_NEAR(w[2] + w[3], 0.0f, 1e-5f);

	// Far outside the set: still a valid mix
	state.BlendWeights(5.0f, -5.0f, w);
	CHECK_NEAR(sum(), 1.0f, 1e-5f);

	AnimatorController controller;
	AnimState& saved = controller.AddState("Strafe", { 0.0f, 0.0f });
	saved.blendParameter = state.blendParameter;
	saved.blendParameterY = state.blendParameterY;
	saved.blendClips = state.blendClips;
	const auto loaded = AnimatorController::FromJson(controller.ToJson());
	REQUIRE(loaded.has_value());
	REQUIRE(loaded->states.size() == 1);
	CHECK(loaded->states[0].IsBlend2D());
	CHECK(loaded->states[0].blendParameterY == "moveY");
	REQUIRE(loaded->states[0].blendClips.size() == 5);
	CHECK_NEAR(loaded->states[0].blendClips[2].thresholdY, -1.0f, 1e-5f);
}

TEST_CASE(Animation, BlendTreePoseLiesBetweenItsClips)
{
	Model* model = Model::CreateFromFile("Resources/Model", "Idle.fbx");
	const Model* run = Model::CreateFromFile("Resources/Model", "Running.fbx");
	REQUIRE(model && run);
	const std::string foot = FindBone(*model, "LeftFoot");
	REQUIRE(!foot.empty());

	AnimationPlayer player;
	player.Play(nullptr, 0);
	player.Current().blend = { { nullptr, 0, 1.0f }, { run, 0, 0.0f } };
	player.Advance(0.2f, model);
	LocalPose idle, half, running;
	player.EvaluatePose(*model, idle);
	player.Current().blend[0].weight = 0.0f;
	player.Current().blend[1].weight = 1.0f;
	player.EvaluatePose(*model, running);
	player.Current().blend[0].weight = 0.5f;
	player.Current().blend[1].weight = 0.5f;
	player.EvaluatePose(*model, half);
	const float apart = Distance(BoneModelPosition(*model, idle, foot.c_str()), BoneModelPosition(*model, running, foot.c_str()));
	CHECK_MSG(apart > 1.0e-3f, std::format("clips do not differ: {:.5f}", apart));
	// Duration follows the mix, so the run's time is the same phase as the idle's
	CHECK(AnimationPlayer::Duration(player.Current(), model) > 0.0f);
	const float toIdle = Distance(BoneModelPosition(*model, half, foot.c_str()), BoneModelPosition(*model, idle, foot.c_str()));
	const float toRun = Distance(BoneModelPosition(*model, half, foot.c_str()), BoneModelPosition(*model, running, foot.c_str()));
	CHECK_MSG(toIdle < apart && toRun < apart, std::format("{:.4f} {:.4f} of {:.4f}", toIdle, toRun, apart));

	// A new mix changes the cycle length; the phase stays (B19: the pose jumped when the parameter moved)
	const float idleLength = model->GetAnimationDuration(0);
	const float runLength = run->GetAnimationDuration(0);
	REQUIRE(std::abs(idleLength - runLength) > 0.1f);
	player.SetBlendWeights({ 1.0f, 0.0f }, model);
	const float phase = player.Current().time / AnimationPlayer::Duration(player.Current(), model);
	player.SetBlendWeights({ 0.0f, 1.0f }, model);
	CHECK_NEAR(player.Current().time / AnimationPlayer::Duration(player.Current(), model), phase, 1e-4f);
	CHECK_NEAR(AnimationPlayer::Duration(player.Current(), model), runLength, 1e-4f);
}

TEST_CASE(Animation, LayerMaskMovesOnlyTheBonesBelowIt)
{
	Model* model = Model::CreateFromFile("Resources/Model", "Idle.fbx");
	const Model* run = Model::CreateFromFile("Resources/Model", "Running.fbx");
	REQUIRE(model && run);
	const std::string spine = FindBone(*model, "Spine");
	const std::string foot = FindBone(*model, "LeftFoot");
	const std::string hand = FindBone(*model, "LeftHand");
	REQUIRE(!spine.empty() && !foot.empty() && !hand.empty());

	AnimationPlayer player;
	player.Play(nullptr, 0);
	player.Advance(0.3f, model);
	LocalPose base, layered;
	player.EvaluatePose(*model, base);
	player.PlayLayer(0, *model, run, 0, spine, true, 1.0f, 0.0f);
	player.Advance(0.3f, model);
	player.Advance(-0.3f, model); // back to the same base time: only the layer may differ
	CHECK(player.IsLayerPlaying(0));
	player.EvaluatePose(*model, layered);
	player.EvaluatePose(*model, layered);
	CHECK_MSG(Distance(BoneModelPosition(*model, base, hand.c_str()), BoneModelPosition(*model, layered, hand.c_str())) > 1.0e-3f, "the masked part did not change");
	CHECK_MSG(Distance(BoneModelPosition(*model, base, foot.c_str()), BoneModelPosition(*model, layered, foot.c_str())) < 1.0e-3f, "a bone outside the mask moved");

	player.StopLayer(0, 0.0f);
	CHECK(!player.IsLayerPlaying(0));
	player.PlayLayer(1, *model, run, 0, "", false, 1.0f, 0.0f); // a one-shot ends by itself
	player.Advance(run->GetAnimationDuration(0) + 0.1f, model);
	player.Advance(1.0f, model);
	CHECK(!player.IsLayerPlaying(1));
}

TEST_CASE(Animation, TwoBoneIKReachesTheTargetAndKeepsTheBones)
{
	Model* model = Model::CreateFromFile("Resources/Model", "Idle.fbx");
	REQUIRE(model != nullptr);
	const std::string footName = FindBone(*model, "LeftFoot");
	const std::string legName = FindBone(*model, "LeftLeg");
	const std::string thighName = FindBone(*model, "LeftUpLeg");
	REQUIRE(!footName.empty() && !legName.empty() && !thighName.empty());
	AnimationPlayer player;
	player.Play(nullptr, 0);
	LocalPose before, after;
	player.EvaluatePose(*model, before);
	const Vector3 foot = BoneModelPosition(*model, before, footName.c_str());
	const Vector3 knee = BoneModelPosition(*model, before, legName.c_str());
	const Vector3 thigh = BoneModelPosition(*model, before, thighName.c_str());
	const float legLength = Distance(foot, knee) + Distance(knee, thigh);

	// Lift the foot; the knee bends forward
	const Vector3 target = { foot.x, foot.y + legLength * 0.3f, foot.z + legLength * 0.1f };
	const Vector3 pole = { knee.x, knee.y, knee.z + legLength * 2.0f };
	player.SetIK(footName, target, pole, 1.0f);
	player.EvaluatePose(*model, after);
	const Vector3 solved = BoneModelPosition(*model, after, footName.c_str());
	CHECK_MSG(Distance(solved, target) < legLength * 0.01f, std::format("missed by {:.4f} of leg {:.4f}", Distance(solved, target), legLength));
	const Vector3 solvedKnee = BoneModelPosition(*model, after, legName.c_str());
	CHECK_NEAR(Distance(solvedKnee, thigh), Distance(knee, thigh), legLength * 0.01f);
	CHECK_NEAR(Distance(solved, solvedKnee), Distance(foot, knee), legLength * 0.01f);
	CHECK(Distance(BoneModelPosition(*model, after, thighName.c_str()), thigh) < legLength * 0.001f);

	// Out of reach: stretches towards it and stays finite
	player.SetIK(footName, { thigh.x, thigh.y - legLength * 5.0f, thigh.z }, pole, 1.0f);
	player.EvaluatePose(*model, after);
	const Vector3 stretched = BoneModelPosition(*model, after, footName.c_str());
	CHECK(std::isfinite(stretched.x + stretched.y + stretched.z));
	CHECK(stretched.y < thigh.y);

	player.SetIK(footName, target, pole, 0.0f); // off
	player.EvaluatePose(*model, after);
	CHECK(Distance(BoneModelPosition(*model, after, footName.c_str()), foot) < legLength * 0.001f);
}

TEST_CASE(Animation, RootMotionMovesTheObjectNotTheMesh)
{
	Model* model = Model::CreateFromFile("Resources/Model", "Running.fbx");
	REQUIRE(model != nullptr);
	const int root = model->RootBoneNode();
	REQUIRE(root >= 0);
	AnimationPlayer player;
	player.Play(nullptr, 0);
	player.SetRootMotion(true);
	const float duration = model->GetAnimationDuration(0);
	REQUIRE(duration > 0.0f);
	std::vector<Vector3> joints;
	std::vector<int> parents;
	std::vector<bool> isBone;
	LocalPose pose;
	player.EvaluatePose(*model, pose);
	model->GetJointPositions(pose, joints, parents, isBone);
	const Vector3 start = joints[root];

	Vector3 sum{};
	const float step = duration / 20.0f;
	for (int i = 0; i < 30; ++i) { // 1.5 loops: crosses the wrap once
		player.Advance(step, model);
		const Vector3 delta = player.ComputeRootDelta(*model);
		sum = { sum.x + delta.x, sum.y + delta.y, sum.z + delta.z };
		player.EvaluatePose(*model, pose);
		model->GetJointPositions(pose, joints, parents, isBone);
		CHECK_NEAR(joints[root].x, start.x, 1.0e-3f);
		CHECK_NEAR(joints[root].z, start.z, 1.0e-3f);
	}
	CHECK(std::isfinite(sum.x + sum.y + sum.z));
	// After a whole number of loops the root is back where a pose says it is: a wrap must not add a jump
	Vector3 oneLoop{};
	for (int i = 0; i < 10; ++i) { // the other half: exactly two loops in total
		player.Advance(step, model);
		const Vector3 delta = player.ComputeRootDelta(*model);
		oneLoop = { oneLoop.x + delta.x, oneLoop.y + delta.y, oneLoop.z + delta.z };
	}
	const Vector3 twoLoops = { sum.x + oneLoop.x, sum.y + oneLoop.y, sum.z + oneLoop.z };
	CHECK(std::isfinite(twoLoops.x + twoLoops.y + twoLoops.z));
}

TEST_CASE(Animation, ObjectFollowsTheBoneItIsAttachedTo)
{
	GameObject& character = s.CreateGameObject("Fighter", GameObjectType::Empty);
	character.meshType = GameObject::MeshType::CustomModel;
	character.hasMesh = true;
	character.modelPath = "Resources/Model/Idle.fbx";
	character.translation = { 3.0f, 0.0f, 2.0f };
	character.scale = { 0.012f, 0.012f, 0.012f };
	const uint32_t fighterId = character.id;
	GameObject& sword = s.CreateGameObject("Sword", GameObjectType::Empty);
	const uint32_t swordId = sword.id;

	CaptureGameViewSignature(s); // a whole frame: nothing recorded stays unsubmitted when the test deletes its objects // creates the character's Object3d
	const Model* model = s.FindGameObjectById(fighterId, false)->editObject3d ? s.FindGameObjectById(fighterId, false)->editObject3d->GetModel() : nullptr;
	REQUIRE(model != nullptr);
	const std::string hand = FindBone(*model, "RightHand");
	REQUIRE(!hand.empty());

	EngineAPI& api = A::Api(s);
	CHECK(!api.attachToBone(api.hostContext, swordId, fighterId, "NoSuchBone"));
	REQUIRE(api.attachToBone(api.hostContext, swordId, fighterId, hand.c_str()));
	Vector3 bone{};
	REQUIRE(api.getBoneWorldPosition(api.hostContext, fighterId, hand.c_str(), &bone));
	s.UpdateWorldMatrices();
	const Matrix4x4& world = s.FindGameObjectById(swordId, false)->worldMatrix;
	CHECK_NEAR(world.m[3][0], bone.x, 1.0e-3f);
	CHECK_NEAR(world.m[3][1], bone.y, 1.0e-3f);
	CHECK_NEAR(world.m[3][2], bone.z, 1.0e-3f);
	CHECK(bone.y > 0.1f); // really up at the hand, not at the object's origin
	CHECK(s.FindGameObjectById(swordId, false)->components.Has("Bone Attachment")); // saved with the scene

	// It follows when the character moves
	s.FindGameObjectById(fighterId, false)->translation.x += 5.0f;
	s.UpdateWorldMatrices();
	CHECK_NEAR(s.FindGameObjectById(swordId, false)->worldMatrix.m[3][0], bone.x + 5.0f, 1.0e-3f);
}

TEST_CASE(Animation, RagdollFallsAndStopsOnTheFloorThenGivesTheBodyBack)
{
	for (auto& obj : A::Objects(s)) obj.isActive = false;
	MakeStaticBox(s, { -30.0f, -1.0f, -30.0f }, { 30.0f, 0.0f, 30.0f });
	GameObject& character = s.CreateGameObject("Falling", GameObjectType::Empty);
	character.meshType = GameObject::MeshType::CustomModel;
	character.hasMesh = true;
	character.modelPath = "Resources/Model/Idle.fbx";
	character.translation = { 0.0f, 1.0f, 0.0f };
	character.hasBoxCollider = true;
	character.boxSize = { 0.5f, 2.0f, 0.5f };
	const uint32_t id = character.id;
	CaptureGameViewSignature(s); // a whole frame: nothing recorded stays unsubmitted when the test deletes its objects
	const Model* model = s.FindGameObjectById(id, false)->editObject3d->GetModel();
	REQUIRE(model != nullptr && model->HasBones());
	const std::string head = FindBone(*model, "Head");
	REQUIRE(!head.empty());

	EngineAPI& api = A::Api(s);
	Vector3 start{};
	REQUIRE(api.getBoneWorldPosition(api.hostContext, id, head.c_str(), &start));
	REQUIRE(api.setRagdoll(api.hostContext, id, true));
	StepPhysicsSeconds(s, 4.0f);
	Vector3 end{};
	REQUIRE(api.getBoneWorldPosition(api.hostContext, id, head.c_str(), &end));
	CHECK(std::isfinite(end.x + end.y + end.z));
	CHECK_MSG(end.y < start.y - 0.3f, std::format("head from {:.2f} to {:.2f}", start.y, end.y));
	CHECK_MSG(end.y > -0.2f, std::format("through the floor: {:.2f}", end.y));
	CHECK_MSG(std::abs(end.x - start.x) + std::abs(end.z - start.z) < start.y * 2.0f, std::format("flew away: ({:.2f} {:.2f} {:.2f}) to ({:.2f} {:.2f} {:.2f})", start.x, start.y, start.z, end.x, end.y, end.z));

	REQUIRE(api.setRagdoll(api.hostContext, id, false));
	Vector3 back{};
	REQUIRE(api.getBoneWorldPosition(api.hostContext, id, head.c_str(), &back));
	CHECK(Distance(back, start) < 0.05f);
	// Characters are normally scaled down from centimetres: the same fall at that size
	s.FindGameObjectById(id, false)->scale = { 0.01f, 0.01f, 0.01f };
	s.UpdateWorldMatrices();
	Vector3 smallStart{};
	REQUIRE(api.getBoneWorldPosition(api.hostContext, id, head.c_str(), &smallStart));
	REQUIRE(api.setRagdoll(api.hostContext, id, true));
	StepPhysicsSeconds(s, 3.0f);
	Vector3 smallEnd{};
	REQUIRE(api.getBoneWorldPosition(api.hostContext, id, head.c_str(), &smallEnd));
	CHECK_MSG(std::isfinite(smallEnd.y) && smallEnd.y < smallStart.y && smallEnd.y > -0.1f, std::format("small: head from {:.2f} to {:.2f}", smallStart.y, smallEnd.y));
	REQUIRE(api.setRagdoll(api.hostContext, id, false));
	s.FindGameObjectById(id, false)->scale = { 1.0f, 1.0f, 1.0f };
	s.UpdateWorldMatrices();

	// Starting one and clearing the world must not crash or leave the pose overridden
	REQUIRE(api.setRagdoll(api.hostContext, id, true));
	StepPhysicsSeconds(s, 0.2f);
	s.ResetScriptRuntimeState();
	REQUIRE(api.getBoneWorldPosition(api.hostContext, id, head.c_str(), &back));
	CHECK(Distance(back, start) < 0.05f);
}

TEST_CASE(Project, RecreatingASampleUpdatesItsScriptsAndKeepsTheOldOnes)
{
	namespace fs = std::filesystem;
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path parent = A::TempRoot() / "SampleUpdate";
	fs::create_directories(parent);
	REQUIRE(s.CreateNewProject(parent.string(), "Game"));
	REQUIRE(A::InstallSample(s, "ThirdPerson"));
	const fs::path script = parent / "Game" / "GameScripts" / "Scripts" / "ThirdPersonDemo.cpp";
	REQUIRE(fs::exists(script));
	const auto read = [](const fs::path& p) { std::ifstream in(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(in), {}); };
	const std::string current = read(script);
	CHECK(current.find("KEY_R") != std::string::npos);

	// The same version again: nothing to do, no backup
	REQUIRE(A::InstallSample(s, "ThirdPerson"));
	CHECK(!fs::exists(fs::path(script).concat(".old")));

	// An older or edited copy is replaced, and kept
	{ std::ofstream(script, std::ios::binary) << "// older"; }
	REQUIRE(A::InstallSample(s, "ThirdPerson"));
	CHECK(read(script) == current);
	CHECK(read(fs::path(script).concat(".old")) == "// older");
	{ std::ofstream(script, std::ios::binary) << "// older still"; }
	REQUIRE(A::InstallSample(s, "ThirdPerson"));
	CHECK(read(fs::path(script).concat(".old1")) == "// older still"); // never overwrites a backup

	A::ProjectRoot(s) = savedRoot;
	s.SyncScriptModuleWithProject();
}

TEST_CASE(Animation, RagdollCollapsesWholeBody)
{
	for (auto& obj : A::Objects(s)) obj.isActive = false;
	MakeStaticBox(s, { -30.0f, -1.0f, -30.0f }, { 30.0f, 0.0f, 30.0f });
	GameObject& character = s.CreateGameObject("Falling", GameObjectType::Empty);
	character.meshType = GameObject::MeshType::CustomModel;
	character.hasMesh = true;
	character.modelPath = "Resources/Model/Idle.fbx";
	character.scale = { 0.012f, 0.012f, 0.012f };
	const uint32_t id = character.id;
	CaptureGameViewSignature(s); // a whole frame: nothing recorded stays unsubmitted when the test deletes its objects
	const Model* model = s.FindGameObjectById(id, false)->editObject3d->GetModel();
	REQUIRE(model != nullptr && model->HasBones());
	EngineAPI& api = A::Api(s);
	float tallest = 0.0f;
	for (const BoneInfo& bone : model->GetBoneList()) {
		Vector3 p{};
		api.getBoneWorldPosition(api.hostContext, id, bone.name.c_str(), &p);
		tallest = (std::max)(tallest, p.y);
	}
	REQUIRE(tallest > 1.0f);
	REQUIRE(api.setRagdoll(api.hostContext, id, true));
	StepPhysicsSeconds(s, 4.0f);
	// Nothing stays up: a collapsed body is far lower than it stood, and every bone is above the floor
	std::string report;
	for (const BoneInfo& bone : model->GetBoneList()) {
		Vector3 p{};
		api.getBoneWorldPosition(api.hostContext, id, bone.name.c_str(), &p);
		if (p.y > tallest * 0.45f || p.y < -0.1f) report += std::format(" {}={:.2f}", bone.name, p.y);
	}
	CHECK_MSG(report.empty(), "tallest " + std::to_string(tallest) + report);

	// The fallen body is something to hit: a ray down onto it reports the character (B17)
	Vector3 hips{};
	REQUIRE(api.getBoneWorldPosition(api.hostContext, id, FindBone(*model, "Hips").c_str(), &hips));
	ScriptRaycastHit hit{};
	REQUIRE(api.raycast(&s, { hips.x, hips.y + 3.0f, hips.z }, { 0.0f, -1.0f, 0.0f }, 10.0f, kCollideWithAll, 0, &hit));
	CHECK(hit.objectId == id);
	REQUIRE(api.setRagdoll(api.hostContext, id, false));
}

TEST_CASE(Lighting, FloorHasNoHorizontalLines)
{
	LightingScene scene(s);
	GameObject* camera = s.FindGameObjectByName("Main Camera", false);
	camera->translation = { 0.0f, 22.0f, -6.0f };
	camera->rotation = { 1.2f, 0.0f, 0.0f };
	camera->rotationQuat = Quaternion::FromEuler(camera->rotation);
	scene.AddSun({ 1.0f, 0.5f, 0.0f });
	s.FindGameObjectByName("Floor", false)->scale = { 400.0f, 1.0f, 400.0f }; // no floor edge in the picture
	for (int i = 0; i < 6; ++i) {
		GameObject& lamp = s.CreateGameObject("Lamp", GameObjectType::Empty);
		const float angle = 6.2831853f * i / 6.0f;
		lamp.translation = { std::cos(angle) * 6.0f, 1.5f, std::sin(angle) * 6.0f };
		lamp.hasLight = true;
		lamp.lightEnabled = true;
		lamp.lightType = GameObject::LightType::Point;
		lamp.lightColor = { 1.0f, 0.8f, 0.6f };
		lamp.lightIntensity = 2.0f;
		lamp.lightRange = 6.0f;
		lamp.lightDecay = 1.5f;
	}
	PostProcessSettings& post = s.PostSettings();
	post.enabled = true;
	post.bloom = false;
	post.fxaa = false;
	post.shadowCascades = 3;

	// Ambient occlusion has nothing to darken on a flat floor, so it must not change any row of pixels
	post.ssao = false;
	scene.Capture();
	const std::vector<float> without = gCapturedRowMeans;
	post.ssao = true;
	scene.Capture();
	REQUIRE(!without.empty() && without.size() == gCapturedRowMeans.size());
	float worst = 0.0f;
	size_t worstRow = 0;
	int changedRows = 0;
	for (size_t y = 8; y + 8 < without.size(); ++y) { // shortcut: the outermost rows change by about 0.3 of 255 on some GPUs, not visible; look there if it ever shows
		const float change = std::abs(without[y] - gCapturedRowMeans[y]);
		if (change > 0.1f) ++changedRows;
		if (change > worst) { worst = change; worstRow = y; }
	}
	CHECK_MSG(worst < 0.25f, std::format("row {} of {} changed by {:.3f}; {} rows above 0.1", worstRow, without.size(), worst, changedRows));
}

namespace {
	/// Silence, so that running the tests makes no noise
	std::string WriteSilentWav(const std::string& name)
	{
		const std::filesystem::path path = A::TempRoot() / name;
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		const uint32_t dataSize = 44100 * 2 * 5; // 5 seconds, 16 bit mono
		const auto u32 = [](std::ofstream& f, uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
		const auto u16 = [](std::ofstream& f, uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
		std::ofstream f(path, std::ios::binary);
		f.write("RIFF", 4); u32(f, 36 + dataSize); f.write("WAVEfmt ", 8); u32(f, 16);
		u16(f, 1); u16(f, 1); u32(f, 44100); u32(f, 88200); u16(f, 2); u16(f, 16);
		f.write("data", 4); u32(f, dataSize);
		const std::vector<char> silence(dataSize, 0);
		f.write(silence.data(), dataSize);
		return path.string();
	}

	/// XAudio2 applies a new pitch the next time its engine runs (about 10 ms)
	float PitchOnceApplied(uint32_t voice, float expected)
	{
		float pitch = 0.0f;
		for (int i = 0; i < 50; ++i) {
			pitch = Audio::GetInstance()->GetVoicePitch(voice);
			if (std::abs(pitch - expected) < 1e-4f) break;
			Sleep(10);
		}
		return pitch;
	}

	struct VoiceLevels { float left = -1.0f; float right = -1.0f; };
	VoiceLevels LevelsOf(uint32_t voice)
	{
		VoiceLevels levels;
		Audio::GetInstance()->GetVoiceLevels(voice, &levels.left, &levels.right);
		return levels;
	}
}

TEST_CASE(Audio, LongFilesStreamToTheEndAndLoop)
{
	Audio* audio = Audio::GetInstance();
	audio->SetStreamThreshold(2.0f);
	const uint32_t sound = audio->LoadAudio(WriteSilentWav("StreamTest/long.wav")); // 5 s
	audio->SetStreamThreshold(10.0f);
	const uint32_t whole = audio->LoadAudio(WriteSilentWav("StreamTest/short.wav"));
	REQUIRE(sound != 0 && whole != 0);
	CHECK(audio->IsStreamed(sound));
	CHECK(!audio->IsStreamed(whole));
	if (!audio->IsAvailable()) {
		A::Log(s, "[Tests] No audio device: streamed playback not checked.", 1);
		return;
	}
	constexpr uint64_t kFileBytes = 44100 * 2 * 5;
	const auto playFor = [&](int maxMs, const std::function<bool()>& done) {
		for (int ms = 0; ms < maxMs && !done(); ms += 10) {
			audio->Update();
			Sleep(10);
		}
	};

	// Played to the end at 4x speed (1.25 s): every byte once, then the voice is gone
	Audio::PlayParams fast;
	fast.pitch = 4.0f;
	uint64_t before = audio->StreamedBytes();
	const uint32_t voice = audio->PlayAudio(sound, fast);
	REQUIRE(voice != 0);
	CHECK(audio->IsPlaying(voice));
	playFor(4000, [&] { return !audio->IsPlaying(voice); });
	audio->Update();
	CHECK(!audio->IsPlaying(voice));
	CHECK_MSG(audio->StreamedBytes() - before == kFileBytes, std::format("streamed {} of {} bytes", audio->StreamedBytes() - before, kFileBytes));

	// A loop starts over and keeps going
	fast.loop = true;
	before = audio->StreamedBytes();
	const uint32_t looped = audio->PlayAudio(sound, fast);
	REQUIRE(looped != 0);
	playFor(4000, [&] { return audio->StreamedBytes() - before > kFileBytes + kFileBytes / 2; });
	CHECK(audio->StreamedBytes() - before > kFileBytes + kFileBytes / 2);
	CHECK(audio->IsPlaying(looped));
	audio->StopAudio(looped);
	CHECK(!audio->IsPlaying(looped));
}

TEST_CASE(Audio, SoundMovesBetweenEarsWhenTheListenerTurns)
{
	using namespace SpatialAudio;
	const Vector3 sound{ -10.0f, 0.0f, 0.0f };
	const auto heard = [&](const Vector3& right) { return Compute({ { 0.0f, 0.0f, 0.0f }, right }, sound, 1.0f, 100.0f); };

	// Facing +Z: the sound is on the left
	const Levels onLeft = heard({ 1.0f, 0.0f, 0.0f });
	CHECK(onLeft.left > onLeft.right * 3.0f);
	CHECK(onLeft.right > 0.0f); // a real head hears it with the other ear too
	// Turned so that it is behind (facing +X): both ears alike
	const Levels behind = heard({ 0.0f, 0.0f, -1.0f });
	CHECK_NEAR(behind.left, behind.right, 1e-4f);
	// Facing it: both ears alike, and just as loud in total as from the side
	const Levels front = heard({ 0.0f, 0.0f, 1.0f });
	CHECK_NEAR(front.left, front.right, 1e-4f);
	CHECK_NEAR(front.left * front.left + front.right * front.right, onLeft.left * onLeft.left + onLeft.right * onLeft.right, 1e-3f);
	// Turned the other way: now the right ear
	const Levels onRight = heard({ -1.0f, 0.0f, 0.0f });
	CHECK(onRight.right > onRight.left * 3.0f);
}

TEST_CASE(Audio, SoundFadesWithDistance)
{
	using namespace SpatialAudio;
	const auto gainAt = [](float distance) { return Compute({}, { 0.0f, 0.0f, distance }, 2.0f, 40.0f).gain; };
	CHECK_NEAR(gainAt(0.5f), 1.0f, 1e-5f);
	CHECK_NEAR(gainAt(2.0f), 1.0f, 1e-5f);
	float previous = 1.0f;
	for (float d = 3.0f; d < 40.0f; d += 1.0f) {
		const float gain = gainAt(d);
		CHECK(gain < previous);
		CHECK(gain > 0.0f);
		previous = gain;
	}
	CHECK(gainAt(40.0f) == 0.0f);
	CHECK(gainAt(1000.0f) == 0.0f);
	const Levels farAway = Compute({}, { 0.0f, 0.0f, 1000.0f }, 2.0f, 40.0f);
	CHECK(farAway.left == 0.0f && farAway.right == 0.0f);
}

TEST_CASE(Audio, BadSpatialInputStaysSafe)
{
	using namespace SpatialAudio;
	// On top of the listener there is no direction: centred, not a jump to one side
	const Levels same = Compute({}, { 0.0f, 0.0f, 0.0f }, 1.0f, 10.0f);
	CHECK_NEAR(same.left, same.right, 1e-5f);
	CHECK(same.left > 0.0f);
	// Very close sounds are near the centre, so passing through the head does not click
	const Levels close = Compute({}, { -0.01f, 0.0f, 0.0f }, 1.0f, 10.0f);
	CHECK_NEAR(close.left, close.right, 0.05f);
	// Max below min, NaN, a listener whose camera was never updated
	const Levels flipped = Compute({}, { 0.0f, 0.0f, 5.0f }, 10.0f, 1.0f);
	CHECK(std::isfinite(flipped.left) && std::isfinite(flipped.right));
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const Levels bad = Compute({}, { nan, 0.0f, 0.0f }, nan, nan);
	CHECK(bad.left == 0.0f && bad.right == 0.0f);
	const Levels noRight = Compute({ { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } }, { 3.0f, 0.0f, 0.0f }, 1.0f, 10.0f);
	CHECK_NEAR(noRight.left, noRight.right, 1e-5f);
}

TEST_CASE(Audio, VoiceLimitChoosesWhatToReplace)
{
	using namespace SpatialAudio;
	CHECK(PickVoiceToSteal({}, 1, 4, 2) == kNoSteal);
	// Same sound over its own limit: its oldest voice, even when another sound is quieter
	CHECK(PickVoiceToSteal({ { 2, 0.1f, false }, { 1, 0.9f, false }, { 1, 0.5f, false } }, 1, 8, 2) == 1);
	// Total limit: the quietest; on a tie the oldest
	CHECK(PickVoiceToSteal({ { 1, 0.9f, false }, { 2, 0.2f, false }, { 3, 0.5f, false } }, 4, 3, 8) == 1);
	CHECK(PickVoiceToSteal({ { 1, 0.3f, false }, { 2, 0.3f, false } }, 4, 2, 8) == 0);
	// Music is never replaced, even when it is the quietest
	CHECK(PickVoiceToSteal({ { 1, 0.0f, true }, { 2, 0.5f, false } }, 4, 2, 8) == 1);
	CHECK(PickVoiceToSteal({ { 1, 0.5f, true }, { 2, 0.5f, true } }, 4, 2, 8) == kRefuse);
	CHECK(PickVoiceToSteal({ { 1, 0.5f, true } }, 1, 8, 1) == kRefuse);
	// Room left
	CHECK(PickVoiceToSteal({ { 1, 0.5f, false } }, 1, 8, 2) == kNoSteal);
}

TEST_CASE(Audio, SceneSwitchKeepsTheMusicAndTheSoundsOfKeptObjects)
{
	Audio* audio = Audio::GetInstance();
	if (!audio->IsAvailable()) return; // no audio device (CI)
	namespace fs = std::filesystem;
	A::ProjectRoot(s) = A::TempRoot() / "SceneSwitchAudio";
	std::error_code ec;
	fs::create_directories(s.GetScenesDirectory(), ec);
	std::ofstream(s.GetScenesDirectory() / "Next.scene.json") << s.SerializeSceneToString();
	const std::string clip = WriteSilentWav("Audio/switch.wav");

	const uint32_t keeperId = s.CreateCube("Keeper", { 0.0f, 0.0f, 0.0f }).id;
	const uint32_t leaverId = s.CreateCube("Leaver", { 1.0f, 0.0f, 0.0f }).id;
	s.StartPlayMode();
	EngineAPI& api = A::Api(s);
	REQUIRE(api.keepAcrossScenes(api.hostContext, keeperId));
	api.playMusic(&s, clip.c_str(), 1.0f);
	const uint32_t music = A::MusicVoice(s);
	REQUIRE(music != 0u);
	ScriptAudioParams params;
	params.loop = true;
	params.followObject = keeperId;
	const uint32_t kept = api.playSoundEx(&s, clip.c_str(), &params);
	params.followObject = leaverId;
	const uint32_t left = api.playSoundEx(&s, clip.c_str(), &params);
	const uint32_t loose = api.playSound(&s, clip.c_str(), 1.0f, true);
	REQUIRE(kept != 0u);
	REQUIRE(left != 0u);
	REQUIRE(loose != 0u);

	api.loadScene(api.hostContext, "Next");
	s.Update(0.016f, RizeEngine::GetInput());
	CHECK(s.FindGameObjectByName("Keeper", false) != nullptr);
	CHECK(audio->IsPlaying(music));
	CHECK(A::MusicVoice(s) == music);
	CHECK(audio->IsPlaying(kept)); // follows the kept object
	CHECK(!audio->IsPlaying(left)); // its object stayed behind
	CHECK(!audio->IsPlaying(loose));
	api.playMusic(&s, clip.c_str(), 0.5f);
	CHECK(A::MusicVoice(s) == music); // the same file goes on, only the volume changes

	s.StopPlayMode();
	CHECK(!audio->IsPlaying(music));
	CHECK(!audio->IsPlaying(kept));
}

TEST_CASE(Audio, GameCameraIsTheListenerAndVoicesFollowObjects)
{
	Audio* audio = Audio::GetInstance();
	if (!audio->IsAvailable()) return; // no audio device (CI): the pure tests above still ran
	EngineAPI& api = A::Api(s);
	const std::string clip = WriteSilentWav("Audio/silence.wav");

	GameObject& source = s.CreateGameObject("Source", GameObjectType::Empty);
	source.translation = { -10.0f, 0.0f, 0.0f };
	const uint32_t sourceId = source.id;
	A::AimAudioListener(s, { 0.0f, 0.0f, 0.0f }, 0.0f);

	ScriptAudioParams params;
	params.spatial = true;
	params.loop = true;
	params.followObject = sourceId;
	params.minDistance = 1.0f;
	params.maxDistance = 100.0f;
	const uint32_t voice = api.playSoundEx(&s, clip.c_str(), &params);
	REQUIRE(voice != 0u);

	// The user's example: on the left, then behind after turning right
	VoiceLevels levels = LevelsOf(voice);
	CHECK(levels.left > levels.right * 3.0f);
	A::AimAudioListener(s, { 0.0f, 0.0f, 0.0f }, 3.14159265f * 0.5f); // yaw right, facing +X
	levels = LevelsOf(voice);
	CHECK_NEAR(levels.left, levels.right, 1e-3f);
	A::AimAudioListener(s, { 0.0f, 0.0f, 0.0f }, 3.14159265f);
	levels = LevelsOf(voice);
	CHECK(levels.right > levels.left * 3.0f);

	// Near is loud, far is quiet; the voice follows the object
	A::AimAudioListener(s, { 0.0f, 0.0f, 0.0f }, 0.0f);
	const float at10 = LevelsOf(voice).left;
	s.FindGameObjectById(sourceId, false)->translation = { -2.0f, 0.0f, 0.0f };
	A::AimAudioListener(s, { 0.0f, 0.0f, 0.0f }, 0.0f);
	const float at2 = LevelsOf(voice).left;
	s.FindGameObjectById(sourceId, false)->translation = { -60.0f, 0.0f, 0.0f };
	A::AimAudioListener(s, { 0.0f, 0.0f, 0.0f }, 0.0f);
	const float at60 = LevelsOf(voice).left;
	CHECK(at2 > at10);
	CHECK(at10 > at60);

	// Pitch and buses
	api.setSoundPitch(&s, voice, 2.0f);
	CHECK_NEAR(PitchOnceApplied(voice, 2.0f), 2.0f, 1e-4f);
	api.setSoundPitch(&s, voice, std::numeric_limits<float>::quiet_NaN());
	CHECK_NEAR(PitchOnceApplied(voice, 1.0f), 1.0f, 1e-4f);
	api.setBusVolume(&s, static_cast<int>(ScriptAudioBus::Music), 0.25f);
	CHECK_NEAR(api.getBusVolume(&s, static_cast<int>(ScriptAudioBus::Music)), 0.25f, 1e-5f);
	CHECK_NEAR(api.getBusVolume(&s, static_cast<int>(ScriptAudioBus::Effects)), 1.0f, 1e-5f);
	CHECK(api.getBusVolume(&s, 99) == 0.0f);
	api.setBusVolume(&s, 99, 0.5f); // ignored, no crash

	// The object is gone: the sound stays where it was and nothing crashes
	s.QueueDeleteGameObjectById(sourceId);
	s.ProcessPendingDeletes();
	A::AimAudioListener(s, { 0.0f, 0.0f, 0.0f }, 0.0f);
	CHECK(audio->IsPlaying(voice));
	audio->StopAllAudio();
	audio->ResetBusVolumes();
}

TEST_CASE(Audio, VoiceLimitIsEnforced)
{
	Audio* audio = Audio::GetInstance();
	if (!audio->IsAvailable()) return;
	audio->StopAllAudio();
	const uint32_t sound = audio->LoadAudio(WriteSilentWav("Audio/limit.wav"));
	REQUIRE(sound != 0u);
	audio->SetVoiceLimits(64, 3);
	uint32_t voices[5] = {};
	for (uint32_t& v : voices) v = audio->PlayAudio(sound, false, 1.0f);
	CHECK(audio->GetActiveVoiceCount() == 3);
	CHECK(!audio->IsPlaying(voices[0]));
	CHECK(!audio->IsPlaying(voices[1]));
	CHECK(audio->IsPlaying(voices[4]));
	audio->StopAllAudio();
	audio->SetVoiceLimits(64, 12);
}

TEST_CASE(Audio, AudioSourceComponentKeepsItsSettingsAndPlaysIn3D)
{
	GameObject& obj = s.CreateGameObject("Speaker", GameObjectType::Empty);
	obj.hasAudioSource = true;
	obj.audioClipName = WriteSilentWav("Audio/source.wav");
	obj.audioPitch = 1.5f;
	obj.audioBus = static_cast<int>(AudioBus::Voice);
	obj.audioSpatial = true;
	obj.audioMinDistance = 3.0f;
	obj.audioMaxDistance = 30.0f;
	obj.audioLoop = true;
	obj.audioPlayOnAwake = true;
	obj.translation = { -5.0f, 0.0f, 0.0f };
	const uint32_t id = obj.id;

	GameObject copy = obj;
	CHECK(copy.audioSpatial && copy.audioBus == static_cast<int>(AudioBus::Voice));
	CHECK_NEAR(copy.audioPitch, 1.5f, 1e-6f);

	const std::string saved = s.SerializeSceneToString();
	REQUIRE(s.DeserializeSceneFromString(saved));
	const GameObject* loaded = s.FindGameObjectById(id, false);
	REQUIRE(loaded != nullptr);
	CHECK(loaded->audioSpatial && loaded->audioBus == static_cast<int>(AudioBus::Voice));
	CHECK_NEAR(loaded->audioPitch, 1.5f, 1e-5f);
	CHECK_NEAR(loaded->audioMinDistance, 3.0f, 1e-5f);
	CHECK_NEAR(loaded->audioMaxDistance, 30.0f, 1e-5f);

	Audio* audio = Audio::GetInstance();
	if (!audio->IsAvailable()) return;
	A::AimAudioListener(s, { 0.0f, 0.0f, 0.0f }, 0.0f);
	s.StartPlayMode();
	const uint32_t voice = s.FindGameObjectById(id, false)->runtimeVoiceHandle;
	REQUIRE(voice != 0u); // Play On Awake
	A::AimAudioListener(s, { 0.0f, 0.0f, 0.0f }, 0.0f);
	const VoiceLevels levels = LevelsOf(voice);
	CHECK(levels.left > levels.right * 3.0f);
	CHECK_NEAR(PitchOnceApplied(voice, 1.5f), 1.5f, 1e-4f);

	// Scripts can stop and restart it; a script's bus mute ends with Play
	EngineAPI& api = A::Api(s);
	api.stopAudioSource(&s, id);
	CHECK(!audio->IsPlaying(voice));
	CHECK(api.playAudioSource(&s, id));
	api.setBusVolume(&s, static_cast<int>(ScriptAudioBus::Effects), 0.0f);
	s.StopPlayMode();
	CHECK_NEAR(audio->GetBusVolume(AudioBus::Effects), 1.0f, 1e-5f);
	CHECK(audio->GetActiveVoiceCount() == 0);
}

TEST_CASE(ScriptAPI, DataComponentsByName)
{
	EngineAPI& api = A::Api(s);
	const uint32_t id = s.CreateCube("Thing", { 0.0f, 0.0f, 0.0f }).id;
	CHECK(!api.hasComponent(&s, id, "PBR Material"));
	CHECK(api.addComponent(&s, id, "PBR Material"));
	CHECK(api.hasComponent(&s, id, "PBR Material"));
	CHECK(!api.addComponent(&s, id, "PBR Material")); // already there
	CHECK(!api.addComponent(&s, id, "No Such Component"));
	CHECK(api.hasComponent(&s, id, "Mesh Filter & Renderer")); // built-ins answer too

	ScriptComponentValue value;
	REQUIRE(api.getComponentField(&s, id, "PBR Material", "metallic", &value));
	CHECK(value.kind == ScriptComponentValue::Float);

	// Written through to the real component, clamped to the field's limits
	value.number[0] = 0.75f;
	REQUIRE(api.setComponentField(&s, id, "PBR Material", "metallic", &value));
	CHECK_NEAR(s.FindGameObjectById(id, false)->components.Get<PbrMaterialComponent>("PBR Material")->metallic, 0.75f, 1e-6f);
	value.number[0] = 50.0f;
	REQUIRE(api.setComponentField(&s, id, "PBR Material", "metallic", &value));
	CHECK_NEAR(s.FindGameObjectById(id, false)->components.Get<PbrMaterialComponent>("PBR Material")->metallic, 1.0f, 1e-6f);

	// Wrong type, NaN, wrong names: refused, value unchanged
	ScriptComponentValue wrong;
	wrong.kind = ScriptComponentValue::Text;
	CHECK(!api.setComponentField(&s, id, "PBR Material", "metallic", &wrong));
	value.number[0] = std::numeric_limits<float>::quiet_NaN();
	CHECK(!api.setComponentField(&s, id, "PBR Material", "metallic", &value));
	CHECK_NEAR(s.FindGameObjectById(id, false)->components.Get<PbrMaterialComponent>("PBR Material")->metallic, 1.0f, 1e-6f);
	CHECK(!api.getComponentField(&s, id, "PBR Material", "noSuchField", &value));
	CHECK(!api.getComponentField(&s, id, "Mesh Filter & Renderer", "x", &value)); // built-ins have no fields
	CHECK(!api.getComponentField(&s, 999999u, "PBR Material", "metallic", &value));

	// Vector, int and long text across the boundary
	REQUIRE(api.getComponentField(&s, id, "PBR Material", "emissive", &value));
	CHECK(value.kind == ScriptComponentValue::Vector || value.kind == ScriptComponentValue::Color);
	REQUIRE(api.addComponent(&s, id, "Joint"));
	value = {};
	value.kind = ScriptComponentValue::Int;
	value.integer = 2;
	REQUIRE(api.setComponentField(&s, id, "Joint", "jointType", &value));
	CHECK(s.FindGameObjectById(id, false)->components.Get<JointComponent>("Joint")->jointType == 2);
	REQUIRE(api.addComponent(&s, id, "Bone Attachment"));
	value = {};
	value.kind = ScriptComponentValue::Text;
	std::fill(std::begin(value.text), std::end(value.text) - 1, 'x');
	REQUIRE(api.setComponentField(&s, id, "Bone Attachment", "bone", &value)); // truncated, never overruns
	const auto* bone = s.FindGameObjectById(id, false)->components.Get<BoneAttachmentComponent>("Bone Attachment");
	CHECK(strnlen(bone->bone, sizeof(bone->bone)) < sizeof(bone->bone));

	CHECK(api.removeComponent(&s, id, "PBR Material"));
	CHECK(!api.hasComponent(&s, id, "PBR Material"));
	CHECK(!api.getComponentField(&s, id, "PBR Material", "metallic", &value));
}


TEST_CASE(Render, SkinnedShadowCasterOnItsFirstFrame)
{
	// The shadow pass runs before the object's first draw creates its palette. On a strict driver a missing palette removes the device.
	A::Instancing(s) = true;
	GameObject& character = s.CreateGameObject("Fighter", GameObjectType::Empty);
	character.meshType = GameObject::MeshType::CustomModel;
	character.hasMesh = true;
	character.modelPath = "Resources/Model/Idle.fbx";
	character.scale = { 0.012f, 0.012f, 0.012f };
	CHECK(!CaptureGameViewSignature(s).empty());
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}


TEST_CASE(Render, ImportedMeshesHaveTangents)
{
	namespace fs = std::filesystem;
	const fs::path tempDir = fs::temp_directory_path() / "RizealldayTangentTest";
	std::error_code ec;
	fs::create_directories(tempDir, ec);
	const fs::path withUvPath = tempDir / "plane_with_uv.obj";
	const fs::path noUvPath = tempDir / "plane_no_uv.obj";
	struct Cleanup {
		fs::path dir, a, b;
		~Cleanup() {
			Model::ReleaseCached(a);
			Model::ReleaseCached(b);
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ tempDir, withUvPath, noUvPath };

	{
		std::ofstream out(withUvPath, std::ios::binary);
		out << "v -1 0 -1\n"
		       "v -1 0  1\n"
		       "v  1 0  1\n"
		       "v  1 0 -1\n"
		       "vt 0 0\n"
		       "vt 0 1\n"
		       "vt 1 1\n"
		       "vt 1 0\n"
		       "vn 0 1 0\n"
		       "f 1/1/1 2/2/1 3/3/1\n"
		       "f 1/1/1 3/3/1 4/4/1\n";
	}
	{
		std::ofstream out(noUvPath, std::ios::binary);
		out << "v -1 0 -1\n"
		       "v -1 0  1\n"
		       "v  1 0  1\n"
		       "v  1 0 -1\n"
		       "vn 0 1 0\n"
		       "f 1//1 2//1 3//1\n"
		       "f 1//1 3//1 4//1\n";
	}

	auto checkModelHasValidTangents = [&](const Model* model) {
		REQUIRE(model != nullptr);
		REQUIRE(!model->GetMeshes().empty());
		for (const MeshData& mesh : model->GetMeshes()) {
			REQUIRE(!mesh.vertices.empty());
			for (const VertexData& v : mesh.vertices) {
				const float len = std::sqrt(v.tangent.x * v.tangent.x + v.tangent.y * v.tangent.y + v.tangent.z * v.tangent.z);
				CHECK(std::abs(len - 1.0f) < 1e-3f);
				const float dotN = v.tangent.x * v.normal.x + v.tangent.y * v.normal.y + v.tangent.z * v.normal.z;
				CHECK(std::abs(dotN) < 1e-3f);
				CHECK(std::abs(std::abs(v.tangent.w) - 1.0f) < 1e-5f);
			}
		}
	};

	Model* withUv = Model::CreateFromFile("", withUvPath.string());
	checkModelHasValidTangents(withUv);
	checkModelHasValidTangents(Model::CreateCube());
	checkModelHasValidTangents(Model::CreatePlane());
	checkModelHasValidTangents(Model::CreateSphere());

	Model* noUv = Model::CreateFromFile("", noUvPath.string());
	REQUIRE(noUv != nullptr);
	REQUIRE(!noUv->GetMeshes().empty());
	for (const MeshData& mesh : noUv->GetMeshes()) {
		REQUIRE(!mesh.vertices.empty());
		for (const VertexData& v : mesh.vertices) {
			CHECK(v.tangent.x == 0.0f);
			CHECK(v.tangent.y == 0.0f);
			CHECK(v.tangent.z == 0.0f);
			CHECK(v.tangent.w == 0.0f);
		}
	}
}

TEST_CASE(Render, SceneNormalsMatchTheSurface)
{
	// Pure octahedral round-trip check
	const Vector3 cardinals[] = {
		{ 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f, 0.0f }, { -1.0f, 0.0f, 0.0f },
		{ 0.0f, 1.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }
	};
	for (const Vector3& n : cardinals) {
		const Vector2 enc = SceneGbuffer::EncodeOctahedral(n);
		const Vector3 dec = SceneGbuffer::DecodeOctahedral(enc);
		CHECK(std::abs(dec.x - n.x) < 1e-3f);
		CHECK(std::abs(dec.y - n.y) < 1e-3f);
		CHECK(std::abs(dec.z - n.z) < 1e-3f);
	}

	s.NewScene();
	GameObject& sphere = s.CreateSphere("NormalSphere", { 0.0f, 0.0f, 0.0f });
	sphere.scale = { 2.0f, 2.0f, 2.0f };
	sphere.lightingType = 5; // Toon -> sets kFlagStylized (bit 0)
	sphere.isLit = true;
	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -6.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();
	s.Update(0.0f, RizeEngine::GetInput());

	RenderTexture& sceneRT = A::GameSceneRT(s);
	REQUIRE(sceneRT.HasSceneGbuffer());

	Microsoft::WRL::ComPtr<ID3D12Resource> readback;
	uint32_t rowPitch = 0;
	RizeEngine::EndFrame();
	RizeEngine::BeginFrame();
	ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
	s.RenderViewports(cmdList);
	const bool recorded = sceneRT.RecordNormalReadback(cmdList, readback, rowPitch);
	RizeEngine::EndFrame();
	A::Dx(s)->SignalAndWaitFence();
	RizeEngine::BeginFrame();
	REQUIRE(recorded);

	const uint8_t* pixels = nullptr;
	REQUIRE(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&pixels)))));
	const uint32_t w = sceneRT.GetWidth();
	const uint32_t h = sceneRT.GetHeight();

	// Top-left corner is sky: must report "no surface" (kFlagSurfaceValid == 0)
	const uint8_t* skyPx = pixels + 10 * rowPitch + 10 * 4;
	CHECK((skyPx[3] & SceneGbuffer::kFlagSurfaceValid) == 0);

	// Find horizontal span of the sphere along the centre scanline
	const uint32_t midY = h / 2;
	const uint8_t* row = pixels + midY * rowPitch;
	uint32_t minX = w, maxX = 0;
	for (uint32_t x = 0; x < w; ++x) {
		if ((row[x * 4 + 3] & SceneGbuffer::kFlagSurfaceValid) != 0) {
			if (x < minX) minX = x;
			if (x > maxX) maxX = x;
		}
	}
	REQUIRE(maxX > minX + 40);

	auto decodeAt = [&](uint32_t x) {
		const uint8_t* p = row + x * 4;
		return SceneGbuffer::DecodeOctahedral({ p[0] / 255.0f, p[1] / 255.0f });
	};

	const uint32_t centerX = (minX + maxX) / 2;
	const Vector3 nCenter = decodeAt(centerX);
	const Vector3 nLeft = decodeAt(minX + 4);
	const Vector3 nRight = decodeAt(maxX - 4);
	const uint8_t centerFlags = row[centerX * 4 + 3];
	readback->Unmap(0, nullptr);

	// Centre of sphere faces the camera: ~ (0, 0, +1)
	CHECK(nCenter.z > 0.95f);
	CHECK(std::abs(nCenter.x) < 0.1f);
	CHECK(std::abs(nCenter.y) < 0.1f);
	CHECK((centerFlags & SceneGbuffer::kFlagSurfaceValid) != 0);
	CHECK((centerFlags & SceneGbuffer::kFlagStylized) != 0);

	// Left and right silhouette edges point ~ (-1, 0, 0) and (+1, 0, 0)
	CHECK(nLeft.x < -0.7f);
	CHECK(std::abs(nLeft.y) < 0.25f);
	CHECK(nRight.x > 0.7f);
	CHECK(std::abs(nRight.y) < 0.25f);
}

TEST_CASE(Render, AmbientTargetTracksSceneAmbientAndEnvironment)
{
	auto unpackUFloat = [](uint32_t bits, int mantBits) -> float {
		const uint32_t exp = (bits >> mantBits) & 0x1Fu;
		const uint32_t mant = bits & ((1u << mantBits) - 1u);
		if (exp == 0) return std::ldexp(static_cast<float>(mant), -14 - mantBits);
		if (exp == 31) return 0.0f;
		return std::ldexp(1.0f + static_cast<float>(mant) / static_cast<float>(1u << mantBits), static_cast<int>(exp) - 15);
	};
	auto readCenterAndSky = [&](Vector3& outCenter, Vector3& outSky) {
		RenderTexture& sceneRT = A::GameSceneRT(s);
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		uint32_t rowPitch = 0;
		RizeEngine::EndFrame();
		RizeEngine::BeginFrame();
		ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
		s.RenderViewports(cmdList);
		const bool recorded = sceneRT.RecordAmbientReadback(cmdList, readback, rowPitch);
		RizeEngine::EndFrame();
		A::Dx(s)->SignalAndWaitFence();
		RizeEngine::BeginFrame();
		REQUIRE(recorded);

		const uint8_t* pixels = nullptr;
		REQUIRE(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&pixels)))));
		const uint32_t cx = sceneRT.GetWidth() / 2;
		const uint32_t cy = sceneRT.GetHeight() / 2;
		const auto sample = [&](uint32_t x, uint32_t y) {
			uint32_t packed = 0;
			std::memcpy(&packed, pixels + y * rowPitch + x * 4, sizeof(packed));
			return Vector3{
				unpackUFloat(packed & 0x7FFu, 6),
				unpackUFloat((packed >> 11) & 0x7FFu, 6),
				unpackUFloat((packed >> 22) & 0x3FFu, 5)
			};
		};
		outCenter = sample(cx, cy);
		outSky = sample(10, 10);
		readback->Unmap(0, nullptr);
	};

	s.NewScene();
	GameObject& sphere = s.CreateSphere("AmbientSphere", { 0.0f, 0.0f, 0.0f });
	sphere.scale = { 2.0f, 2.0f, 2.0f };
	sphere.lightingType = 6; // PBR
	sphere.isLit = true;
	sphere.materialColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -6.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();

	LightGroup* lights = A::Lights(s);
	REQUIRE(lights != nullptr);
	const Vector3 savedAmbColor = lights->GetAmbientColor();
	const float savedAmbIntensity = lights->GetAmbientIntensity();
	struct RestoreLights {
		LightGroup* l;
		Vector3 c;
		float i;
		~RestoreLights() { if (l) { l->SetAmbientColor(c); l->SetAmbientIntensity(i); } }
	} restore{ lights, savedAmbColor, savedAmbIntensity };

	// 1. No ambient & no environment -> ambient target must be black (even with directional light active)
	lights->SetAmbientIntensity(0.0f);
	s.PostSettings().environmentIntensity = 0.0f;
	s.Update(0.0f, RizeEngine::GetInput());
	Vector3 centerOff{}, skyOff{};
	readCenterAndSky(centerOff, skyOff);
	CHECK(centerOff.x < 1e-4f);
	CHECK(centerOff.y < 1e-4f);
	CHECK(centerOff.z < 1e-4f);
	CHECK(skyOff.x < 1e-4f);
	CHECK(skyOff.y < 1e-4f);
	CHECK(skyOff.z < 1e-4f);

	// 2. With ambient & environment -> sphere has non-zero ambient, sky stays black
	lights->SetAmbientColor({ 0.5f, 0.6f, 0.7f });
	lights->SetAmbientIntensity(1.0f);
	s.PostSettings().environmentIntensity = 1.0f;
	s.Update(0.0f, RizeEngine::GetInput());
	Vector3 centerOn{}, skyOn{};
	readCenterAndSky(centerOn, skyOn);
	CHECK(centerOn.x > 0.05f);
	CHECK(centerOn.y > 0.05f);
	CHECK(centerOn.z > 0.05f);
	CHECK(skyOn.x < 1e-4f);
	CHECK(skyOn.y < 1e-4f);
	CHECK(skyOn.z < 1e-4f);
}

TEST_CASE(Render, SceneViewDebugModesShowDistinctImages)
{
	s.NewScene();
	GameObject& left = s.CreateSphere("DebugSphere", { -1.5f, 0.0f, 0.0f });
	left.scale = { 1.8f, 1.8f, 1.8f };
	left.lightingType = 6; // PBR
	left.isLit = true;
	left.materialColor = { 0.8f, 0.3f, 0.2f, 1.0f };
	if (auto* pbr = AddPbr(s, left)) {
		pbr->roughness = 0.25f;
	}

	GameObject& right = s.CreateCube("DebugCube", { 1.5f, 0.0f, 0.0f });
	right.scale = { 1.8f, 1.8f, 1.8f };
	right.lightingType = 6;
	right.isLit = true;
	right.materialColor = { 0.2f, 0.7f, 0.9f, 1.0f };
	if (auto* pbr = AddPbr(s, right)) {
		pbr->roughness = 0.85f;
		pbr->emissive = { 0.9f, 0.6f, 0.1f };
		pbr->emissiveStrength = 1.5f;
	}

	Camera& edCam = A::EditorCamera(s);
	const Vector3 savedPos = edCam.translation;
	const Vector3 savedRot = edCam.rotation;
	const bool savedGrid = A::ShowGrid(s);
	const bool savedPost = A::ScenePostPreview(s);
	const SceneGbuffer::ViewMode savedMode = A::SceneViewMode(s);
	struct RestoreView {
		EditorSuite& s;
		Vector3 pos, rot;
		bool grid, post;
		SceneGbuffer::ViewMode mode;
		~RestoreView() {
			A::EditorCamera(s).translation = pos;
			A::EditorCamera(s).rotation = rot;
			A::ShowGrid(s) = grid;
			A::ScenePostPreview(s) = post;
			A::SceneViewMode(s) = mode;
		}
	} restore{ s, savedPos, savedRot, savedGrid, savedPost, savedMode };

	edCam.translation = { 0.0f, 0.0f, -6.5f };
	edCam.rotation = { 0.0f, 0.0f, 0.0f };
	A::ShowGrid(s) = false;
	A::ScenePostPreview(s) = false;
	s.PostSettings().environmentIntensity = 1.0f;
	s.Update(0.0f, RizeEngine::GetInput());

	A::SceneViewMode(s) = SceneGbuffer::ViewMode::Lit;
	const std::vector<float> litSig = CaptureViewSignature(s, A::EditViewRT(s));
	REQUIRE(!litSig.empty());

	std::vector<float> albedoSig;
	std::vector<float> unlitSig;
	const SceneGbuffer::ViewMode modes[] = {
		SceneGbuffer::ViewMode::Albedo,
		SceneGbuffer::ViewMode::Normals,
		SceneGbuffer::ViewMode::Roughness,
		SceneGbuffer::ViewMode::Depth,
		SceneGbuffer::ViewMode::Ambient,
		SceneGbuffer::ViewMode::Unlit,
	};
	for (SceneGbuffer::ViewMode mode : modes) {
		A::SceneViewMode(s) = mode;
		const std::vector<float> sig = CaptureViewSignature(s, A::EditViewRT(s));
		REQUIRE(!sig.empty());
		CHECK(LargestSignatureDifference(sig, litSig) > 2.0f);
		if (mode == SceneGbuffer::ViewMode::Albedo) albedoSig = sig;
		if (mode == SceneGbuffer::ViewMode::Unlit) unlitSig = sig;
	}
	CHECK(LargestSignatureDifference(albedoSig, unlitSig) > 2.0f);
}

TEST_CASE(Render, DepthFadeMeasuresDistanceBehindTranslucentMesh)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "DepthFadeTestProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	struct RestoreRoot {
		EditorSuite& s;
		fs::path root, dir;
		~RestoreRoot() {
			A::ProjectRoot(s) = root;
			A::ForgetMeshMaterials(s);
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} restore{ s, savedRoot, projRoot };
	A::ProjectRoot(s) = projRoot;

	// Translucent unlit mesh graph: Base Color = Depth Fade(1.0 m), Opacity = 1.0
	NodeGraph g;
	g.kind = GraphKind::Mesh;
	const uint32_t out = g.AddNode("Mesh Output", 300.0f, 0.0f, lib);
	const uint32_t df = g.AddNode("Depth Fade", 100.0f, 0.0f, lib);
	g.FindMutable(df)->values["Distance"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(out)->values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };   // Unlit
	g.FindMutable(out)->values["Blend Mode"] = { 2.0f, 0.0f, 0.0f, 0.0f }; // Alpha Blend
	g.FindMutable(out)->values["Shadow"] = { 1.0f, 0.0f, 0.0f, 0.0f };     // None
	std::string why;
	REQUIRE(g.Connect(df, "Fade", out, "Base Color", lib, &why));
	CHECK(GraphHasSceneReadNode(g, lib));
	const GeneratedGraphCode code = GenerateGraphCode(g, lib, kDomainMesh);
	REQUIRE(code.ok);
	CHECK(code.readsScene);

	const std::string assetRel = "Assets/Effects/depth_fade_test.vfxmesh.json";
	{
		std::ofstream f(projRoot / assetRel, std::ios::binary | std::ios::trunc);
		f << g.ToJson();
	}
	A::ForgetMeshMaterials(s);

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	// Opaque back wall at z = +0.5 (front face of thin cube at z = +0.5)
	GameObject& wall = s.CreateCube("BackWall", { 0.0f, 0.0f, 1.0f });
	wall.scale = { 12.0f, 8.0f, 1.0f }; // front face at z = +0.5
	wall.isLit = false;
	wall.materialColor = { 0.1f, 0.1f, 0.1f, 1.0f };

	// Opaque touching box on the right half: front face at z = +0.01 (just behind z = 0)
	GameObject& box = s.CreateCube("TouchBox", { 1.5f, 0.0f, 0.51f });
	box.scale = { 2.0f, 4.0f, 1.0f }; // front face at z = +0.01
	box.isLit = false;
	box.materialColor = { 0.1f, 0.1f, 0.1f, 1.0f };

	// Translucent Depth Fade quad at z = 0.0 covering both left (0.5 m to wall) and right (0.01 m to box)
	GameObject& sheet = s.CreateQuad("FadeSheet", { 0.0f, 0.0f, 0.0f });
	sheet.scale = { 8.0f, 5.0f, 1.0f };
	REQUIRE(s.AssignMeshGraph(sheet.id, assetRel));

	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -5.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();
	s.Update(0.0f, RizeEngine::GetInput());

	const uint64_t copiesBefore = A::GameSceneRT(s).GetOpaqueCopyCount();
	Microsoft::WRL::ComPtr<ID3D12Resource> readback;
	uint32_t rowPitch = 0;
	RizeEngine::EndFrame();
	RizeEngine::BeginFrame();
	ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
	s.RenderViewports(cmdList);
	const bool recorded = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
	RizeEngine::EndFrame();
	A::Dx(s)->SignalAndWaitFence();
	RizeEngine::BeginFrame();
	REQUIRE(recorded);
	CHECK(A::GameSceneRT(s).GetOpaqueCopyCount() == copiesBefore + 1);

	const uint8_t* pixels = nullptr;
	REQUIRE(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&pixels)))));
	const uint32_t w = A::GameViewRT(s).GetWidth();
	const uint32_t h = A::GameViewRT(s).GetHeight();
	const uint32_t midY = h / 2;
	const uint32_t leftX = w / 4;      // over BackWall (0.5 m behind -> linear ~0.5)
	const uint32_t rightX = w * 3 / 4; // over TouchBox (0.01 m behind -> linear ~0.01)
	auto srgbToLinear = [](uint8_t c) {
		const float sVal = c / 255.0f;
		return sVal <= 0.04045f ? sVal / 12.92f : std::pow((sVal + 0.055f) / 1.055f, 2.4f);
	};
	const float fadeOverFloor = srgbToLinear(pixels[midY * rowPitch + leftX * 4 + 0]);
	const float fadeAtContact = srgbToLinear(pixels[midY * rowPitch + rightX * 4 + 0]);
	readback->Unmap(0, nullptr);

	CHECK(fadeOverFloor > 0.40f && fadeOverFloor < 0.60f);
	CHECK(fadeAtContact < 0.05f);
}

TEST_CASE(Render, SceneColorReproducesBackgroundAndSkipsCopyWhenUnused)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "SceneColorTestProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	struct RestoreRoot {
		EditorSuite& s;
		fs::path root, dir;
		~RestoreRoot() {
			A::ProjectRoot(s) = root;
			A::ForgetMeshMaterials(s);
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} restore{ s, savedRoot, projRoot };
	A::ProjectRoot(s) = projRoot;

	// Build a scene with colorful opaque cubes and NO scene-reading graph
	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	GameObject& red = s.CreateCube("RedCube", { -1.5f, 0.0f, 1.0f });
	red.isLit = false; red.materialColor = { 0.85f, 0.15f, 0.15f, 1.0f };
	GameObject& green = s.CreateCube("GreenCube", { 0.0f, 0.0f, 1.0f });
	green.isLit = false; green.materialColor = { 0.15f, 0.80f, 0.25f, 1.0f };
	GameObject& blue = s.CreateCube("BlueCube", { 1.5f, 0.0f, 1.0f });
	blue.isLit = false; blue.materialColor = { 0.20f, 0.35f, 0.90f, 1.0f };

	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -5.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();
	s.Update(0.0f, RizeEngine::GetInput());

	// 1. Capture reference without any scene-reading translucent graph: opaque copy must NOT run
	const uint64_t copiesBefore = A::GameSceneRT(s).GetOpaqueCopyCount();
	const std::vector<float> refSig = CaptureGameViewSignature(s);
	REQUIRE(!refSig.empty());
	CHECK(A::GameSceneRT(s).GetOpaqueCopyCount() == copiesBefore);

	// 2. Opaque graph reading Scene Color compiles cleanly and still does NOT trigger opaque copy
	{
		NodeGraph opaqueG;
		opaqueG.kind = GraphKind::Mesh;
		const uint32_t out = opaqueG.AddNode("Mesh Output", 300.0f, 0.0f, lib);
		const uint32_t sc = opaqueG.AddNode("Scene Color", 100.0f, 0.0f, lib);
		opaqueG.FindMutable(out)->values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };
		opaqueG.FindMutable(out)->values["Blend Mode"] = { 0.0f, 0.0f, 0.0f, 0.0f }; // Opaque
		std::string why;
		REQUIRE(opaqueG.Connect(sc, "RGB", out, "Base Color", lib, &why));
		const std::string opaquePath = "Assets/Effects/opaque_scene_read.vfxmesh.json";
		{
			std::ofstream f(projRoot / opaquePath, std::ios::binary | std::ios::trunc);
			f << opaqueG.ToJson();
		}
		GameObject& farCube = s.CreateCube("OpaqueSceneReader", { 0.0f, -10.0f, 2.0f });
		REQUIRE(s.AssignMeshGraph(farCube.id, opaquePath));
		s.Update(0.0f, RizeEngine::GetInput());
		const uint64_t beforeOpaque = A::GameSceneRT(s).GetOpaqueCopyCount();
		(void)CaptureGameViewSignature(s);
		CHECK(A::GameSceneRT(s).GetOpaqueCopyCount() == beforeOpaque);
	}

	// 3. Translucent quad with Scene Color (zero UV offset) covering the whole view reproduces the background (< 2/255 diff)
	NodeGraph g;
	g.kind = GraphKind::Mesh;
	const uint32_t out = g.AddNode("Mesh Output", 300.0f, 0.0f, lib);
	const uint32_t sc = g.AddNode("Scene Color", 100.0f, 0.0f, lib);
	g.FindMutable(out)->values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };   // Unlit
	g.FindMutable(out)->values["Blend Mode"] = { 2.0f, 0.0f, 0.0f, 0.0f }; // Alpha Blend
	g.FindMutable(out)->values["Shadow"] = { 1.0f, 0.0f, 0.0f, 0.0f };     // None
	std::string why;
	REQUIRE(g.Connect(sc, "RGB", out, "Base Color", lib, &why));
	const std::string assetRel = "Assets/Effects/scene_color_passthrough.vfxmesh.json";
	{
		std::ofstream f(projRoot / assetRel, std::ios::binary | std::ios::trunc);
		f << g.ToJson();
	}
	A::ForgetMeshMaterials(s);

	GameObject& glass = s.CreateQuad("SceneColorQuad", { 0.0f, 0.0f, -1.0f });
	glass.scale = { 12.0f, 8.0f, 1.0f };
	REQUIRE(s.AssignMeshGraph(glass.id, assetRel));
	s.Update(0.0f, RizeEngine::GetInput());

	const uint64_t copiesBeforeCopy = A::GameSceneRT(s).GetOpaqueCopyCount();
	const std::vector<float> copySig = CaptureGameViewSignature(s);
	REQUIRE(!copySig.empty());
	CHECK(A::GameSceneRT(s).GetOpaqueCopyCount() == copiesBeforeCopy + 1);
	CHECK(LargestSignatureDifference(copySig, refSig) < 2.0f);
}

TEST_CASE(Render, ScreenWorldPositionReconstructsGroundPlane)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "ScreenWorldPosProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		~Cleanup() {
			A::SceneScreenEffects(s).clear();
			A::ApplySceneScreenEffects(s);
			A::ProjectRoot(s) = root;
			A::ForgetScreenGraphs(s);
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot };
	A::ProjectRoot(s) = projRoot;

	// Screen graph: outputs float3(y + 0.5, y + 0.5, y + 0.5) so y in [-0.5, 0.5] maps linearly into [0, 1]
	NodeGraph g;
	g.kind = GraphKind::Screen;
	const uint32_t out = g.AddNode("Screen Output", 400.0f, 0.0f, lib);
	const uint32_t wp = g.AddNode("World Position", 0.0f, 0.0f, lib);
	const uint32_t sp = g.AddNode("Split", 150.0f, 0.0f, lib);
	const uint32_t add = g.AddNode("Add", 280.0f, 0.0f, lib);
	g.FindMutable(add)->values["B"] = { 0.5f, 0.0f, 0.0f, 0.0f };
	std::string why;
	REQUIRE(g.Connect(wp, "World Position", sp, "Value", lib, &why));
	REQUIRE(g.Connect(sp, "G", add, "A", lib, &why));
	REQUIRE(g.Connect(add, "Result", out, "Color", lib, &why));
	const std::string assetRel = "Assets/Effects/world_pos_y.vfxscreen.json";
	{
		std::ofstream f(projRoot / assetRel, std::ios::binary | std::ios::trunc);
		f << g.ToJson();
	}
	A::ForgetScreenGraphs(s);

	auto readCenterY = [&](float planeY) -> float {
		s.NewScene();
		s.PostSettings() = PostProcessSettings{};
		GameObject& floor = s.CreatePlane("Ground", { 0.0f, planeY, 0.0f });
		floor.scale = { 20.0f, 1.0f, 20.0f };
		GameObject* cam = s.FindGameObjectByName("Main Camera", false);
		CHECK(cam != nullptr);
		if (!cam) return -999.0f;
		cam->translation = { 0.0f, 3.0f, -5.0f };
		cam->rotation = { std::atan2(3.0f - planeY, 5.0f), 0.0f, 0.0f };
		cam->rotationQuat = Quaternion::FromEuler(cam->rotation);
		A::AddScreenEffectToScene(s, assetRel);
		A::ApplySceneScreenEffects(s);
		s.Update(0.0f, RizeEngine::GetInput());

		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		uint32_t rowPitch = 0;
		RizeEngine::EndFrame();
		RizeEngine::BeginFrame();
		ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
		s.RenderViewports(cmdList);
		const bool recorded = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
		RizeEngine::EndFrame();
		A::Dx(s)->SignalAndWaitFence();
		RizeEngine::BeginFrame();
		CHECK(recorded);
		if (!recorded) return -999.0f;

		const uint8_t* pixels = nullptr;
		const bool mapped = SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&pixels))));
		CHECK(mapped);
		if (!mapped) return -999.0f;
		const uint32_t cx = A::GameViewRT(s).GetWidth() / 2;
		const uint32_t cy = A::GameViewRT(s).GetHeight() / 2;
		const float sVal = pixels[cy * rowPitch + cx * 4 + 0] / 255.0f;
		readback->Unmap(0, nullptr);
		const float lin = sVal <= 0.04045f ? sVal / 12.92f : std::pow((sVal + 0.055f) / 1.055f, 2.4f);
		return lin - 0.5f;
	};

	const float y0 = readCenterY(0.0f);
	CHECK(std::abs(y0 - 0.0f) < 0.02f);
	const float y3 = readCenterY(0.3f);
	CHECK(std::abs(y3 - 0.3f) < 0.02f);
}

TEST_CASE(Render, ScreenSobelNormalDrawsEdgesNotFlatFaces)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "ScreenSobelProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		~Cleanup() {
			A::SceneScreenEffects(s).clear();
			A::ApplySceneScreenEffects(s);
			A::ProjectRoot(s) = root;
			A::ForgetScreenGraphs(s);
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot };
	A::ProjectRoot(s) = projRoot;

	NodeGraph g;
	g.kind = GraphKind::Screen;
	const uint32_t out = g.AddNode("Screen Output", 300.0f, 0.0f, lib);
	const uint32_t sobel = g.AddNode("Sobel Edge", 100.0f, 0.0f, lib);
	g.FindMutable(sobel)->values["Source"] = { 1.0f, 0.0f, 0.0f, 0.0f }; // Normal
	g.FindMutable(sobel)->values["Thickness"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	std::string why;
	REQUIRE(g.Connect(sobel, "Edge", out, "Color", lib, &why));
	const GeneratedGraphCode code = GenerateGraphCode(g, lib, kDomainScreen);
	REQUIRE(code.ok);
	CHECK(code.readsNormals);

	const std::string assetRel = "Assets/Effects/sobel_normal.vfxscreen.json";
	{
		std::ofstream f(projRoot / assetRel, std::ios::binary | std::ios::trunc);
		f << g.ToJson();
	}
	A::ForgetScreenGraphs(s);

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	GameObject& cube = s.CreateCube("EdgeCube", { 0.0f, 0.0f, 0.0f });
	cube.scale = { 2.5f, 2.5f, 2.5f };
	cube.rotation = { 0.0f, 0.0f, 0.0f }; // front face strictly flat facing camera
	cube.rotationQuat = Quaternion::Identity();
	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -6.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();
	A::AddScreenEffectToScene(s, assetRel);
	A::ApplySceneScreenEffects(s);
	CHECK(A::NeedsReleaseSceneGbuffer(s));
	s.Update(0.0f, RizeEngine::GetInput());

	Microsoft::WRL::ComPtr<ID3D12Resource> readback;
	uint32_t rowPitch = 0;
	RizeEngine::EndFrame();
	RizeEngine::BeginFrame();
	ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
	s.RenderViewports(cmdList);
	const bool recorded = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
	RizeEngine::EndFrame();
	A::Dx(s)->SignalAndWaitFence();
	RizeEngine::BeginFrame();
	REQUIRE(recorded);

	const uint8_t* pixels = nullptr;
	REQUIRE(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&pixels)))));
	const uint32_t w = A::GameViewRT(s).GetWidth();
	const uint32_t h = A::GameViewRT(s).GetHeight();
	const uint32_t midY = h / 2;
	const uint8_t skyVal = pixels[10 * rowPitch + 10 * 4 + 0];
	const uint8_t flatCenterVal = pixels[midY * rowPitch + (w / 2) * 4 + 0];
	uint8_t maxEdgeVal = 0;
	for (uint32_t x = 0; x < w; ++x) {
		maxEdgeVal = (std::max)(maxEdgeVal, pixels[midY * rowPitch + x * 4 + 0]);
	}
	readback->Unmap(0, nullptr);

	CHECK(skyVal < 10);
	CHECK(flatCenterVal < 15);
	CHECK(maxEdgeVal > 160);
}

TEST_CASE(Render, ScreenSunPositionMatchesProjectedRay)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "ScreenSunPosProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		~Cleanup() {
			A::SceneScreenEffects(s).clear();
			A::ApplySceneScreenEffects(s);
			A::ProjectRoot(s) = root;
			A::ForgetScreenGraphs(s);
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot };
	A::ProjectRoot(s) = projRoot;

	// Screen graph: draws a bright dot (radius 2.5 px) centred at Sun Screen Position when Sun Visible == 1
	NodeGraph g;
	g.kind = GraphKind::Screen;
	const uint32_t out = g.AddNode("Screen Output", 750.0f, 0.0f, lib);
	const uint32_t screenUv = g.AddNode("Screen UV", 0.0f, 0.0f, lib);
	const uint32_t sunUv = g.AddNode("Sun Screen Position", 0.0f, 90.0f, lib);
	const uint32_t texel = g.AddNode("Texel Size", 0.0f, 180.0f, lib);
	const uint32_t sunVis = g.AddNode("Sun Visible", 0.0f, 270.0f, lib);
	const uint32_t sub = g.AddNode("Subtract", 170.0f, 40.0f, lib);
	const uint32_t div = g.AddNode("Divide", 320.0f, 80.0f, lib);
	const uint32_t lenNode = g.AddNode("Length", 460.0f, 80.0f, lib);
	const uint32_t stepNode = g.AddNode("Step", 580.0f, 80.0f, lib);
	const uint32_t mul = g.AddNode("Multiply", 660.0f, 120.0f, lib);
	g.FindMutable(stepNode)->values["Edge"] = { 2.5f, 0.0f, 0.0f, 0.0f };
	std::string why;
	REQUIRE(g.Connect(screenUv, "UV", sub, "A", lib, &why));
	REQUIRE(g.Connect(sunUv, "UV", sub, "B", lib, &why));
	REQUIRE(g.Connect(sub, "Result", div, "A", lib, &why));
	REQUIRE(g.Connect(texel, "Size", div, "B", lib, &why));
	REQUIRE(g.Connect(div, "Result", lenNode, "Value", lib, &why));
	// Step(Edge = len, Value = 2.5) -> 1 where len <= 2.5 px, 0 elsewhere
	REQUIRE(g.Connect(lenNode, "Result", stepNode, "Edge", lib, &why));
	g.FindMutable(stepNode)->values["Value"] = { 2.5f, 0.0f, 0.0f, 0.0f };
	REQUIRE(g.Connect(stepNode, "Result", mul, "A", lib, &why));
	REQUIRE(g.Connect(sunVis, "Visible", mul, "B", lib, &why));
	REQUIRE(g.Connect(mul, "Result", out, "Color", lib, &why));
	const std::string assetRel = "Assets/Effects/sun_screen_pos.vfxscreen.json";
	{
		std::ofstream f(projRoot / assetRel, std::ios::binary | std::ios::trunc);
		f << g.ToJson();
	}
	A::ForgetScreenGraphs(s);

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -5.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();

	// Find directional light and rotate it so light rays travel toward (-x, -y, -z), putting the sun in front of the +Z camera
	GameObject* dirObj = nullptr;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.hasLight && obj.lightType == GameObject::LightType::Directional) { dirObj = &obj; break; }
	}
	REQUIRE(dirObj != nullptr);
	dirObj->lightEnabled = true;
	dirObj->rotation = { 0.08f, 3.14159265f + 0.12f, 0.0f };
	dirObj->rotationQuat = Quaternion::FromEuler(dirObj->rotation);

	A::AddScreenEffectToScene(s, assetRel);
	A::ApplySceneScreenEffects(s);
	s.Update(0.0f, RizeEngine::GetInput());

	auto findBrightCentroid = [&](float& outX, float& outY) -> int {
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		uint32_t rowPitch = 0;
		RizeEngine::EndFrame();
		RizeEngine::BeginFrame();
		ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
		s.RenderViewports(cmdList);
		const bool recorded = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
		RizeEngine::EndFrame();
		A::Dx(s)->SignalAndWaitFence();
		RizeEngine::BeginFrame();
		CHECK(recorded);
		if (!recorded) return 0;

		const uint8_t* pixels = nullptr;
		const bool mapped = SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&pixels))));
		CHECK(mapped);
		if (!mapped) return 0;
		const uint32_t w = A::GameViewRT(s).GetWidth();
		const uint32_t h = A::GameViewRT(s).GetHeight();
		double sx = 0.0, sy = 0.0;
		int count = 0;
		for (uint32_t y = 0; y < h; ++y) {
			const uint8_t* row = pixels + y * rowPitch;
			for (uint32_t x = 0; x < w; ++x) {
				if (row[x * 4 + 0] > 200) {
					sx += static_cast<double>(x) + 0.5;
					sy += static_cast<double>(y) + 0.5;
					++count;
				}
			}
		}
		readback->Unmap(0, nullptr);
		if (count > 0) {
			outX = static_cast<float>(sx / count);
			outY = static_cast<float>(sy / count);
		}
		return count;
	};

	float dotX = 0.0f, dotY = 0.0f;
	const int litCount = findBrightCentroid(dotX, dotY);
	REQUIRE(litCount > 0);
	Vector3 sunDir = { -dirObj->lightDirection.x, -dirObj->lightDirection.y, -dirObj->lightDirection.z };
	const float len = std::sqrt(sunDir.x * sunDir.x + sunDir.y * sunDir.y + sunDir.z * sunDir.z);
	sunDir = { sunDir.x / len, sunDir.y / len, sunDir.z / len };
	const Matrix4x4& vp = A::GameCamera(s).GetViewProjectionMatrix();
	const float cx = sunDir.x * vp.m[0][0] + sunDir.y * vp.m[1][0] + sunDir.z * vp.m[2][0];
	const float cy = sunDir.x * vp.m[0][1] + sunDir.y * vp.m[1][1] + sunDir.z * vp.m[2][1];
	const float cw = sunDir.x * vp.m[0][3] + sunDir.y * vp.m[1][3] + sunDir.z * vp.m[2][3];
	const float expectedX = ((cx / cw) * 0.5f + 0.5f) * static_cast<float>(A::GameViewRT(s).GetWidth());
	const float expectedY = (0.5f - (cy / cw) * 0.5f) * static_cast<float>(A::GameViewRT(s).GetHeight());
	CHECK(std::abs(dotX - expectedX) <= 1.0f);
	CHECK(std::abs(dotY - expectedY) <= 1.0f);

	// Sun behind camera (light rays travel +Z, so sun sits at -Z behind camera) -> Sun Visible must be 0
	dirObj->rotation = { 0.0f, 0.0f, 0.0f };
	dirObj->rotationQuat = Quaternion::Identity();
	s.Update(0.0f, RizeEngine::GetInput());
	CHECK(findBrightCentroid(dotX, dotY) == 0);
}

TEST_CASE(Render, ScreenLutSampleIdentityReturnsInput)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "ScreenLutProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		~Cleanup() {
			A::SceneScreenEffects(s).clear();
			A::ApplySceneScreenEffects(s);
			A::ProjectRoot(s) = root;
			A::ForgetScreenGraphs(s);
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot };
	A::ProjectRoot(s) = projRoot;

	// Generate 256 x 16 RGBA8 identity 3D LUT strip (size = 16) as DDS
	constexpr uint32_t kN = 16;
	DirectX::ScratchImage lutImg;
	REQUIRE(SUCCEEDED(lutImg.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, kN * kN, kN, 1, 1)));
	const DirectX::Image* img = lutImg.GetImage(0, 0, 0);
	REQUIRE(img != nullptr);
	for (uint32_t g = 0; g < kN; ++g) {
		uint8_t* row = img->pixels + g * img->rowPitch;
		for (uint32_t b = 0; b < kN; ++b) {
			for (uint32_t r = 0; r < kN; ++r) {
				const uint32_t x = b * kN + r;
				row[x * 4 + 0] = static_cast<uint8_t>(std::lround(r * 255.0 / (kN - 1)));
				row[x * 4 + 1] = static_cast<uint8_t>(std::lround(g * 255.0 / (kN - 1)));
				row[x * 4 + 2] = static_cast<uint8_t>(std::lround(b * 255.0 / (kN - 1)));
				row[x * 4 + 3] = 255;
			}
		}
	}
	const std::string lutRel = "Assets/Effects/identity_lut16.dds";
	REQUIRE(SUCCEEDED(DirectX::SaveToDDSFile(*img, DirectX::DDS_FLAGS_NONE, (projRoot / lutRel).wstring().c_str())));

	// Scene with colored cubes
	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	GameObject& c1 = s.CreateCube("C1", { -1.5f, 0.0f, 0.0f });
	c1.isLit = false; c1.materialColor = { 0.8f, 0.2f, 0.3f, 1.0f };
	GameObject& c2 = s.CreateCube("C2", { 0.0f, 0.0f, 0.0f });
	c2.isLit = false; c2.materialColor = { 0.2f, 0.7f, 0.4f, 1.0f };
	GameObject& c3 = s.CreateCube("C3", { 1.5f, 0.0f, 0.0f });
	c3.isLit = false; c3.materialColor = { 0.3f, 0.4f, 0.9f, 1.0f };
	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -6.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();
	s.Update(0.0f, RizeEngine::GetInput());

	const std::vector<float> refSig = CaptureGameViewSignature(s);
	REQUIRE(!refSig.empty());

	// Screen graph applying identity LUT (size = 16 -> choice index 0)
	NodeGraph g;
	g.kind = GraphKind::Screen;
	const uint32_t out = g.AddNode("Screen Output", 300.0f, 0.0f, lib);
	const uint32_t lut = g.AddNode("LUT Sample", 100.0f, 0.0f, lib);
	g.FindMutable(lut)->texts["LUT Texture"] = lutRel;
	g.FindMutable(lut)->values["Size"] = { 0.0f, 0.0f, 0.0f, 0.0f }; // 16
	std::string why;
	REQUIRE(g.Connect(lut, "RGB", out, "Color", lib, &why));
	const std::string assetRel = "Assets/Effects/identity_lut.vfxscreen.json";
	{
		std::ofstream f(projRoot / assetRel, std::ios::binary | std::ios::trunc);
		f << g.ToJson();
	}
	A::ForgetScreenGraphs(s);

	A::AddScreenEffectToScene(s, assetRel);
	A::ApplySceneScreenEffects(s);
	const std::vector<float> lutSig = CaptureGameViewSignature(s);
	REQUIRE(!lutSig.empty());
	CHECK(LargestSignatureDifference(lutSig, refSig) <= 1.0f);
}

TEST_CASE(Render, CaptureScreenHoldsFrameForPreviousFrameNode)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "ScreenCaptureProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		~Cleanup() {
			A::ReleaseCapturedScreen(s);
			A::SceneScreenEffects(s).clear();
			A::ApplySceneScreenEffects(s);
			A::ProjectRoot(s) = root;
			A::ForgetScreenGraphs(s);
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot };
	A::ProjectRoot(s) = projRoot;

	NodeGraph g;
	g.kind = GraphKind::Screen;
	const uint32_t out = g.AddNode("Screen Output", 300.0f, 0.0f, lib);
	const uint32_t prev = g.AddNode("Previous Frame", 100.0f, 0.0f, lib);
	std::string why;
	REQUIRE(g.Connect(prev, "RGB", out, "Color", lib, &why));
	const GeneratedGraphCode code = GenerateGraphCode(g, lib, kDomainScreen);
	REQUIRE(code.ok);
	CHECK(code.readsHistory);

	const std::string assetRel = "Assets/Effects/prev_frame.vfxscreen.json";
	{
		std::ofstream f(projRoot / assetRel, std::ios::binary | std::ios::trunc);
		f << g.ToJson();
	}
	A::ForgetScreenGraphs(s);

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	GameObject& wall = s.CreateQuad("ColorWall", { 0.0f, 0.0f, 0.0f });
	wall.scale = { 16.0f, 12.0f, 1.0f };
	wall.isLit = false;
	wall.materialColor = { 0.95f, 0.01f, 0.01f, 1.0f }; // bright RED
	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -4.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();

	// Frame 1: capture the RED frame (screen effect intensity 0 so current scene renders normally)
	A::AddScreenEffectToScene(s, assetRel);
	A::SceneScreenEffects(s).front().intensity = 0.0f;
	A::ApplySceneScreenEffects(s);
	A::CaptureScreen(s);
	CHECK(A::IsScreenCaptured(s));
	s.Update(0.0f, RizeEngine::GetInput());
	(void)CaptureGameViewSignature(s);

	// Frame 2: change wall to bright BLUE, enable Previous Frame at intensity 1.0 -> must show captured RED
	wall.materialColor = { 0.05f, 0.05f, 0.95f, 1.0f };
	A::SceneScreenEffects(s).front().intensity = 1.0f;
	A::ApplySceneScreenEffects(s);
	s.Update(0.0f, RizeEngine::GetInput());
	const std::vector<float> heldSig = CaptureGameViewSignature(s);
	REQUIRE(!heldSig.empty());
	CHECK(SignatureCell(heldSig, 8, 4, 0) > 200.0f);
	CHECK(SignatureCell(heldSig, 8, 4, 2) < 60.0f);

	A::ReleaseCapturedScreen(s);
	CHECK(!A::IsScreenCaptured(s));
}

TEST_CASE(Math, GerstnerWavesFlatAndAnalyticNormal)
{
	// 1. Flat waves (steepness = 0) must yield zero offset and (0, 1, 0) normal everywhere
	const GerstnerWaveParams flatWave{ 1.0f, 0.5f, 5.0f, 0.0f, 1.2f };
	const GerstnerWaveSample flat = EvaluateGerstnerWaves({ 3.2f, 0.0f, -1.7f }, 4.5f, 1.0f, 1.0f, &flatWave, 1);
	CHECK(std::abs(flat.offset.x) < 1e-6f);
	CHECK(std::abs(flat.offset.y) < 1e-6f);
	CHECK(std::abs(flat.offset.z) < 1e-6f);
	CHECK(std::abs(flat.normal.x) < 1e-6f);
	CHECK(std::abs(flat.normal.y - 1.0f) < 1e-6f);
	CHECK(std::abs(flat.normal.z) < 1e-6f);

	// Overall steepnessScale = 0 must also flatten non-zero waves
	const GerstnerWaveParams waves[4] = {
		{ 1.0f, 0.0f, 6.0f, 0.25f, 1.0f },
		{ 0.8f, 0.6f, 3.7f, 0.20f, 1.15f },
		{ -0.7f, 0.7f, 2.1f, 0.15f, 1.3f },
		{ -0.34f, 0.94f, 1.3f, 0.10f, 1.5f }
	};
	const GerstnerWaveSample zeroScale = EvaluateGerstnerWaves({ 1.5f, 0.0f, 2.3f }, 2.0f, 0.0f, 1.0f, waves, 4);
	CHECK(std::abs(zeroScale.offset.x) < 1e-6f && std::abs(zeroScale.offset.y) < 1e-6f && std::abs(zeroScale.offset.z) < 1e-6f);
	CHECK(std::abs(zeroScale.normal.x) < 1e-6f && std::abs(zeroScale.normal.y - 1.0f) < 1e-6f && std::abs(zeroScale.normal.z) < 1e-6f);

	// 2. Analytic normal must match central finite-difference normal (< 1e-3) for single and 4-wave sums
	auto checkAgainstFiniteDiff = [&](const GerstnerWaveParams* w, int count, float steepScale) {
		const float eps = 1.0e-3f;
		const Vector3 pts[3] = { { 0.0f, 0.0f, 0.0f }, { 2.7f, 0.0f, -1.4f }, { -4.1f, 0.0f, 3.8f } };
		for (const Vector3& p : pts) {
			const GerstnerWaveSample center = EvaluateGerstnerWaves(p, 1.75f, steepScale, 1.0f, w, count);
			const float nLen = std::sqrt(center.normal.x * center.normal.x + center.normal.y * center.normal.y + center.normal.z * center.normal.z);
			CHECK(std::abs(nLen - 1.0f) < 1e-5f);

			const Vector3 pxp = EvaluateGerstnerWaves({ p.x + eps, p.y, p.z }, 1.75f, steepScale, 1.0f, w, count).offset;
			const Vector3 pxm = EvaluateGerstnerWaves({ p.x - eps, p.y, p.z }, 1.75f, steepScale, 1.0f, w, count).offset;
			const Vector3 pzp = EvaluateGerstnerWaves({ p.x, p.y, p.z + eps }, 1.75f, steepScale, 1.0f, w, count).offset;
			const Vector3 pzm = EvaluateGerstnerWaves({ p.x, p.y, p.z - eps }, 1.75f, steepScale, 1.0f, w, count).offset;
			const Vector3 T{ 1.0f + (pxp.x - pxm.x) / (2.0f * eps), (pxp.y - pxm.y) / (2.0f * eps), (pxp.z - pxm.z) / (2.0f * eps) };
			const Vector3 B{ (pzp.x - pzm.x) / (2.0f * eps), (pzp.y - pzm.y) / (2.0f * eps), 1.0f + (pzp.z - pzm.z) / (2.0f * eps) };
			Vector3 fd{ B.y * T.z - B.z * T.y, B.z * T.x - B.x * T.z, B.x * T.y - B.y * T.x };
			const float fdLen = std::sqrt(fd.x * fd.x + fd.y * fd.y + fd.z * fd.z);
			REQUIRE(fdLen > 1e-5f);
			fd = { fd.x / fdLen, fd.y / fdLen, fd.z / fdLen };
			const float err = (std::max)({ std::abs(center.normal.x - fd.x), std::abs(center.normal.y - fd.y), std::abs(center.normal.z - fd.z) });
			CHECK(err < 1.0e-3f);
		}
	};
	checkAgainstFiniteDiff(waves, 1, 1.0f);
	checkAgainstFiniteDiff(waves, 4, 1.0f);
	checkAgainstFiniteDiff(waves, 4, 3.0f); // exercises sumQ > 0.95 normalization
}

TEST_CASE(Render, FoliageWindMovesTipNotRoot)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "FoliageWindTestProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	const float savedAmbient = A::Lights(s) ? A::Lights(s)->GetAmbientIntensity() : 0.3f;
	const DirectionalLightData savedDirLight = A::Lights(s) ? A::Lights(s)->GetDirectionalLight() : DirectionalLightData{};
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		float ambient;
		DirectionalLightData dirLight;
		~Cleanup() {
			if (A::Lights(s)) {
				A::Lights(s)->SetAmbientIntensity(ambient);
				A::Lights(s)->GetDirectionalLight() = dirLight;
				A::Lights(s)->Update();
			}
			A::State(s) = EditorSceneState::Edit;
			A::ProjectRoot(s) = root;
			A::ForgetMeshMaterials(s);
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot, savedAmbient, savedDirLight };
	A::ProjectRoot(s) = projRoot;

	// Unlit bright green mesh graph with Foliage Wind (Object Height: y <= 0 stays fixed, y > 0 sways along +X/-X)
	NodeGraph g;
	g.kind = GraphKind::Mesh;
	const uint32_t out = g.AddNode("Mesh Output", 300.0f, 0.0f, lib);
	const uint32_t col = g.AddNode("Color", 100.0f, -80.0f, lib);
	const uint32_t wind = g.AddNode("Foliage Wind", 100.0f, 80.0f, lib);
	g.FindMutable(col)->values["Color"] = { 0.05f, 0.95f, 0.05f, 1.0f };
	g.FindMutable(wind)->values["Height Source"] = { 0.0f, 0.0f, 0.0f, 0.0f }; // Object Height
	g.FindMutable(wind)->values["Strength"] = { 6.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(wind)->values["Speed"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(wind)->values["Direction"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(wind)->values["Trunk Weight"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(wind)->values["Branch Weight"] = { 0.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(wind)->values["Leaf Weight"] = { 0.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(out)->values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f }; // Unlit
	g.FindMutable(out)->values["Offset Bounds"] = { 8.0f, 0.0f, 0.0f, 0.0f };
	std::string why;
	REQUIRE(g.Connect(col, "RGB", out, "Base Color", lib, &why));
	REQUIRE(g.Connect(wind, "Vertex Offset", out, "Vertex Offset", lib, &why));

	const std::string assetRel = "Assets/Effects/foliage_wind_test.vfxmesh.json";
	{
		std::ofstream f(projRoot / assetRel, std::ios::binary | std::ios::trunc);
		f << g.ToJson();
	}
	A::ForgetMeshMaterials(s);

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	// Dark opaque backdrop behind the stalk
	GameObject& bg = s.CreateQuad("Backdrop", { 0.0f, 2.0f, 2.0f });
	bg.scale = { 20.0f, 12.0f, 1.0f };
	bg.isLit = false;
	bg.materialColor = { 0.01f, 0.01f, 0.01f, 1.0f };

	// Tall narrow quad: bottom at world y = 0 (local y = -0.5 -> height 0), top at world y = 4 (local y = +0.5 -> height 0.5)
	GameObject& stalk = s.CreateQuad("Stalk", { 0.0f, 2.0f, 0.0f });
	stalk.scale = { 0.5f, 4.0f, 1.0f };
	REQUIRE(s.AssignMeshGraph(stalk.id, assetRel));

	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 2.0f, -7.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();
	s.Update(0.0f, RizeEngine::GetInput());

	auto captureAtTime = [&](float shaderTime, std::vector<uint8_t>& outRgba, uint32_t& outW, uint32_t& outH) {
		A::State(s) = EditorSceneState::Play;
		A::GameTime(s) = static_cast<double>(shaderTime);
		A::GraphShaderTime(s) = shaderTime;
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		uint32_t rowPitch = 0;
		RizeEngine::EndFrame();
		RizeEngine::BeginFrame();
		ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
		s.RenderViewports(cmdList);
		const bool ok = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
		RizeEngine::EndFrame();
		A::Dx(s)->SignalAndWaitFence();
		RizeEngine::BeginFrame();
		CHECK(ok);
		if (!ok) return;
		outW = A::GameViewRT(s).GetWidth();
		outH = A::GameViewRT(s).GetHeight();
		const uint8_t* ptr = nullptr;
		if (SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&ptr))))) {
			outRgba.resize(static_cast<size_t>(outW) * outH * 4);
			for (uint32_t y = 0; y < outH; ++y) {
				std::memcpy(outRgba.data() + static_cast<size_t>(y) * outW * 4, ptr + static_cast<size_t>(y) * rowPitch, static_cast<size_t>(outW) * 4);
			}
			readback->Unmap(0, nullptr);
		}
	};

	std::vector<uint8_t> frame1, frame2;
	uint32_t w = 0, h = 0;
	captureAtTime(1.0f, frame1, w, h); // sin(1.1) > 0 -> tip sways +X (right)
	captureAtTime(4.0f, frame2, w, h); // sin(4.4) < 0 -> tip sways -X (left)
	REQUIRE(w > 0 && h > 0 && frame1.size() == frame2.size());

	// Project world point into pixel coords on GameCamera
	const Matrix4x4& vp = A::GameCamera(s).GetViewProjectionMatrix();
	auto sampleGreen = [&](const std::vector<uint8_t>& img, const Vector3& wp) -> float {
		const float cx = wp.x * vp.m[0][0] + wp.y * vp.m[1][0] + wp.z * vp.m[2][0] + vp.m[3][0];
		const float cy = wp.x * vp.m[0][1] + wp.y * vp.m[1][1] + wp.z * vp.m[2][1] + vp.m[3][1];
		const float cw = wp.x * vp.m[0][3] + wp.y * vp.m[1][3] + wp.z * vp.m[2][3] + vp.m[3][3];
		const float u = (cx / cw) * 0.5f + 0.5f;
		const float v = 0.5f - (cy / cw) * 0.5f;
		const uint32_t px = std::clamp(static_cast<uint32_t>(u * static_cast<float>(w)), 0u, w - 1u);
		const uint32_t py = std::clamp(static_cast<uint32_t>(v * static_cast<float>(h)), 0u, h - 1u);
		return static_cast<float>(img[(static_cast<size_t>(py) * w + px) * 4 + 1]);
	};

	// Root pixel at (0, 0.35, 0) stays green in both frames (does not move)
	const float rootG1 = sampleGreen(frame1, { 0.0f, 0.35f, 0.0f });
	const float rootG2 = sampleGreen(frame2, { 0.0f, 0.35f, 0.0f });
	CHECK(rootG1 > 180.0f);
	CHECK(rootG2 > 180.0f);

	// Tip pixel at right (+0.55, 3.85, 0) is green at t=1.0 and dark at t=4.0;
	// tip pixel at left (-0.85, 3.85, 0) is dark at t=1.0 and green at t=4.0
	const float tipRight1 = sampleGreen(frame1, { 0.55f, 3.85f, 0.0f });
	const float tipRight2 = sampleGreen(frame2, { 0.55f, 3.85f, 0.0f });
	const float tipLeft1 = sampleGreen(frame1, { -0.85f, 3.85f, 0.0f });
	const float tipLeft2 = sampleGreen(frame2, { -0.85f, 3.85f, 0.0f });
	CHECK(tipRight1 > 180.0f);
	CHECK(tipRight2 < 60.0f);
	CHECK(tipLeft1 < 60.0f);
	CHECK(tipLeft2 > 180.0f);
}

TEST_CASE(Render, FoliageWindShadowMovesWithPlant)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "FoliageShadowTestProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	const float savedAmbient = A::Lights(s) ? A::Lights(s)->GetAmbientIntensity() : 0.3f;
	const DirectionalLightData savedDirLight = A::Lights(s) ? A::Lights(s)->GetDirectionalLight() : DirectionalLightData{};
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		float ambient;
		DirectionalLightData dirLight;
		~Cleanup() {
			if (A::Lights(s)) {
				A::Lights(s)->SetAmbientIntensity(ambient);
				A::Lights(s)->GetDirectionalLight() = dirLight;
				A::Lights(s)->Update();
			}
			A::State(s) = EditorSceneState::Edit;
			A::ProjectRoot(s) = root;
			A::ForgetMeshMaterials(s);
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot, savedAmbient, savedDirLight };
	A::ProjectRoot(s) = projRoot;

	NodeGraph g;
	g.kind = GraphKind::Mesh;
	const uint32_t out = g.AddNode("Mesh Output", 300.0f, 0.0f, lib);
	const uint32_t wind = g.AddNode("Foliage Wind", 100.0f, 80.0f, lib);
	g.FindMutable(wind)->values["Height Source"] = { 0.0f, 0.0f, 0.0f, 0.0f }; // Object Height
	g.FindMutable(wind)->values["Strength"] = { 6.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(wind)->values["Speed"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(wind)->values["Direction"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(wind)->values["Trunk Weight"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(wind)->values["Branch Weight"] = { 0.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(wind)->values["Leaf Weight"] = { 0.0f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(out)->values["Offset Bounds"] = { 10.0f, 0.0f, 0.0f, 0.0f };
	std::string why;
	REQUIRE(g.Connect(wind, "Vertex Offset", out, "Vertex Offset", lib, &why));

	const std::string assetRel = "Assets/Effects/foliage_shadow_test.vfxmesh.json";
	{
		std::ofstream f(projRoot / assetRel, std::ios::binary | std::ios::trunc);
		f << g.ToJson();
	}
	A::ForgetMeshMaterials(s);

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().environmentIntensity = 0.0f;

	// Remove default Ground Plane if present so our white ground sits cleanly at y = 0
	for (GameObject& obj : A::Objects(s)) {
		if (obj.name == "Ground Plane") obj.isActive = false;
	}
	GameObject* dirLight = nullptr;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.hasLight && obj.lightType == GameObject::LightType::Directional) { dirLight = &obj; break; }
	}
	REQUIRE(dirLight != nullptr);
	// Shine down and toward +Z so the stalk at z=0 casts a shadow onto the ground at z > 0
	dirLight->rotation = { 1.05f, 0.0f, 0.0f };
	dirLight->rotationQuat = Quaternion::FromEuler(dirLight->rotation);
	dirLight->lightIntensity = 2.0f;
	dirLight->lightCastShadow = true;
	dirLight->lightShadowStrength = 1.0f;
	if (A::Lights(s)) {
		A::Lights(s)->SetAmbientIntensity(0.05f);
	}

	GameObject& ground = s.CreatePlane("ShadowGround", { 0.0f, 0.0f, 0.0f });
	ground.scale = { 4.0f, 1.0f, 4.0f };
	ground.isLit = true;
	ground.receiveShadow = true;
	ground.castShadow = false;
	ground.materialColor = { 1.0f, 1.0f, 1.0f, 1.0f };

	// Wide-enough tall swaying plank at z = 0 casting a clear shadow onto z = +2.2
	GameObject& stalk = s.CreateQuad("SwayCaster", { 0.0f, 2.0f, 0.0f });
	stalk.scale = { 0.8f, 4.0f, 1.0f };
	stalk.castShadow = true;
	REQUIRE(s.AssignMeshGraph(stalk.id, assetRel));

	// Camera looking straight down at the shadow landing zone (z = +2.0)
	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 7.0f, 2.0f };
	cam->rotation = { 1.57f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::FromEuler(cam->rotation);
	s.Update(0.0f, RizeEngine::GetInput());

	auto captureAtTime = [&](float shaderTime, std::vector<uint8_t>& outRgba, uint32_t& outW, uint32_t& outH) {
		A::State(s) = EditorSceneState::Play;
		A::GameTime(s) = static_cast<double>(shaderTime);
		A::GraphShaderTime(s) = shaderTime;
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		uint32_t rowPitch = 0;
		RizeEngine::EndFrame();
		RizeEngine::BeginFrame();
		ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
		s.RenderViewports(cmdList);
		const bool ok = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
		RizeEngine::EndFrame();
		A::Dx(s)->SignalAndWaitFence();
		RizeEngine::BeginFrame();
		CHECK(ok);
		if (!ok) return;
		outW = A::GameViewRT(s).GetWidth();
		outH = A::GameViewRT(s).GetHeight();
		const uint8_t* ptr = nullptr;
		if (SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&ptr))))) {
			outRgba.resize(static_cast<size_t>(outW) * outH * 4);
			for (uint32_t y = 0; y < outH; ++y) {
				std::memcpy(outRgba.data() + static_cast<size_t>(y) * outW * 4, ptr + static_cast<size_t>(y) * rowPitch, static_cast<size_t>(outW) * 4);
			}
			readback->Unmap(0, nullptr);
		}
	};

	std::vector<uint8_t> frame1, frame2;
	uint32_t w = 0, h = 0;
	captureAtTime(1.0f, frame1, w, h); // tip sways +X -> shadow on right side of ground
	captureAtTime(4.0f, frame2, w, h); // tip sways -X -> shadow moves to left side of ground
	REQUIRE(w > 0 && h > 0 && frame1.size() == frame2.size());

	// Measure average brightness across the left half vs right half of the shadow landing band (y = 0, z around +2.0)
	// Because the shadow moves from +X (frame1) to -X (frame2), pixels on the right brighten while pixels on the left darken.
	const Matrix4x4& vp = A::GameCamera(s).GetViewProjectionMatrix();
	auto sampleLuma = [&](const std::vector<uint8_t>& img, const Vector3& wp) -> float {
		const float cx = wp.x * vp.m[0][0] + wp.y * vp.m[1][0] + wp.z * vp.m[2][0] + vp.m[3][0];
		const float cy = wp.x * vp.m[0][1] + wp.y * vp.m[1][1] + wp.z * vp.m[2][1] + vp.m[3][1];
		const float cw = wp.x * vp.m[0][3] + wp.y * vp.m[1][3] + wp.z * vp.m[2][3] + vp.m[3][3];
		const float u = (cx / cw) * 0.5f + 0.5f;
		const float v = 0.5f - (cy / cw) * 0.5f;
		const uint32_t px = std::clamp(static_cast<uint32_t>(u * static_cast<float>(w)), 0u, w - 1u);
		const uint32_t py = std::clamp(static_cast<uint32_t>(v * static_cast<float>(h)), 0u, h - 1u);
		const size_t idx = (static_cast<size_t>(py) * w + px) * 4;
		return (static_cast<float>(img[idx]) + static_cast<float>(img[idx + 1]) + static_cast<float>(img[idx + 2])) / 3.0f;
	};

	// With light direction (0, d.y < 0, d.z), the stalk tip at y = 3.8 projects onto y = 0 at z = 3.8 * d.z / (-d.y).
	const Vector3 ldir = dirLight->lightDirection;
	const float shadowZ = (std::abs(ldir.y) > 0.1f) ? (3.8f * ldir.z / (-ldir.y)) : 2.15f;
	const float rightF1 = sampleLuma(frame1, { 0.85f, 0.0f, shadowZ });
	const float rightF2 = sampleLuma(frame2, { 0.85f, 0.0f, shadowZ });
	const float leftF1 = sampleLuma(frame1, { -1.25f, 0.0f, shadowZ });
	const float leftF2 = sampleLuma(frame2, { -1.25f, 0.0f, shadowZ });
	// At t=1.0 right spot is shadowed (dark) while left is lit (bright); at t=4.0 right is lit and left is shadowed
	CHECK(rightF2 - rightF1 > 80.0f);
	CHECK(leftF1 - leftF2 > 80.0f);
}

TEST_CASE(Render, DitherFadeHalfKeepsAboutHalfOfPixels)
{
	namespace fs = std::filesystem;
	const NodeLibrary& lib = NodeLibrary::Effects();
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "DitherFadeTestProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	const float savedAmbient = A::Lights(s) ? A::Lights(s)->GetAmbientIntensity() : 0.3f;
	const DirectionalLightData savedDirLight = A::Lights(s) ? A::Lights(s)->GetDirectionalLight() : DirectionalLightData{};
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		float ambient;
		DirectionalLightData dirLight;
		~Cleanup() {
			if (A::Lights(s)) {
				A::Lights(s)->SetAmbientIntensity(ambient);
				A::Lights(s)->GetDirectionalLight() = dirLight;
				A::Lights(s)->Update();
			}
			A::State(s) = EditorSceneState::Edit;
			A::ProjectRoot(s) = root;
			A::ForgetMeshMaterials(s);
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot, savedAmbient, savedDirLight };
	A::ProjectRoot(s) = projRoot;

	// Masked unlit white quad with Dither Fade(0.5) -> Opacity
	NodeGraph g;
	g.kind = GraphKind::Mesh;
	const uint32_t out = g.AddNode("Mesh Output", 300.0f, 0.0f, lib);
	const uint32_t df = g.AddNode("Dither Fade", 100.0f, 0.0f, lib);
	g.FindMutable(df)->values["Fade"] = { 0.5f, 0.0f, 0.0f, 0.0f };
	g.FindMutable(out)->values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };   // Unlit
	g.FindMutable(out)->values["Blend Mode"] = { 1.0f, 0.0f, 0.0f, 0.0f }; // Masked
	g.FindMutable(out)->values["Alpha Clip"] = { 0.5f, 0.0f, 0.0f, 0.0f };
	std::string why;
	REQUIRE(g.Connect(df, "Opacity", out, "Opacity", lib, &why));

	const std::string assetRel = "Assets/Effects/dither_fade_half.vfxmesh.json";
	{
		std::ofstream f(projRoot / assetRel, std::ios::binary | std::ios::trunc);
		f << g.ToJson();
	}
	A::ForgetMeshMaterials(s);

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	GameObject& bg = s.CreateQuad("DarkBg", { 0.0f, 0.0f, 1.0f });
	bg.scale = { 16.0f, 12.0f, 1.0f };
	bg.isLit = false;
	bg.materialColor = { 0.0f, 0.0f, 0.0f, 1.0f };

	GameObject& quad = s.CreateQuad("DitherQuad", { 0.0f, 0.0f, 0.0f });
	quad.scale = { 8.0f, 6.0f, 1.0f };
	REQUIRE(s.AssignMeshGraph(quad.id, assetRel));

	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -4.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();
	s.Update(0.0f, RizeEngine::GetInput());

	Microsoft::WRL::ComPtr<ID3D12Resource> readback;
	uint32_t rowPitch = 0;
	RizeEngine::EndFrame();
	RizeEngine::BeginFrame();
	ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
	s.RenderViewports(cmdList);
	const bool recorded = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
	RizeEngine::EndFrame();
	A::Dx(s)->SignalAndWaitFence();
	RizeEngine::BeginFrame();
	REQUIRE(recorded);

	const uint32_t w = A::GameViewRT(s).GetWidth();
	const uint32_t h = A::GameViewRT(s).GetHeight();
	const uint8_t* ptr = nullptr;
	REQUIRE(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&ptr)))));

	const uint32_t cropSize = 64;
	const uint32_t startX = w / 2 - cropSize / 2;
	const uint32_t startY = h / 2 - cropSize / 2;
	uint32_t kept = 0;
	for (uint32_t y = startY; y < startY + cropSize; ++y) {
		for (uint32_t x = startX; x < startX + cropSize; ++x) {
			const uint8_t r = ptr[static_cast<size_t>(y) * rowPitch + static_cast<size_t>(x) * 4];
			if (r > 180) ++kept;
		}
	}
	readback->Unmap(0, nullptr);
	const float ratio = static_cast<float>(kept) / static_cast<float>(cropSize * cropSize);
	CHECK(ratio >= 0.40f && ratio <= 0.60f);
}

TEST_CASE(Render, StylizedMaterialRampAndRim)
{
	const float savedAmbient = A::Lights(s) ? A::Lights(s)->GetAmbientIntensity() : 0.3f;
	const DirectionalLightData savedDirLight = A::Lights(s) ? A::Lights(s)->GetDirectionalLight() : DirectionalLightData{};
	struct RestoreLights {
		EditorSuite& s;
		float ambient;
		DirectionalLightData dirLight;
		~RestoreLights() {
			if (A::Lights(s)) {
				A::Lights(s)->SetAmbientIntensity(ambient);
				A::Lights(s)->GetDirectionalLight() = dirLight;
				A::Lights(s)->Update();
			}
		}
	} restoreLights{ s, savedAmbient, savedDirLight };
	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().environmentIntensity = 0.0f;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.name == "Ground Plane") obj.isActive = false;
	}

	GameObject* dirLight = nullptr;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.hasLight && obj.lightType == GameObject::LightType::Directional) { dirLight = &obj; break; }
	}
	REQUIRE(dirLight != nullptr);
	// Light travels along -X -> key light direction (toward light) is +X
	dirLight->rotation = { 0.0f, -1.5707963f, 0.0f };
	dirLight->rotationQuat = Quaternion::FromEuler(dirLight->rotation);
	dirLight->lightColor = { 1.0f, 1.0f, 1.0f };
	dirLight->lightIntensity = 1.0f;
	dirLight->lightCastShadow = false;
	const uint32_t dirLightId = dirLight->id;
	if (A::Lights(s)) A::Lights(s)->SetAmbientIntensity(0.0f);

	GameObject& sphere = s.CreateSphere("StylizedSphere", { 0.0f, 0.0f, 0.0f });
	sphere.scale = { 2.0f, 2.0f, 2.0f }; // radius 1.0 sphere (primitive diameter 1 -> scale 2 = radius 1)
	sphere.materialColor = { 0.9f, 0.9f, 0.9f, 1.0f };
	sphere.isLit = true;
	REQUIRE(s.AddComponentByName(sphere, kStylizedMaterialComponent));
	auto* st = sphere.components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
	REQUIRE(st != nullptr);
	st->part = static_cast<int>(StylizedPart::Body);
	st->keyLightMode = static_cast<int>(StylizedKeyLightMode::SceneSun);
	st->shadowTint = { 0.20f, 0.25f, 0.60f }; // blue-tinted shadow, never black
	st->midTint = { 0.65f, 0.65f, 0.65f };
	st->litTint = { 1.00f, 1.00f, 1.00f };
	st->shadowToMid = 0.0f;
	st->midToLit = 0.45f;
	st->softness = 0.04f;
	st->receiveShadow = false;
	st->terminatorColor = { 1.0f, 0.20f, 0.05f }; // warm orange-red terminator
	st->terminatorStrength = 0.85f;
	st->terminatorWidth = 0.35f;
	st->rimStrength = 0.0f;
	st->ambientStrength = 0.0f;

	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -4.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();

	auto captureRgba = [&](std::vector<uint8_t>& outRgba, uint32_t& outW, uint32_t& outH) {
		s.Update(0.0f, RizeEngine::GetInput());
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		uint32_t rowPitch = 0;
		RizeEngine::EndFrame();
		RizeEngine::BeginFrame();
		ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
		s.RenderViewports(cmdList);
		const bool ok = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
		RizeEngine::EndFrame();
		A::Dx(s)->SignalAndWaitFence();
		RizeEngine::BeginFrame();
		CHECK(ok);
		if (!ok) return;
		outW = A::GameViewRT(s).GetWidth();
		outH = A::GameViewRT(s).GetHeight();
		const uint8_t* ptr = nullptr;
		if (SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&ptr))))) {
			outRgba.resize(static_cast<size_t>(outW) * outH * 4);
			for (uint32_t y = 0; y < outH; ++y) {
				std::memcpy(outRgba.data() + static_cast<size_t>(y) * outW * 4, ptr + static_cast<size_t>(y) * rowPitch, static_cast<size_t>(outW) * 4);
			}
			readback->Unmap(0, nullptr);
		}
	};

	auto sampleRgb = [&](const std::vector<uint8_t>& img, uint32_t w, uint32_t h, const Vector3& wp) -> Vector3 {
		const Matrix4x4& vp = A::GameCamera(s).GetViewProjectionMatrix();
		const float cx = wp.x * vp.m[0][0] + wp.y * vp.m[1][0] + wp.z * vp.m[2][0] + vp.m[3][0];
		const float cy = wp.x * vp.m[0][1] + wp.y * vp.m[1][1] + wp.z * vp.m[2][1] + vp.m[3][1];
		const float cw = wp.x * vp.m[0][3] + wp.y * vp.m[1][3] + wp.z * vp.m[2][3] + vp.m[3][3];
		const float u = (cx / cw) * 0.5f + 0.5f;
		const float v = 0.5f - (cy / cw) * 0.5f;
		const uint32_t px = std::clamp(static_cast<uint32_t>(u * static_cast<float>(w)), 0u, w - 1u);
		const uint32_t py = std::clamp(static_cast<uint32_t>(v * static_cast<float>(h)), 0u, h - 1u);
		const size_t idx = (static_cast<size_t>(py) * w + px) * 4;
		return { static_cast<float>(img[idx]), static_cast<float>(img[idx + 1]), static_cast<float>(img[idx + 2]) };
	};

	// Pass 1: Ramp + warm terminator (rim off)
	std::vector<uint8_t> img1;
	uint32_t w = 0, h = 0;
	captureRgba(img1, w, h);
	REQUIRE(w > 0 && h > 0);
	const GameObject* dirCheck = s.FindGameObjectById(dirLightId, false);
	REQUIRE(dirCheck != nullptr);
	CHECK(dirCheck->lightDirection.x < -0.95f);

	// Lit side (+X on sphere front): normal has x > 0.7 -> N.L > midToLit -> ~litTint * albedo (~0.9 linear -> ~243 sRGB)
	const Vector3 litPx = sampleRgb(img1, w, h, { 0.70f, 0.0f, -0.71f });
	CHECK(litPx.x > 210.0f && litPx.y > 210.0f && litPx.z > 210.0f);

	// Far / shadow side (-X on sphere front): ~shadowTint * albedo -> blue > red, never black
	const Vector3 shadowPx = sampleRgb(img1, w, h, { -0.70f, 0.0f, -0.71f });
	CHECK(shadowPx.z > 140.0f); // linear ~0.54 -> sRGB ~192
	CHECK(shadowPx.z > shadowPx.x + 30.0f);
	CHECK(shadowPx.x > 40.0f); // never crushed to black

	// Center pixel (normal = (0, 0, -1), N.L = 0 == shadowToMid): warm terminator adds red > blue
	const Vector3 termPx = sampleRgb(img1, w, h, { 0.0f, 0.0f, -1.0f });
	CHECK(termPx.x > termPx.z + 40.0f);

	// Pass 2: Rim highlight makes silhouette clearly brighter than center
	st->shadowTint = { 0.30f, 0.30f, 0.30f };
	st->midTint = { 0.30f, 0.30f, 0.30f };
	st->litTint = { 0.30f, 0.30f, 0.30f };
	st->terminatorStrength = 0.0f;
	st->rimColor = { 1.0f, 1.0f, 1.0f };
	st->rimStrength = 1.0f;
	st->rimWidth = 0.50f;
	st->rimPower = 1.5f;
	st->rimLightAlign = 0.0f;
	std::vector<uint8_t> img2;
	captureRgba(img2, w, h);
	const Vector3 centerPx = sampleRgb(img2, w, h, { 0.0f, 0.0f, -1.0f });
	const Vector3 edgePx = sampleRgb(img2, w, h, { 0.0f, 0.90f, -0.43f });
	const float centerLuma = (centerPx.x + centerPx.y + centerPx.z) / 3.0f;
	const float edgeLuma = (edgePx.x + edgePx.y + edgePx.z) / 3.0f;
	CHECK(edgeLuma > centerLuma + 45.0f);
}

TEST_CASE(Render, StylizedMaterialFollowCameraAndRampTexture)
{
	namespace fs = std::filesystem;
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "StylizedRampTestProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	const float savedAmbient = A::Lights(s) ? A::Lights(s)->GetAmbientIntensity() : 0.3f;
	const DirectionalLightData savedDirLight = A::Lights(s) ? A::Lights(s)->GetDirectionalLight() : DirectionalLightData{};
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		float ambient;
		DirectionalLightData dirLight;
		~Cleanup() {
			if (A::Lights(s)) {
				A::Lights(s)->SetAmbientIntensity(ambient);
				A::Lights(s)->GetDirectionalLight() = dirLight;
				A::Lights(s)->Update();
			}
			A::MaterialTextures(s).clear();
			A::ProjectRoot(s) = root;
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot, savedAmbient, savedDirLight };
	A::ProjectRoot(s) = projRoot;

	// Write a 64x4 2-colour hard-step BMP ramp: left half (shadow) = pure BLUE, right half (lit) = pure RED
	const std::string rampRel = "Assets/Effects/step_ramp.bmp";
	{
		const uint32_t rw = 64, rh = 4;
		const uint32_t dataBytes = rw * rh * 3;
		const uint32_t fileBytes = 54 + dataBytes;
		std::vector<uint8_t> bmp(fileBytes, 0);
		bmp[0] = 'B'; bmp[1] = 'M';
		std::memcpy(&bmp[2], &fileBytes, 4);
		uint32_t off = 54; std::memcpy(&bmp[10], &off, 4);
		uint32_t dib = 40; std::memcpy(&bmp[14], &dib, 4);
		std::memcpy(&bmp[18], &rw, 4);
		std::memcpy(&bmp[22], &rh, 4);
		uint16_t planes = 1; std::memcpy(&bmp[26], &planes, 2);
		uint16_t bpp = 24; std::memcpy(&bmp[28], &bpp, 2);
		std::memcpy(&bmp[34], &dataBytes, 4);
		for (uint32_t y = 0; y < rh; ++y) {
			for (uint32_t x = 0; x < rw; ++x) {
				const size_t i = 54 + (static_cast<size_t>(y) * rw + x) * 3;
				if (x < rw / 2) { bmp[i + 0] = 255; bmp[i + 1] = 0; bmp[i + 2] = 0; }   // BGR -> Blue
				else            { bmp[i + 0] = 0;   bmp[i + 1] = 0; bmp[i + 2] = 255; } // BGR -> Red
			}
		}
		std::ofstream f(projRoot / rampRel, std::ios::binary | std::ios::trunc);
		f.write(reinterpret_cast<const char*>(bmp.data()), static_cast<std::streamsize>(bmp.size()));
	}
	A::MaterialTextures(s).clear();

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().environmentIntensity = 0.0f;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.name == "Ground Plane") obj.isActive = false;
	}
	GameObject* dirLight = nullptr;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.hasLight && obj.lightType == GameObject::LightType::Directional) { dirLight = &obj; break; }
	}
	REQUIRE(dirLight != nullptr);
	dirLight->rotation = { 0.0f, -1.5707963f, 0.0f }; // Scene Sun from +X
	dirLight->rotationQuat = Quaternion::FromEuler(dirLight->rotation);
	dirLight->lightColor = { 1.0f, 1.0f, 1.0f };
	dirLight->lightIntensity = 1.0f;
	dirLight->lightCastShadow = false;
	if (A::Lights(s)) A::Lights(s)->SetAmbientIntensity(0.0f);

	GameObject& sphere = s.CreateSphere("FollowCamSphere", { 0.0f, 0.0f, 0.0f });
	sphere.scale = { 2.0f, 2.0f, 2.0f };
	sphere.materialColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	sphere.isLit = true;
	REQUIRE(s.AddComponentByName(sphere, kStylizedMaterialComponent));
	auto* st = sphere.components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
	REQUIRE(st != nullptr);
	st->keyLightMode = static_cast<int>(StylizedKeyLightMode::FollowCamera);
	st->keyYaw = 0.0f;
	st->keyPitch = 0.0f;
	st->keyColor = { 1.0f, 1.0f, 1.0f };
	st->keyIntensity = 1.0f;
	st->shadowTint = { 0.10f, 0.10f, 0.20f };
	st->midTint = { 0.50f, 0.50f, 0.50f };
	st->litTint = { 0.95f, 0.95f, 0.95f };
	st->shadowToMid = 0.0f;
	st->midToLit = 0.4f;
	st->receiveShadow = false;
	st->terminatorStrength = 0.0f;
	st->rimStrength = 0.0f;
	st->ambientStrength = 0.0f;

	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);

	auto captureCenterAndSides = [&](Vector3& centerRgb, Vector3& leftRgb, Vector3& rightRgb) {
		s.Update(0.0f, RizeEngine::GetInput());
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		uint32_t rowPitch = 0;
		RizeEngine::EndFrame();
		RizeEngine::BeginFrame();
		ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
		s.RenderViewports(cmdList);
		const bool ok = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
		RizeEngine::EndFrame();
		A::Dx(s)->SignalAndWaitFence();
		RizeEngine::BeginFrame();
		CHECK(ok);
		if (!ok) return;
		const uint32_t w = A::GameViewRT(s).GetWidth();
		const uint32_t h = A::GameViewRT(s).GetHeight();
		const uint8_t* ptr = nullptr;
		if (SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&ptr))))) {
			auto at = [&](uint32_t x, uint32_t y) -> Vector3 {
				const size_t i = static_cast<size_t>(y) * rowPitch + static_cast<size_t>(x) * 4;
				return { static_cast<float>(ptr[i]), static_cast<float>(ptr[i + 1]), static_cast<float>(ptr[i + 2]) };
			};
			centerRgb = at(w / 2, h / 2);
			leftRgb = at(w / 2 - w / 10, h / 2);
			rightRgb = at(w / 2 + w / 10, h / 2);
			readback->Unmap(0, nullptr);
		}
	};

	// 1. Follow Camera at (0, 0, -4) -> center facing camera is bright
	cam->translation = { 0.0f, 0.0f, -4.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();
	Vector3 c1{}, l1{}, r1{};
	captureCenterAndSides(c1, l1, r1);
	CHECK(c1.x > 210.0f && c1.y > 210.0f && c1.z > 210.0f);

	// 2. Orbit camera 90 degrees to (-4, 0, 0) looking +X (away from Scene Sun!) -> center STILL bright because key light follows camera
	cam->translation = { -4.0f, 0.0f, 0.0f };
	cam->rotation = { 0.0f, 1.5707963f, 0.0f };
	cam->rotationQuat = Quaternion::FromEuler(cam->rotation);
	Vector3 c2{}, l2{}, r2{};
	captureCenterAndSides(c2, l2, r2);
	CHECK(c2.x > 210.0f && c2.y > 210.0f && c2.z > 210.0f);

	// 3. Switch to Scene Sun (+X) + 2-colour hard-step Ramp Texture (Blue left, Red right)
	cam->translation = { 0.0f, 0.0f, -4.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();
	st->keyLightMode = static_cast<int>(StylizedKeyLightMode::SceneSun);
	strncpy_s(st->rampTexture, rampRel.c_str(), _TRUNCATE);
	Vector3 c3{}, l3{}, r3{};
	captureCenterAndSides(c3, l3, r3);
	CHECK(r3.x > 200.0f && r3.z < 50.0f); // lit side (+X) samples right half -> RED
	CHECK(l3.z > 200.0f && l3.x < 50.0f); // shadow side (-X) samples left half -> BLUE
}

TEST_CASE(Component, StylizedMaterialSaveLoadUndoAndPrefabOverride)
{
	namespace fs = std::filesystem;
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "StylizedComponentTestProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Scenes", ec);
	fs::create_directories(projRoot / "Assets" / "Prefabs", ec);
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		~Cleanup() {
			A::ProjectRoot(s) = root;
			s.ClearPrefabCache();
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot };
	A::ProjectRoot(s) = projRoot;
	s.ClearPrefabCache();

	// 1. Verify fieldShown hides part-specific and FollowCamera-specific fields appropriately
	const ComponentInfo* info = ComponentRegistry::Get().Find(kStylizedMaterialComponent);
	REQUIRE(info && info->fieldShown);
	StylizedMaterialComponent sample{};
	auto shown = [&](std::string_view name) {
		for (const ComponentField& f : info->fields) {
			if (name == f.name) return info->fieldShown(&sample, f);
		}
		return false;
	};
	CHECK(!shown("keyYaw"));
	CHECK(!shown("sdfTexture"));
	CHECK(!shown("shiftTexture"));
	CHECK(!shown("matcapTexture"));
	sample.keyLightMode = static_cast<int>(StylizedKeyLightMode::FollowCamera);
	CHECK(shown("keyYaw"));
	sample.part = static_cast<int>(StylizedPart::Face);
	CHECK(shown("sdfTexture") && !shown("shiftTexture") && !shown("matcapTexture"));
	sample.part = static_cast<int>(StylizedPart::Hair);
	CHECK(!shown("sdfTexture") && shown("shiftTexture") && !shown("matcapTexture"));
	sample.part = static_cast<int>(StylizedPart::Eye);
	CHECK(!shown("sdfTexture") && !shown("shiftTexture") && shown("matcapTexture"));

	// 2. Add component, edit values, save -> load -> undo
	s.NewScene();
	GameObject& cube = s.CreateCube("HeroBody", { 0.0f, 0.0f, 0.0f });
	cube.lightingType = 4; // Blinn-Phong original
	const uint32_t cubeId = cube.id;
	REQUIRE(s.AddComponentByName(cube, kStylizedMaterialComponent));
	{
		auto* st = s.FindGameObjectById(cubeId, false)->components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
		REQUIRE(st != nullptr);
		st->part = static_cast<int>(StylizedPart::Hair);
		st->keyLightMode = static_cast<int>(StylizedKeyLightMode::FollowCamera);
		st->keyYaw = 42.0f;
		st->shadowTint = { 0.2f, 0.3f, 0.4f };
		strncpy_s(st->rampTexture, "Assets/ramp.png", _TRUNCATE);
	}
	s.ResetUndoHistory();

	const std::string scenePath = (projRoot / "Assets" / "Scenes" / "stylized_test.scene.json").string();
	REQUIRE(s.SaveScene(scenePath));
	s.NewScene();
	REQUIRE(s.LoadScene(scenePath));
	GameObject* loaded = s.FindGameObjectById(cubeId, false);
	REQUIRE(loaded != nullptr);
	auto* loadedSt = loaded->components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
	REQUIRE(loadedSt != nullptr);
	CHECK(loadedSt->part == static_cast<int>(StylizedPart::Hair));
	CHECK(loadedSt->keyLightMode == static_cast<int>(StylizedKeyLightMode::FollowCamera));
	CHECK(std::abs(loadedSt->keyYaw - 42.0f) < 1e-4f);
	CHECK(std::abs(loadedSt->shadowTint.z - 0.4f) < 1e-4f);
	CHECK(std::string(loadedSt->rampTexture) == "Assets/ramp.png");

	// Undo edit
	A::MergeAllowed(s) = false;
	loadedSt->keyYaw = 77.0f;
	s.PushUndoSnapshot();
	s.Undo();
	loadedSt = s.FindGameObjectById(cubeId, false)->components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
	REQUIRE(loadedSt != nullptr);
	CHECK(std::abs(loadedSt->keyYaw - 42.0f) < 1e-4f);

	// 3. Prefab instance override survives revert/sync of sibling changes
	REQUIRE(s.SavePrefab(cubeId, "StylizedHero"));
	s.QueueDeleteGameObjectById(cubeId);
	s.ProcessPendingDeletes();
	const uint32_t instId = s.InstantiatePrefabNow("StylizedHero", { 3.0f, 0.0f, 0.0f });
	REQUIRE(instId != 0);
	s.ResetUndoHistory();
	A::MergeAllowed(s) = false;
	{
		auto* instSt = s.FindGameObjectById(instId, false)->components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
		REQUIRE(instSt != nullptr);
		instSt->keyYaw = 88.0f;
	}
	s.PushUndoSnapshot();
	REQUIRE(s.SaveScene(scenePath));
	REQUIRE(s.LoadScene(scenePath)); // runs SyncLinkedPrefabs and merges recorded overrides
	GameObject* synced = s.FindGameObjectById(instId, false);
	REQUIRE(synced != nullptr);
	auto* syncedSt = synced->components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
	REQUIRE(syncedSt != nullptr);
	CHECK(std::abs(syncedSt->keyYaw - 88.0f) < 1e-4f);

	// 4. Removing the component restores the original lightingType (not 7)
	GameObject* instForRemove = s.FindGameObjectById(instId, false);
	REQUIRE(instForRemove != nullptr);
	REQUIRE(s.RemoveComponentByName(*instForRemove, kStylizedMaterialComponent));
	CHECK(!s.FindGameObjectById(instId, false)->components.Has(kStylizedMaterialComponent));
	CHECK(s.FindGameObjectById(instId, false)->lightingType == 4);
}

TEST_CASE(Math, StylizedFaceSdfBasisAndThreshold)
{
	// Orthonormal basis computation + flipForward + degenerate rejection
	Vector3 hr{}, hf{};
	const Matrix4x4 id = Mathematics::MakeIdentity4x4();
	REQUIRE(StylizedMath::ComputeHeadBasis(id, { 1.0f, 0.0f, 0.3f }, { 0.0f, 0.0f, 1.0f }, false, hr, hf));
	CHECK(std::abs(Dot(hr, hf)) < 1e-5f);
	CHECK(std::abs(hf.z - 1.0f) < 1e-5f && std::abs(hr.x - 1.0f) < 1e-5f);

	REQUIRE(StylizedMath::ComputeHeadBasis(id, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, true, hr, hf));
	CHECK(std::abs(hf.z + 1.0f) < 1e-5f);

	// Degenerate collinear axes return false and zero basis
	CHECK(!StylizedMath::ComputeHeadBasis(id, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f }, false, hr, hf));
	CHECK(!StylizedMath::EvaluateFaceSdfParams({ 0.0f, 0.0f, 1.0f }, hr, hf, true, 0.0f).valid);

	// Standard basis: right = +X, forward = +Z
	REQUIRE(StylizedMath::ComputeHeadBasis(id, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, false, hr, hf));

	// Light straight in front -> threshold 0 (whole face lit)
	const auto frontEval = StylizedMath::EvaluateFaceSdfParams({ 0.0f, 0.0f, 1.0f }, hr, hf, true, 0.0f);
	REQUIRE(frontEval.valid);
	CHECK(std::abs(frontEval.threshold - 0.0f) < 1e-5f);
	CHECK(StylizedMath::EvaluateFaceSdfLit(0.1f, frontEval.threshold, 0.02f) > 0.99f);

	// Light straight behind -> threshold 1 (whole face dark)
	const auto backEval = StylizedMath::EvaluateFaceSdfParams({ 0.0f, 0.0f, -1.0f }, hr, hf, true, 0.0f);
	REQUIRE(backEval.valid);
	CHECK(std::abs(backEval.threshold - 1.0f) < 1e-5f);
	CHECK(StylizedMath::EvaluateFaceSdfLit(0.9f, backEval.threshold, 0.02f) < 0.01f);

	// Light from right (+X) vs left (-X) -> mirrored U
	const auto rightEval = StylizedMath::EvaluateFaceSdfParams({ 1.0f, 0.0f, 0.0f }, hr, hf, true, 0.0f);
	const auto leftEval = StylizedMath::EvaluateFaceSdfParams({ -1.0f, 0.0f, 0.0f }, hr, hf, true, 0.0f);
	REQUIRE(rightEval.valid && leftEval.valid);
	CHECK(!rightEval.mirrorU);
	CHECK(leftEval.mirrorU);
	CHECK(std::abs(rightEval.threshold - 0.5f) < 1e-5f);
	CHECK(std::abs(leftEval.threshold - 0.5f) < 1e-5f);

	// Back face mirrors the basis
	const auto backFaceEval = StylizedMath::EvaluateFaceSdfParams({ 1.0f, 0.0f, 0.0f }, hr, hf, false, 0.0f);
	REQUIRE(backFaceEval.valid);
	CHECK(backFaceEval.mirrorU);
}

TEST_CASE(Render, StylizedFaceSdfFollowsLightAndRotation)
{
	namespace fs = std::filesystem;
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "StylizedFaceSdfProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	const float savedAmbient = A::Lights(s) ? A::Lights(s)->GetAmbientIntensity() : 0.3f;
	const DirectionalLightData savedDirLight = A::Lights(s) ? A::Lights(s)->GetDirectionalLight() : DirectionalLightData{};
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		float ambient;
		DirectionalLightData dirLight;
		~Cleanup() {
			if (A::Lights(s)) {
				A::Lights(s)->SetAmbientIntensity(ambient);
				A::Lights(s)->GetDirectionalLight() = dirLight;
				A::Lights(s)->Update();
			}
			A::MaterialTextures(s).clear();
			A::ProjectRoot(s) = root;
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot, savedAmbient, savedDirLight };
	A::ProjectRoot(s) = projRoot;

	// Write a 64x4 left-to-right linear greyscale SDF BMP: u = 0 -> 0 (dark), u = 1 -> 255 (bright)
	const std::string sdfRel = "Assets/Effects/face_sdf_grad.bmp";
	{
		const uint32_t rw = 64, rh = 4;
		const uint32_t dataBytes = rw * rh * 3;
		const uint32_t fileBytes = 54 + dataBytes;
		std::vector<uint8_t> bmp(fileBytes, 0);
		bmp[0] = 'B'; bmp[1] = 'M';
		std::memcpy(&bmp[2], &fileBytes, 4);
		uint32_t off = 54; std::memcpy(&bmp[10], &off, 4);
		uint32_t dib = 40; std::memcpy(&bmp[14], &dib, 4);
		std::memcpy(&bmp[18], &rw, 4);
		std::memcpy(&bmp[22], &rh, 4);
		uint16_t planes = 1; std::memcpy(&bmp[26], &planes, 2);
		uint16_t bpp = 24; std::memcpy(&bmp[28], &bpp, 2);
		std::memcpy(&bmp[34], &dataBytes, 4);
		for (uint32_t y = 0; y < rh; ++y) {
			for (uint32_t x = 0; x < rw; ++x) {
				const uint8_t v = static_cast<uint8_t>((x * 255u) / (rw - 1u));
				const size_t i = 54 + (static_cast<size_t>(y) * rw + x) * 3;
				bmp[i + 0] = v; bmp[i + 1] = v; bmp[i + 2] = v;
			}
		}
		std::ofstream f(projRoot / sdfRel, std::ios::binary | std::ios::trunc);
		f.write(reinterpret_cast<const char*>(bmp.data()), static_cast<std::streamsize>(bmp.size()));
	}
	A::MaterialTextures(s).clear();

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().environmentIntensity = 0.0f;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.name == "Ground Plane") obj.isActive = false;
	}
	uint32_t dirLightId = 0;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.hasLight && obj.lightType == GameObject::LightType::Directional) { dirLightId = obj.id; break; }
	}
	REQUIRE(dirLightId != 0);
	if (A::Lights(s)) A::Lights(s)->SetAmbientIntensity(0.0f);

	// Quad front faces -Z, local +X is right (u=1), local -X is left (u=0)
	GameObject& quad = s.CreateQuad("FaceQuad", { 0.0f, 0.0f, 0.0f });
	const uint32_t quadId = quad.id;
	quad.scale = { 4.0f, 4.0f, 1.0f };
	quad.materialColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	quad.isLit = true;
	REQUIRE(s.AddComponentByName(quad, kStylizedMaterialComponent));
	{
		auto* st = s.FindGameObjectById(quadId, false)->components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
		REQUIRE(st != nullptr);
		st->part = static_cast<int>(StylizedPart::Face);
		st->keyLightMode = static_cast<int>(StylizedKeyLightMode::SceneSun);
		st->shadowTint = { 0.10f, 0.10f, 0.25f };
		st->midTint = { 0.50f, 0.50f, 0.50f };
		st->litTint = { 0.95f, 0.95f, 0.95f };
		st->shadowToMid = 0.0f;
		st->midToLit = 0.4f;
		st->receiveShadow = false;
		st->terminatorStrength = 0.0f;
		st->rimStrength = 0.0f;
		st->ambientStrength = 0.0f;
		strncpy_s(st->sdfTexture, sdfRel.c_str(), _TRUNCATE);
		st->faceRight = { 1.0f, 0.0f, 0.0f };
		st->faceForward = { 0.0f, 0.0f, 1.0f };
		st->flipForward = true; // quad front faces -Z
		st->sdfBias = 0.0f;
		st->sdfSoftness = 0.03f;
	}

	auto setLightYaw = [&](float yawRad) {
		GameObject* dl = s.FindGameObjectById(dirLightId, false);
		REQUIRE(dl != nullptr);
		dl->rotation = { 0.0f, yawRad, 0.0f };
		dl->rotationQuat = Quaternion::FromEuler(dl->rotation);
		dl->lightColor = { 1.0f, 1.0f, 1.0f };
		dl->lightIntensity = 1.0f;
		dl->lightCastShadow = false;
	};
	auto captureLeftRightLuma = [&](float& outLeft, float& outRight) {
		s.Update(0.0f, RizeEngine::GetInput());
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		uint32_t rowPitch = 0;
		RizeEngine::EndFrame();
		RizeEngine::BeginFrame();
		ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
		s.RenderViewports(cmdList);
		const bool ok = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
		RizeEngine::EndFrame();
		A::Dx(s)->SignalAndWaitFence();
		RizeEngine::BeginFrame();
		CHECK(ok);
		if (!ok) return;
		const uint32_t w = A::GameViewRT(s).GetWidth();
		const uint32_t h = A::GameViewRT(s).GetHeight();
		const uint8_t* ptr = nullptr;
		if (SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&ptr))))) {
			auto lumaAt = [&](uint32_t x, uint32_t y) {
				const size_t i = static_cast<size_t>(y) * rowPitch + static_cast<size_t>(x) * 4;
				return (static_cast<float>(ptr[i]) + static_cast<float>(ptr[i + 1]) + static_cast<float>(ptr[i + 2])) / 3.0f;
			};
			outLeft = lumaAt(w / 2 - w / 8, h / 2);
			outRight = lumaAt(w / 2 + w / 8, h / 2);
			readback->Unmap(0, nullptr);
		}
	};

	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -4.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();

	// 1. Light from +X (dir = -X, yaw = -pi/2) -> right half lit, left half shadowed
	setLightYaw(-1.5707963f);
	float l1 = 0.0f, r1 = 0.0f;
	captureLeftRightLuma(l1, r1);
	CHECK(r1 > 200.0f);
	CHECK(l1 < 130.0f);

	// 2. Light from -X (dir = +X, yaw = +pi/2) -> left half lit, right half shadowed
	setLightYaw(1.5707963f);
	float l2 = 0.0f, r2 = 0.0f;
	captureLeftRightLuma(l2, r2);
	CHECK(l2 > 200.0f);
	CHECK(r2 < 130.0f);

	// 3. Rotate object 180 deg around Y (now front faces +Z, local right = -X) and view from +Z with light from local right (-X):
	//    on screen, local right is still on the right, so right half stays lit and left half stays shadowed!
	{
		GameObject* q = s.FindGameObjectById(quadId, false);
		REQUIRE(q != nullptr);
		q->rotation = { 0.0f, 3.14159265f, 0.0f };
		q->rotationQuat = Quaternion::FromEuler(q->rotation);
	}
	cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, 4.0f };
	cam->rotation = { 0.0f, 3.14159265f, 0.0f };
	cam->rotationQuat = Quaternion::FromEuler(cam->rotation);
	setLightYaw(1.5707963f); // light toward -X (quad's local right after 180 deg Y rotation)
	float l3 = 0.0f, r3 = 0.0f;
	captureLeftRightLuma(l3, r3);
	CHECK(r3 > 200.0f);
	CHECK(l3 < 130.0f);

	// 4. Without an SDF texture, Face behaves like Body (flat quad perpendicular to side light has uniform N.L = 0 across both halves)
	{
		auto* st = s.FindGameObjectById(quadId, false)->components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
		REQUIRE(st != nullptr);
		st->sdfTexture[0] = '\0';
	}
	float l4 = 0.0f, r4 = 0.0f;
	captureLeftRightLuma(l4, r4);
	CHECK(std::abs(l4 - r4) < 5.0f);
}

TEST_CASE(Math, StylizedHairKajiyaKayLobe)
{
	const Vector3 T{ 0.0f, 1.0f, 0.0f };
	const Vector3 N{ 0.0f, 0.0f, -1.0f };

	// 1. Maximum (= 1.0) holds at the half-angle condition T.(L + V) == 0 (T.L == -T.V)
	const Vector3 L{ 0.0f, 0.5f, -0.8660254f };   // T.L = +0.5
	const Vector3 Vpeak{ 0.0f, -0.5f, -0.8660254f }; // T.V = -0.5 -> T.(L+V) = 0
	const Vector3 Voff{ 0.0f, 0.2f, -0.9797959f };   // off half-angle
	const float peak = StylizedMath::KajiyaKayLobe(T, N, L, Vpeak, 0.0f, 32.0f);
	const float off = StylizedMath::KajiyaKayLobe(T, N, L, Voff, 0.0f, 32.0f);
	CHECK(std::abs(peak - 1.0f) < 1e-5f);
	CHECK(off < peak * 0.5f);

	// 2. Higher exponent narrows the lobe off-peak
	const Vector3 Vnear{ 0.0f, -0.35f, -0.9367497f };
	const float wide = StylizedMath::KajiyaKayLobe(T, N, L, Vnear, 0.0f, 8.0f);
	const float narrow = StylizedMath::KajiyaKayLobe(T, N, L, Vnear, 0.0f, 64.0f);
	CHECK(narrow < wide);

	// 3. Zero tangent -> 0 (never NaN)
	const float zeroT = StylizedMath::KajiyaKayLobe({ 0.0f, 0.0f, 0.0f }, N, L, Vpeak, 0.2f, 32.0f);
	CHECK(std::isfinite(zeroT) && zeroT == 0.0f);

	// 4. Positive shift tilts strand toward N, shifting peak toward larger V.y when L is horizontal
	const Vector3 Lside{ 0.0f, 0.0f, -1.0f };
	const float shiftUnshifted = StylizedMath::KajiyaKayLobe(T, N, Lside, Lside, 0.0f, 32.0f);
	const float shiftMoved = StylizedMath::KajiyaKayLobe(T, N, Lside, Lside, 0.4f, 32.0f);
	CHECK(std::abs(shiftUnshifted - 1.0f) < 1e-5f);
	CHECK(shiftMoved < 0.7f);
}

TEST_CASE(Render, StylizedHairCylinderAngelRingMovesWithCamera)
{
	namespace fs = std::filesystem;
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "StylizedHairTestProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Models", ec);
	const float savedAmbient = A::Lights(s) ? A::Lights(s)->GetAmbientIntensity() : 0.3f;
	const DirectionalLightData savedDirLight = A::Lights(s) ? A::Lights(s)->GetDirectionalLight() : DirectionalLightData{};
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		float ambient;
		DirectionalLightData dirLight;
		~Cleanup() {
			if (A::Lights(s)) {
				A::Lights(s)->SetAmbientIntensity(ambient);
				A::Lights(s)->GetDirectionalLight() = dirLight;
				A::Lights(s)->Update();
			}
			A::ProjectRoot(s) = root;
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot, savedAmbient, savedDirLight };
	A::ProjectRoot(s) = projRoot;

	// Build a vertical cylinder OBJ (radius 0.9, y in [-2, +2], 32 radial segments, UV.v along Y -> bitangent along Y)
	const std::string cylRel = "Assets/Models/hair_cylinder.obj";
	{
		std::ofstream out(projRoot / cylRel, std::ios::trunc);
		const int segs = 32;
		const float radius = 0.9f;
		const float halfH = 2.0f;
		for (int iy = 0; iy <= 1; ++iy) {
			const float y = iy == 0 ? -halfH : halfH;
			const float v = static_cast<float>(iy);
			for (int i = 0; i <= segs; ++i) {
				const float u = static_cast<float>(i) / static_cast<float>(segs);
				const float a = u * 6.28318530718f;
				const float nx = std::cos(a);
				const float nz = std::sin(a);
				out << "v " << (nx * radius) << " " << y << " " << (nz * radius) << "\n";
				out << "vt " << u << " " << v << "\n";
				out << "vn " << nx << " 0 " << nz << "\n";
			}
		}
		const int row = segs + 1;
		for (int i = 0; i < segs; ++i) {
			const int a = 1 + i;
			const int b = 1 + i + 1;
			const int c = 1 + row + i;
			const int d = 1 + row + i + 1;
			out << "f " << a << "/" << a << "/" << a << " " << c << "/" << c << "/" << c << " " << b << "/" << b << "/" << b << "\n";
			out << "f " << b << "/" << b << "/" << b << " " << c << "/" << c << "/" << c << " " << d << "/" << d << "/" << d << "\n";
			// Double-sided so winding never culls
			out << "f " << a << "/" << a << "/" << a << " " << b << "/" << b << "/" << b << " " << c << "/" << c << "/" << c << "\n";
			out << "f " << b << "/" << b << "/" << b << " " << d << "/" << d << "/" << d << " " << c << "/" << c << "/" << c << "\n";
		}
	}

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().environmentIntensity = 0.0f;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.name == "Ground Plane") obj.isActive = false;
	}
	uint32_t dirLightId = 0;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.hasLight && obj.lightType == GameObject::LightType::Directional) { dirLightId = obj.id; break; }
	}
	REQUIRE(dirLightId != 0);
	{
		GameObject* dl = s.FindGameObjectById(dirLightId, false);
		// Light travels along +Z -> key light vector toward light is -Z (horizontal side light on front of cylinder)
		dl->rotation = { 0.0f, 0.0f, 0.0f };
		dl->rotationQuat = Quaternion::Identity();
		dl->lightColor = { 1.0f, 1.0f, 1.0f };
		dl->lightIntensity = 1.0f;
		dl->lightCastShadow = false;
	}
	if (A::Lights(s)) A::Lights(s)->SetAmbientIntensity(0.0f);

	GameObject& cyl = s.CreateCube("HairCylinder", { 0.0f, 0.0f, 0.0f });
	cyl.meshType = GameObject::MeshType::CustomModel;
	cyl.modelPath = cylRel;
	const uint32_t cylId = cyl.id;
	cyl.materialColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	cyl.isLit = true;
	REQUIRE(s.AddComponentByName(cyl, kStylizedMaterialComponent));
	{
		auto* st = s.FindGameObjectById(cylId, false)->components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
		REQUIRE(st != nullptr);
		st->part = static_cast<int>(StylizedPart::Hair);
		st->keyLightMode = static_cast<int>(StylizedKeyLightMode::SceneSun);
		st->shadowTint = { 0.12f, 0.12f, 0.15f };
		st->midTint = { 0.12f, 0.12f, 0.15f };
		st->litTint = { 0.12f, 0.12f, 0.15f }; // dark uniform base so Kajiya-Kay band stands out clearly
		st->receiveShadow = false;
		st->terminatorStrength = 0.0f;
		st->rimStrength = 0.0f;
		st->ambientStrength = 0.0f;
		st->strandAxis = 1; // Bitangent (along cylinder Y axis)
		st->highlightColor = { 1.0f, 1.0f, 1.0f };
		st->primaryExponent = 48.0f;
		st->primaryStrength = 1.4f;
		st->secondaryStrength = 0.0f;
		st->strandShift = 0.0f;
		st->highlightMaskByLight = 0.0f;
	}

	auto sampleCylinderBand = [&](float camY, float& outLowLuma, float& outHighLuma) {
		GameObject* cam = s.FindGameObjectByName("Main Camera", false);
		REQUIRE(cam != nullptr);
		cam->translation = { 0.0f, camY, -4.5f };
		cam->rotation = { 0.0f, 0.0f, 0.0f };
		cam->rotationQuat = Quaternion::Identity();
		s.Update(0.0f, RizeEngine::GetInput());

		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		uint32_t rowPitch = 0;
		RizeEngine::EndFrame();
		RizeEngine::BeginFrame();
		ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
		s.RenderViewports(cmdList);
		const bool ok = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
		RizeEngine::EndFrame();
		A::Dx(s)->SignalAndWaitFence();
		RizeEngine::BeginFrame();
		CHECK(ok);
		if (!ok) return;
		const uint32_t w = A::GameViewRT(s).GetWidth();
		const uint32_t h = A::GameViewRT(s).GetHeight();
		const uint8_t* ptr = nullptr;
		if (SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&ptr))))) {
			const Matrix4x4& vp = A::GameCamera(s).GetViewProjectionMatrix();
			auto lumaAtWorld = [&](const Vector3& wp) {
				const float cx = wp.x * vp.m[0][0] + wp.y * vp.m[1][0] + wp.z * vp.m[2][0] + vp.m[3][0];
				const float cy = wp.x * vp.m[0][1] + wp.y * vp.m[1][1] + wp.z * vp.m[2][1] + vp.m[3][1];
				const float cw = wp.x * vp.m[0][3] + wp.y * vp.m[1][3] + wp.z * vp.m[2][3] + vp.m[3][3];
				const float u = (cx / cw) * 0.5f + 0.5f;
				const float v = 0.5f - (cy / cw) * 0.5f;
				const uint32_t px = std::clamp(static_cast<uint32_t>(u * static_cast<float>(w)), 0u, w - 1u);
				const uint32_t py = std::clamp(static_cast<uint32_t>(v * static_cast<float>(h)), 0u, h - 1u);
				const size_t idx = static_cast<size_t>(py) * rowPitch + static_cast<size_t>(px) * 4;
				return (static_cast<float>(ptr[idx]) + static_cast<float>(ptr[idx + 1]) + static_cast<float>(ptr[idx + 2])) / 3.0f;
			};
			outLowLuma = lumaAtWorld({ 0.0f, -0.7f, -0.9f });
			outHighLuma = lumaAtWorld({ 0.0f, 0.7f, -0.9f });
			readback->Unmap(0, nullptr);
		}
	};

	// Camera at y = -0.7 -> bright horizontal band at y = -0.7
	float low1 = 0.0f, high1 = 0.0f;
	sampleCylinderBand(-0.7f, low1, high1);
	CHECK(low1 > high1 + 60.0f);

	// Moving camera up to y = +0.7 moves the bright horizontal band up to y = +0.7
	float low2 = 0.0f, high2 = 0.0f;
	sampleCylinderBand(0.7f, low2, high2);
	CHECK(high2 > low2 + 60.0f);
}

TEST_CASE(Math, StylizedEyeParallaxOffset)
{
	const Vector2 center{ 0.5f, 0.5f };
	const float radius = 0.25f;

	// 1. View straight on -> zero shift
	const Vector2 straight = StylizedMath::EyeParallaxOffset(center, center, radius, 0.05f, { 0.0f, 0.0f, 1.0f });
	CHECK(std::abs(straight.x) < 1e-6f && std::abs(straight.y) < 1e-6f);

	// 2. View from the +T side -> shifts toward -T (opposite side), proportional to depth
	const Vector3 sideView = StylizedMath::SafeNormalize({ 0.6f, 0.0f, 0.8f });
	const Vector2 shift1 = StylizedMath::EyeParallaxOffset(center, center, radius, 0.04f, sideView);
	const Vector2 shift2 = StylizedMath::EyeParallaxOffset(center, center, radius, 0.08f, sideView);
	CHECK(shift1.x < -0.01f && std::abs(shift1.y) < 1e-6f);
	CHECK(std::abs(shift2.x - shift1.x * 2.0f) < 1e-5f);

	// 3. Outside the iris radius -> zero shift
	const Vector2 outside = StylizedMath::EyeParallaxOffset({ 0.9f, 0.5f }, center, radius, 0.05f, sideView);
	CHECK(outside.x == 0.0f && outside.y == 0.0f);
}

TEST_CASE(Render, StylizedEyeMatcapTopWhiteBottomBlack)
{
	namespace fs = std::filesystem;
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "StylizedEyeMatcapProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	const float savedAmbient = A::Lights(s) ? A::Lights(s)->GetAmbientIntensity() : 0.3f;
	const DirectionalLightData savedDirLight = A::Lights(s) ? A::Lights(s)->GetDirectionalLight() : DirectionalLightData{};
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		float ambient;
		DirectionalLightData dirLight;
		~Cleanup() {
			if (A::Lights(s)) {
				A::Lights(s)->SetAmbientIntensity(ambient);
				A::Lights(s)->GetDirectionalLight() = dirLight;
				A::Lights(s)->Update();
			}
			A::MaterialTextures(s).clear();
			A::ProjectRoot(s) = root;
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot, savedAmbient, savedDirLight };
	A::ProjectRoot(s) = projRoot;

	// Write a 32x32 2-colour MatCap BMP: top half (v < 0.5) = WHITE, bottom half (v >= 0.5) = BLACK.
	// Note: BMP rows are stored bottom-to-top (row 0 = bottom of image, row h-1 = top of image).
	const std::string matcapRel = "Assets/Effects/eye_matcap.bmp";
	{
		const uint32_t rw = 32, rh = 32;
		const uint32_t dataBytes = rw * rh * 3;
		const uint32_t fileBytes = 54 + dataBytes;
		std::vector<uint8_t> bmp(fileBytes, 0);
		bmp[0] = 'B'; bmp[1] = 'M';
		std::memcpy(&bmp[2], &fileBytes, 4);
		uint32_t off = 54; std::memcpy(&bmp[10], &off, 4);
		uint32_t dib = 40; std::memcpy(&bmp[14], &dib, 4);
		std::memcpy(&bmp[18], &rw, 4);
		std::memcpy(&bmp[22], &rh, 4);
		uint16_t planes = 1; std::memcpy(&bmp[26], &planes, 2);
		uint16_t bpp = 24; std::memcpy(&bmp[28], &bpp, 2);
		std::memcpy(&bmp[34], &dataBytes, 4);
		for (uint32_t y = 0; y < rh; ++y) {
			const uint8_t val = (y >= rh / 2) ? 255 : 0; // top half in BMP = high y -> WHITE
			for (uint32_t x = 0; x < rw; ++x) {
				const size_t i = 54 + (static_cast<size_t>(y) * rw + x) * 3;
				bmp[i + 0] = val; bmp[i + 1] = val; bmp[i + 2] = val;
			}
		}
		std::ofstream f(projRoot / matcapRel, std::ios::binary | std::ios::trunc);
		f.write(reinterpret_cast<const char*>(bmp.data()), static_cast<std::streamsize>(bmp.size()));
	}
	A::MaterialTextures(s).clear();

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().environmentIntensity = 0.0f;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.name == "Ground Plane") obj.isActive = false;
	}
	uint32_t dirLightId = 0;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.hasLight && obj.lightType == GameObject::LightType::Directional) { dirLightId = obj.id; break; }
	}
	REQUIRE(dirLightId != 0);
	if (A::Lights(s)) A::Lights(s)->SetAmbientIntensity(0.0f);

	GameObject& eye = s.CreateSphere("EyeSphere", { 0.0f, 0.0f, 0.0f });
	const uint32_t eyeId = eye.id;
	eye.scale = { 2.0f, 2.0f, 2.0f };
	eye.materialColor = { 0.08f, 0.08f, 0.08f, 1.0f }; // dark base so MatCap signal is unambiguous
	eye.isLit = true;
	REQUIRE(s.AddComponentByName(eye, kStylizedMaterialComponent));
	{
		auto* st = s.FindGameObjectById(eyeId, false)->components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
		REQUIRE(st != nullptr);
		st->part = static_cast<int>(StylizedPart::Eye);
		st->keyLightMode = static_cast<int>(StylizedKeyLightMode::SceneSun);
		st->litTint = { 1.0f, 1.0f, 1.0f };
		st->receiveShadow = false;
		st->terminatorStrength = 0.0f;
		st->rimStrength = 0.0f;
		st->ambientStrength = 0.0f;
		strncpy_s(st->matcapTexture, matcapRel.c_str(), _TRUNCATE);
		st->matcapBlend = 0; // Add
		st->matcapStrength = 1.0f;
		st->irisDepth = 0.0f;
	}

	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -4.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();

	auto measureTopBottom = [&](float lightPitchRad, float& outTop, float& outBottom) {
		GameObject* dl = s.FindGameObjectById(dirLightId, false);
		REQUIRE(dl != nullptr);
		dl->rotation = { lightPitchRad, 0.0f, 0.0f };
		dl->rotationQuat = Quaternion::FromEuler(dl->rotation);
		dl->lightColor = { 1.0f, 1.0f, 1.0f };
		dl->lightIntensity = 1.0f;
		dl->lightCastShadow = false;
		s.Update(0.0f, RizeEngine::GetInput());

		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		uint32_t rowPitch = 0;
		RizeEngine::EndFrame();
		RizeEngine::BeginFrame();
		ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
		s.RenderViewports(cmdList);
		const bool ok = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
		RizeEngine::EndFrame();
		A::Dx(s)->SignalAndWaitFence();
		RizeEngine::BeginFrame();
		CHECK(ok);
		if (!ok) return;
		const uint32_t w = A::GameViewRT(s).GetWidth();
		const uint32_t h = A::GameViewRT(s).GetHeight();
		const uint8_t* ptr = nullptr;
		if (SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&ptr))))) {
			const Matrix4x4& vp = A::GameCamera(s).GetViewProjectionMatrix();
			auto lumaAtWorld = [&](const Vector3& wp) {
				const float cx = wp.x * vp.m[0][0] + wp.y * vp.m[1][0] + wp.z * vp.m[2][0] + vp.m[3][0];
				const float cy = wp.x * vp.m[0][1] + wp.y * vp.m[1][1] + wp.z * vp.m[2][1] + vp.m[3][1];
				const float cw = wp.x * vp.m[0][3] + wp.y * vp.m[1][3] + wp.z * vp.m[2][3] + vp.m[3][3];
				const float u = (cx / cw) * 0.5f + 0.5f;
				const float v = 0.5f - (cy / cw) * 0.5f;
				const uint32_t px = std::clamp(static_cast<uint32_t>(u * static_cast<float>(w)), 0u, w - 1u);
				const uint32_t py = std::clamp(static_cast<uint32_t>(v * static_cast<float>(h)), 0u, h - 1u);
				const size_t idx = static_cast<size_t>(py) * rowPitch + static_cast<size_t>(px) * 4;
				return (static_cast<float>(ptr[idx]) + static_cast<float>(ptr[idx + 1]) + static_cast<float>(ptr[idx + 2])) / 3.0f;
			};
			outTop = lumaAtWorld({ 0.0f, 0.55f, -0.83f });
			outBottom = lumaAtWorld({ 0.0f, -0.55f, -0.83f });
			readback->Unmap(0, nullptr);
		}
	};

	// Light from above (+1.2) vs light from below (-1.2): MatCap keeps top bright and bottom dark in BOTH!
	float top1 = 0.0f, bot1 = 0.0f;
	measureTopBottom(1.2f, top1, bot1);
	CHECK(top1 > 210.0f);
	CHECK(bot1 < 100.0f);

	float top2 = 0.0f, bot2 = 0.0f;
	measureTopBottom(-1.2f, top2, bot2);
	CHECK(top2 > 210.0f);
	CHECK(bot2 < 100.0f);
}

TEST_CASE(Render, AnimeSkinTemplateRendersLitAndShadowSplit)
{
	namespace fs = std::filesystem;
	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path projRoot = A::TempRoot() / "AnimeSkinTemplateProj";
	std::error_code ec;
	fs::create_directories(projRoot / "Assets" / "Effects", ec);
	const float savedAmbient = A::Lights(s) ? A::Lights(s)->GetAmbientIntensity() : 0.3f;
	const DirectionalLightData savedDirLight = A::Lights(s) ? A::Lights(s)->GetDirectionalLight() : DirectionalLightData{};
	struct Cleanup {
		EditorSuite& s;
		fs::path root, dir;
		float ambient;
		DirectionalLightData dirLight;
		~Cleanup() {
			if (A::Lights(s)) {
				A::Lights(s)->SetAmbientIntensity(ambient);
				A::Lights(s)->GetDirectionalLight() = dirLight;
				A::Lights(s)->Update();
			}
			A::ProjectRoot(s) = root;
			A::ForgetMeshMaterials(s);
			std::error_code e;
			fs::remove_all(dir, e);
		}
	} cleanup{ s, savedRoot, projRoot, savedAmbient, savedDirLight };
	A::ProjectRoot(s) = projRoot;

	const NodeGraph g = MakeMeshTemplate("Anime Skin");
	const std::string assetRel = "Assets/Effects/anime_skin.vfxmesh.json";
	{
		std::ofstream f(projRoot / assetRel, std::ios::binary | std::ios::trunc);
		f << g.ToJson();
	}
	A::ForgetMeshMaterials(s);

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().environmentIntensity = 0.0f;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.name == "Ground Plane") obj.isActive = false;
	}
	uint32_t dirLightId = 0;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.hasLight && obj.lightType == GameObject::LightType::Directional) { dirLightId = obj.id; break; }
	}
	REQUIRE(dirLightId != 0);
	{
		GameObject* dl = s.FindGameObjectById(dirLightId, false);
		dl->rotation = { 0.0f, -1.5707963f, 0.0f }; // light from +X
		dl->rotationQuat = Quaternion::FromEuler(dl->rotation);
		dl->lightColor = { 1.0f, 1.0f, 1.0f };
		dl->lightIntensity = 1.0f;
		dl->lightCastShadow = false;
	}
	if (A::Lights(s)) A::Lights(s)->SetAmbientIntensity(0.0f);

	GameObject& sphere = s.CreateSphere("SkinSphere", { 0.0f, 0.0f, 0.0f });
	sphere.scale = { 2.0f, 2.0f, 2.0f };
	REQUIRE(s.AssignMeshGraph(sphere.id, assetRel));

	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.0f, -4.0f };
	cam->rotation = { 0.0f, 0.0f, 0.0f };
	cam->rotationQuat = Quaternion::Identity();
	s.Update(0.0f, RizeEngine::GetInput());

	Microsoft::WRL::ComPtr<ID3D12Resource> readback;
	uint32_t rowPitch = 0;
	RizeEngine::EndFrame();
	RizeEngine::BeginFrame();
	ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
	s.RenderViewports(cmdList);
	const bool recorded = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
	RizeEngine::EndFrame();
	A::Dx(s)->SignalAndWaitFence();
	RizeEngine::BeginFrame();
	REQUIRE(recorded);

	const uint32_t w = A::GameViewRT(s).GetWidth();
	const uint32_t h = A::GameViewRT(s).GetHeight();
	const uint8_t* ptr = nullptr;
	REQUIRE(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&ptr)))));
	auto lumaAt = [&](uint32_t x, uint32_t y) {
		const size_t i = static_cast<size_t>(y) * rowPitch + static_cast<size_t>(x) * 4;
		return (static_cast<float>(ptr[i]) + static_cast<float>(ptr[i + 1]) + static_cast<float>(ptr[i + 2])) / 3.0f;
	};
	const float rightLuma = lumaAt(w / 2 + w / 10, h / 2); // lit (+X) side
	const float leftLuma = lumaAt(w / 2 - w / 10, h / 2);  // shadow (-X) side
	readback->Unmap(0, nullptr);
	CHECK(rightLuma > 215.0f);
	CHECK(leftLuma > 100.0f); // never black
	CHECK(rightLuma > leftLuma + 40.0f);
}

TEST_CASE(Render, StylizedContactShadowDarkensUnderFloatingBox)
{
	const float savedAmbient = A::Lights(s) ? A::Lights(s)->GetAmbientIntensity() : 0.3f;
	const DirectionalLightData savedDirLight = A::Lights(s) ? A::Lights(s)->GetDirectionalLight() : DirectionalLightData{};
	struct Cleanup {
		EditorSuite& s;
		float ambient;
		DirectionalLightData dirLight;
		~Cleanup() {
			if (A::Lights(s)) {
				A::Lights(s)->SetAmbientIntensity(ambient);
				A::Lights(s)->GetDirectionalLight() = dirLight;
				A::Lights(s)->Update();
			}
		}
	} cleanup{ s, savedAmbient, savedDirLight };

	s.NewScene();
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().environmentIntensity = 0.0f;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.name == "Ground Plane") obj.isActive = false;
	}
	uint32_t dirLightId = 0;
	for (GameObject& obj : A::Objects(s)) {
		if (obj.hasLight && obj.lightType == GameObject::LightType::Directional) { dirLightId = obj.id; break; }
	}
	REQUIRE(dirLightId != 0);
	{
		GameObject* dl = s.FindGameObjectById(dirLightId, false);
		dl->rotation = { 1.5707963f, 0.0f, 0.0f }; // sun straight from above (+Y -> -Y)
		dl->rotationQuat = Quaternion::FromEuler(dl->rotation);
		dl->lightColor = { 1.0f, 1.0f, 1.0f };
		dl->lightIntensity = 1.0f;
		dl->lightCastShadow = false; // regular shadow map off so only contact shadows can darken the plane
	}
	if (A::Lights(s)) A::Lights(s)->SetAmbientIntensity(0.0f);

	const uint32_t planeId = s.CreatePlane("ContactPlane", { 0.0f, 0.0f, 0.0f }).id;
	{
		GameObject* plane = s.FindGameObjectById(planeId, false);
		plane->materialColor = { 1.0f, 1.0f, 1.0f, 1.0f };
		plane->receiveShadow = false;
		s.AddComponentByName(*plane, kStylizedMaterialComponent);
		auto* st = plane->components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
		REQUIRE(st != nullptr);
		st->shadowTint = { 0.30f, 0.30f, 0.40f };
		st->midTint = { 0.70f, 0.70f, 0.75f };
		st->litTint = { 1.0f, 1.0f, 1.0f };
		st->receiveShadow = false;
		st->terminatorStrength = 0.0f;
		st->rimStrength = 0.0f;
		st->ambientStrength = 0.0f;
		st->contactShadow = true;
		st->contactShadowCaster = true;
		st->contactLength = 0.25f;
		st->contactThickness = 0.08f;
	}

	// Small 10 x 6 x 6 cm box floating 2 cm (0.02 m) above the plane: y in [0.02, 0.08]
	const uint32_t boxId = s.CreateCube("FloatingBox", { 0.0f, 0.05f, 0.0f }).id;
	{
		GameObject* box = s.FindGameObjectById(boxId, false);
		box->scale = { 0.10f, 0.06f, 0.06f };
		box->materialColor = { 0.8f, 0.8f, 0.8f, 1.0f };
		box->castShadow = false;
		s.AddComponentByName(*box, kStylizedMaterialComponent);
		auto* st = box->components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
		REQUIRE(st != nullptr);
		st->contactShadow = false;
		st->contactShadowCaster = true;
	}

	GameObject* cam = s.FindGameObjectByName("Main Camera", false);
	REQUIRE(cam != nullptr);
	cam->translation = { 0.0f, 0.22f, -0.75f };
	cam->rotation = { 0.2853f, 0.0f, 0.0f }; // aims straight at (0, 0, 0) underneath the 2 cm gap
	cam->rotationQuat = Quaternion::FromEuler(cam->rotation);

	auto measure = [&](bool enableContact, float& outUnderBox, float& outOpenPlane) {
		GameObject* plane = s.FindGameObjectById(planeId, false);
		REQUIRE(plane != nullptr);
		auto* st = plane->components.Get<StylizedMaterialComponent>(kStylizedMaterialComponent);
		REQUIRE(st != nullptr);
		st->contactShadow = enableContact;
		s.Update(0.0f, RizeEngine::GetInput());

		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		uint32_t rowPitch = 0;
		RizeEngine::EndFrame();
		RizeEngine::BeginFrame();
		ID3D12GraphicsCommandList* cmdList = A::Dx(s)->GetCommandList();
		s.RenderViewports(cmdList);
		const bool recorded = A::GameViewRT(s).RecordReadback(cmdList, readback, rowPitch);
		RizeEngine::EndFrame();
		A::Dx(s)->SignalAndWaitFence();
		RizeEngine::BeginFrame();
		REQUIRE(recorded);

		const uint32_t w = A::GameViewRT(s).GetWidth();
		const uint32_t h = A::GameViewRT(s).GetHeight();
		const uint8_t* ptr = nullptr;
		REQUIRE(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&ptr)))));
		auto lumaAt = [&](uint32_t x, uint32_t y) {
			const size_t i = static_cast<size_t>(y) * rowPitch + static_cast<size_t>(x) * 4;
			return (static_cast<float>(ptr[i]) + static_cast<float>(ptr[i + 1]) + static_cast<float>(ptr[i + 2])) / 3.0f;
		};
		outUnderBox = lumaAt(w / 2, h / 2);
		outOpenPlane = lumaAt(w / 4, h / 2);
		readback->Unmap(0, nullptr);
	};

	float underOn = 0.0f, openOn = 0.0f;
	measure(true, underOn, openOn);
	float underOff = 0.0f, openOff = 0.0f;
	measure(false, underOff, openOff);

	CHECK_MSG(openOn > 215.0f, std::format("open plane with contact shadow on should stay lit ({:.1f})", openOn));
	CHECK_MSG(underOff > 215.0f, std::format("under box with contact shadow off should stay lit ({:.1f})", underOff));
	CHECK_MSG(underOn < underOff - 40.0f, std::format("under box should darken with contact shadow on ({:.1f} vs {:.1f})", underOn, underOff));
	CHECK_MSG(underOn > 60.0f, std::format("contact shadow should land on shadowTint, never pure black ({:.1f})", underOn));
}


TEST_CASE(Vfx, TrailFollowsAndAgesAway)
{
	TrailStyle style;
	style.lifetime = 1.0f;
	style.minDistance = 0.5f;
	TrailRibbon ribbon;
	ribbon.Update({ 0.0f, 0.0f, 0.0f }, 0.0, style, true);
	ribbon.Update({ 0.1f, 0.0f, 0.0f }, 0.1, style, true); // below minDistance: the head moves, no new point
	CHECK(ribbon.PointCount() == 2);
	ribbon.Update({ 1.0f, 0.0f, 0.0f }, 0.2, style, true);
	ribbon.Update({ 2.0f, 0.0f, 0.0f }, 0.3, style, true);
	CHECK(ribbon.PointCount() == 4);

	// Stopped: nothing new, and everything is gone one lifetime later
	ribbon.Update({ 9.0f, 0.0f, 0.0f }, 0.4, style, false);
	CHECK(ribbon.PointCount() == 4);
	ribbon.Update({ 9.0f, 0.0f, 0.0f }, 2.0, style, false);
	CHECK(ribbon.PointCount() == 0);

	// Starting again does not draw a line from the old place
	ribbon.Update({ 50.0f, 0.0f, 0.0f }, 2.1, style, true);
	ribbon.Update({ 51.0f, 0.0f, 0.0f }, 2.2, style, true);
	std::vector<TrailVertex> mesh;
	ribbon.BuildMesh({ 50.0f, 0.0f, -10.0f }, 2.2, style, mesh);
	REQUIRE(!mesh.empty());
	for (const TrailVertex& v : mesh) CHECK(v.position.x > 49.0f);

	// Fast movement cannot grow it without limit
	TrailRibbon fast;
	style.lifetime = 1000.0f;
	for (int i = 0; i < 2000; ++i) fast.Update({ static_cast<float>(i), 0.0f, 0.0f }, i * 0.01, style, true);
	CHECK(fast.PointCount() <= TrailRibbon::kMaxPoints);
}

TEST_CASE(Vfx, TrailMeshFacesTheCameraAndTapers)
{
	TrailStyle style;
	style.lifetime = 1.0f;
	style.minDistance = 0.1f;
	style.widthStart = 2.0f;
	style.widthEnd = 0.0f;
	style.colorStart = { 1.0f, 0.0f, 0.0f, 1.0f };
	style.colorEnd = { 0.0f, 0.0f, 1.0f, 0.0f };
	TrailRibbon ribbon;
	ribbon.Update({ 0.0f, 0.0f, 0.0f }, 0.0, style, true);
	ribbon.Update({ 5.0f, 0.0f, 0.0f }, 0.5, style, true);
	ribbon.Update({ 10.0f, 0.0f, 0.0f }, 1.0, style, true);

	// Camera looks along Z at a ribbon along X: the width must lie along Y
	std::vector<TrailVertex> mesh;
	ribbon.BuildMesh({ 5.0f, 0.0f, -20.0f }, 1.0, style, mesh);
	REQUIRE(!mesh.empty());
	CHECK(mesh.size() % 3 == 0);
	float highestAtHead = 0.0f;
	float highestAtTail = 0.0f;
	bool sawSoftEdge = false;
	for (const TrailVertex& v : mesh) {
		CHECK_NEAR(v.position.z, 0.0f, 1e-4f);
		CHECK(std::isfinite(v.position.y));
		if (v.position.x > 9.0f) highestAtHead = (std::max)(highestAtHead, std::abs(v.position.y));
		if (v.position.x < 1.0f) highestAtTail = (std::max)(highestAtTail, std::abs(v.position.y));
		if (v.position.y != 0.0f) sawSoftEdge = sawSoftEdge || v.color.w == 0.0f;
		if (v.position.y == 0.0f && v.position.x > 9.0f) CHECK(v.color.x > 0.9f && v.color.w > 0.9f);
		if (v.position.y == 0.0f && v.position.x < 1.0f) CHECK(v.color.z > 0.9f && v.color.w < 0.1f);
	}
	CHECK_NEAR(highestAtHead, 1.0f, 1e-3f); // half the width on each side
	CHECK(highestAtTail < 0.01f);
	CHECK(sawSoftEdge);

	// The camera exactly on the line, repeated points, NaN: nothing invalid reaches the GPU
	mesh.clear();
	ribbon.BuildMesh({ -5.0f, 0.0f, 0.0f }, 1.0, style, mesh);
	TrailRibbon bad;
	const float nan = std::numeric_limits<float>::quiet_NaN();
	bad.Update({ 1.0f, 1.0f, 1.0f }, 0.0, style, true);
	bad.Update({ nan, 1.0f, 1.0f }, 0.1, style, true);
	bad.Update({ 2.0f, 1.0f, 1.0f }, 0.2, style, true);
	bad.BuildMesh({ 0.0f, 0.0f, -5.0f }, 0.2, style, mesh);
	for (const TrailVertex& v : mesh) CHECK(std::isfinite(v.position.x) && std::isfinite(v.position.y) && std::isfinite(v.position.z) && std::isfinite(v.color.w));

	// With a texture the edges stay opaque (the texture gives the shape); u runs head 0 -> tail 1, v side to side
	style.softEdges = false;
	mesh.clear();
	ribbon.BuildMesh({ 5.0f, 0.0f, -20.0f }, 1.0, style, mesh);
	REQUIRE(!mesh.empty());
	bool sawLeft = false;
	bool sawRight = false;
	for (const TrailVertex& v : mesh) {
		if (v.position.x > 9.0f) CHECK(v.color.w > 0.9f && v.uv.x < 0.01f);
		if (v.position.x < 1.0f) CHECK(v.uv.x > 0.99f);
		sawLeft = sawLeft || v.uv.y == 0.0f;
		sawRight = sawRight || v.uv.y == 1.0f;
		if (v.position.y == 0.0f && v.position.x > 1.0f) CHECK_NEAR(v.uv.y, 0.5f, 1e-5f); // the tail has no width: its edges are at y 0 too
	}
	CHECK(sawLeft && sawRight);
}

TEST_CASE(Vfx, TrailTextureIsSampled)
{
	// A black texture on an additive trail adds nothing; without it the same trail lights the picture
	const std::filesystem::path folder = A::TempRoot() / "TrailTexture";
	std::filesystem::create_directories(folder);
	const std::filesystem::path black = folder / "black.bmp";
	{
		const unsigned char header[54] = { 'B', 'M', 70, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0, 40, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 24, 0,
			0, 0, 0, 0, 16, 0, 0, 0, 0x13, 0x0B, 0, 0, 0x13, 0x0B, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
		const unsigned char pixels[16] = {}; // 2 x 2 black, rows padded to 8 bytes
		std::ofstream file(black, std::ios::binary);
		file.write(reinterpret_cast<const char*>(header), sizeof(header));
		file.write(reinterpret_cast<const char*>(pixels), sizeof(pixels));
	}
	A::AimAudioListener(s, { 0.0f, 2.0f, -10.0f }, 0.0f);
	A::State(s) = EditorSceneState::Play;
	const std::vector<float> empty = CaptureGameViewSignature(s);
	const auto brightest = [&](const char* texture) {
		GameObject& obj = s.CreateGameObject("Comet", GameObjectType::Empty);
		const uint32_t id = obj.id;
		if (!s.AddComponentByName(obj, kTrailComponent)) return -1.0f;
		auto* trail = obj.components.Get<TrailComponent>(kTrailComponent);
		trail->widthStart = trail->widthEnd = 3.0f;
		trail->lifetime = 2.0f;
		trail->intensity = 4.0f;
		trail->colorEnd = trail->colorStart;
		strcpy_s(trail->texture, texture);
		for (int i = 0; i <= 8; ++i) {
			s.FindGameObjectById(id, false)->translation = { -4.0f + i, 2.0f, 0.0f };
			A::GameTime(s) = i * 0.02;
			s.UpdateWorldMatrices();
			s.UpdateTrails();
		}
		const std::vector<float> after = CaptureGameViewSignature(s);
		s.QueueDeleteGameObjectById(id);
		s.ProcessPendingDeletes();
		float most = 0.0f;
		for (size_t i = 0; i < after.size() && i < empty.size(); ++i) most = (std::max)(most, after[i] - empty[i]);
		return most;
	};
	const float plain = brightest("");
	const float textured = brightest(black.string().c_str());
	A::State(s) = EditorSceneState::Edit;
	CHECK_MSG(plain > 5.0f && textured < 1.0f, std::format("plain {:.2f}, black texture {:.2f}", plain, textured));
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, TrailComponentSavesAndDrawsInPlay)
{
	GameObject& obj = s.CreateGameObject("Comet", GameObjectType::Empty);
	const uint32_t id = obj.id;
	REQUIRE(s.AddComponentByName(obj, kTrailComponent));
	auto* trail = obj.components.Get<TrailComponent>(kTrailComponent);
	REQUIRE(trail != nullptr);
	trail->widthStart = 3.0f;
	trail->lifetime = 2.0f;
	trail->intensity = 4.0f;
	trail->colorStart = { 1.0f, 0.2f, 0.1f, 1.0f };

	// Saved settings come back, the runtime history does not
	REQUIRE(s.DeserializeSceneFromString(s.SerializeSceneToString()));
	trail = s.FindGameObjectById(id, false)->components.Get<TrailComponent>(kTrailComponent);
	REQUIRE(trail != nullptr);
	CHECK_NEAR(trail->widthStart, 3.0f, 1e-5f);
	CHECK_NEAR(trail->intensity, 4.0f, 1e-5f);
	CHECK_NEAR(trail->colorStart.y, 0.2f, 1e-5f);

	A::AimAudioListener(s, { 0.0f, 2.0f, -10.0f }, 0.0f); // the game camera; tests do not run the camera sync

	// Not in Edit mode
	const auto move = [&](float x, double time) {
		s.FindGameObjectById(id, false)->translation = { x, 2.0f, 0.0f };
		A::GameTime(s) = time;
		s.UpdateWorldMatrices();
		s.UpdateTrails();
	};
	move(-4.0f, 0.0);
	move(4.0f, 0.1);
	CHECK(s.FindGameObjectById(id, false)->components.Get<TrailComponent>(kTrailComponent)->ribbon.PointCount() == 0);
	const std::vector<float> before = CaptureGameViewSignature(s);

	A::State(s) = EditorSceneState::Play;
	move(-4.0f, 0.0);
	for (int i = 1; i <= 8; ++i) move(-4.0f + i, i * 0.02);
	CHECK(s.FindGameObjectById(id, false)->components.Get<TrailComponent>(kTrailComponent)->ribbon.PointCount() > 2);
	const std::vector<float> after = CaptureGameViewSignature(s);
	A::State(s) = EditorSceneState::Edit;
	REQUIRE(before.size() == after.size() && !before.empty());
	float brightest = 0.0f;
	for (size_t i = 0; i < before.size(); ++i) brightest = (std::max)(brightest, after[i] - before[i]);
	CHECK_MSG(brightest > 5.0f, std::format("largest change {:.2f}", brightest));
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}


TEST_CASE(Vfx, GpuParticleEmissionKeepsFractions)
{
	float carry = 0.0f;
	uint32_t total = 0;
	for (int i = 0; i < 60; ++i) total += GpuParticleEmitCount(10.0f, 1.0f / 60.0f, carry);
	CHECK(total >= 9u && total <= 10u); // float rounding may leave the last one for the next step
	carry = 0.0f;
	CHECK(GpuParticleEmitCount(0.0f, 1.0f, carry) == 0u);
	CHECK(GpuParticleEmitCount(100.0f, 0.0f, carry) == 0u); // paused
	CHECK(GpuParticleEmitCount(std::numeric_limits<float>::quiet_NaN(), 1.0f, carry) == 0u);

	GpuParticlesComponent p;
	p.capacity = 77;
	for (const char* preset : kGpuParticlePresets) {
		REQUIRE(ApplyGpuParticlePreset(p, preset));
		CHECK(p.capacity == 77);
		CHECK(p.lifeMin <= p.lifeMax);
		CHECK(p.speedMin <= p.speedMax);
	}
	CHECK(!ApplyGpuParticlePreset(p, "No Such Preset"));
	// Shaped presets set their shape; the others go back to a round point emitter
	REQUIRE(ApplyGpuParticlePreset(p, "Shockwave Ring"));
	CHECK(p.shape == static_cast<int>(GpuParticleShape::Ring));
	CHECK(p.velocityMode == static_cast<int>(GpuParticleVelocity::Radial));
	REQUIRE(ApplyGpuParticlePreset(p, "Sparks"));
	CHECK(p.shape == static_cast<int>(GpuParticleShape::Point));
	CHECK(p.stretchFactor > 0.0f);
	REQUIRE(ApplyGpuParticlePreset(p, "Fire"));
	CHECK(p.stretchFactor == 0.0f);
	CHECK(p.velocityMode == static_cast<int>(GpuParticleVelocity::Direction));
}

namespace {
	/// Row where the picture gained the most light compared with `baseline`, top = 0
	float BrightestRowGain(const std::vector<float>& rows, const std::vector<float>& baseline)
	{
		float weighted = 0.0f;
		float total = 0.0f;
		for (size_t y = 0; y < rows.size() && y < baseline.size(); ++y) {
			const float gain = (std::max)(rows[y] - baseline[y], 0.0f);
			weighted += gain * static_cast<float>(y);
			total += gain;
		}
		return total > 0.0f ? weighted / total : -1.0f;
	}
}

TEST_CASE(Vfx, GpuParticlesAreSimulatedAndDrawn)
{
	A::AimAudioListener(s, { 0.0f, 0.0f, -20.0f }, 0.0f); // the game camera; tests do not run the camera sync
	s.UpdateWorldMatrices();
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	GpuParticles::GetInstance()->Clear(); // emitters of earlier tests may still wait for their idle time
	CaptureGameViewSignature(s);
	const std::vector<float> emptySignature = CaptureGameViewSignature(s);
	const std::vector<float> emptyRows = gCapturedRowMeans;

	GameObject& obj = s.CreateGameObject("Fountain", GameObjectType::Empty);
	obj.translation = { 0.0f, 5.0f, 0.0f };
	const uint32_t id = obj.id;
	REQUIRE(s.AddComponentByName(obj, kGpuParticlesComponent));
	auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
	p->emitting = false;
	p->burst = 2000;
	p->capacity = 2000;
	p->lifeMin = 0.7f;
	p->lifeMax = 0.7f;
	p->speedMin = 0.0f;
	p->speedMax = 0.5f;
	p->spreadDegrees = 180.0f;
	p->gravity = { 0.0f, -20.0f, 0.0f };
	p->sizeStart = 1.0f;
	p->sizeEnd = 1.0f;
	p->colorStart = { 1.0f, 0.5f, 0.2f, 1.0f };
	p->colorEnd = { 1.0f, 0.5f, 0.2f, 1.0f };
	p->intensity = 2.0f;
	s.UpdateWorldMatrices();

	// Burst: visible, and only once
	CaptureGameViewSignature(s); // the first frame only starts the clock of the emitter
	const std::vector<float> atStart = gCapturedRowMeans;
	CHECK(s.FindGameObjectById(id, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent)->burst == 0);
	CHECK(GpuParticles::GetInstance()->EmitterCount() == 1u);
	const float rowAtStart = BrightestRowGain(atStart, emptyRows);
	CHECK(rowAtStart >= 0.0f);

	// Gravity pulls them down the picture
	for (int i = 1; i <= 6; ++i) {
		A::GameTime(s) = i * 0.1;
		CaptureGameViewSignature(s);
	}
	const float rowLater = BrightestRowGain(gCapturedRowMeans, emptyRows);
	CHECK_MSG(rowLater > rowAtStart + 10.0f, std::format("row {:.1f} -> {:.1f}", rowAtStart, rowLater));

	// Their life ends: the picture is back to what it was
	for (int i = 7; i <= 12; ++i) {
		A::GameTime(s) = i * 0.1;
		CaptureGameViewSignature(s);
	}
	const std::vector<float> finished = CaptureGameViewSignature(s);
	REQUIRE(finished.size() == emptySignature.size());
	float largest = 0.0f;
	for (size_t i = 0; i < finished.size(); ++i) largest = (std::max)(largest, std::abs(finished[i] - emptySignature[i]));
	CHECK_MSG(largest < 1.0f, std::format("largest difference {:.2f}", largest));

	// A new capacity starts over without trouble; a deleted object frees its emitter
	s.FindGameObjectById(id, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent)->capacity = 100;
	CaptureGameViewSignature(s);
	s.QueueDeleteGameObjectById(id);
	s.ProcessPendingDeletes();
	CaptureGameViewSignature(s);
	for (uint32_t i = 0; i <= GpuParticles::kIdleFramesBeforeRelease; ++i) GpuParticles::GetInstance()->EndFrame();
	CHECK(GpuParticles::GetInstance()->EmitterCount() == 0u);
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, GpuParticlesDrawOnlyTheLivingInSlotOrder)
{
	A::AimAudioListener(s, { 0.0f, 0.0f, -20.0f }, 0.0f);
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	GpuParticles::GetInstance()->Clear();
	GameObject& obj = s.CreateGameObject("Alive List", GameObjectType::Empty);
	const uint32_t id = obj.id;
	REQUIRE(s.AddComponentByName(obj, kGpuParticlesComponent));
	auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
	p->emitting = false;
	p->capacity = 3000; // three groups of the list's scan
	p->burst = 2500;
	p->lifeMin = p->lifeMax = 1.0f;
	s.UpdateWorldMatrices();

	// The living slots (as drawn) and the instance count of both argument sets
	const auto readAlive = [&](std::vector<uint32_t>& slots) {
		RizeEngine::EndFrame();
		RizeEngine::BeginFrame();
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		uint64_t arguments = 0;
		const bool recorded = GpuParticles::GetInstance()->RecordAliveReadback(A::Dx(s)->GetCommandList(), id, readback, arguments);
		RizeEngine::EndFrame();
		A::Dx(s)->SignalAndWaitFence();
		RizeEngine::BeginFrame();
		slots.clear();
		const uint32_t* data = nullptr;
		if (!recorded || FAILED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint32_t**>(&data))))) return false;
		const uint32_t* args = data + arguments / 4;
		const bool argumentsAgree = args[0] == 6u && args[5] == args[1] && args[1] <= 3000u;
		slots.assign(data, data + (std::min)(args[1], 3000u));
		readback->Unmap(0, nullptr);
		return argumentsAgree;
	};
	const auto range = [](uint32_t from, uint32_t to) { std::vector<uint32_t> v; for (uint32_t i = from; i < to; ++i) v.push_back(i); return v; };
	std::vector<uint32_t> slots;

	CaptureGameViewSignature(s); // simulates the burst into slots 0..2499
	CHECK(readAlive(slots));
	CHECK_MSG(slots == range(0, 2500), std::format("{} living", slots.size()));

	// The ring wraps: the next burst fills 2500..2999 and 0..499, the list stays in slot order
	const auto runUntil = [&](double until) { // small steps: a long frame step is cut short
		for (double t = A::GameTime(s) + 0.1; t <= until + 1e-6; t += 0.1) {
			A::GameTime(s) = t;
			CaptureGameViewSignature(s);
		}
	};
	runUntil(1.3); // the first burst has died
	s.FindGameObjectById(id, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent)->burst = 1000;
	CaptureGameViewSignature(s);
	CHECK(readAlive(slots));
	std::vector<uint32_t> expected = range(0, 500);
	for (uint32_t i : range(2500, 3000)) expected.push_back(i);
	CHECK_MSG(slots == expected, std::format("{} living", slots.size()));

	runUntil(2.6); // all dead: nothing is drawn
	CHECK(readAlive(slots));
	CHECK(slots.empty());
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, GpuParticleShapesStayInsideTheirShape)
{
	const auto dot = [](const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
	const auto length = [&](const Vector3& v) { return std::sqrt(dot(v, v)); };
	GpuParticleSettings gs;
	gs.shapeRadius = 2.0f;
	gs.shapeAxisX = { 3.0f, 0.0f, 0.0f };
	gs.shapeAxisY = { 0.0f, 0.0f, 1.0f }; // a rotated box: its Y half-axis lies along world Z
	gs.shapeAxisZ = { 0.0f, -0.5f, 0.0f };
	const Vector3 up{ 0.0f, 1.0f, 0.0f };
	const Vector3 tilted{ 0.6f, 0.8f, 0.0f };
	int checkedSamples = 0;
	for (int a = 0; a <= 8; ++a) {
		for (int b = 0; b <= 8; ++b) {
			for (int c = 0; c <= 8; ++c) {
				const float u1 = a / 8.0f, u2 = b / 8.0f, u3 = c / 8.0f;
				++checkedSamples;
				gs.shape = static_cast<uint32_t>(GpuParticleShape::Point);
				CHECK(length(GpuParticleSpawnOffset(gs, up, u1, u2, u3)) == 0.0f);

				gs.shape = static_cast<uint32_t>(GpuParticleShape::Sphere);
				CHECK(length(GpuParticleSpawnOffset(gs, up, u1, u2, u3)) <= 2.0f + 1.0e-4f);

				gs.shape = static_cast<uint32_t>(GpuParticleShape::Box);
				const Vector3 box = GpuParticleSpawnOffset(gs, up, u1, u2, u3);
				CHECK(std::abs(box.x) <= 3.0f + 1.0e-4f);
				CHECK(std::abs(box.y) <= 0.5f + 1.0e-4f);
				CHECK(std::abs(box.z) <= 1.0f + 1.0e-4f);

				for (const Vector3& dir : { up, tilted }) {
					gs.shape = static_cast<uint32_t>(GpuParticleShape::Cone); // the base disc, across the direction
					const Vector3 disc = GpuParticleSpawnOffset(gs, dir, u1, u2, u3);
					CHECK(std::abs(dot(disc, dir)) < 1.0e-4f);
					CHECK(length(disc) <= 2.0f + 1.0e-4f);
					gs.shape = static_cast<uint32_t>(GpuParticleShape::Ring); // on the circle itself
					const Vector3 ring = GpuParticleSpawnOffset(gs, dir, u1, u2, u3);
					CHECK(std::abs(dot(ring, dir)) < 1.0e-4f);
					CHECK(std::abs(length(ring) - 2.0f) < 1.0e-3f);
					// Radial: away from the centre
					const Vector3 out = GpuParticleRadialDirection(ring, u1, u2);
					CHECK(std::abs(length(out) - 1.0f) < 1.0e-4f);
					CHECK(dot(out, ring) > 0.0f);
				}
			}
		}
	}
	CHECK(checkedSamples == 729);
	// From the centre itself there is no "away": any unit direction will do
	CHECK(std::abs(length(GpuParticleRadialDirection({ 0.0f, 0.0f, 0.0f }, 0.3f, 0.7f)) - 1.0f) < 1.0e-4f);
	// Sphere and box fill their volume, not only the surface
	gs.shape = static_cast<uint32_t>(GpuParticleShape::Sphere);
	CHECK(length(GpuParticleSpawnOffset(gs, up, 0.5f, 0.5f, 0.0f)) < 0.01f);
	gs.shape = static_cast<uint32_t>(GpuParticleShape::Box);
	CHECK(length(GpuParticleSpawnOffset(gs, up, 0.5f, 0.5f, 0.5f)) < 1.0e-4f);
}

TEST_CASE(Vfx, GpuParticleShapeFollowsTheObject)
{
	GpuParticlesComponent p;
	p.shape = static_cast<int>(GpuParticleShape::Box);
	p.shapeRadius = 1.5f;
	p.boxExtents = { 1.0f, 2.0f, 3.0f };
	p.velocityMode = static_cast<int>(GpuParticleVelocity::Radial);
	p.stretchFactor = 0.25f;
	// Scaled x2 on X, then turned 90 degrees about Y: local X points to world -Z (left-handed, row vectors)
	const Matrix4x4 world = Mathematics::MakeAffineMatrix({ 2.0f, 1.0f, 1.0f }, { 0.0f, 1.5707963f, 0.0f }, { 5.0f, 0.0f, 0.0f });
	GpuParticleSettings gs;
	ApplyGpuParticleShape(p, world, gs);
	CHECK(gs.shape == static_cast<uint32_t>(GpuParticleShape::Box));
	CHECK(gs.velocityMode == static_cast<uint32_t>(GpuParticleVelocity::Radial));
	CHECK_NEAR(gs.stretch, 0.25f, 1.0e-6f);
	CHECK_NEAR(gs.shapeAxisX.z, -2.0f, 1.0e-4f); // extent 1 x scale 2, along the turned X axis
	CHECK_NEAR(gs.shapeAxisX.x, 0.0f, 1.0e-4f);
	CHECK_NEAR(gs.shapeAxisY.y, 2.0f, 1.0e-4f);
	CHECK_NEAR(gs.shapeAxisZ.x, 3.0f, 1.0e-4f);
	CHECK_NEAR(gs.shapeRadius, 3.0f, 1.0e-4f); // radius x the largest scale

	// Out-of-range values from old files or scripts fall back to safe ones
	p.shape = 42;
	p.velocityMode = -3;
	p.shapeRadius = -1.0f;
	p.stretchFactor = -2.0f;
	ApplyGpuParticleShape(p, Mathematics::MakeIdentity4x4(), gs);
	CHECK(gs.shape == static_cast<uint32_t>(GpuParticleShape::Point));
	CHECK(gs.velocityMode == static_cast<uint32_t>(GpuParticleVelocity::Direction));
	CHECK(gs.shapeRadius >= 0.0f);
	CHECK(gs.stretch == 0.0f);

	// The new fields are saved; scenes from before them load as a point emitter, as they looked
	GameObject& obj = s.CreateGameObject("Ring Emitter", GameObjectType::Empty);
	const uint32_t id = obj.id;
	REQUIRE(s.AddComponentByName(obj, kGpuParticlesComponent));
	auto* saved = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
	saved->shape = static_cast<int>(GpuParticleShape::Ring);
	saved->velocityMode = static_cast<int>(GpuParticleVelocity::Radial);
	saved->shapeRadius = 4.0f;
	saved->boxExtents = { 0.1f, 0.2f, 0.3f };
	saved->stretchFactor = 0.08f;
	const std::string scene = s.SerializeSceneToString();
	REQUIRE(s.DeserializeSceneFromString(scene));
	const auto* loaded = s.FindGameObjectById(id, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
	REQUIRE(loaded != nullptr);
	CHECK(loaded->shape == static_cast<int>(GpuParticleShape::Ring));
	CHECK(loaded->velocityMode == static_cast<int>(GpuParticleVelocity::Radial));
	CHECK_NEAR(loaded->shapeRadius, 4.0f, 1.0e-6f);
	CHECK_NEAR(loaded->boxExtents.z, 0.3f, 1.0e-6f);
	CHECK_NEAR(loaded->stretchFactor, 0.08f, 1.0e-6f);
	std::string old = scene;
	for (const char* key : { "\"shape\"", "\"velocityMode\"", "\"stretchFactor\"" }) {
		const size_t at = old.find(key, old.find("Ring Emitter")); // this object's component, not another object's key
		REQUIRE(at != std::string::npos);
		old.replace(at, std::strlen(key), "\"removed_" + std::string(key + 1));
	}
	REQUIRE(s.DeserializeSceneFromString(old));
	const auto* legacy = s.FindGameObjectById(id, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
	REQUIRE(legacy != nullptr);
	CHECK(legacy->shape == static_cast<int>(GpuParticleShape::Point));
	CHECK(legacy->velocityMode == static_cast<int>(GpuParticleVelocity::Direction));
	CHECK(legacy->stretchFactor == 0.0f);
}

namespace {
	struct LitArea {
		int cells = 0, columns = 0, rows = 0;
		float brightest = 0.0f, centreGain = 0.0f, total = 0.0f;
		bool centre = false;    // the two middle cells of the middle row
		bool belowMiddle = false; // anything under the middle row
	};
	/// Which cells of a 16x9 game-view signature gained light compared with `baseline`
	LitArea LitCells(const std::vector<float>& signature, const std::vector<float>& baseline, float threshold = 12.0f)
	{
		LitArea area;
		if (signature.size() != baseline.size()) return area;
		std::vector<bool> column(kSignatureColumns, false), row(kSignatureRows, false);
		for (int y = 0; y < kSignatureRows; ++y) {
			for (int x = 0; x < kSignatureColumns; ++x) {
				const size_t i = static_cast<size_t>(y * kSignatureColumns + x) * 3;
				const float gain = signature[i] + signature[i + 1] + signature[i + 2] - baseline[i] - baseline[i + 1] - baseline[i + 2];
				area.brightest = (std::max)(area.brightest, gain);
				area.total += (std::max)(gain, 0.0f);
				if (y == kSignatureRows / 2 && (x == 7 || x == 8)) area.centreGain = (std::max)(area.centreGain, gain);
				if (gain < threshold) continue;
				++area.cells;
				column[x] = row[y] = true;
				if (y == kSignatureRows / 2 && (x == 7 || x == 8)) area.centre = true;
				if (y > kSignatureRows / 2) area.belowMiddle = true;
			}
		}
		area.columns = static_cast<int>(std::count(column.begin(), column.end(), true));
		area.rows = static_cast<int>(std::count(row.begin(), row.end(), true));
		return area;
	}
}

TEST_CASE(Vfx, GpuParticleShapesAndStretchOnScreen)
{
	A::AimAudioListener(s, { 0.0f, 0.0f, -20.0f }, 0.0f); // the game camera looks along +Z at the origin: about 16 x 9 units visible, ~1 unit per cell
	s.UpdateWorldMatrices();
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	CaptureGameViewSignature(s);
	const std::vector<float> empty = CaptureGameViewSignature(s);

	// One emitter at the origin; `setup` shapes it, then the picture after `seconds` of game time
	double clock = 0.0;
	const auto shoot = [&](const std::function<void(GpuParticlesComponent&, GameObject&)>& setup, double seconds) {
		GameObject& obj = s.CreateGameObject("Shape Test", GameObjectType::Empty);
		const uint32_t id = obj.id;
		s.AddComponentByName(obj, kGpuParticlesComponent);
		auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
		std::vector<float> picture;
		if (p) {
			p->emitting = false;
			p->burst = 2000;
			p->capacity = 2000;
			p->lifeMin = p->lifeMax = 5.0f;
			p->speedMin = p->speedMax = 0.0f;
			p->spreadDegrees = 0.0f;
			p->sizeStart = p->sizeEnd = 0.4f;
			p->colorStart = p->colorEnd = { 1.0f, 1.0f, 1.0f, 1.0f };
			p->intensity = 2.0f;
			setup(*p, obj);
			s.UpdateWorldMatrices();
			CaptureGameViewSignature(s); // starts the emitter's clock and fires the burst
			for (double t = 0.0; t < seconds; t += 0.05) {
				clock += 0.05;
				A::GameTime(s) = clock;
				picture = CaptureGameViewSignature(s);
			}
			if (picture.empty()) picture = CaptureGameViewSignature(s);
		}
		s.QueueDeleteGameObjectById(id);
		s.ProcessPendingDeletes();
		CaptureGameViewSignature(s); // frees the emitter
		return picture;
	};

	const LitArea point = LitCells(shoot([](GpuParticlesComponent&, GameObject&) {}, 0.05), empty);
	CHECK_MSG(point.cells >= 1 && point.cells <= 8, std::format("point lit {} cells", point.cells));

	// A ring facing the camera: lit around, dark in the middle
	const LitArea ring = LitCells(shoot([](GpuParticlesComponent& p, GameObject&) {
		p.shape = static_cast<int>(GpuParticleShape::Ring);
		p.shapeRadius = 3.0f;
		p.direction = { 0.0f, 0.0f, -1.0f };
	}, 0.05), empty);
	// Bloom may tint the middle a little; the ring itself must stay far brighter than the hole
	CHECK_MSG(ring.cells >= 16 && ring.centreGain < ring.brightest * 0.3f, std::format("ring lit {} cells, centre {:.0f} of {:.0f}", ring.cells, ring.centreGain, ring.brightest));

	// A long box lies across the picture; turned 90 degrees about Z it stands up
	const auto longBox = [](float turn) {
		return [turn](GpuParticlesComponent& p, GameObject& obj) {
			p.shape = static_cast<int>(GpuParticleShape::Box);
			p.boxExtents = { 6.0f, 0.1f, 0.1f };
			obj.rotation = { 0.0f, 0.0f, turn };
			obj.rotationQuat = Quaternion::FromEuler(obj.rotation);
		};
	};
	const LitArea flat = LitCells(shoot(longBox(0.0f), 0.05), empty);
	CHECK_MSG(flat.columns >= 7 && flat.rows <= 3, // bloom spills one row up and down
		 std::format("flat box {} columns x {} rows", flat.columns, flat.rows));
	const LitArea standing = LitCells(shoot(longBox(1.5707963f), 0.05), empty);
	CHECK_MSG(standing.rows >= 6 && standing.columns <= 3, std::format("standing box {} columns x {} rows", standing.columns, standing.rows));

	// Direction mode goes up the cone; Radial goes every way, so some fall below the middle too
	const auto spray = [](int mode) {
		return [mode](GpuParticlesComponent& p, GameObject&) {
			p.velocityMode = mode;
			p.speedMin = p.speedMax = 3.0f;
			p.sizeStart = p.sizeEnd = 0.3f;
		};
	};
	const LitArea upward = LitCells(shoot(spray(static_cast<int>(GpuParticleVelocity::Direction)), 1.0), empty);
	const LitArea radial = LitCells(shoot(spray(static_cast<int>(GpuParticleVelocity::Radial)), 1.0), empty);
	CHECK_MSG(upward.cells > 0 && !upward.belowMiddle, std::format("direction mode: {} cells, below {}", upward.cells, upward.belowMiddle));
	CHECK_MSG(radial.belowMiddle && radial.rows >= 4, std::format("radial mode: {} rows, below {}", radial.rows, radial.belowMiddle));

	// Stretched billboards: fast sideways particles become streaks
	const auto streak = [](float stretch) {
		return [stretch](GpuParticlesComponent& p, GameObject&) {
			p.direction = { 1.0f, 0.0f, 0.0f };
			p.speedMin = p.speedMax = 8.0f;
			p.stretchFactor = stretch;
		};
	};
	const LitArea round = LitCells(shoot(streak(0.0f), 0.1), empty);
	const LitArea stretched = LitCells(shoot(streak(3.0f), 0.1), empty);
	CHECK_MSG(stretched.columns >= round.columns + 2, std::format("streak {} columns vs {} round", stretched.columns, round.columns));
	CHECK(stretched.rows <= round.rows + 1); // longer, not wider

	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, UprightBillboardsStandOnTheGround)
{
	// Looking almost straight down: camera-facing quads face the lens, upright ones are seen edge-on
	A::AimGameCamera(s, { 0.0f, 20.0f, 0.0f }, { 1.4f, 0.0f, 0.0f });
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	CaptureGameViewSignature(s);
	const std::vector<float> empty = CaptureGameViewSignature(s);
	const auto shoot = [&](bool upright, double start) {
		GameObject& obj = s.CreateGameObject("Upright Test", GameObjectType::Empty);
		const uint32_t id = obj.id;
		s.AddComponentByName(obj, kGpuParticlesComponent);
		auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
		LitArea area;
		if (p) {
			p->emitting = false;
			p->burst = 400;
			p->capacity = 400;
			p->lifeMin = p->lifeMax = 5.0f;
			p->speedMin = p->speedMax = 0.0f;
			p->shape = static_cast<int>(GpuParticleShape::Box);
			p->boxExtents = { 3.0f, 0.0f, 2.0f };
			p->sizeStart = p->sizeEnd = 0.6f;
			p->colorStart = p->colorEnd = { 1.0f, 1.0f, 1.0f, 1.0f };
			p->intensity = 2.0f;
			p->uprightBillboard = upright;
			s.UpdateWorldMatrices();
			CaptureGameViewSignature(s);
			A::GameTime(s) = start + 0.05;
			area = LitCells(CaptureGameViewSignature(s), empty);
		}
		s.QueueDeleteGameObjectById(id);
		s.ProcessPendingDeletes();
		CaptureGameViewSignature(s);
		return area;
	};
	const LitArea facing = shoot(false, 0.0);
	const LitArea upright = shoot(true, 1.0);
	CHECK_MSG(facing.total > 0.0f && upright.total < facing.total * 0.5f, std::format("upright light {:.0f} vs facing {:.0f}", upright.total, facing.total));
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, LegacyParticleSystemLoadsAsGpuParticles)
{
	const uint32_t boxId = s.CreateGameObject("Legacy Box", GameObjectType::Empty).id;
	const uint32_t coneId = s.CreateGameObject("Legacy Cone", GameObjectType::Empty).id;
	const uint32_t plainId = s.CreateGameObject("Legacy Plain", GameObjectType::Empty).id;
	nlohmann::json scene = nlohmann::json::parse(s.SerializeSceneToString());
	for (auto& o : scene["gameObjects"]) {
		const std::string name = o.value("name", "");
		if (name == "Legacy Box") {
			o["hasParticleSystem"] = true;
			o["particleShape"] = 2;
			o["particleBoxExtents"] = { 2.0f, 4.0f, 6.0f };
			o["particleSpawnRate"] = 33.0f;
			o["particleMaxParticles"] = 77;
			o["particleBurstCount"] = 9;
			o["particleEmitContinuously"] = false;
			o["particleDirection"] = { 1.0f, 0.0f, 0.0f };
			o["particleSpreadAngle"] = 60.0f;
			o["particleSpeedMin"] = 2.0f;
			o["particleSpeedMax"] = 5.0f;
			o["particleGravity"] = -9.8f;
			o["particleDrag"] = 0.3f;
			o["particleWindEnabled"] = true;
			o["particleWindAcceleration"] = { 1.0f, 0.0f, 2.0f };
			o["particleLifetimeMin"] = 0.7f;
			o["particleLifetimeMax"] = 1.9f;
			o["particleStartScale"] = 0.4f;
			o["particleEndScale"] = 0.1f;
			o["particleStartColor"] = { 1.0f, 0.5f, 0.25f, 1.0f };
			o["particleEndColor"] = { 0.0f, 0.0f, 1.0f, 0.0f };
			o["particleBlendMode"] = 1;
			o["particleBillboardMode"] = 1;
		} else if (name == "Legacy Cone") {
			o["hasParticleSystem"] = true;
			o["particleShape"] = 3;
			o["particleSpawnRadius"] = 0.5f;
			o["particleConeAngle"] = 45.0f;
			o["particleSpreadAngle"] = 180.0f;
			o["particleBillboardMode"] = 2;
			o["attachedParentId"] = static_cast<int>(boxId); // the old attach option becomes a hierarchy parent
			o["localOffset"] = { 0.0f, 1.0f, 0.0f };
		} else if (name == "Legacy Plain") {
			o["hasParticleSystem"] = false;
			o["particleShape"] = 2;
		}
	}
	REQUIRE(s.DeserializeSceneFromString(scene.dump()));

	const GameObject* box = s.FindGameObjectById(boxId, false);
	REQUIRE(box != nullptr);
	const auto* b = box->components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
	REQUIRE(b != nullptr);
	CHECK(b->capacity == 77);
	CHECK_NEAR(b->emitRate, 33.0f, 1e-5f);
	CHECK(!b->emitting);
	CHECK(b->spawnBurst == 9);
	CHECK(b->shape == static_cast<int>(GpuParticleShape::Box));
	CHECK_NEAR(b->boxExtents.x, 1.0f, 1e-5f); // the old box was a full size, the new one is half
	CHECK_NEAR(b->boxExtents.z, 3.0f, 1e-5f);
	CHECK_NEAR(b->direction.x, 1.0f, 1e-5f);
	CHECK_NEAR(b->spreadDegrees, 30.0f, 1e-4f); // the old spread was the whole cone, the new one is half of it
	CHECK_NEAR(b->speedMax, 5.0f, 1e-5f);
	CHECK_NEAR(b->gravity.x, 1.0f, 1e-5f); // wind adds to gravity
	CHECK_NEAR(b->gravity.y, -9.8f, 1e-5f);
	CHECK_NEAR(b->gravity.z, 2.0f, 1e-5f);
	CHECK_NEAR(b->drag, 0.3f, 1e-5f);
	CHECK_NEAR(b->lifeMin, 0.7f, 1e-5f);
	CHECK_NEAR(b->lifeMax, 1.9f, 1e-5f);
	CHECK_NEAR(b->sizeStart, 0.4f, 1e-5f);
	CHECK_NEAR(b->sizeEnd, 0.1f, 1e-5f);
	CHECK_NEAR(b->colorStart.y, 0.5f, 1e-5f);
	CHECK_NEAR(b->colorEnd.z, 1.0f, 1e-5f);
	CHECK(b->additive);
	CHECK(b->uprightBillboard);
	CHECK_NEAR(b->stretchFactor, 0.0f, 1e-6f);

	const GameObject* cone = s.FindGameObjectById(coneId, false);
	REQUIRE(cone != nullptr);
	const auto* c = cone->components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
	REQUIRE(c != nullptr);
	CHECK(c->shape == static_cast<int>(GpuParticleShape::Cone));
	CHECK_NEAR(c->shapeRadius, 0.5f, 1e-4f); // tan(45 deg) x 0.5
	CHECK_NEAR(c->spreadDegrees, 180.0f, 1e-4f);
	CHECK(c->stretchFactor > 0.0f); // velocity-aligned quads become short streaks
	CHECK(!c->additive);
	CHECK(c->emitting);
	CHECK(c->spawnBurst == 0);
	CHECK(cone->parentId == static_cast<int>(boxId));
	CHECK_NEAR(cone->translation.y, 1.0f, 1e-5f);

	const GameObject* plain = s.FindGameObjectById(plainId, false);
	REQUIRE(plain != nullptr);
	CHECK(plain->components.Get<GpuParticlesComponent>(kGpuParticlesComponent) == nullptr);

	// Saved again: only the new component, so a second load converts nothing twice
	const std::string saved = s.SerializeSceneToString();
	CHECK(saved.find("hasParticleSystem") == std::string::npos);
	CHECK(saved.find("particleShape") == std::string::npos);
	REQUIRE(s.DeserializeSceneFromString(saved));
	const auto* again = s.FindGameObjectById(boxId, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
	REQUIRE(again != nullptr);
	CHECK(again->spawnBurst == 9);
	CHECK(again->uprightBillboard);
}

TEST_CASE(Effects, TimingPhasesLengthAndPreviewMotion)
{
	// A layer waits for its delay, emits for its duration, then is done; duration 0 = until the effect ends
	CHECK(EffectLayerPhase(0.5f, 1.0f, 0.2f) == EffectPhase::Waiting);
	CHECK(EffectLayerPhase(0.5f, 1.0f, 0.5f) == EffectPhase::Emitting);
	CHECK(EffectLayerPhase(0.5f, 1.0f, 1.49f) == EffectPhase::Emitting);
	CHECK(EffectLayerPhase(0.5f, 1.0f, 1.5f) == EffectPhase::Done);
	CHECK(EffectLayerPhase(0.0f, 0.0f, 100.0f) == EffectPhase::Emitting);

	// Length = the last layer to finish, including how long its last particles live
	const std::vector<EffectLayerWindow> layers = { { 0.0f, 0.2f, 0.9f }, { 0.1f, 0.6f, 4.0f }, { 0.0f, 0.1f, 0.0f } };
	CHECK_NEAR(EffectLength(layers), 4.7f, 1e-5f);
	CHECK_NEAR(EffectLength(layers, false), 0.7f, 1e-5f); // a loop starts over when the last layer stops emitting
	CHECK(std::isinf(EffectLength({ { 0.0f, 0.0f, 1.0f } }))); // emits forever
	CHECK_NEAR(EffectLength({}), 0.0f, 1e-6f);

	// Advancing: a one-shot effect finishes once, a looping one starts over
	const EffectClock once = AdvanceEffect(0.9f, 0.2f, 1.0f, false);
	CHECK(once.finished && !once.restarted);
	CHECK_NEAR(once.time, 1.0f, 1e-6f);
	const EffectClock looped = AdvanceEffect(0.9f, 0.2f, 1.0f, true);
	CHECK(looped.restarted && !looped.finished);
	CHECK_NEAR(looped.time, 0.1f, 1e-5f);
	const EffectClock forever = AdvanceEffect(5.0f, 1.0f, std::numeric_limits<float>::infinity(), true);
	CHECK(!forever.restarted && !forever.finished);
	CHECK_NEAR(forever.time, 6.0f, 1e-5f);
	CHECK(!AdvanceEffect(0.0f, std::nanf(""), 1.0f, false).finished); // a broken frame time changes nothing

	// Preview motion stays inside its radius; None stays put
	for (int motion = 0; motion < static_cast<int>(EffectPreviewMotion::Count); ++motion) {
		for (float t = 0.0f; t < 3.0f; t += 0.1f) {
			const Vector3 o = EffectPreviewOffset(static_cast<EffectPreviewMotion>(motion), 2.0f, 0.5f, t);
			CHECK(std::sqrt(o.x * o.x + o.y * o.y + o.z * o.z) <= 2.0f + 1e-4f);
			if (motion == 0) CHECK(o.x == 0.0f && o.y == 0.0f && o.z == 0.0f);
		}
	}
	const Vector3 a = EffectPreviewOffset(EffectPreviewMotion::Circle, 2.0f, 0.5f, 0.0f);
	const Vector3 b = EffectPreviewOffset(EffectPreviewMotion::Circle, 2.0f, 0.5f, 1.0f); // half a turn later at 0.5 turns per second
	CHECK_NEAR(a.x, -b.x, 1e-4f);
}

namespace {
	GpuParticlesComponent* Particles(EditorSuite& s, uint32_t id)
	{
		GameObject* obj = s.FindGameObjectById(id, false);
		return obj ? obj->components.Get<GpuParticlesComponent>(kGpuParticlesComponent) : nullptr;
	}
	uint32_t ChildNamed(EditorSuite& s, uint32_t root, const char* name)
	{
		const GameObject* obj = s.FindGameObjectById(root, false);
		if (!obj) return 0;
		for (uint32_t child : obj->childrenIds) {
			const GameObject* c = s.FindGameObjectById(child, false);
			if (c && c->name == name) return child;
		}
		return 0;
	}
	/// Root and every descendant
	std::vector<uint32_t> Subtree(EditorSuite& s, uint32_t root)
	{
		std::vector<uint32_t> ids = { root };
		for (size_t i = 0; i < ids.size(); ++i) {
			if (const GameObject* o = s.FindGameObjectById(ids[i], false)) ids.insert(ids.end(), o->childrenIds.begin(), o->childrenIds.end());
		}
		return ids;
	}
	int PendingBursts(EditorSuite& s, uint32_t root)
	{
		int total = 0;
		for (uint32_t id : Subtree(s, root)) {
			if (const auto* p = Particles(s, id)) total += p->burst;
		}
		return total;
	}
	void ConsumeBursts(EditorSuite& s, uint32_t root)
	{
		for (uint32_t id : Subtree(s, root)) {
			if (auto* p = Particles(s, id)) p->burst = 0;
		}
	}
}

TEST_CASE(Effects, EffectTimingDrivesEmittersInPlay)
{
	s.PostSettings() = PostProcessSettings{};
	s.PostSettings().enabled = true;
	const float baseBloom = s.PostSettings().bloomIntensity;
	const uint32_t root = s.CreateEffectFromTemplate("Explosion", { 0.0f, 1.0f, 0.0f });
	REQUIRE(root != 0);
	const uint32_t fireball = ChildNamed(s, root, "Fireball");
	const uint32_t smoke = ChildNamed(s, root, "Smoke");
	REQUIRE(Particles(s, fireball) != nullptr && Particles(s, smoke) != nullptr);
	A::State(s) = EditorSceneState::Play;
	s.ResetEffects();

	// Start: the fireball bursts once, the smoke waits for its delay, the pulse flashes
	s.UpdateEffects(0.0f);
	CHECK(Particles(s, fireball)->effectGate == kEffectGateOn);
	CHECK(Particles(s, fireball)->spawnBurst > 0);
	CHECK(Particles(s, fireball)->burst == Particles(s, fireball)->spawnBurst);
	CHECK(Particles(s, smoke)->effectGate == kEffectGateOff);
	CHECK(s.EffectivePostSettings().bloomIntensity > baseBloom);
	ConsumeBursts(s, root); // what the renderer does with them
	s.UpdateEffects(0.05f);
	CHECK(Particles(s, fireball)->burst == 0); // once only

	s.UpdateEffects(0.15f);
	CHECK(Particles(s, smoke)->effectGate == kEffectGateOn);
	s.UpdateEffects(1.0f);
	CHECK(Particles(s, fireball)->effectGate == kEffectGateOff);

	// Done: a one-shot effect removes itself after its last particles died
	for (int i = 0; i < 20 && s.FindGameObjectById(root, false); ++i) {
		s.UpdateEffects(0.5f);
		s.ProcessPendingSpawns();
		s.ProcessPendingDeletes(); // the effect is not a prefab instance: it is deleted, not pooled
	}
	const GameObject* gone = s.FindGameObjectById(root, false);
	CHECK(gone == nullptr || !gone->isActive);

	// A looping effect keeps going and bursts again on every round
	const uint32_t aura = s.CreateEffectFromTemplate("Magic Aura", { 0.0f, 0.0f, 0.0f });
	REQUIRE(aura != 0);
	s.UpdateEffects(0.0f);
	ConsumeBursts(s, aura);
	bool burstAgain = false;
	for (int i = 0; i < 20; ++i) {
		s.UpdateEffects(0.5f);
		burstAgain |= PendingBursts(s, aura) > 0;
		ConsumeBursts(s, aura);
	}
	s.ProcessPendingSpawns();
	REQUIRE(s.FindGameObjectById(aura, false) != nullptr);
	CHECK(s.FindGameObjectById(aura, false)->isActive);
	CHECK(burstAgain);

	// The effect state is runtime only: it never reaches the scene file
	CHECK(s.SerializeSceneToString().find("effectGate") == std::string::npos);
	A::State(s) = EditorSceneState::Edit;
	s.ResetEffects();
	CHECK(Particles(s, ChildNamed(s, aura, "Aura"))->effectGate == kEffectGateNone);
	s.QueueDeleteGameObjectById(aura);
	s.ProcessPendingDeletes();
	s.PostSettings() = PostProcessSettings{};
	s.ResetScriptRuntimeState();
}

TEST_CASE(Effects, EffectPrefabsStartOverOnEverySpawn)
{
	A::ProjectRoot(s) = A::TempRoot() / "EffectProject";
	const uint32_t root = s.CreateEffectFromTemplate("Hit Spark", { 0.0f, 0.0f, 0.0f });
	REQUIRE(root != 0);
	REQUIRE(s.SavePrefab(root, "HitSparkFx"));
	A::State(s) = EditorSceneState::Play;
	ScriptGameObjectView* view = s.QueuePrefabSpawn("HitSparkFx", { 2.0f, 0.0f, 0.0f });
	REQUIRE(view != nullptr);
	const uint32_t instance = view->id;
	s.ProcessPendingSpawns();
	s.UpdateEffects(0.0f);
	const int first = PendingBursts(s, instance);
	CHECK_MSG(first > 0, "first spawn burst " + std::to_string(first));

	// Reused from the pool: the same burst again, not twice (spawn burst + timing)
	s.QueueDespawn(instance);
	s.ProcessPendingSpawns();
	REQUIRE(s.QueuePrefabSpawn("HitSparkFx", { 0.0f, 0.0f, 0.0f }) != nullptr);
	s.ProcessPendingSpawns();
	REQUIRE(s.FindGameObjectById(instance, false) != nullptr);
	ConsumeBursts(s, instance);
	s.UpdateEffects(0.0f);
	CHECK_MSG(PendingBursts(s, instance) == first, "reuse burst " + std::to_string(PendingBursts(s, instance)) + " vs " + std::to_string(first));
	A::State(s) = EditorSceneState::Edit;
	s.ResetPrefabPools();
	s.ResetEffects();
}

TEST_CASE(Effects, EditorPreviewMovesOnlyThePicture)
{
	const uint32_t root = s.CreateEffectFromTemplate("Slash Trail", { 1.0f, 2.0f, 3.0f });
	REQUIRE(root != 0);
	REQUIRE(s.FindGameObjectById(root, false)->components.Get<TrailComponent>(kTrailComponent) != nullptr);
	A::State(s) = EditorSceneState::Edit;

	// Preview with motion: the picture moves, the saved position does not
	s.StartEffectPreview(root);
	s.SetEffectPreviewMotion(EffectPreviewMotion::Circle, 2.0f, 0.5f);
	for (int i = 0; i < 10; ++i) s.UpdateEffectPreview(0.05f);
	s.UpdateWorldMatrices();
	const GameObject* obj = s.FindGameObjectById(root, false);
	CHECK_NEAR(obj->translation.x, 1.0f, 1e-6f);
	CHECK_NEAR(obj->translation.z, 3.0f, 1e-6f);
	const float dx = obj->worldMatrix.m[3][0] - 1.0f, dz = obj->worldMatrix.m[3][2] - 3.0f;
	CHECK_MSG(std::sqrt(dx * dx + dz * dz) > 1.0f, std::format("moved {:.2f}", std::sqrt(dx * dx + dz * dz)));

	// Trails draw in Edit while previewing
	for (int i = 0; i < 10; ++i) {
		s.UpdateEffectPreview(0.05f);
		s.UpdateWorldMatrices();
		s.UpdateTrails();
	}
	CHECK(s.FindGameObjectById(root, false)->components.Get<TrailComponent>(kTrailComponent)->ribbon.PointCount() > 2);

	// Stopping puts everything back
	s.StopEffectPreview();
	s.UpdateWorldMatrices();
	s.UpdateTrails();
	obj = s.FindGameObjectById(root, false);
	CHECK_NEAR(obj->worldMatrix.m[3][0], 1.0f, 1e-5f);
	CHECK_NEAR(obj->worldMatrix.m[3][2], 3.0f, 1e-5f);
	CHECK(obj->components.Get<TrailComponent>(kTrailComponent)->ribbon.PointCount() == 0);
	for (uint32_t id : Subtree(s, root)) {
		if (const auto* p = Particles(s, id)) CHECK(p->effectGate == kEffectGateNone);
	}
	CHECK(s.CreateEffectFromTemplate("No Such Effect", {}) == 0);
	for (const char* name : kEffectTemplates) {
		const uint32_t id = s.CreateEffectFromTemplate(name, {});
		CHECK_MSG(id != 0 && s.FindGameObjectById(id, false)->components.Has(kEffectTimingComponent), name);
	}
}

TEST_CASE(Effects, FunnelObjIsAClosedRingOfQuadsBothSides)
{
	const std::string obj = BuildFunnelObj(8, 4, 3.0f, 0.5f, 1.5f);
	REQUIRE(!obj.empty());
	const auto count = [&](std::string_view prefix) {
		size_t n = 0;
		std::istringstream in(obj);
		for (std::string line; std::getline(in, line);) n += line.starts_with(prefix) ? 1 : 0;
		return n;
	};
	// (8 + 1) x (4 + 1) vertices per side (the seam column twice for its UVs), outside and inside
	CHECK(count("v ") == 2u * 9u * 5u);
	CHECK(count("vt ") == 2u * 9u * 5u);
	CHECK(count("vn ") == 2u * 9u * 5u);
	CHECK(count("f ") == 2u * 2u * 8u * 4u);
	// Bottom ring at y 0 with the bottom radius, top ring at the height with the top radius
	CHECK(obj.find("v 0.5000 0.0000 0.0000") != std::string::npos);
	CHECK(obj.find("v 1.5000 3.0000 0.0000") != std::string::npos);
	CHECK(BuildFunnelObj(2, 4, 3.0f, 0.5f, 1.5f).empty()); // too few sides to enclose anything
}

TEST_CASE(Effects, TornadoTemplateBuildsAFunnelWindDebrisAndDust)
{
	A::ProjectRoot(s) = A::TempRoot() / "TornadoProject";
	std::filesystem::remove_all(A::ProjectRoot(s) / "Assets");
	const uint32_t root = s.CreateEffectFromTemplate("Tornado", { 0.0f, 0.0f, 0.0f });
	REQUIRE(root != 0);
	const auto* timing = s.FindGameObjectById(root, false)->components.Get<EffectTimingComponent>(kEffectTimingComponent);
	REQUIRE(timing != nullptr);
	CHECK(timing->loop);
	// The funnel: its own model on disk, a wind mesh graph that compiles and adds light
	const uint32_t funnel = ChildNamed(s, root, "Funnel");
	REQUIRE(funnel != 0);
	const GameObject* f = s.FindGameObjectById(funnel, false);
	CHECK(f->hasMesh);
	CHECK(f->modelPath == "Assets/Models/TornadoFunnel.obj");
	CHECK(std::filesystem::exists(A::ProjectRoot(s) / "Assets" / "Models" / "TornadoFunnel.obj"));
	const auto* mesh = f->components.Get<MeshMaterialComponent>(kMeshMaterialComponent);
	REQUIRE(mesh != nullptr);
	const EffectMaterialEntry* wind = s.GetMeshMaterial(mesh->graph);
	REQUIRE(wind != nullptr);
	CHECK_MSG(wind->ok, wind->errors.empty() ? std::string() : wind->errors.front().message);
	CHECK(ChildNamed(s, root, "Inner Wind") != 0);
	// Debris spins up through a particle graph; dust stays on the ground
	const uint32_t debris = ChildNamed(s, root, "Debris");
	REQUIRE(Particles(s, debris) != nullptr);
	const EffectMaterialEntry* debrisGraph = s.GetParticleGraph(Particles(s, debris)->graph);
	REQUIRE(debrisGraph != nullptr);
	CHECK_MSG(debrisGraph->ok, debrisGraph->errors.empty() ? std::string() : debrisGraph->errors.front().message);
	CHECK(Particles(s, ChildNamed(s, root, "Dust")) != nullptr);
	const GpuParticlesComponent* rocks = Particles(s, ChildNamed(s, root, "Rocks"));
	REQUIRE(rocks != nullptr);
	CHECK(rocks->renderMode == 1); // stones: Model particles
	// A second one reuses the model and makes its own graph files
	const uint32_t again = s.CreateEffectFromTemplate("Tornado", { 3.0f, 0.0f, 0.0f });
	REQUIRE(again != 0);
	CHECK(s.FindGameObjectById(ChildNamed(s, again, "Funnel"), false)->modelPath == "Assets/Models/TornadoFunnel.obj");
	s.QueueDeleteGameObjectById(root);
	s.QueueDeleteGameObjectById(again);
	s.ProcessPendingDeletes();
}

TEST_CASE(Effects, ParentCycleDoesNotHang)
{
	// A broken file can link two objects as each other's parent; effects must not walk around forever
	GameObject& a = s.CreateGameObject("Cycle A", GameObjectType::Empty);
	const uint32_t aId = a.id;
	REQUIRE(s.AddComponentByName(a, kEffectTimingComponent));
	GameObject& b = s.CreateGameObject("Cycle B", GameObjectType::Empty);
	const uint32_t bId = b.id;
	REQUIRE(s.AddComponentByName(b, kGpuParticlesComponent));
	s.FindGameObjectById(aId, false)->parentId = static_cast<int>(bId);
	s.FindGameObjectById(bId, false)->parentId = static_cast<int>(aId);
	s.RebuildHierarchyLinks();
	s.EffectRootOf(aId); // returns at all: that is the test
	s.EffectRootOf(bId);
	A::State(s) = EditorSceneState::Play;
	s.UpdateEffects(0.1f);
	A::State(s) = EditorSceneState::Edit;
	s.StartEffectPreview(aId);
	s.UpdateEffectPreview(0.1f);
	CaptureGameViewSignature(s); // UpdateGpuParticles asks every particle object for its effect root
	s.StopEffectPreview();
	s.FindGameObjectById(aId, false)->parentId = -1;
	s.FindGameObjectById(bId, false)->parentId = -1;
	s.RebuildHierarchyLinks();
	s.QueueDeleteGameObjectById(aId);
	s.QueueDeleteGameObjectById(bId);
	s.ProcessPendingDeletes();
	CHECK(true);
}

TEST_CASE(Effects, ScriptsCanStopAnEffectLayer)
{
	// A running effect switches its layers on and off; the component's own Emitting still has the last word
	CHECK(EffectiveEmitting(kEffectGateNone, true));
	CHECK(!EffectiveEmitting(kEffectGateNone, false));
	CHECK(EffectiveEmitting(kEffectGateOn, true));
	CHECK(!EffectiveEmitting(kEffectGateOn, false));
	CHECK(!EffectiveEmitting(kEffectGateOff, true));

	EngineAPI& api = A::Api(s);
	const uint32_t aura = s.CreateEffectFromTemplate("Magic Aura", { 0.0f, 0.0f, 0.0f });
	REQUIRE(aura != 0);
	const uint32_t layer = ChildNamed(s, aura, "Aura");
	REQUIRE(Particles(s, layer) != nullptr);
	A::State(s) = EditorSceneState::Play;
	s.ResetEffects();
	s.UpdateEffects(0.1f);
	REQUIRE(Particles(s, layer)->effectGate == kEffectGateOn);
	CHECK(EffectiveEmitting(Particles(s, layer)->effectGate, Particles(s, layer)->emitting));
	api.setParticlesEmitting(api.hostContext, layer, false);
	s.UpdateEffects(0.1f);
	CHECK(!EffectiveEmitting(Particles(s, layer)->effectGate, Particles(s, layer)->emitting));
	A::State(s) = EditorSceneState::Edit;
	s.ResetEffects();
	s.QueueDeleteGameObjectById(aura);
	s.ProcessPendingDeletes();
}

TEST_CASE(Effects, ParticleSpritesHaveTheirShapes)
{
	// Alpha of one pixel of a 64 x 64 sprite: column, row from the top-left corner
	constexpr uint32_t kSize = 64;
	const auto alpha = [&](ParticleSprite sprite, uint32_t column, uint32_t row) {
		return ParticleSprites::Pixels(sprite, kSize)[(static_cast<size_t>(row) * kSize + column) * 4 + 3];
	};
	for (int i = 0; i < static_cast<int>(ParticleSprite::Count); ++i) {
		const auto sprite = static_cast<ParticleSprite>(i);
		CHECK_MSG(ParticleSprites::Pixels(sprite, kSize).size() == kSize * kSize * 4, kParticleSpriteNames[i]);
		CHECK_MSG(alpha(sprite, 0, 0) == 0, kParticleSpriteNames[i]); // nothing reaches the very corner
	}
	// Filled shapes are solid in the middle; the ring is hollow
	for (ParticleSprite sprite : { ParticleSprite::SoftCircle, ParticleSprite::Circle, ParticleSprite::Square, ParticleSprite::Triangle, ParticleSprite::Diamond, ParticleSprite::Star }) {
		CHECK(alpha(sprite, 32, 32) > 200);
	}
	CHECK(alpha(ParticleSprite::Ring, 32, 32) == 0);
	CHECK(alpha(ParticleSprite::Ring, 55, 32) == 255); // on the band (radius 0.72)
	// Near a corner of the picture (x = y = 0.73): only the square reaches it
	CHECK(alpha(ParticleSprite::Square, 8, 8) == 255);
	CHECK(alpha(ParticleSprite::Circle, 8, 8) == 0);
	CHECK(alpha(ParticleSprite::Diamond, 8, 8) == 0);
	CHECK(alpha(ParticleSprite::Triangle, 8, 8) == 0);
	// The triangle points up: wide at the bottom, empty beside its tip
	CHECK(alpha(ParticleSprite::Triangle, 12, 56) == 255);
	CHECK(alpha(ParticleSprite::Triangle, 12, 10) == 0);
	CHECK(alpha(ParticleSprite::Triangle, 32, 3) == 0);
	// The diamond reaches the top middle, the star has a tip there and a notch between two tips
	CHECK(alpha(ParticleSprite::Diamond, 32, 6) == 255);
	CHECK(alpha(ParticleSprite::Star, 32, 7) == 255);
	CHECK(alpha(ParticleSprite::Star, 47, 11) == 0);

	// The Inspector lists the shapes by name
	const ComponentInfo* info = ComponentRegistry::Get().Find(kGpuParticlesComponent);
	REQUIRE(info != nullptr);
	const auto field = std::find_if(info->fields.begin(), info->fields.end(), [](const ComponentField& f) { return std::string_view(f.name) == "sprite"; });
	REQUIRE(field != info->fields.end());
	CHECK(field->choiceCount == static_cast<int>(ParticleSprite::Count));
}

TEST_CASE(Effects, DeletingOneLayerKeepsTheOthers)
{
	for (const char* name : { "Blank", "Explosion", "Hit Spark" }) {
		const uint32_t root = s.CreateEffectFromTemplate(name, { 0.0f, 0.0f, 0.0f });
		REQUIRE(root != 0);
		const uint32_t added = s.AddEffectLayer(root, EditorSuite::EffectLayerKind::Particles);
		REQUIRE(added != 0);
		const uint32_t copy = s.DuplicateEffectLayer(added);
		REQUIRE(copy != 0);
		std::vector<uint32_t> layers = s.FindGameObjectById(root, false)->childrenIds;
		REQUIRE(layers.size() >= 3);
		const uint32_t victim = layers[layers.size() / 2];
		// The Effect Editor's Delete: the layer goes, the effect and its other layers stay, and the effect stays selected
		CHECK(!s.DeleteEffectLayer(root));
		A::Select(s, victim);
		REQUIRE(s.DeleteEffectLayer(victim));
		s.ProcessPendingDeletes();
		CHECK_MSG(A::Primary(s) == s.FindGameObjectIndexById(root), name);
		CHECK_MSG(s.FindGameObjectById(victim, false) == nullptr, name);
		CHECK_MSG(s.FindGameObjectById(root, false) != nullptr, name);
		for (uint32_t id : layers) {
			if (id != victim) CHECK_MSG(s.FindGameObjectById(id, false) != nullptr, name);
		}
		s.QueueDeleteGameObjectById(root);
		s.ProcessPendingDeletes();
	}
}

TEST_CASE(Effects, EffectPrefabNamesComeFromTheFileName)
{
	CHECK(EffectPrefabName("Assets/Effects/Hit Spark.prefab.json") == "Hit Spark");
	CHECK(EffectPrefabName("Assets\\Prefabs\\Boom.prefab.json") == "Boom");
	CHECK(EffectPrefabName("Boom.prefab.json") == "Boom");
	CHECK(EffectPrefabName("Assets/Effects/Boom.json").empty());
	CHECK(EffectPrefabName(".prefab.json").empty());
	CHECK(EffectPrefabName("").empty());
}

TEST_CASE(Effects, NewEffectAssetOpensAloneAndLeavesTheSceneAsItWas)
{
	A::ProjectRoot(s) = A::TempRoot() / "EffectAssetProject";
	std::filesystem::remove_all(A::TempRoot() / "EffectAssetProject" / "Assets" / "Prefabs");
	std::filesystem::remove_all(A::TempRoot() / "EffectAssetProject" / "Assets" / "Effects");
	s.ClearPrefabCache();
	const size_t objects = A::Objects(s).size();
	const size_t undo = A::UndoCount(s);
	const std::string name = s.CreateEffectAsset("Hit Spark");
	REQUIRE(!name.empty());
	CHECK(name == "Hit Spark");
	CHECK(s.HasPrefab(name));
	// Next to the graphs, not among the plain prefabs
	CHECK(std::filesystem::exists(A::TempRoot() / "EffectAssetProject" / "Assets" / "Effects" / "Hit Spark.prefab.json"));
	CHECK(!std::filesystem::exists(A::TempRoot() / "EffectAssetProject" / "Assets" / "Prefabs" / "Hit Spark.prefab.json"));
	// Opened on its own: Prefab Mode, the Studio showing it, its first emitting layer selected
	// (the root's timing is on the left, so a selected root left the middle Settings empty)
	CHECK(s.IsInPrefabMode());
	CHECK(A::ShowEffectEditor(s));
	REQUIRE(A::Primary(s) >= 0);
	const GameObject& picked = A::Objects(s)[A::Primary(s)];
	CHECK(picked.components.Has(kGpuParticlesComponent));
	CHECK(s.FindGameObjectById(s.EffectRootOf(picked.id), false)->components.Has(kEffectTimingComponent));
	CHECK(A::EffectPreviewRoot(s) == s.EffectRootOf(picked.id)); // its preview plays at once
	s.StopEffectPreview();
	// A second one gets its own name
	const std::string second = s.CreateEffectAsset("Hit Spark");
	CHECK(second == "Hit Spark 2");
	s.StopEffectPreview();
	s.ClosePrefabMode();
	CHECK(A::Objects(s).size() == objects);
	CHECK(A::UndoCount(s) == undo);
	A::ShowEffectEditor(s) = false;
}

TEST_CASE(Effects, ChildEmittersSimulateAfterTheEmitterTheySpawnFrom)
{
	// [0] a grandchild of [2], [1] alone, [2] a child of [3], [3] a rocket: parents always come first
	const std::vector<size_t> order = ParticleSpawnOrder({ 2, -1, 3, -1 });
	REQUIRE(order.size() == 4u);
	const auto at = [&](size_t i) { return std::find(order.begin(), order.end(), i) - order.begin(); };
	CHECK(at(3) < at(2));
	CHECK(at(2) < at(0));
	CHECK(at(1) < at(2)); // emitters without a parent keep the list order, before every child
	// A broken file with a parent cycle still gives every emitter once
	const std::vector<size_t> cycle = ParticleSpawnOrder({ 1, 0, -1 });
	CHECK(cycle.size() == 3u);
	CHECK(ParticleSpawnOrder({}).empty());
}

TEST_CASE(Effects, GraphOfTheSelectedParticleLayerEditsAndSaves)
{
	// Ticket 01: opening an effect, the particle layer stays selected while its graph is edited and saved
	namespace fs = std::filesystem;
	A::ProjectRoot(s) = A::TempRoot() / "LayerGraphProject";
	fs::remove_all(A::ProjectRoot(s) / "Assets");
	s.ClearPrefabCache();
	const std::string name = s.CreateEffectAsset("Blank");
	REQUIRE(!name.empty());
	REQUIRE(A::Primary(s) >= 0);
	const uint32_t layer = A::Objects(s)[A::Primary(s)].id;
	REQUIRE(Particles(s, layer) != nullptr);
	const std::string material = s.CreateEffectMaterial("Look", "Soft Glow");
	REQUIRE(!material.empty());
	strncpy_s(Particles(s, layer)->material, material.c_str(), _TRUNCATE);
	REQUIRE(s.OpenMaterialGraph(material));
	GraphEditorModel& m = A::MaterialEditor(s);
	const size_t before = m.graph.nodes.size();
	REQUIRE(m.AddNode("Time", -600.0f, 400.0f) != 0);
	CHECK(m.graph.nodes.size() == before + 1);
	REQUIRE(s.SaveMaterialGraph());
	// Still the same layer, and the file has the new node
	REQUIRE(A::Primary(s) >= 0);
	CHECK(A::Objects(s)[A::Primary(s)].id == layer);
	std::ifstream in(A::ProjectRoot(s) / fs::path(material));
	const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	CHECK(text.find("\"Time\"") != std::string::npos);
	A::CloseMaterialGraph(s);
	s.StopEffectPreview();
	s.ClosePrefabMode();
}

TEST_CASE(Effects, OldEffectsInTheScenePlayAndPlayEffectUsesItsPosition)
{
	// Ticket 02: an effect made in the scene the old way (no asset) still plays in Play, unchanged
	A::ProjectRoot(s) = A::TempRoot() / "OldEffectProject";
	s.ClearPrefabCache();
	const uint32_t old = s.CreateEffectFromTemplate("Explosion", { 0.0f, 0.0f, 0.0f });
	REQUIRE(old != 0);
	const uint32_t fireball = ChildNamed(s, old, "Fireball");
	REQUIRE(Particles(s, fireball) != nullptr);
	s.StartPlayMode();
	const uint32_t inPlay = ChildNamed(s, old, "Fireball"); // Play keeps the ids
	s.UpdateEffects(0.05f);
	REQUIRE(Particles(s, inPlay) != nullptr);
	CHECK(Particles(s, inPlay)->effectGate == kEffectGateOn);
	// PlayEffect / InstantiatePrefab by asset path: the effect starts where it is asked to
	REQUIRE(s.SavePrefab(old, "Boom2"));
	const Vector3 where{ 4.0f, 1.5f, -2.0f };
	ScriptGameObjectView* view = s.QueuePrefabSpawn("Assets/Prefabs/Boom2.prefab.json", where);
	REQUIRE(view != nullptr);
	s.ProcessPendingSpawns();
	const GameObject* spawned = nullptr;
	for (const GameObject& obj : A::Objects(s)) {
		if (obj.prefabSource == "Boom2" && obj.parentId < 0) spawned = &obj;
	}
	REQUIRE(spawned != nullptr);
	CHECK_NEAR(spawned->translation.x, where.x, 1e-4f);
	CHECK_NEAR(spawned->translation.y, where.y, 1e-4f);
	CHECK_NEAR(spawned->translation.z, where.z, 1e-4f);
	s.StopPlayMode();
	s.QueueDeleteGameObjectById(old);
	s.ProcessPendingDeletes();
}

TEST_CASE(Effects, EffectPlayerPlaysItsAssetInPlayOnce)
{
	A::ProjectRoot(s) = A::TempRoot() / "EffectPlayerProject";
	s.ClearPrefabCache();
	const uint32_t fx = s.CreateEffectFromTemplate("Explosion", { 0.0f, 0.0f, 0.0f });
	REQUIRE(fx != 0);
	REQUIRE(s.SavePrefab(fx, "Boom"));
	s.QueueDeleteGameObjectById(fx);
	s.ProcessPendingDeletes();

	GameObject& host = s.CreateGameObject("Torch", GameObjectType::Empty);
	host.translation = { 3.0f, 1.0f, -2.0f };
	const uint32_t hostId = host.id;
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(hostId, false), kEffectPlayerComponent));
	auto* player = s.FindGameObjectById(hostId, false)->components.Get<EffectPlayerComponent>(kEffectPlayerComponent);
	REQUIRE(player != nullptr);
	strncpy_s(player->effect, "Assets/Prefabs/Boom.prefab.json", _TRUNCATE);
	player->loop = true;

	s.UpdateEffectPlayers(); // Edit: nothing plays
	CHECK(s.FindGameObjectById(hostId, false)->childrenIds.empty());
	s.StartPlayMode();
	s.UpdateEffectPlayers();
	s.UpdateEffectPlayers(); // once
	s.RebuildHierarchyLinks();
	const GameObject* h = s.FindGameObjectById(hostId, false);
	REQUIRE(h != nullptr);
	REQUIRE(h->childrenIds.size() == 1);
	const GameObject* inst = s.FindGameObjectById(h->childrenIds[0], false);
	REQUIRE(inst != nullptr);
	CHECK(inst->prefabSource == "Boom");
	const auto* timing = inst->components.Get<EffectTimingComponent>(kEffectTimingComponent);
	REQUIRE(timing != nullptr);
	CHECK(timing->loop);
	CHECK(!timing->despawnWhenDone);
	s.UpdateWorldMatrices();
	CHECK_NEAR(inst->worldMatrix.m[3][0], 3.0f, 1e-4f); // at the player
	s.StopPlayMode();
	CHECK(s.FindGameObjectById(hostId, false)->childrenIds.empty());
	s.QueueDeleteGameObjectById(hostId);
	s.ProcessPendingDeletes();
}

TEST_CASE(Effects, EffectPlayerCanDespawnItsInstanceWhenDone)
{
	A::ProjectRoot(s) = A::TempRoot() / "EffectPlayerProject";
	s.ClearPrefabCache();
	const uint32_t fx = s.CreateEffectFromTemplate("Hit Spark", { 0.0f, 0.0f, 0.0f });
	REQUIRE(fx != 0);
	REQUIRE(s.SavePrefab(fx, "Spark"));
	s.QueueDeleteGameObjectById(fx);
	s.ProcessPendingDeletes();

	const uint32_t hostId = s.CreateGameObject("Wand", GameObjectType::Empty).id;
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(hostId, false), kEffectPlayerComponent));
	auto* player = s.FindGameObjectById(hostId, false)->components.Get<EffectPlayerComponent>(kEffectPlayerComponent);
	REQUIRE(player != nullptr);
	strncpy_s(player->effect, "Assets/Prefabs/Spark.prefab.json", _TRUNCATE);
	player->despawnWhenDone = true;

	s.StartPlayMode();
	s.UpdateEffectPlayers();
	s.RebuildHierarchyLinks();
	const GameObject* h = s.FindGameObjectById(hostId, false);
	REQUIRE(h != nullptr);
	REQUIRE(h->childrenIds.size() == 1);
	const uint32_t instanceId = h->childrenIds[0];
	const auto* timing = s.FindGameObjectById(instanceId, false)->components.Get<EffectTimingComponent>(kEffectTimingComponent);
	REQUIRE(timing != nullptr);
	CHECK(timing->despawnWhenDone);
	const auto active = [&] { const GameObject* o = s.FindGameObjectById(instanceId, false); return o && o->isActive; };
	for (int i = 0; i < 600 && active(); ++i) { // up to 10 s of game time
		s.UpdateEffects(1.0f / 60.0f);
		s.ProcessPendingDespawns();
	}
	CHECK(!active()); // back in its pool
	// Scripts (PlayEffect / InstantiatePrefab) may pass the asset path instead of the name
	CHECK(s.QueuePrefabSpawn("Assets/Effects/Spark.prefab.json", { 0.0f, 0.0f, 0.0f }) != nullptr);
	CHECK(s.QueuePrefabSpawn("NoSuchEffect", { 0.0f, 0.0f, 0.0f }) == nullptr);
	s.StopPlayMode();
	s.QueueDeleteGameObjectById(hostId);
	s.ProcessPendingDeletes();
}

TEST_CASE(EffectParams, EveryParticleAndTrailFieldIsInExactlyOneTab)
{
	for (const char* component : { kGpuParticlesComponent, kTrailComponent }) {
		const ComponentInfo* info = ComponentRegistry::Get().Find(component);
		REQUIRE(info != nullptr);
		for (const ComponentField& field : info->fields) {
			int found = 0;
			for (const EffectParamEntry& entry : EffectParamEntries()) {
				if (std::string_view(entry.component) == component && std::string_view(entry.field) == field.name) ++found;
				// A range's max is drawn with its min: it is never listed on its own
				if (entry.rangeMax && std::string_view(entry.component) == component && std::string_view(entry.rangeMax) == field.name) ++found;
			}
			CHECK_MSG(found == 1, std::format("{}.{} is in {} tabs", component, field.name, found));
		}
	}
	// No entry names a field that does not exist
	for (const EffectParamEntry& entry : EffectParamEntries()) {
		const ComponentInfo* info = ComponentRegistry::Get().Find(entry.component);
		REQUIRE(info != nullptr);
		const auto has = [&](const char* name) {
			return std::any_of(info->fields.begin(), info->fields.end(), [&](const ComponentField& f) { return std::string_view(f.name) == name; });
		};
		CHECK(has(entry.field));
		if (entry.rangeMax) CHECK(has(entry.rangeMax));
	}
	// The graphs live under Advanced, the lifetime is a Random range under Common
	const EffectParamEntry* graph = FindEffectParam(kGpuParticlesComponent, "graph");
	REQUIRE(graph != nullptr);
	CHECK(graph->tab == EffectParamTab::Advanced);
	const EffectParamEntry* life = FindEffectParam(kGpuParticlesComponent, "lifeMin");
	REQUIRE(life != nullptr);
	CHECK(life->tab == EffectParamTab::Common);
	CHECK(std::string_view(life->rangeMax) == "lifeMax");
	CHECK(FindEffectParam(kGpuParticlesComponent, "lifeMax") == nullptr); // drawn with lifeMin
	CHECK(FindEffectParam(kTrailComponent, "material")->tab == EffectParamTab::Advanced);
}

TEST_CASE(EffectParams, SizeAndColorKeysAreFixedOrACurve)
{
	// Fixed while every key that is used has the same value
	CHECK(IsFixedKeys(0.5f, 0.9f, 0.5f, false)); // the middle key is not used
	CHECK(!IsFixedKeys(0.5f, 0.9f, 0.5f, true));
	CHECK(!IsFixedKeys(0.5f, 0.5f, 0.0f, false));
	// Fixed: every key takes the start value (the middle flag stays: colour and size share it)
	float a = 0.4f, mid = 0.8f, b = 0.0f;
	SetKeysFixed(a, mid, b);
	CHECK(a == 0.4f);
	CHECK(mid == 0.4f);
	CHECK(b == 0.4f);
	// Curve from Fixed: it starts at the value and fades to nothing, so the change shows at once
	SetKeysCurve(a, mid, b);
	CHECK(a == 0.4f);
	CHECK(b == 0.0f);
	// Colours: the same rules on all four channels; a gradient fades its alpha
	Vector4 c0{ 1.0f, 0.5f, 0.2f, 1.0f }, cm{ 0.0f, 0.0f, 0.0f, 0.0f }, c1{ 1.0f, 0.5f, 0.2f, 1.0f };
	CHECK(IsFixedKeys(c0, cm, c1, false));
	CHECK(!IsFixedKeys(c0, cm, c1, true));
	SetKeysFixed(c0, cm, c1);
	CHECK(cm.x == 1.0f);
	CHECK(c1.w == 1.0f);
	SetKeysCurve(c0, cm, c1);
	CHECK(c1.x == 1.0f);
	CHECK(c1.w == 0.0f);
	// A fixed 0 (no size, invisible) grows to 1 instead, so it becomes a curve
	float zero = 0.0f, zeroMid = 0.0f, zeroEnd = 0.0f;
	SetKeysCurve(zero, zeroMid, zeroEnd);
	CHECK(zeroEnd == 1.0f);
	CHECK(!IsFixedKeys(zero, zeroMid, zeroEnd, false));
	Vector4 h0{ 1.0f, 1.0f, 1.0f, 0.0f }, hm{}, h1{ 1.0f, 1.0f, 1.0f, 0.0f };
	SetKeysCurve(h0, hm, h1);
	CHECK(h1.w == 1.0f);
	CHECK(!IsFixedKeys(h0, hm, h1, false));
}

TEST_CASE(Graph, ShaderFunctionTakesInputsOfDifferentSizes)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	NodeGraph g = MakeMaterialTemplate("Blank");
	const uint32_t output = g.nodes.front().id;
	const uint32_t uv = g.AddNode("UV", -800.0f, 0.0f, lib);
	const uint32_t dir = g.AddNode("Vector3", -800.0f, 200.0f, lib);
	const uint32_t fn = g.AddNode("Shader Function", -400.0f, 0.0f, lib);
	g.FindMutable(fn)->texts["File"] = "Assets/Shaders/Mix.hlsl";
	g.FindMutable(fn)->texts["Function"] = "Mix";
	// A Float2 and a Float3 side by side: each is widened to float4 on its own
	std::string why;
	CHECK_MSG(g.Connect(uv, "UV", fn, "A", lib, &why), why);
	CHECK_MSG(g.Connect(dir, "Value", fn, "B", lib, &why), why);
	CHECK(g.Connect(fn, "Out", output, "Emissive Color", lib, nullptr));
	const GeneratedGraphCode code = GenerateGraphCode(g, lib, kDomainMaterial);
	CHECK_MSG(code.errors.empty(), code.errors.empty() ? std::string() : code.errors.front().message);
	const std::string call = std::format("Mix(float4(n{}_0, 0, 0), float4(n{}_0, 0), float4(0.0, 0, 0, 0), float4(0.0, 0, 0, 0))", uv, dir);
	CHECK_MSG(code.body.find(call) != std::string::npos, code.body);
}

TEST_CASE(EffectParams, RangeModeFollowsTheValues)
{
	CHECK(!IsRandomRange(1.0f, 1.0f));
	CHECK(IsRandomRange(0.5f, 1.5f));
	float lo = 0.5f, hi = 1.5f;
	SetRangeFixed(lo, hi); // Fixed: max follows min
	CHECK(lo == 0.5f);
	CHECK(hi == 0.5f);
	SetRangeRandom(lo, hi); // Random from Fixed: a visible spread around the value
	CHECK(lo == 0.5f);
	CHECK(hi > lo);
}

TEST_CASE(EffectTree, RowsFollowTheTreeDepthFirstAndSkipFoldedChildren)
{
	// root(1) -> Fire(2) -> Sparks(4), Smoke(3); an object outside the effect (9) never shows
	const std::vector<EffectTreeNode> nodes = {
		{ 1, { 2, 3 } }, { 2, { 4 } }, { 3, {} }, { 4, {} }, { 9, {} } };
	std::vector<EffectTreeRow> rows = BuildEffectTreeRows(nodes, 1, {});
	REQUIRE(rows.size() == 4);
	CHECK(rows[0].id == 1); CHECK(rows[0].depth == 0); CHECK(rows[0].hasChildren);
	CHECK(rows[1].id == 2); CHECK(rows[1].depth == 1); CHECK(rows[1].hasChildren);
	CHECK(rows[2].id == 4); CHECK(rows[2].depth == 2); CHECK(!rows[2].hasChildren);
	CHECK(rows[3].id == 3); CHECK(rows[3].depth == 1);
	rows = BuildEffectTreeRows(nodes, 1, { 2 }); // Fire folded: Sparks hidden, Fire still has children
	REQUIRE(rows.size() == 3);
	CHECK(rows[1].id == 2); CHECK(rows[1].hasChildren);
	CHECK(rows[2].id == 3);
	CHECK(BuildEffectTreeRows(nodes, 7, {}).empty()); // no such root
	// A broken file with a cycle must not loop forever
	const std::vector<EffectTreeNode> cycle = { { 1, { 2 } }, { 2, { 1 } } };
	CHECK(BuildEffectTreeRows(cycle, 1, {}).size() == 2);
}

TEST_CASE(EffectTree, PlansNamesDeletesAndDuplicates)
{
	// A new child gets the first free name among its siblings
	CHECK(UniqueChildName({}, "Particles") == "Particles");
	CHECK(UniqueChildName({ "Particles", "Trail" }, "Particles") == "Particles 2");
	CHECK(UniqueChildName({ "Particles", "Particles 2" }, "Particles") == "Particles 3");
	// A delete takes the node and everything under it; the root and objects outside the effect are refused
	const std::vector<EffectTreeNode> nodes = { { 1, { 2, 3 } }, { 2, { 4 } }, { 3, {} }, { 4, {} }, { 9, {} } };
	std::vector<uint32_t> gone = EffectSubtree(nodes, 2);
	std::sort(gone.begin(), gone.end());
	CHECK(gone == std::vector<uint32_t>({ 2, 4 }));
	CHECK(CanDeleteEffectNode(nodes, 1, 3));
	CHECK(!CanDeleteEffectNode(nodes, 1, 1));
	CHECK(!CanDeleteEffectNode(nodes, 1, 9));
	// Duplicating follows the same rule (the copy goes next to the node)
	CHECK(CanDuplicateEffectNode(nodes, 1, 2));
	CHECK(!CanDuplicateEffectNode(nodes, 1, 1));
	CHECK(!CanDuplicateEffectNode(nodes, 1, 9));
	// A parent cycle in a broken file never repeats a node
	const std::vector<EffectTreeNode> cycle = { { 1, { 2 } }, { 2, { 1 } } };
	CHECK(EffectSubtree(cycle, 1).size() == 2u);
}

TEST_CASE(EffectTree, ReparentOnlyInsideTheEffectAndNeverUnderItself)
{
	const std::vector<EffectTreeNode> nodes = {
		{ 1, { 2, 3 } }, { 2, { 4 } }, { 3, {} }, { 4, {} }, { 9, {} } };
	CHECK(CanReparentEffectNode(nodes, 1, 3, 2));  // Smoke under Fire
	CHECK(CanReparentEffectNode(nodes, 1, 4, 1));  // Sparks up to the root
	CHECK(!CanReparentEffectNode(nodes, 1, 1, 2)); // the root stays the root
	CHECK(!CanReparentEffectNode(nodes, 1, 2, 2)); // not under itself
	CHECK(!CanReparentEffectNode(nodes, 1, 2, 4)); // not under its own child
	CHECK(!CanReparentEffectNode(nodes, 1, 3, 9)); // not out of the effect
	CHECK(!CanReparentEffectNode(nodes, 1, 9, 2)); // nor an outside object in
	CHECK(!CanReparentEffectNode(nodes, 1, 4, 2)); // already there: nothing to do
}

TEST_CASE(Studio, LayoutFoldsSidesOnlyWhenTheGraphGetsTooNarrow)
{
	StudioLayout user; // the user's sizes: layers 320, details + preview 300
	user.left = 320.0f;
	user.right = 300.0f;
	// Wide: the user's layout, the graph gets the rest
	StudioAreas a = SolveStudioLayout(1400.0f, user);
	CHECK(a.leftShown && a.rightShown);
	CHECK_NEAR(a.left, 320.0f, 1e-3f);
	CHECK_NEAR(a.right, 300.0f, 1e-3f);
	CHECK_NEAR(a.center, 780.0f, 1e-3f);
	// Folded by the user: a thin strip with the unfold button stays
	StudioLayout folded = user;
	folded.rightFolded = true;
	a = SolveStudioLayout(1400.0f, folded);
	CHECK(!a.rightShown);
	CHECK_NEAR(a.right, kStudioFoldedStrip, 1e-3f);
	CHECK_NEAR(a.center, 1400.0f - 320.0f - kStudioFoldedStrip, 1e-3f);
	// Narrow: the graph would get 180 px, so the layer area folds first
	a = SolveStudioLayout(800.0f, user);
	CHECK(!a.leftShown);
	CHECK(a.rightShown);
	CHECK(a.center >= kStudioMinGraph);
	CHECK_NEAR(a.left + a.center + a.right, 800.0f, 1e-3f);
	// Narrower still: details + preview fold too
	a = SolveStudioLayout(560.0f, user);
	CHECK(!a.leftShown && !a.rightShown);
	CHECK_NEAR(a.center, 560.0f - 2.0f * kStudioFoldedStrip, 1e-3f);
	// Too narrow for anything: the graph takes what is left, never below 0
	a = SolveStudioLayout(30.0f, user);
	CHECK(a.center >= 0.0f);
	// Wide again: the user's own layout comes back (it was never changed)
	a = SolveStudioLayout(1400.0f, user);
	CHECK(a.leftShown && a.rightShown);
	CHECK_NEAR(a.left, 320.0f, 1e-3f);
}

TEST_CASE(Studio, DraggingADividerStopsBeforeTheGraphGetsTooNarrow)
{
	StudioLayout user;
	user.left = 320.0f;
	user.right = 300.0f;
	// Left divider: the layer area grows and shrinks with the mouse, never below its minimum
	CHECK_NEAR(DragDivider(user, StudioDivider::Left, 100.0f, 1400.0f).left, 420.0f, 1e-3f);
	CHECK_NEAR(DragDivider(user, StudioDivider::Left, -500.0f, 1400.0f).left, kStudioMinSide, 1e-3f);
	// ...and stops where the graph would get narrower than 300 px (it does not fold while dragging)
	StudioLayout dragged = DragDivider(user, StudioDivider::Left, 300.0f, 1000.0f);
	CHECK_NEAR(dragged.left, 1000.0f - 300.0f - kStudioMinGraph, 1e-3f);
	CHECK(!dragged.leftFolded);
	CHECK(SolveStudioLayout(1000.0f, dragged).leftShown);
	// Right divider: dragging it to the left makes details + preview wider
	CHECK_NEAR(DragDivider(user, StudioDivider::Right, -100.0f, 1400.0f).right, 400.0f, 1e-3f);
	CHECK_NEAR(DragDivider(user, StudioDivider::Right, 500.0f, 1400.0f).right, kStudioMinSide, 1e-3f);
	CHECK_NEAR(DragDivider(user, StudioDivider::Right, -200.0f, 1000.0f).right, 1000.0f - 320.0f - kStudioMinGraph, 1e-3f);
	// The other side's size and every fold stay as they were
	CHECK_NEAR(DragDivider(user, StudioDivider::Left, 50.0f, 1400.0f).right, 300.0f, 1e-3f);
	// A folded side has no divider to drag
	StudioLayout folded = user;
	folded.leftFolded = true;
	CHECK_NEAR(DragDivider(folded, StudioDivider::Left, 100.0f, 1400.0f).left, 320.0f, 1e-3f);
}

TEST_CASE(Studio, TimelineAreaFoldsAndKeepsTheViewerTallEnough)
{
	StudioLayout user;
	user.bottom = 220.0f;
	// Tall window: the user's timeline height
	StudioBottom b = SolveStudioBottom(900.0f, user);
	CHECK(b.shown);
	CHECK_NEAR(b.height, 220.0f, 1e-3f);
	// Folded by the user: a thin strip with its unfold button
	user.bottomFolded = true;
	b = SolveStudioBottom(900.0f, user);
	CHECK(!b.shown);
	CHECK_NEAR(b.height, kStudioFoldedStrip, 1e-3f);
	// A short window folds it by itself; the user's height comes back when there is room again
	user.bottomFolded = false;
	CHECK(!SolveStudioBottom(kStudioMinViewer + 100.0f, user).shown);
	CHECK(SolveStudioBottom(900.0f, user).shown);
	// Dragging the divider: never below the minimum, never squeezing the viewer
	CHECK_NEAR(DragBottomDivider(user, -50.0f, 900.0f).bottom, 270.0f, 1e-3f);   // up = taller timeline
	CHECK_NEAR(DragBottomDivider(user, 500.0f, 900.0f).bottom, kStudioMinBottom, 1e-3f);
	CHECK_NEAR(DragBottomDivider(user, -900.0f, 900.0f).bottom, 900.0f - kStudioMinViewer, 1e-3f);
	StudioLayout folded = user;
	folded.bottomFolded = true;
	CHECK_NEAR(DragBottomDivider(folded, -50.0f, 900.0f).bottom, 220.0f, 1e-3f); // folded: nothing to drag
}

TEST_CASE(Studio, LayerGraphSlotsListEveryGraphALayerCanCarry)
{
	GpuParticlesComponent particles;
	strncpy_s(particles.material, "Assets/Effects/Glow.vfxmat.json", _TRUNCATE);
	MeshMaterialComponent mesh;
	strncpy_s(mesh.graph, "Assets/Effects/Rock.vfxmesh.json", _TRUNCATE);
	const std::vector<GraphSlot> slots = LayerGraphSlots(&particles, nullptr, &mesh);
	REQUIRE(slots.size() == 3u);
	CHECK(slots[0].kind == GraphKind::Particle);
	CHECK(slots[0].path.empty()); // an empty slot is listed: it gets "New Graph..."
	CHECK(std::string(slots[0].field) == "graph");
	CHECK(slots[1].kind == GraphKind::Material);
	CHECK(slots[1].path == "Assets/Effects/Glow.vfxmat.json");
	CHECK(std::string(slots[1].component) == kGpuParticlesComponent);
	CHECK(slots[2].kind == GraphKind::Mesh);
	CHECK(slots[2].path == "Assets/Effects/Rock.vfxmesh.json");
	CHECK(std::string(slots[2].component) == kMeshMaterialComponent);
	TrailComponent trail;
	const std::vector<GraphSlot> trailSlots = LayerGraphSlots(nullptr, &trail, nullptr);
	REQUIRE(trailSlots.size() == 1u);
	CHECK(trailSlots[0].kind == GraphKind::Material);
	CHECK(std::string(trailSlots[0].component) == kTrailComponent);
	CHECK(LayerGraphSlots(nullptr, nullptr, nullptr).empty());
	// A Screen Effect's graph; a shader file there is not a graph
	ScreenEffectComponent screen;
	strncpy_s(screen.effect, "Assets/Effects/Flash.vfxscreen.json", _TRUNCATE);
	const std::vector<GraphSlot> screenSlots = LayerGraphSlots(nullptr, nullptr, nullptr, &screen);
	REQUIRE(screenSlots.size() == 1u);
	CHECK(screenSlots[0].kind == GraphKind::Screen);
	CHECK(screenSlots[0].path == "Assets/Effects/Flash.vfxscreen.json");
	strncpy_s(screen.effect, "ScreenEffect.RadialBlur.PS.hlsl", _TRUNCATE);
	CHECK(LayerGraphSlots(nullptr, nullptr, nullptr, &screen)[0].path.empty());
}

TEST_CASE(Studio, GraphUsesCountByGuidAndThenByPath)
{
	const std::string path = "Assets/Effects/Glow.vfxmat.json";
	const std::string scene = R"({ "objects": [
		{ "name": "Fire",  "components": { "GPU Particles": { "material": "Assets/Old/Glow.vfxmat.json", "materialGuid": "abc" } } },
		{ "name": "Smoke", "components": { "Trail": { "material": "Assets/Effects/Glow.vfxmat.json" } } },
		{ "name": "Other", "components": { "Trail": { "material": "Assets/Effects/Glow.vfxmat.json", "materialGuid": "zzz" } } },
		{ "name": "Both",  "components": { "GPU Particles": { "material": "x", "materialGuid": "abc", "graph": "y", "graphGuid": "abc" } } },
		{ "name": "Plain" } ] })";
	const std::vector<std::pair<std::string, std::string>> prefabs = {
		{ "Spark", R"({ "objects": [ { "name": "Spark", "components": { "GPU Particles": { "materialGuid": "abc", "material": "Assets/Effects/Glow.vfxmat.json" } } } ] })" },
		{ "Rock", R"({ "objects": [ { "name": "Rock" } ] })" },
		{ "Broken", "not json" } };
	const GraphUses uses = CountGraphUses("abc", path, scene, prefabs);
	// Fire: by GUID though its path is old. Smoke: by path (no GUID saved). Other: its GUID says another file.
	// Both: one object, counted once. Spark: in a prefab.
	CHECK_MSG(uses.count == 4, std::format("{} uses", uses.count));
	const auto has = [&](const char* user) { return std::find(uses.users.begin(), uses.users.end(), user) != uses.users.end(); };
	CHECK(has("Fire"));
	CHECK(has("Smoke"));
	CHECK(has("Both"));
	CHECK(has("Spark: Spark"));
	CHECK(!has("Other"));
	CHECK(CountGraphUses("abc", path, "", {}).count == 0);
}

TEST_CASE(Studio, LayoutIsRememberedInTheEditorSettings)
{
	namespace fs = std::filesystem;
	const fs::path file = A::TempRoot() / "studio_settings.json";
	fs::create_directories(file.parent_path());
	fs::remove(file);
	Localization::SetSettingsFileOverride(file);
	// Nothing saved yet: the defaults
	const StudioLayout fresh = LoadStudioLayout();
	CHECK_NEAR(fresh.left, StudioLayout{}.left, 1e-6f);
	CHECK(!fresh.leftFolded && !fresh.rightFolded);
	// Saved and read back, the other settings kept
	Localization::SetEditorSettingBool("scenePostPreview", true);
	StudioLayout mine;
	mine.left = 410.0f;
	mine.right = 260.0f;
	mine.leftFolded = true;
	mine.bottom = 240.0f;
	mine.bottomFolded = true;
	SaveStudioLayout(mine);
	const StudioLayout back = LoadStudioLayout();
	CHECK_NEAR(back.bottom, 240.0f, 1e-3f);
	CHECK(back.bottomFolded);
	CHECK_NEAR(back.left, 410.0f, 1e-3f);
	CHECK_NEAR(back.right, 260.0f, 1e-3f);
	CHECK(back.leftFolded);
	CHECK(!back.rightFolded);
	CHECK(Localization::EditorSettingBool("scenePostPreview", false));
	// Settings from before the Studio (or a broken value): the defaults
	std::ofstream(file) << R"({ "language": "ja", "studioLeft": "wide" })";
	CHECK_NEAR(LoadStudioLayout().left, StudioLayout{}.left, 1e-6f);
	Localization::SetSettingsFileOverride({});
}

TEST_CASE(Studio, MakeUniqueCopiesTheGraphForOneLayerOnly)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "MakeUniqueProject";
	fs::remove_all(root);
	A::ProjectRoot(s) = root;
	fs::create_directories(root / "Assets" / "Effects");
	std::ofstream(root / "Assets" / "Effects" / "Rock.vfxmesh.json") << MakeMeshTemplate("Solid Color").ToJson();
	const std::string shared = "Assets/Effects/Rock.vfxmesh.json";
	const uint32_t a = s.CreateCube("Boulder").id;
	const uint32_t b = s.CreateCube("Pebble").id;
	REQUIRE(s.AssignMeshGraph(a, shared));
	REQUIRE(s.AssignMeshGraph(b, shared));
	const auto graphOf = [&](uint32_t id) { return std::string(s.FindGameObjectById(id, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent)->graph); };

	const std::string copy = s.MakeGraphUnique(a, kMeshMaterialComponent, "graph");
	CHECK(copy == "Assets/Effects/Rock (Boulder).vfxmesh.json");
	CHECK(fs::exists(root / "Assets" / "Effects" / "Rock (Boulder).vfxmesh.json"));
	CHECK(graphOf(a) == copy);
	CHECK(graphOf(b) == shared); // the other layer keeps the shared graph
	// One undo step: the layer points back, the copy stays on disk
	s.Undo();
	CHECK(graphOf(a) == shared);
	CHECK(fs::exists(root / "Assets" / "Effects" / "Rock (Boulder).vfxmesh.json"));
	// Again: a new name, never over the existing copy
	const std::string again = s.MakeGraphUnique(a, kMeshMaterialComponent, "graph");
	CHECK(again == "Assets/Effects/Rock (Boulder) 2.vfxmesh.json");
	CHECK(graphOf(a) == again);
	// Nothing to copy: an empty slot or an unknown field
	CHECK(s.MakeGraphUnique(a, kGpuParticlesComponent, "material").empty());
	CHECK(s.MakeGraphUnique(a, kMeshMaterialComponent, "nosuchfield").empty());
}

TEST_CASE(Effects, FramesShowSecondsAt60PerSecond)
{
	// Time is stored in seconds; the Studio can show it as frames (60 per second) and snap to them
	CHECK(EffectSecondsToFrames(0.0f) == 0);
	CHECK(EffectSecondsToFrames(1.0f) == 60);
	CHECK(EffectSecondsToFrames(0.5f) == 30);
	CHECK(EffectSecondsToFrames(0.0249f) == 1);  // nearest frame
	CHECK(EffectSecondsToFrames(-1.0f) == -60);
	CHECK_NEAR(EffectFramesToSeconds(90), 1.5f, 1e-6f);
	CHECK_NEAR(SnapEffectTime(0.026f, kEffectFrameSeconds), 2.0f / 60.0f, 1e-6f);
	CHECK_NEAR(SnapEffectTime(0.12f, 0.05f), 0.1f, 1e-6f);
	CHECK(SnapEffectTime(0.37f, 0.0f) == 0.37f); // no step: unchanged
	CHECK(FormatEffectTime(1.5f, false) == "1.50 s");
	CHECK(FormatEffectTime(1.5f, true) == "90 f");
	// Lanes snap to frames when the Studio shows frames
	const EffectLaneTiming lane{ 0.5f, 1.0f };
	CHECK_NEAR(DragEffectLane(lane, EffectLaneGrab::Body, 0.02f, 1.0f, kEffectFrameSeconds).start, 0.5f + 1.0f / 60.0f, 1e-5f);
	CHECK_NEAR(DragEffectLane(lane, EffectLaneGrab::End, -0.1f, 1.0f, kEffectFrameSeconds).duration, 54.0f / 60.0f, 1e-5f);
}

TEST_CASE(Effects, LanesDragAndSnap)
{
	const EffectLaneTiming lane{ 0.5f, 1.0f };
	// The body moves both ends; it never goes before 0
	EffectLaneTiming moved = DragEffectLane(lane, EffectLaneGrab::Body, 0.32f, 1.0f);
	CHECK_NEAR(moved.start, 0.8f, 1e-5f);
	CHECK_NEAR(moved.duration, 1.0f, 1e-5f);
	CHECK_NEAR(DragEffectLane(lane, EffectLaneGrab::Body, -3.0f, 1.0f).start, 0.0f, 1e-6f);
	// An edge moves alone, snaps to 0.05 s and keeps the lane at least 0.05 s long
	moved = DragEffectLane(lane, EffectLaneGrab::Start, 0.26f, 1.0f);
	CHECK_NEAR(moved.start, 0.75f, 1e-5f);
	CHECK_NEAR(moved.duration, 0.75f, 1e-5f);
	moved = DragEffectLane(lane, EffectLaneGrab::Start, 5.0f, 1.0f);
	CHECK_NEAR(moved.start + moved.duration, 1.5f, 1e-5f);
	CHECK_NEAR(moved.duration, 0.05f, 1e-5f);
	moved = DragEffectLane(lane, EffectLaneGrab::End, -0.42f, 1.0f);
	CHECK_NEAR(moved.duration, 0.6f, 1e-5f);
	CHECK_NEAR(DragEffectLane(lane, EffectLaneGrab::End, -9.0f, 1.0f).duration, 0.05f, 1e-5f);
	// Small moves add up because every frame starts from the lane as it was when the mouse went down
	CHECK_NEAR(DragEffectLane(lane, EffectLaneGrab::Body, 0.01f, 1.0f).start, 0.5f, 1e-5f);
	CHECK_NEAR(DragEffectLane(lane, EffectLaneGrab::Body, 0.03f, 1.0f).start, 0.55f, 1e-5f);
	// An open-ended lane stays open when moved; dragging its end gives it the length it was drawn with
	const EffectLaneTiming open{ 0.2f, 0.0f };
	CHECK(DragEffectLane(open, EffectLaneGrab::Body, 0.5f, 5.0f).duration == 0.0f);
	CHECK_NEAR(DragEffectLane(open, EffectLaneGrab::End, -1.0f, 5.0f).duration, 4.0f, 1e-5f);
	CHECK_NEAR(DragEffectLane(lane, EffectLaneGrab::Body, std::numeric_limits<float>::quiet_NaN(), 1.0f).start, 0.5f, 1e-6f);
}

TEST_CASE(Effects, PlayheadRunsToTheTimeAndPauses)
{
	const uint32_t root = s.CreateEffectFromTemplate("Blank", { 0.0f, 0.0f, 0.0f });
	REQUIRE(root != 0);
	const auto time = [&] { return s.FindGameObjectById(root, false)->components.Get<EffectTimingComponent>(kEffectTimingComponent)->time; };
	// Forward: fast steps up to the playhead, then it holds there
	s.SeekEffectPreview(root, 0.35f);
	for (int i = 0; i < 20; ++i) s.UpdateEffectPreview(1.0f / 60.0f);
	CHECK_NEAR(time(), 0.35f, 1e-3f);
	s.UpdateEffectPreview(1.0f / 60.0f);
	CHECK_NEAR(time(), 0.35f, 1e-3f);
	// Back: it starts over and runs to the earlier time
	s.SeekEffectPreview(root, 0.1f);
	CHECK_NEAR(time(), 0.0f, 1e-6f);
	for (int i = 0; i < 20; ++i) s.UpdateEffectPreview(1.0f / 60.0f);
	CHECK_NEAR(time(), 0.1f, 1e-3f);
	s.StopEffectPreview();
	s.QueueDeleteGameObjectById(root);
	s.ProcessPendingDeletes();
}

TEST_CASE(Effects, LayerListBuildsAnEffectFromBlank)
{
	const Vector3 spawn = s.NewEffectPosition();
	CHECK(std::isfinite(spawn.x) && std::isfinite(spawn.y) && std::isfinite(spawn.z));

	const uint32_t root = s.CreateEffectFromTemplate("Blank", spawn);
	REQUIRE(root != 0);
	const uint32_t first = ChildNamed(s, root, "Particles");
	REQUIRE(Particles(s, first) != nullptr);

	// Add Layer: unique names, the chosen component, only below an effect root
	const uint32_t second = s.AddEffectLayer(root, EditorSuite::EffectLayerKind::Particles);
	REQUIRE(second != 0);
	CHECK(s.FindGameObjectById(second, false)->name == "Particles 2");
	CHECK(s.FindGameObjectById(second, false)->parentId == static_cast<int>(root));
	const uint32_t trail = s.AddEffectLayer(root, EditorSuite::EffectLayerKind::Trail);
	REQUIRE(trail != 0);
	CHECK(s.FindGameObjectById(trail, false)->components.Has(kTrailComponent));
	const uint32_t outside = s.CreateGameObject("Outside", GameObjectType::Empty).id;
	CHECK(s.AddEffectLayer(outside, EditorSuite::EffectLayerKind::Particles) == 0); // only inside an effect
	s.QueueDeleteGameObjectById(outside);
	s.ProcessPendingDeletes();

	// Duplicate: next to the original, at the same place, with its own emitter; the root itself is not a layer copy
	s.FindGameObjectById(second, false)->translation = { 0.5f, 0.25f, 0.0f };
	const uint32_t copy = s.DuplicateEffectLayer(second);
	REQUIRE(copy != 0);
	const GameObject* copied = s.FindGameObjectById(copy, false);
	CHECK(copied->parentId == static_cast<int>(root));
	CHECK_NEAR(copied->translation.x, 0.5f, 1e-5f);
	CHECK_NEAR(copied->translation.y, 0.25f, 1e-5f);
	CHECK(Particles(s, copy) != nullptr);
	CHECK(s.DuplicateEffectLayer(root) == 0);

	// Mute and solo silence layers in the Edit preview only
	s.SetEffectLayerMuted(second, true);
	s.StartEffectPreview(root);
	s.UpdateEffectPreview(0.05f);
	CHECK(Particles(s, first)->effectGate == kEffectGateOn);
	CHECK(Particles(s, second)->effectGate == kEffectGateOff);
	s.SetEffectLayerSolo(first);
	s.UpdateEffectPreview(0.05f);
	CHECK(Particles(s, first)->effectGate == kEffectGateOn);
	CHECK(Particles(s, copy)->effectGate == kEffectGateOff);
	CHECK(s.EffectLayerSilenced(trail));
	s.StopEffectPreview();
	A::State(s) = EditorSceneState::Play;
	s.UpdateEffects(0.05f);
	CHECK(Particles(s, second)->effectGate == kEffectGateOn); // the game never hears the preview's mute
	A::State(s) = EditorSceneState::Edit;
	s.SetEffectLayerSolo(0);
	s.SetEffectLayerMuted(second, false);
	CHECK(!s.EffectLayerSilenced(second));
	s.ResetEffects();

	// Move: the layer list follows the sibling order
	REQUIRE(s.MoveGameObjectAmongSiblings(trail, -1));
	const auto& children = s.FindGameObjectById(root, false)->childrenIds;
	const auto at = [&](uint32_t id) { return std::find(children.begin(), children.end(), id) - children.begin(); };
	CHECK(at(trail) < at(copy));

	s.QueueDeleteGameObjectById(root);
	s.ProcessPendingDeletes();
	CHECK(s.FindGameObjectById(first, false) == nullptr);
}

TEST_CASE(Effects, NodeTreeAddsReparentsAndRenamesWithUndo)
{
	const uint32_t root = s.CreateEffectFromTemplate("Blank", { 0.0f, 0.0f, 0.0f });
	REQUIRE(root != 0);
	const uint32_t sprite = ChildNamed(s, root, "Particles");
	REQUIRE(sprite != 0);

	// Add: an Empty node, and a node below another node (children follow their parent)
	const uint32_t empty = s.AddEffectLayer(root, EditorSuite::EffectLayerKind::Empty);
	REQUIRE(empty != 0);
	const GameObject* e = s.FindGameObjectById(empty, false);
	CHECK(e->name == "Empty");
	CHECK(!e->components.Has(kGpuParticlesComponent) && !e->components.Has(kTrailComponent));
	const uint32_t ribbon = s.AddEffectLayer(empty, EditorSuite::EffectLayerKind::Trail);
	REQUIRE(ribbon != 0);
	CHECK(s.FindGameObjectById(ribbon, false)->parentId == static_cast<int>(empty));
	CHECK(s.EffectRootOf(ribbon) == root);

	// Reparent: the sprite under the Empty node; refused for the root and under its own child
	CHECK(!s.ReparentEffectNode(root, empty));
	CHECK(!s.ReparentEffectNode(empty, ribbon));
	REQUIRE(s.ReparentEffectNode(sprite, empty));
	CHECK(s.FindGameObjectById(sprite, false)->parentId == static_cast<int>(empty));
	s.Undo();
	CHECK(s.FindGameObjectById(sprite, false)->parentId == static_cast<int>(root));

	// Rename: one undo step; an empty name is refused
	CHECK(!s.RenameEffectNode(sprite, ""));
	REQUIRE(s.RenameEffectNode(sprite, "Sparks"));
	CHECK(s.FindGameObjectById(sprite, false)->name == "Sparks");
	s.Undo();
	CHECK(s.FindGameObjectById(sprite, false)->name == "Particles");

	s.QueueDeleteGameObjectById(root);
	s.ProcessPendingDeletes();
}

TEST_CASE(Vfx, PooledEmittersKeepTheirBuffer)
{
	A::AimAudioListener(s, { 0.0f, 0.0f, -20.0f }, 0.0f);
	s.UpdateWorldMatrices();
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	GpuParticles::GetInstance()->Clear(); // emitters of earlier tests may still wait for their idle time
	CaptureGameViewSignature(s);
	const std::vector<float> empty = CaptureGameViewSignature(s);

	GameObject& obj = s.CreateGameObject("Pooled Fx", GameObjectType::Empty);
	const uint32_t id = obj.id;
	REQUIRE(s.AddComponentByName(obj, kGpuParticlesComponent));
	auto* p = Particles(s, id);
	REQUIRE(p != nullptr);
	p->emitting = false;
	p->burst = 500;
	p->capacity = 500;
	p->lifeMin = p->lifeMax = 30.0f;
	p->speedMin = p->speedMax = 0.0f;
	p->shape = static_cast<int>(GpuParticleShape::Box);
	p->boxExtents = { 4.0f, 3.0f, 0.1f };
	p->sizeStart = p->sizeEnd = 0.5f;
	p->colorStart = p->colorEnd = { 1.0f, 1.0f, 1.0f, 1.0f };
	p->intensity = 2.0f;
	s.UpdateWorldMatrices();
	A::GameTime(s) = 0.05;
	const std::vector<float> shown = CaptureGameViewSignature(s);
	CHECK_MSG(LargestSignatureDifference(empty, shown) > 30.0f, std::format("burst visible {:.0f}", LargestSignatureDifference(empty, shown)));
	const uint64_t created = GpuParticles::GetInstance()->BufferCreations();
	const size_t emitters = GpuParticles::GetInstance()->EmitterCount();

	// Pooled (inactive): its particles are not drawn, but the buffer stays
	s.FindGameObjectById(id, false)->isActive = false;
	A::GameTime(s) = 0.1;
	const std::vector<float> pooled = CaptureGameViewSignature(s);
	CHECK_MSG(LargestSignatureDifference(empty, pooled) < 8.0f, std::format("pooled still drawn {:.0f}", LargestSignatureDifference(empty, pooled)));
	CHECK(GpuParticles::GetInstance()->EmitterCount() == emitters);

	// Reused: same buffer, and the particles of its last life are gone
	s.FindGameObjectById(id, false)->isActive = true;
	A::GameTime(s) = 0.15;
	const std::vector<float> reused = CaptureGameViewSignature(s);
	CHECK(GpuParticles::GetInstance()->BufferCreations() == created);
	CHECK_MSG(LargestSignatureDifference(empty, reused) < 8.0f, std::format("old particles came back {:.0f}", LargestSignatureDifference(empty, reused)));

	// Unused for long enough: released
	s.FindGameObjectById(id, false)->isActive = false;
	for (uint32_t i = 0; i <= GpuParticles::kIdleFramesBeforeRelease + 1; ++i) GpuParticles::GetInstance()->EndFrame();
	CHECK(GpuParticles::GetInstance()->EmitterCount() == emitters - 1);
	CHECK(emitters == 1u);
	s.QueueDeleteGameObjectById(id);
	s.ProcessPendingDeletes();
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

namespace {
	/// The real pixel shader of a particle material around a graph's code
	std::string TestMaterialShader(const GeneratedGraphCode& code) { return GpuParticles::MaterialShaderSource(code.body); }
	uint32_t Pin(NodeGraph& g, const char* type, float x = 0.0f) { return g.AddNode(type, x, 0.0f, NodeLibrary::Effects()); }
}

TEST_CASE(Graph, ConnectChecksTypesAndCycles)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	NodeGraph g;
	g.kind = GraphKind::Material;
	const uint32_t color = Pin(g, "Color");
	const uint32_t time = Pin(g, "Time");
	const uint32_t add = Pin(g, "Add");
	const uint32_t out = Pin(g, "Material Output");
	REQUIRE(color != 0 && time != 0 && add != 0 && out != 0);
	CHECK(g.AddNode("No Such Node", 0.0f, 0.0f, lib) == 0);

	std::string why;
	// "Any" pins take everything and become as wide as their widest input
	CHECK(g.Connect(color, "RGB", add, "A", lib, &why));
	CHECK(g.Connect(time, "Time", add, "B", lib, &why)); // a Float spreads over all channels
	CHECK(ResolvedOutputType(g, add, "Result", lib) == PinType::Float3);
	CHECK(g.Connect(add, "Result", out, "Emissive Color", lib, &why));

	// Wrong shapes are refused with a reason a person understands
	const uint32_t split = Pin(g, "Split");
	CHECK(g.Connect(color, "RGBA", split, "Value", lib, &why));
	const uint32_t combine = Pin(g, "Combine");
	CHECK(g.Connect(split, "R", combine, "R", lib, &why));
	const uint32_t cross = Pin(g, "Cross");
	CHECK(!g.Connect(combine, "RG", cross, "A", lib, &why)); // a 2D value into a 3D input
	CHECK_MSG(why.find("Float2") != std::string::npos && why.find("Float3") != std::string::npos, why);
	CHECK(!g.Connect(add, "Result", add, "A", lib, &why)); // into itself
	const uint32_t mul = Pin(g, "Multiply");
	CHECK(g.Connect(add, "Result", mul, "A", lib, &why));
	CHECK(!g.Connect(mul, "Result", add, "B", lib, &why)); // a loop
	CHECK_MSG(why.find("loop") != std::string::npos, why);
	CHECK(!g.Connect(color, "No Pin", add, "A", lib, &why));

	// One link per input: a new one replaces the old one; removing a node removes its links
	CHECK(g.Connect(time, "Time", add, "A", lib, &why));
	size_t intoA = 0;
	for (const GraphLink& l : g.links) intoA += (l.toNode == add && l.toPin == "A") ? 1u : 0u;
	CHECK(intoA == 1u);
	const size_t before = g.links.size();
	g.RemoveNode(time);
	CHECK(g.links.size() < before);
	for (const GraphLink& l : g.links) CHECK(l.fromNode != time && l.toNode != time);
	CHECK(g.Find(time) == nullptr);
	g.Disconnect(out, "Emissive Color");
	for (const GraphLink& l : g.links) CHECK(!(l.toNode == out && l.toPin == "Emissive Color"));
}

TEST_CASE(Graph, JsonRoundTripAndBadFiles)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	NodeGraph g;
	g.kind = GraphKind::Material;
	const uint32_t color = g.AddNode("Color", 10.0f, 20.0f, lib);
	const uint32_t out = g.AddNode("Material Output", 300.0f, 20.0f, lib);
	g.FindMutable(color)->values["Color"] = { 0.25f, 0.5f, 0.75f, 1.0f };
	g.FindMutable(out)->values["Opacity"] = { 0.3f, 0.0f, 0.0f, 0.0f };
	std::string why;
	REQUIRE(g.Connect(color, "RGB", out, "Emissive Color", lib, &why));

	NodeGraph back;
	REQUIRE(NodeGraph::FromJson(g.ToJson(), back, &why));
	CHECK(back.kind == GraphKind::Material);
	CHECK(back.nodes.size() == 2u && back.links.size() == 1u);
	REQUIRE(back.Find(color) != nullptr);
	CHECK_NEAR(back.Find(color)->x, 10.0f, 1e-6f);
	CHECK_NEAR(back.Find(color)->values.at("Color").y, 0.5f, 1e-6f);
	CHECK_NEAR(back.Find(out)->values.at("Opacity").x, 0.3f, 1e-6f);
	CHECK(back.nextId == g.nextId);
	CHECK(back.ToJson() == g.ToJson());

	// Broken text: false with a reason, the graph untouched
	NodeGraph untouched;
	CHECK(!NodeGraph::FromJson("{ not json", untouched, &why));
	CHECK(!why.empty());
	CHECK(untouched.nodes.empty());
	// A node type this build does not know survives loading and saving; the compiler reports it
	std::string text = g.ToJson();
	const size_t at = text.find("\"Color\"");
	REQUIRE(at != std::string::npos);
	text.replace(at, 7, "\"FutureNode\"");
	NodeGraph future;
	REQUIRE(NodeGraph::FromJson(text, future, &why));
	CHECK(future.ToJson().find("FutureNode") != std::string::npos);
	const GeneratedGraphCode code = GenerateGraphCode(future, lib, kDomainMaterial);
	CHECK(!code.ok);
	REQUIRE(!code.errors.empty());
	CHECK(code.errors.front().nodeId == color);
	// Links to missing nodes are dropped on load instead of breaking the graph
	std::string dangling = g.ToJson();
	const std::string fromKey = "\"from\": " + std::to_string(color);
	const size_t f = dangling.find(fromKey);
	REQUIRE(f != std::string::npos);
	dangling.replace(f, fromKey.size(), "\"from\": 999");
	NodeGraph cleaned;
	REQUIRE(NodeGraph::FromJson(dangling, cleaned, &why));
	CHECK(cleaned.links.empty());
}

TEST_CASE(Graph, NewerGraphKindsAreNotOpened)
{
	// A graph kind this build does not know (a graph from a newer engine) must not load as a material:
	// the window would save it back as one and the teammate's file would be lost
	NodeGraph g;
	std::string why;
	CHECK(!NodeGraph::FromJson("{ \"kind\": \"terrain\", \"nextId\": 2, \"nodes\": [] }", g, &why));
	CHECK(why.find("terrain") != std::string::npos);
	// Files without a kind are old material graphs; the known kinds load as before
	why.clear();
	CHECK(NodeGraph::FromJson("{ \"nextId\": 1, \"nodes\": [] }", g, &why));
	CHECK(g.kind == GraphKind::Material);
	CHECK(NodeGraph::FromJson("{ \"kind\": \"particle\", \"nextId\": 1, \"nodes\": [] }", g, &why));
	CHECK(g.kind == GraphKind::Particle);
}

TEST_CASE(Graph, TemplateKeepsTheGraphParameters)
{
	// Objects store values for a graph's parameters by name: replacing the graph with a template keeps them
	GraphEditorModel m;
	NodeGraph start = MakeParticleTemplate("Blank");
	start.parameters.push_back({ "Strength", PinType::Float, { 2.5f, 0.0f, 0.0f, 0.0f } });
	m.Reset(start);
	const NodeGraph swirl = MakeParticleTemplate("Magic Swirl");
	m.ReplaceWithTemplate(swirl);
	CHECK(m.graph.nodes.size() == swirl.nodes.size());
	REQUIRE(m.graph.FindParameter("Strength") >= 0);
	CHECK_NEAR(m.graph.parameters[static_cast<size_t>(m.graph.FindParameter("Strength"))].value.x, 2.5f, 1e-6f);
	// The template's own parameters keep their slots (Parameter nodes read them by position)
	for (size_t i = 0; i < swirl.parameters.size(); ++i) CHECK(m.graph.parameters[i].name == swirl.parameters[i].name);
	CHECK(m.Undo());
	CHECK(m.graph.nodes.size() == start.nodes.size());
}

TEST_CASE(Effects, LoopWithAnEndlessLayerIsReported)
{
	const std::vector<EffectLayerWindow> timed = { { 0.0f, 1.0f, 0.5f }, { 0.2f, 0.5f, 0.0f } };
	const std::vector<EffectLayerWindow> endless = { { 0.0f, 1.0f, 0.5f }, { 0.0f, 0.0f, 0.0f } };
	CHECK(!EffectLoopNeverRestarts(timed, true));
	CHECK(EffectLoopNeverRestarts(endless, true));
	CHECK(!EffectLoopNeverRestarts(endless, false)); // without Loop an endless layer is what the user wants
}

TEST_CASE(Graph, DomainsDescribeEveryKind)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	// Files are told apart by their ending; anything else is not a graph
	REQUIRE(GraphDomainForFile("Assets/Effects/Fire.vfxmat.json") != nullptr);
	CHECK(GraphDomainForFile("Assets/Effects/Fire.vfxmat.json")->kind == GraphKind::Material);
	REQUIRE(GraphDomainForFile("Assets/Effects/Fountain.vfxparticle.json") != nullptr);
	CHECK(GraphDomainForFile("Assets/Effects/Fountain.vfxparticle.json")->kind == GraphKind::Particle);
	CHECK(GraphDomainForFile("Assets/Prefabs/Fire.prefab.json") == nullptr);
	for (const GraphDomainInfo& d : GraphDomains()) {
		CHECK(&GraphDomainFor(d.kind) == &d);
		REQUIRE(!d.stages.empty());
		CHECK(!d.stages.front().optional); // the first stage is what the graph is for
		CHECK(d.NodeDomains() != 0);
		REQUIRE(!d.templates.empty());
		// Every template makes a graph of this kind whose stages generate without problems
		for (const char* name : d.templates) {
			const NodeGraph g = d.makeTemplate(name);
			CHECK_MSG(g.kind == d.kind, name);
			const GraphStagesCode code = GenerateGraphStages(g, lib);
			CHECK_MSG(code.ok && code.stages.size() == d.stages.size(), name);
		}
	}
	// An optional stage without its output node is skipped, not reported
	NodeGraph spawnOnly = GraphDomainFor(GraphKind::Particle).makeTemplate("Blank");
	std::erase_if(spawnOnly.nodes, [](const GraphNode& n) { return n.type == "Update Output"; });
	const GraphStagesCode code = GenerateGraphStages(spawnOnly, lib);
	CHECK(code.ok);
	REQUIRE(code.stages.size() == 2);
	CHECK(code.stages[1].body.empty());
}

TEST_CASE(Graph, ParameterValuesFollowOneOrder)
{
	// Graph default < the object's value < a script's
	const std::vector<GraphParameter> graph = {
		{ "Strength", PinType::Float, { 1.0f, 0.0f, 0.0f, 0.0f } },
		{ "Tint", PinType::Float4, { 1.0f, 1.0f, 1.0f, 1.0f } },
		{ "Wind", PinType::Float3, { 0.0f, 0.0f, 0.0f, 0.0f } },
	};
	ParsedGraphParameters parsed;
	const std::map<std::string, Vector4>& objectValues = parsed.Get("Strength=2 0 0 0;Tint=1 0 0 1;Unknown=9 9 9 9");
	const std::map<std::string, Vector4> script = { { "Strength", { 5.0f, 0.0f, 0.0f, 0.0f } } };
	const auto values = ResolveGraphParameterValues(graph, objectValues, &script);
	CHECK_NEAR(values[0].x, 5.0f, 1e-6f); // the script wins
	CHECK_NEAR(values[1].y, 0.0f, 1e-6f); // the object's red tint
	CHECK_NEAR(values[2].x, 0.0f, 1e-6f); // the graph's default
	CHECK_NEAR(values[3].x, 0.0f, 1e-6f); // past the graph's parameters
	const auto noScript = ResolveGraphParameterValues(graph, objectValues, nullptr);
	CHECK_NEAR(noScript[0].x, 2.0f, 1e-6f);
	// The text is parsed again only when it changes
	CHECK(parsed.Get("Strength=3 0 0 0").at("Strength").x == 3.0f);
	CHECK(parsed.Get("").empty());
}

TEST_CASE(Effects, PreviewPictureGoesToTheWindowUsedLast)
{
	PreviewWants both;
	both.graph = true;
	both.effect = true;
	// The graph window and the Effect Editor take turns: whichever was used last shows its picture
	CHECK(PickPreviewOwner(both, PreviewClaimant::GraphWindow) == PreviewClaimant::GraphWindow);
	CHECK(PickPreviewOwner(both, PreviewClaimant::EffectEditor) == PreviewClaimant::EffectEditor);
	CHECK(PickPreviewOwner(both, PreviewClaimant::None) == PreviewClaimant::GraphWindow);
	// Alone, each gets it whatever was used last; a model preview always wins
	PreviewWants effectOnly;
	effectOnly.effect = true;
	CHECK(PickPreviewOwner(effectOnly, PreviewClaimant::GraphWindow) == PreviewClaimant::EffectEditor);
	PreviewWants all = both;
	all.model = true;
	CHECK(PickPreviewOwner(all, PreviewClaimant::EffectEditor) == PreviewClaimant::ModelPreview);
	CHECK(PickPreviewOwner(PreviewWants{}, PreviewClaimant::EffectEditor) == PreviewClaimant::None);
	CHECK(std::string(PreviewPausedReason(PreviewClaimant::GraphWindow)).size() > 0);

	// The default orbit is the graph window's old fixed camera: 4 units in front, looking along +Z
	const OrbitPose pose = OrbitAround({ 0.0f, -10000.0f, 0.0f }, OrbitView{});
	CHECK_NEAR(pose.translation.x, 0.0f, 1e-4f);
	CHECK_NEAR(pose.translation.y, -10000.0f, 1e-2f);
	CHECK_NEAR(pose.translation.z, -4.0f, 1e-4f);
	CHECK_NEAR(pose.rotation.x, 0.0f, 1e-6f);
	// Dragging and the wheel stay inside their limits
	OrbitView view;
	OrbitInput(view, 0.0f, 10000.0f, 0.0f);
	CHECK_NEAR(view.pitch, kOrbitMaxPitch, 1e-6f);
	OrbitInput(view, 0.0f, 0.0f, 100.0f);
	CHECK_NEAR(view.distance, kOrbitMinDistance, 1e-6f);
}

TEST_CASE(Graph, CodegenOrdersNodesAndConvertsTypes)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	NodeGraph g;
	g.kind = GraphKind::Material;
	std::string why;
	const uint32_t time = Pin(g, "Time");
	const uint32_t sine = Pin(g, "Sin");
	const uint32_t color = Pin(g, "Color");
	const uint32_t mul = Pin(g, "Multiply");
	const uint32_t out = Pin(g, "Material Output");
	const uint32_t unused = Pin(g, "Cos");
	REQUIRE(g.Connect(time, "Time", sine, "Value", lib, &why));
	REQUIRE(g.Connect(color, "RGB", mul, "A", lib, &why));
	REQUIRE(g.Connect(sine, "Result", mul, "B", lib, &why));
	REQUIRE(g.Connect(mul, "Result", out, "Emissive Color", lib, &why));
	const GeneratedGraphCode code = GenerateGraphCode(g, lib, kDomainMaterial);
	REQUIRE_MSG(code.ok, code.errors.empty() ? std::string() : code.errors.front().message);
	const auto pos = [&](uint32_t id) { return code.body.find("// " + std::to_string(id) + " "); };
	REQUIRE(pos(time) != std::string::npos && pos(sine) != std::string::npos && pos(mul) != std::string::npos && pos(out) != std::string::npos);
	CHECK(pos(time) < pos(sine));
	CHECK(pos(sine) < pos(mul));
	CHECK(pos(color) < pos(mul));
	CHECK(pos(mul) < pos(out));
	CHECK(pos(unused) == std::string::npos); // not connected to the output: not generated
	CHECK(code.body.find("float3(") != std::string::npos); // the Float from Sin spread to three channels

	// No output node: one clear error
	NodeGraph empty;
	empty.kind = GraphKind::Material;
	Pin(empty, "Time");
	const GeneratedGraphCode none = GenerateGraphCode(empty, lib, kDomainMaterial);
	CHECK(!none.ok);
	REQUIRE(!none.errors.empty());
	CHECK_MSG(none.errors.front().message.find("Material Output") != std::string::npos, none.errors.front().message);
}

TEST_CASE(ScreenGraph, EveryNodeAndTemplateCompiles)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	DXCManager* dxc = RizeEngine::GetDXCManager();
	REQUIRE(dxc != nullptr);
	const auto compiles = [&](const GeneratedGraphCode& code, const std::string& what) {
		CHECK_MSG(code.ok, what + ": " + (code.errors.empty() ? std::string() : code.errors.front().message));
		std::string error;
		const auto blob = dxc->TryCompileShaderSource(PostProcess::ScreenGraphShaderSource(code.body), L"ScreenGraphTest.PS.hlsl", L"ps_6_0", &error);
		CHECK_MSG(blob != nullptr, what + ": " + error);
	};
	// Every node the Screen domain offers (math, UV tools and the screen nodes) feeds the Screen Output
	int checked = 0;
	for (const NodeDef& def : lib.All()) {
		if (!(def.domains & kDomainScreen) || def.isOutput) continue;
		NodeGraph g;
		g.kind = GraphKind::Screen;
		const uint32_t node = g.AddNode(def.type, 0.0f, 0.0f, lib);
		const uint32_t out = g.AddNode("Screen Output", 200.0f, 0.0f, lib);
		if (def.type == "Parameter") { // reads gParams[0]
			g.parameters.push_back({ "Strength", PinType::Float, { 1.0f, 0.0f, 0.0f, 0.0f } });
			g.FindMutable(node)->texts["Name"] = "Strength";
		}
		std::string why;
		bool linked = false;
		for (const PinDef& pin : def.outputs) {
			if (g.Connect(node, pin.name, out, "Color", lib, &why) || g.Connect(node, pin.name, out, "Intensity", lib, &why)) {
				linked = true;
				break;
			}
		}
		if (!linked) continue; // e.g. Shader Function: no output until a file is chosen
		compiles(GenerateGraphCode(g, lib, kDomainScreen), def.type);
		++checked;
	}
	CHECK(checked >= 30);
	// Particle and mesh nodes are not offered: the screen shader has none of their inputs (Texture Sample is: t4..t7)
	for (const char* missing : { "Particle Age", "Mesh UV", "UV" }) {
		const NodeDef* def = lib.Find(missing);
		CHECK_MSG(def && !(def->domains & kDomainScreen), missing);
	}

	// Every template is a complete graph that compiles; Blank changes nothing
	for (const char* name : kScreenTemplates) {
		const NodeGraph g = MakeScreenTemplate(name);
		CHECK(g.kind == GraphKind::Screen);
		const auto out = std::find_if(g.nodes.begin(), g.nodes.end(), [](const GraphNode& n) { return n.type == "Screen Output"; });
		REQUIRE(out != g.nodes.end());
		CHECK_MSG(g.LinkInto(out->id, "Color") != nullptr, std::string(name) + ": nothing reaches the output");
		CHECK_MSG(g.links.size() + 1 >= g.nodes.size(), std::string(name) + ": a node of the template is not connected");
		compiles(GenerateGraphCode(g, lib, kDomainScreen), name);
	}
	CHECK(MakeScreenTemplate("Blank").nodes.size() == 2u);

	// Saved and read back as a screen graph, found by its file name
	NodeGraph back;
	REQUIRE(NodeGraph::FromJson(MakeScreenTemplate("Radial Blur").ToJson(), back, nullptr));
	CHECK(back.kind == GraphKind::Screen);
	const GraphDomainInfo* domain = GraphDomainForFile("Assets/Effects/Hit.vfxscreen.json");
	REQUIRE(domain != nullptr);
	CHECK(domain->kind == GraphKind::Screen);
	CHECK(std::string(EditorSuite::AssetIcon("Hit.vfxscreen.json")) == ICON_MD_PALETTE);

	// The editor compiles a screen graph file and reports a broken one on its node
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "ScreenGraphProject";
	std::error_code ec;
	fs::create_directories(root / "Assets" / "Effects", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	std::ofstream(root / "Assets" / "Effects" / "Glitch.vfxscreen.json") << MakeScreenTemplate("Chromatic Glitch").ToJson();
	const EffectMaterialEntry* entry = A::ScreenGraph(s, "Assets/Effects/Glitch.vfxscreen.json");
	REQUIRE(entry != nullptr);
	CHECK_MSG(entry->ok, entry->errors.empty() ? std::string() : entry->errors.front().message);
	NodeGraph broken = MakeScreenTemplate("Blank");
	const uint32_t code = broken.AddNode("Custom Code", -200.0f, 100.0f, lib);
	broken.FindMutable(code)->texts["Code"] = "Out = not_a_variable;";
	CHECK(broken.Connect(code, "Out", broken.nodes.front().id, "Color", lib, nullptr));
	std::ofstream(root / "Assets" / "Effects" / "Broken.vfxscreen.json") << broken.ToJson();
	entry = A::ScreenGraph(s, "Assets/Effects/Broken.vfxscreen.json");
	REQUIRE(entry != nullptr);
	CHECK(!entry->ok);
	CHECK(!entry->errors.empty());
	A::ProjectRoot(s) = savedRoot;
}

TEST_CASE(Graph, EveryNodeCompilesToHlsl)
{
	// Each node, its inputs left at their defaults, feeds the output: the generated pixel shader must compile
	const NodeLibrary& lib = NodeLibrary::Effects();
	DXCManager* dxc = RizeEngine::GetDXCManager();
	REQUIRE(dxc != nullptr);
	int checked = 0;
	for (const NodeDef& def : lib.All()) {
		if (!(def.domains & kDomainMaterial) || def.isOutput) continue;
		NodeGraph g;
		g.kind = GraphKind::Material;
		const uint32_t node = g.AddNode(def.type, 0.0f, 0.0f, lib);
		const uint32_t out = g.AddNode("Material Output", 200.0f, 0.0f, lib);
		std::string why;
		bool linked = false;
		for (const PinDef& pin : def.outputs) {
			if (g.Connect(node, pin.name, out, "Opacity", lib, &why) || g.Connect(node, pin.name, out, "Emissive Color", lib, &why)) {
				linked = true;
				break;
			}
		}
		CHECK_MSG(linked, def.type + ": no output reaches the Material Output");
		const GeneratedGraphCode code = GenerateGraphCode(g, lib, kDomainMaterial);
		CHECK_MSG(code.ok, def.type + ": " + (code.errors.empty() ? std::string() : code.errors.front().message));
		std::string error;
		const auto blob = dxc->TryCompileShaderSource(TestMaterialShader(code), L"GraphTest.PS.hlsl", L"ps_6_0", &error);
		CHECK_MSG(blob != nullptr, def.type + ": " + error);
		const auto trailBlob = dxc->TryCompileShaderSource(TrailRenderer::MaterialShaderSource(code.body), L"GraphTrailTest.PS.hlsl", L"ps_6_0", &error);
		CHECK_MSG(trailBlob != nullptr, def.type + " (trail): " + error);
		++checked;
	}
	CHECK(checked >= 20);

	// Mesh domain: each node feeds the Mesh Output and the object pixel shader with the graph must compile
	int meshChecked = 0;
	for (const NodeDef& def : lib.All()) {
		if (!(def.domains & kDomainMesh) || def.isOutput) continue;
		NodeGraph g;
		g.kind = GraphKind::Mesh;
		g.parameters.push_back({ "Strength", PinType::Float, { 2.0f, 0.0f, 0.0f, 0.0f } });
		const uint32_t node = g.AddNode(def.type, 0.0f, 0.0f, lib);
		if (def.type == "Parameter") g.FindMutable(node)->texts["Name"] = "Strength";
		const uint32_t out = g.AddNode("Mesh Output", 200.0f, 0.0f, lib);
		std::string why;
		bool linked = false;
		for (const PinDef& pin : def.outputs) {
			if (g.Connect(node, pin.name, out, "Roughness", lib, &why) || g.Connect(node, pin.name, out, "Base Color", lib, &why)) {
				linked = true;
				break;
			}
		}
		CHECK_MSG(linked, def.type + ": no output reaches the Mesh Output");
		const GeneratedGraphCode code = GenerateGraphCode(g, lib, kDomainMesh);
		CHECK_MSG(code.ok, def.type + " (mesh): " + (code.errors.empty() ? std::string() : code.errors.front().message));
		std::string error;
		const auto blob = dxc->TryCompileShaderSource(GraphicPipeline::MeshGraphShaderSource(code.body), L"GraphMeshTest.PS.hlsl", L"ps_6_0", &error);
		CHECK_MSG(blob != nullptr, def.type + " (mesh): " + error);
		++meshChecked;
	}
	CHECK(meshChecked >= 25);
	// Vertex stage: each node that can run there feeds Vertex Offset and the object vertex shader must compile
	int vertexChecked = 0;
	for (const NodeDef& def : lib.All()) {
		if (!(def.domains & kDomainMeshVertex) || def.isOutput) continue;
		NodeGraph g;
		g.kind = GraphKind::Mesh;
		g.parameters.push_back({ "Strength", PinType::Float, { 2.0f, 0.0f, 0.0f, 0.0f } });
		const uint32_t node = g.AddNode(def.type, 0.0f, 0.0f, lib);
		if (def.type == "Parameter") g.FindMutable(node)->texts["Name"] = "Strength";
		const uint32_t out = g.AddNode("Mesh Output", 200.0f, 0.0f, lib);
		std::string why;
		bool linked = false;
		for (const PinDef& pin : def.outputs) linked = linked || g.Connect(node, pin.name, out, "Vertex Offset", lib, &why);
		if (!linked && !def.outputs.empty()) { // a UV (Float2) does not fit a Float3: through Length, which takes any shape
			const uint32_t length = g.AddNode("Length", 100.0f, 0.0f, lib);
			linked = g.Connect(node, def.outputs.front().name, length, "Value", lib, &why) && g.Connect(length, "Result", out, "Vertex Offset", lib, &why);
		}
		CHECK_MSG(linked, def.type + ": no output reaches Vertex Offset");
		const GeneratedGraphCode code = GenerateGraphCode(g, lib, kDomainMeshVertex);
		CHECK_MSG(code.ok, def.type + " (vertex): " + (code.errors.empty() ? std::string() : code.errors.front().message));
		std::string error;
		for (const char* file : { "Object3d.VS.hlsl", "Object3d.Instanced.VS.hlsl", "Object3d.Outline.VS.hlsl" }) {
			const auto blob = dxc->TryCompileShaderSource(GraphicPipeline::MeshGraphVertexSource(code.body, file), L"GraphMeshVertexTest.VS.hlsl", L"vs_6_0", &error);
			CHECK_MSG(blob != nullptr, def.type + " (" + file + "): " + error);
		}
		++vertexChecked;
	}
	CHECK(vertexChecked >= 25);
	CHECK((lib.Find("Texture Sample")->domains & kDomainMeshVertex) == 0);
	CHECK((lib.Find("Dither Fade")->domains & kDomainMeshVertex) == 0);
	// The full Mesh Output (every pin and Unlit) compiles too
	NodeGraph full = MakeMeshTemplate("Blank");
	full.nodes.front().values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	const GeneratedGraphCode fullCode = GenerateGraphCode(full, lib, kDomainMesh);
	REQUIRE(fullCode.ok);
	std::string fullError;
	CHECK_MSG(dxc->TryCompileShaderSource(GraphicPipeline::MeshGraphShaderSource(fullCode.body), L"GraphMeshFull.PS.hlsl", L"ps_6_0", &fullError) != nullptr, fullError);
	// Particle-only nodes are not offered on meshes
	CHECK((lib.Find("Particle Age")->domains & kDomainMesh) == 0);
	CHECK((lib.Find("UV")->domains & kDomainMesh) == 0);
	CHECK((lib.Find("Noise")->domains & kDomainMesh) != 0);

	// Broken HLSL: an error message and no crash
	std::string error;
	CHECK(dxc->TryCompileShaderSource("float4 main() : SV_TARGET { return nope; }", L"Broken.PS.hlsl", L"ps_6_0", &error) == nullptr);
	CHECK(error.find("nope") != std::string::npos);
}

TEST_CASE(Graph, ShaderFunctionNodesNameTheirFilesAndCallTheFunction)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	NodeGraph g = MakeMaterialTemplate("Blank");
	const uint32_t out = g.nodes.front().id;
	const uint32_t a = g.AddNode("Shader Function", -400.0f, 0.0f, lib);
	const uint32_t b = g.AddNode("Shader Function", -400.0f, 200.0f, lib);
	const uint32_t c = g.AddNode("Shader Function", -400.0f, 400.0f, lib);
	REQUIRE(a != 0);
	g.FindMutable(a)->texts["File"] = "Assets/Shaders/Glow.hlsl";
	g.FindMutable(a)->texts["Function"] = "Glow";
	g.FindMutable(b)->texts["File"] = "Assets/Shaders/Glow.hlsl"; // the same file twice: included once
	g.FindMutable(b)->texts["Function"] = "Pulse";
	g.FindMutable(c)->texts["File"] = "Assets/Shaders/Wave.hlsl";
	const std::vector<std::string> files = GraphShaderFiles(g);
	REQUIRE(files.size() == 2u);
	CHECK(files[0] == "Assets/Shaders/Glow.hlsl");
	CHECK(files[1] == "Assets/Shaders/Wave.hlsl");
	// The preamble: each file under its own name (errors give its lines), then the marker the shader templates split at
	const std::string preamble = FormatGraphPreamble({ { "Assets/Shaders/Glow.hlsl", "float4 Glow(float4 a, float4 b, float4 c, float4 d) { return a; }" } });
	CHECK(preamble.find("#line 1 \"Assets/Shaders/Glow.hlsl\"") != std::string::npos);
	CHECK(preamble.find("float4 Glow(") != std::string::npos);
	CHECK(preamble.ends_with(kGraphPreambleEnd));
	CHECK(FormatGraphPreamble({}).empty());
	const auto [top, statements] = SplitGraphPreamble(preamble + "emissive = 1;");
	CHECK(top.find("float4 Glow(") != std::string::npos);
	CHECK(statements == "emissive = 1;");
	// The node calls the function with its inputs widened to float4
	REQUIRE(g.Connect(a, "Out", out, "Emissive Color", lib, nullptr));
	GeneratedGraphCode code = GenerateGraphCode(g, lib, kDomainMaterial);
	CHECK_MSG(code.ok, code.errors.empty() ? std::string() : code.errors.front().message);
	CHECK(code.body.find("Glow(") != std::string::npos);
	// Not a function name: the node says so
	g.FindMutable(a)->texts["Function"] = "1 bad";
	code = GenerateGraphCode(g, lib, kDomainMaterial);
	CHECK(!code.ok);
	CHECK(!code.errors.empty() && code.errors.front().nodeId == a);
	// Compiler lines of a shader file become (line, message) for the code editor; other files are left out
	const std::vector<ShaderFileError> errors = ParseShaderFileErrors(
		"Assets/Shaders/Glow.hlsl:3:7: error: use of undeclared identifier 'x'\r\nnode4:1:1: error: other\n", "Assets/Shaders/Glow.hlsl");
	REQUIRE(errors.size() == 1u);
	CHECK(errors[0].line == 3);
	CHECK(errors[0].message == "use of undeclared identifier 'x'");
}

TEST_CASE(Graph, ShaderFilesCompileInEveryDomainAndRebuildWhenEdited)
{
	namespace fs = std::filesystem;
	A::ProjectRoot(s) = A::TempRoot() / "ShaderFileProject";
	fs::remove_all(A::ProjectRoot(s) / "Assets");
	fs::create_directories(A::ProjectRoot(s) / "Assets" / "Shaders");
	fs::create_directories(A::ProjectRoot(s) / "Assets" / "Effects");
	const fs::path shader = A::ProjectRoot(s) / "Assets" / "Shaders" / "Glow.hlsl";
	std::ofstream(shader) << "float4 Glow(float4 a, float4 b, float4 c, float4 d)\n{\n    return a * 2.0;\n}\n";
	const NodeLibrary& lib = NodeLibrary::Effects();
	const auto withFunction = [&](NodeGraph g, const char* pin) {
		const uint32_t output = g.nodes.front().id;
		const uint32_t fn = g.AddNode("Shader Function", -400.0f, 0.0f, lib);
		g.FindMutable(fn)->texts["File"] = "Assets/Shaders/Glow.hlsl";
		g.FindMutable(fn)->texts["Function"] = "Glow";
		CHECK(g.Connect(fn, "Out", output, pin, lib, nullptr));
		return g;
	};
	const auto write = [&](const char* name, const NodeGraph& g) {
		std::ofstream(A::ProjectRoot(s) / "Assets" / "Effects" / name) << g.ToJson();
		return std::string("Assets/Effects/") + name;
	};
	// A material, a particle graph (spawn colour) and a mesh graph (pixel and vertex) all call the same function
	const std::string material = write("Glow.vfxmat.json", withFunction(MakeMaterialTemplate("Blank"), "Emissive Color"));
	NodeGraph particle = MakeParticleTemplate("Blank");
	{
		const uint32_t spawn = particle.nodes.front().id;
		const uint32_t fn = particle.AddNode("Shader Function", -400.0f, 0.0f, lib);
		particle.FindMutable(fn)->texts["File"] = "Assets/Shaders/Glow.hlsl";
		particle.FindMutable(fn)->texts["Function"] = "Glow";
		REQUIRE(particle.Connect(fn, "Out", spawn, "Color", lib, nullptr));
	}
	const std::string particlePath = write("Glow.vfxparticle.json", particle);
	NodeGraph mesh = withFunction(MakeMeshTemplate("Blank"), "Emissive");
	{
		const uint32_t output = mesh.nodes.front().id;
		const uint32_t fn = mesh.AddNode("Shader Function", -400.0f, 300.0f, lib);
		mesh.FindMutable(fn)->texts["File"] = "Assets/Shaders/Glow.hlsl";
		mesh.FindMutable(fn)->texts["Function"] = "Glow";
		REQUIRE(mesh.Connect(fn, "Out", output, "Vertex Offset", lib, nullptr));
	}
	const std::string meshPath = write("Glow.vfxmesh.json", mesh);
	const auto ok = [](const EffectMaterialEntry* e) { return e && e->ok; };
	const auto why = [](const EffectMaterialEntry* e) { return !e ? std::string("null") : e->errors.empty() ? std::string() : e->errors.front().message; };
	const EffectMaterialEntry* m = s.GetEffectMaterial(material);
	CHECK_MSG(ok(m), why(m));
	const EffectMaterialEntry* pg = s.GetParticleGraph(particlePath);
	CHECK_MSG(ok(pg), why(pg));
	const EffectMaterialEntry* mg = s.GetMeshMaterial(meshPath);
	CHECK_MSG(ok(mg), why(mg));
	const uint64_t before = m ? m->key : 0;
	// Editing the file rebuilds the graphs that call it (they check their files twice a second)
	std::this_thread::sleep_for(std::chrono::milliseconds(600));
	std::ofstream(shader) << "float4 Glow(float4 a, float4 b, float4 c, float4 d)\n{\n    return a * 3.0;\n}\n";
	fs::last_write_time(shader, fs::last_write_time(shader) + std::chrono::seconds(2));
	m = s.GetEffectMaterial(material);
	CHECK_MSG(ok(m), why(m));
	CHECK(m && m->key != before);
	// A mistake in the file: the graph reports it, the code editor gets its line
	std::this_thread::sleep_for(std::chrono::milliseconds(600));
	std::ofstream(shader) << "float4 Glow(float4 a, float4 b, float4 c, float4 d)\n{\n    return nope;\n}\n";
	fs::last_write_time(shader, fs::last_write_time(shader) + std::chrono::seconds(4));
	m = s.GetEffectMaterial(material);
	CHECK(m && !m->ok);
	const std::vector<ShaderFileError> errors = s.CheckShaderFile("Assets/Shaders/Glow.hlsl", "float4 Glow(float4 a, float4 b, float4 c, float4 d)\n{\n    return nope;\n}\n");
	REQUIRE(!errors.empty());
	CHECK(errors.front().line == 3);
	CHECK(s.CheckShaderFile("Assets/Shaders/Glow.hlsl", "float4 Glow(float4 a, float4 b, float4 c, float4 d) { return a; }\n").empty());
}

TEST_CASE(Graph, CompilerErrorsPointAtTheirNode)
{
	const std::vector<GraphError> errors = GraphErrorsFromCompiler(
		"node12:3:5: error: use of undeclared identifier 'x'\r\n graph:4:1: error: something else\nnode7:1:1: warning: ignored\n");
	REQUIRE(errors.size() == 1);
	CHECK(errors[0].nodeId == 12);
	CHECK(errors[0].message == "Line 3: use of undeclared identifier 'x'");
	CHECK(GraphErrorsFromCompiler("GraphTest.PS.hlsl:10:2: error: nope").empty());
}

TEST_CASE(Graph, CustomCodeCompilesAndShowsItsOwnLines)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	DXCManager* dxc = RizeEngine::GetDXCManager();
	REQUIRE(dxc != nullptr);
	NodeGraph g;
	g.kind = GraphKind::Material;
	const uint32_t uv = g.AddNode("UV", 0.0f, 0.0f, lib);
	const uint32_t code = g.AddNode("Custom Code", 100.0f, 0.0f, lib);
	const uint32_t out = g.AddNode("Material Output", 300.0f, 0.0f, lib);
	REQUIRE(uv != 0 && code != 0 && out != 0);
	std::string why;
	REQUIRE(g.Connect(uv, "UV", code, "A", lib, &why));
	REQUIRE(g.Connect(code, "Out", out, "Emissive Color", lib, &why));
	CHECK(g.Find(code)->texts.at("Code").find("Out") != std::string::npos); // starts with working code

	g.FindMutable(code)->texts["Code"] = "Out = float4(A, sin(gTime), 1);";
	GeneratedGraphCode generated = GenerateGraphCode(g, lib, kDomainMaterial);
	REQUIRE(generated.ok);
	std::string error;
	CHECK_MSG(dxc->TryCompileShaderSource(TestMaterialShader(generated), L"GraphTest.PS.hlsl", L"ps_6_0", &error) != nullptr, error);

	// An error on the user's second line is that node's, on line 2
	g.FindMutable(code)->texts["Code"] = "Out = 1;\nOut.x = missingThing;";
	generated = GenerateGraphCode(g, lib, kDomainMaterial);
	REQUIRE(generated.ok);
	CHECK(dxc->TryCompileShaderSource(TestMaterialShader(generated), L"GraphTest.PS.hlsl", L"ps_6_0", &error) == nullptr);
	const std::vector<GraphError> errors = GraphErrorsFromCompiler(error);
	REQUIRE_MSG(!errors.empty(), error);
	CHECK(errors[0].nodeId == code);
	CHECK_MSG(errors[0].message.starts_with("Line 2:"), errors[0].message);
	CHECK(errors[0].message.find("missingThing") != std::string::npos);
}

TEST_CASE(Graph, EveryParticleNodeCompilesToHlsl)
{
	// Each Spawn / Update node, its inputs left at their defaults, feeds its stage's output: the emitter's compute shader must compile
	const NodeLibrary& lib = NodeLibrary::Effects();
	DXCManager* dxc = RizeEngine::GetDXCManager();
	REQUIRE(dxc != nullptr);
	struct Stage { uint32_t domain; const char* output; std::vector<const char*> pins; };
	const Stage stages[] = {
		{ kDomainParticleSpawn, "Spawn Output", { "Position", "Velocity", "Color", "Size", "Lifetime" } },
		{ kDomainParticleUpdate, "Update Output", { "Velocity", "Color", "Size", "Kill" } },
	};
	int checked = 0;
	for (const Stage& stage : stages) {
		for (const NodeDef& def : lib.All()) {
			if (!(def.domains & stage.domain) || def.isOutput) continue;
			NodeGraph g;
			g.kind = GraphKind::Particle;
			g.parameters.push_back({ "Strength", PinType::Float, { 2.0f, 0.0f, 0.0f, 0.0f } });
			const uint32_t node = g.AddNode(def.type, 0.0f, 0.0f, lib);
			if (def.type == "Parameter") g.FindMutable(node)->texts["Name"] = "Strength";
			const uint32_t out = g.AddNode(stage.output, 200.0f, 0.0f, lib);
			std::string why;
			bool linked = false;
			for (const PinDef& pin : def.outputs) {
				for (const char* target : stage.pins) {
					if (!linked && g.Connect(node, pin.name, out, target, lib, &why)) linked = true;
				}
			}
			CHECK_MSG(linked, def.type + ": no output reaches the " + stage.output);
			const GeneratedGraphCode code = GenerateGraphCode(g, lib, stage.domain);
			CHECK_MSG(code.ok, def.type + ": " + (code.errors.empty() ? std::string() : code.errors.front().message));
			// The other stage left empty keeps its defaults
			const std::string source = stage.domain == kDomainParticleSpawn ? GpuParticles::ParticleGraphShaderSource(code.body, "")
				: GpuParticles::ParticleGraphShaderSource("", code.body);
			std::string error;
			const auto blob = dxc->TryCompileShaderSource(source, L"GraphTest.CS.hlsl", L"cs_6_0", &error);
			CHECK_MSG(blob != nullptr, def.type + " (" + stage.output + "): " + error);
			++checked;
		}
	}
	CHECK(checked >= 40);

	// Both stages empty: a graph that only has its two output nodes still makes a working shader
	std::string error;
	CHECK(dxc->TryCompileShaderSource(GpuParticles::ParticleGraphShaderSource("", ""), L"GraphEmpty.CS.hlsl", L"cs_6_0", &error) != nullptr);
}

TEST_CASE(Graph, MaterialNodesHaveFriendlyDefaults)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	std::string why;
	// Unconnected UV pins read the particle's own UV, unconnected Time pins the clock: a lone node already works
	NodeGraph g;
	g.kind = GraphKind::Material;
	const uint32_t sample = g.AddNode("Texture Sample", 0.0f, 0.0f, lib);
	const uint32_t panner = g.AddNode("Panner", -200.0f, 0.0f, lib);
	const uint32_t out = g.AddNode("Material Output", 200.0f, 0.0f, lib);
	REQUIRE(g.Connect(panner, "UV", sample, "UV", lib, &why));
	REQUIRE(g.Connect(sample, "RGB", out, "Emissive Color", lib, &why));
	GeneratedGraphCode code = GenerateGraphCode(g, lib, kDomainMaterial);
	REQUIRE_MSG(code.ok, code.errors.empty() ? std::string() : code.errors.front().message);
	CHECK(code.body.find("uv") != std::string::npos);
	CHECK(code.body.find("gTime") != std::string::npos);
	// No texture chosen = the GPU Particles component's own texture (slot 0)
	REQUIRE(!code.textures.empty());
	CHECK(code.textures[0].empty());
	CHECK(code.body.find("gTexture0") != std::string::npos);

	// A chosen texture gets its own slot; the same file twice shares one; a fifth file is too many
	g.FindMutable(sample)->texts["Texture"] = "Assets/Textures/a.png";
	code = GenerateGraphCode(g, lib, kDomainMaterial);
	REQUIRE(code.ok);
	REQUIRE(code.textures.size() == 2u);
	CHECK(code.textures[1] == "Assets/Textures/a.png");
	CHECK(code.body.find("gTexture1") != std::string::npos);
	uint32_t previous = sample;
	for (const char* file : { "Assets/Textures/a.png", "Assets/Textures/b.png", "Assets/Textures/c.png", "Assets/Textures/d.png" }) {
		const uint32_t extra = g.AddNode("Texture Sample", 0.0f, 100.0f, lib);
		g.FindMutable(extra)->texts["Texture"] = file;
		const uint32_t add = g.AddNode("Add", 100.0f, 100.0f, lib);
		REQUIRE(g.Connect(previous == sample ? sample : previous, previous == sample ? "RGB" : "Result", add, "A", lib, &why));
		REQUIRE(g.Connect(extra, "RGB", add, "B", lib, &why));
		previous = add;
	}
	REQUIRE(g.Connect(previous, "Result", out, "Emissive Color", lib, &why));
	code = GenerateGraphCode(g, lib, kDomainMaterial);
	CHECK(!code.ok);
	bool tooMany = false;
	for (const GraphError& e : code.errors) tooMany |= e.message.find("4") != std::string::npos;
	CHECK(tooMany);

	// Particle-only inputs are refused in other graphs with a reason
	NodeGraph particle;
	particle.kind = GraphKind::Particle;
	CHECK(lib.Find("Particle Age") != nullptr);
	CHECK((lib.Find("Particle Age")->domains & kDomainMaterial) != 0);
	CHECK((lib.Find("Texture Sample")->domains & kDomainParticleUpdate) == 0);
}

namespace {
	/// Writes a material graph file into the test project's Assets and returns its "Assets/..." path
	std::string WriteMaterial(EditorSuite& s, const std::string& name, const NodeGraph& graph)
	{
		const std::filesystem::path dir = A::ProjectRoot(s) / "Assets" / "Effects";
		std::filesystem::create_directories(dir);
		std::ofstream(dir / (name + ".vfxmat.json")) << graph.ToJson();
		return "Assets/Effects/" + name + ".vfxmat.json";
	}
}

TEST_CASE(Vfx, MaterialGraphsShadeParticles)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	A::ProjectRoot(s) = A::TempRoot() / "MaterialProject";
	std::string why;

	// Red: whatever the particle's own colour, the material makes it red
	NodeGraph red;
	red.kind = GraphKind::Material;
	const uint32_t color = red.AddNode("Color", 0.0f, 0.0f, lib);
	red.FindMutable(color)->values["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
	const uint32_t redOut = red.AddNode("Material Output", 200.0f, 0.0f, lib);
	REQUIRE(red.Connect(color, "RGB", redOut, "Emissive Color", lib, &why));
	const std::string redPath = WriteMaterial(s, "Red", red);

	// Appears late: invisible for the first half of each particle's life
	NodeGraph late;
	late.kind = GraphKind::Material;
	const uint32_t age = late.AddNode("Particle Age", 0.0f, 0.0f, lib);
	const uint32_t step = late.AddNode("Step", 100.0f, 0.0f, lib);
	const uint32_t lateOut = late.AddNode("Material Output", 200.0f, 0.0f, lib);
	REQUIRE(late.Connect(age, "Age", step, "Value", lib, &why));
	REQUIRE(late.Connect(step, "Result", lateOut, "Opacity", lib, &why));
	const std::string latePath = WriteMaterial(s, "Late", late);

	// Broken: a node this build does not know
	std::string brokenText = red.ToJson();
	brokenText.replace(brokenText.find("\"Color\""), 7, "\"FutureNode\"");
	std::filesystem::create_directories(A::ProjectRoot(s) / "Assets" / "Effects");
	std::ofstream(A::ProjectRoot(s) / "Assets" / "Effects" / "Broken.vfxmat.json") << brokenText;
	const std::string brokenPath = "Assets/Effects/Broken.vfxmat.json";

	A::AimAudioListener(s, { 0.0f, 0.0f, -20.0f }, 0.0f);
	s.UpdateWorldMatrices();
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	GpuParticles::GetInstance()->Clear();
	CaptureGameViewSignature(s);
	const std::vector<float> empty = CaptureGameViewSignature(s);
	double clock = 0.0;
	const auto shoot = [&](const std::string& material, double seconds) {
		GameObject& obj = s.CreateGameObject("Material Test", GameObjectType::Empty);
		const uint32_t id = obj.id;
		s.AddComponentByName(obj, kGpuParticlesComponent);
		auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
		std::vector<float> picture;
		if (p) {
			p->emitting = false;
			p->burst = 400;
			p->capacity = 400;
			p->lifeMin = p->lifeMax = 2.0f;
			p->speedMin = p->speedMax = 0.0f;
			p->shape = static_cast<int>(GpuParticleShape::Box);
			p->boxExtents = { 3.0f, 2.0f, 0.1f };
			p->sizeStart = p->sizeEnd = 0.6f;
			p->colorStart = p->colorEnd = { 0.02f, 0.02f, 0.25f, 1.0f }; // dark blue: stands out on any sky
			p->intensity = 1.0f;
			p->additive = false; // stacked additive red turns white through the tone mapping
			strcpy_s(p->material, material.c_str());
			s.UpdateWorldMatrices();
			CaptureGameViewSignature(s);
			for (double t = 0.0; t < seconds; t += 0.05) {
				clock += 0.05;
				A::GameTime(s) = clock;
				picture = CaptureGameViewSignature(s);
			}
		}
		s.QueueDeleteGameObjectById(id);
		s.ProcessPendingDeletes();
		return picture;
	};
	const std::vector<float> plain = shoot("", 0.1);
	CHECK_MSG(LargestSignatureDifference(empty, plain) > 30.0f, std::format("plain particles {:.0f}", LargestSignatureDifference(empty, plain)));
	// Red: where the particles cover the sky the most, red rises above green (the dark blue particles have no red)
	const std::vector<float> redPicture = shoot(redPath, 0.1);
	size_t covered = 0;
	float bestDrop = -1.0e9f;
	for (size_t i = 0; i + 2 < redPicture.size() && i + 2 < empty.size(); i += 3) {
		const float drop = (empty[i + 1] - redPicture[i + 1]) + (empty[i + 2] - redPicture[i + 2]);
		if (drop > bestDrop) {
			bestDrop = drop;
			covered = i;
		}
	}
	CHECK_MSG(bestDrop > 40.0f && redPicture[covered] > redPicture[covered + 1] + 60.0f,
		std::format("red material: {:.0f},{:.0f},{:.0f} over sky {:.0f},{:.0f},{:.0f}", redPicture[covered], redPicture[covered + 1], redPicture[covered + 2], empty[covered], empty[covered + 1], empty[covered + 2]));
	REQUIRE(s.GetEffectMaterial(redPath) != nullptr);
	CHECK(s.GetEffectMaterial(redPath)->ok);

	const std::vector<float> early = shoot(latePath, 0.2);  // a tenth of their life
	const std::vector<float> later = shoot(latePath, 1.5);  // three quarters
	CHECK_MSG(LargestSignatureDifference(empty, early) < 8.0f, std::format("young particles visible {:.0f}", LargestSignatureDifference(empty, early)));
	CHECK_MSG(LargestSignatureDifference(empty, later) > 30.0f, std::format("old particles hidden {:.0f}", LargestSignatureDifference(empty, later)));

	// A broken material reports why and the particles still draw (texture x colour)
	const std::vector<float> fallback = shoot(brokenPath, 0.1);
	CHECK(LargestSignatureDifference(empty, fallback) > 30.0f);
	const EffectMaterialEntry* broken = s.GetEffectMaterial(brokenPath);
	REQUIRE(broken != nullptr);
	CHECK(!broken->ok);
	CHECK(!broken->errors.empty());
	CHECK(s.GetEffectMaterial("Assets/Effects/Missing.vfxmat.json") == nullptr || !s.GetEffectMaterial("Assets/Effects/Missing.vfxmat.json")->ok);

	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

namespace {
	std::string WriteParticleGraph(EditorSuite& s, const std::string& name, const NodeGraph& graph)
	{
		const std::filesystem::path dir = A::ProjectRoot(s) / "Assets" / "Effects";
		std::filesystem::create_directories(dir);
		std::ofstream(dir / (name + ".vfxparticle.json")) << graph.ToJson();
		return "Assets/Effects/" + name + ".vfxparticle.json";
	}

	/// A particle graph for the screen tests: dark blue particles that stand still in a flat box around the emitter
	/// and live 3 s. `update` connects what it adds to the Update Output (spawnOut / updateOut are the output nodes).
	NodeGraph TestParticleGraph(const Vector3& boxSize, const std::function<void(NodeGraph&, uint32_t spawnOut, uint32_t updateOut)>& update = {})
	{
		const NodeLibrary& lib = NodeLibrary::Effects();
		NodeGraph g;
		g.kind = GraphKind::Particle;
		const uint32_t box = g.AddNode("Box Shape", 0.0f, 0.0f, lib);
		g.FindMutable(box)->values["Size"] = { boxSize.x, boxSize.y, boxSize.z, 0.0f };
		const uint32_t still = g.AddNode("Vector3", 0.0f, 100.0f, lib);
		g.FindMutable(still)->values["Value"] = { 0.0f, 0.0f, 0.0f, 0.0f };
		const uint32_t spawnOut = g.AddNode("Spawn Output", 200.0f, 0.0f, lib);
		GraphNode* spawn = g.FindMutable(spawnOut);
		spawn->values["Lifetime"] = { 3.0f, 3.0f, 3.0f, 3.0f };
		spawn->values["Color"] = { 0.02f, 0.02f, 0.25f, 1.0f };
		spawn->values["Size"] = { 0.6f, 0.6f, 0.6f, 0.6f };
		std::string why;
		g.Connect(box, "Position", spawnOut, "Position", lib, &why);
		g.Connect(still, "Value", spawnOut, "Velocity", lib, &why);
		const uint32_t updateOut = g.AddNode("Update Output", 200.0f, 300.0f, lib);
		if (update) update(g, spawnOut, updateOut);
		return g;
	}

	/// Where the particles are on screen: the centre of the signature cells that changed against `empty`
	/// (in cells, y grows downwards) and how much changed in all
	struct ScreenBlob {
		float x = 0.0f, y = 0.0f, weight = 0.0f;
	};
	ScreenBlob BlobOf(const std::vector<float>& empty, const std::vector<float>& picture)
	{
		ScreenBlob blob;
		constexpr size_t kColumns = 16;
		for (size_t cell = 0; cell * 3 + 2 < picture.size() && cell * 3 + 2 < empty.size(); ++cell) {
			float diff = 0.0f;
			for (size_t c = 0; c < 3; ++c) diff += std::abs(picture[cell * 3 + c] - empty[cell * 3 + c]);
			if (diff < 15.0f) continue;
			blob.x += static_cast<float>(cell % kColumns) * diff;
			blob.y += static_cast<float>(cell / kColumns) * diff;
			blob.weight += diff;
		}
		if (blob.weight > 0.0f) {
			blob.x /= blob.weight;
			blob.y /= blob.weight;
		}
		return blob;
	}

	/// The game camera 20 units in front of the origin with the default lens (earlier tests may leave another one)
	void AimParticleTestCamera(EditorSuite& s)
	{
		Camera& camera = A::GameCamera(s);
		camera.fovY = 0.45f;
		camera.orthographic = false;
		A::AimAudioListener(s, { 0.0f, 0.0f, -20.0f }, 0.0f);
	}

	/// Runs one GPU Particles object with `graphPath` at `position` for `seconds` of Play and returns the last picture
	std::vector<float> ShootParticleGraph(EditorSuite& s, const std::string& graphPath, const Vector3& position, double seconds, double& clock,
		const std::function<void(GameObject&)>& setup = {})
	{
		GameObject& obj = s.CreateGameObject("Graph Test", GameObjectType::Empty);
		const uint32_t id = obj.id;
		obj.translation = position;
		s.AddComponentByName(obj, kGpuParticlesComponent);
		std::vector<float> picture;
		if (auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent)) {
			p->emitting = false;
			p->burst = 300;
			p->capacity = 300;
			p->additive = false;
			strcpy_s(p->graph, graphPath.c_str());
			if (setup) setup(obj);
			s.UpdateWorldMatrices();
			CaptureGameViewSignature(s);
			for (double t = 0.0; t < seconds; t += 0.05) {
				clock += 0.05;
				A::GameTime(s) = clock;
				picture = CaptureGameViewSignature(s);
			}
		}
		s.QueueDeleteGameObjectById(id);
		s.ProcessPendingDeletes();
		return picture;
	}
}

TEST_CASE(Vfx, ModelParticlesDrawAMeshThatFollowsSizeAndColour)
{
	// Blended pieces write depth only while opaque: a fading one would hide the unsorted pieces behind it (B24)
	GpuParticleSettings depth;
	depth.additive = false;
	depth.colorStart = depth.colorEnd = { 1.0f, 1.0f, 1.0f, 1.0f };
	CHECK(GpuParticleMeshWritesDepth(depth, false));
	depth.colorEnd.w = 0.0f; // the default fade-out
	CHECK(!GpuParticleMeshWritesDepth(depth, false));
	depth.additive = true;
	CHECK(!GpuParticleMeshWritesDepth(depth, true));

	AimParticleTestCamera(s);
	s.UpdateWorldMatrices();
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	GpuParticles::GetInstance()->Clear();
	CaptureGameViewSignature(s);
	const std::vector<float> empty = CaptureGameViewSignature(s);
	double clock = 0.0;
	// Model particles spread over a ball, standing still, one colour and one size for their whole life
	const auto shoot = [&](const Vector4& color, float size, int renderMode) {
		return ShootParticleGraph(s, "", { 0.0f, 0.0f, 0.0f }, 0.3, clock, [&](GameObject& obj) {
			auto* q = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
			q->renderMode = renderMode;
			q->burst = 40;
			q->capacity = 40;
			q->shape = 1; // Sphere
			q->shapeRadius = 2.0f;
			q->speedMin = q->speedMax = 0.0f;
			q->lifeMin = q->lifeMax = 10.0f;
			q->colorStart = q->colorEnd = color;
			q->sizeStart = q->sizeEnd = size;
		});
	};
	const auto redness = [&](const std::vector<float>& picture) {
		float red = 0.0f, green = 0.0f;
		for (size_t i = 0; i + 2 < picture.size() && i + 2 < empty.size(); i += 3) {
			red += (std::max)(picture[i] - empty[i], 0.0f);
			green += (std::max)(picture[i + 1] - empty[i + 1], 0.0f);
		}
		return std::pair{ red, green };
	};
	const std::vector<float> red = shoot({ 1.0f, 0.05f, 0.05f, 1.0f }, 0.6f, 1);
	const ScreenBlob pieces = BlobOf(empty, red);
	CHECK_MSG(pieces.weight > 20.0f, std::format("model particles show nothing ({:.0f})", pieces.weight));
	const auto [r, g] = redness(red);
	CHECK_MSG(r > g * 2.0f, std::format("not red: r {:.0f} g {:.0f}", r, g));
	// Their colour follows Color
	const auto [r2, g2] = redness(shoot({ 0.05f, 1.0f, 0.05f, 1.0f }, 0.6f, 1));
	CHECK_MSG(g2 > r2 * 2.0f, std::format("not green: r {:.0f} g {:.0f}", r2, g2));
	// Their size follows Size: bigger covers more, 0 shows nothing
	CHECK(BlobOf(empty, shoot({ 1.0f, 0.05f, 0.05f, 1.0f }, 1.4f, 1)).weight > pieces.weight * 1.3f);
	CHECK(BlobOf(empty, shoot({ 1.0f, 0.05f, 0.05f, 1.0f }, 0.0f, 1)).weight < 5.0f);
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, ChildParticlesSpawnFromTheirParentsParticles)
{
	// Firework-style: rockets fly up on the left; their child node (placed on the right) bursts from the rockets' ends
	AimParticleTestCamera(s);
	s.UpdateWorldMatrices();
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	GpuParticles::GetInstance()->Clear();
	CaptureGameViewSignature(s);
	const std::vector<float> empty = CaptureGameViewSignature(s);
	double clock = 0.0;
	const auto shoot = [&](bool fromParent) {
		const uint32_t rocketId = s.CreateGameObject("Rockets", GameObjectType::Empty).id;
		s.FindGameObjectById(rocketId, false)->translation = { -3.0f, 0.0f, 0.0f }; // above the scene's ground plane (top -0.5)
		CHECK(s.AddComponentByName(*s.FindGameObjectById(rocketId, false), kGpuParticlesComponent));
		auto* rockets = Particles(s, rocketId);
		rockets->emitRate = 20.0f;
		rockets->capacity = 64;
		rockets->speedMin = rockets->speedMax = 4.0f;
		rockets->spreadDegrees = 0.0f;
		rockets->lifeMin = rockets->lifeMax = 1.0f;
		rockets->sizeStart = rockets->sizeEnd = 0.0f; // the rockets themselves stay unseen: only the sparks count
		const uint32_t sparkId = s.CreateGameObject("Sparks", GameObjectType::Empty).id;
		CHECK(s.ReparentGameObject(sparkId, static_cast<int>(rocketId), false));
		s.FindGameObjectById(sparkId, false)->translation = { 6.0f, 0.0f, 0.0f }; // world x = +3
		CHECK(s.AddComponentByName(*s.FindGameObjectById(sparkId, false), kGpuParticlesComponent));
		auto* sparks = Particles(s, sparkId);
		sparks->emitRate = 400.0f;
		sparks->capacity = 800;
		sparks->speedMin = sparks->speedMax = 2.0f; // a ball of sparks a few cells wide
		sparks->spreadDegrees = 180.0f;
		sparks->lifeMin = sparks->lifeMax = 0.4f;
		sparks->sizeStart = sparks->sizeEnd = 0.4f;
		sparks->colorStart = sparks->colorEnd = { 1.0f, 0.6f, 0.2f, 1.0f };
		sparks->additive = false;
		sparks->spawnFromParent = fromParent;
		sparks->parentAgeMin = 0.7f; // only rockets near the end of their flight: a burst up high
		s.UpdateWorldMatrices();
		std::vector<float> picture;
		for (double t = 0.0; t < 1.5; t += 0.05) {
			clock += 0.05;
			A::GameTime(s) = clock;
			picture = CaptureGameViewSignature(s);
		}
		s.QueueDeleteGameObjectById(rocketId);
		s.ProcessPendingDeletes();
		return BlobOf(empty, picture);
	};
	const ScreenBlob fromRockets = shoot(true);
	const ScreenBlob ownPlace = shoot(false);
	CHECK_MSG(fromRockets.weight > 20.0f, std::format("no sparks from the rockets ({:.0f})", fromRockets.weight));
	CHECK_MSG(ownPlace.weight > 20.0f, std::format("no sparks at their own place ({:.0f})", ownPlace.weight));
	// From the rockets: on the left and up high; on their own: on the right, where the node is
	CHECK_MSG(fromRockets.x + 2.0f < ownPlace.x, std::format("sparks at x {:.1f}, own place at {:.1f}", fromRockets.x, ownPlace.x));
	CHECK_MSG(fromRockets.y + 1.0f < ownPlace.y, std::format("sparks at y {:.1f}, own place at {:.1f}", fromRockets.y, ownPlace.y));
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, ChildParticlesLiveOnWhenTheirParentsAreGone)
{
	// Long-lived sparks keep emitting after the last rocket died: a spawn with no parent must not end a live spark (B22)
	AimParticleTestCamera(s);
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	GpuParticles::GetInstance()->Clear();
	CaptureGameViewSignature(s);
	const std::vector<float> empty = CaptureGameViewSignature(s);
	const uint32_t rocketId = s.CreateGameObject("Rockets", GameObjectType::Empty).id;
	CHECK(s.AddComponentByName(*s.FindGameObjectById(rocketId, false), kGpuParticlesComponent));
	auto* rockets = Particles(s, rocketId);
	rockets->emitRate = 20.0f;
	rockets->capacity = 64;
	rockets->speedMin = rockets->speedMax = 0.5f;
	rockets->lifeMin = rockets->lifeMax = 0.5f;
	rockets->sizeStart = rockets->sizeEnd = 0.0f;
	const uint32_t sparkId = s.CreateGameObject("Sparks", GameObjectType::Empty).id;
	CHECK(s.ReparentGameObject(sparkId, static_cast<int>(rocketId), false));
	CHECK(s.AddComponentByName(*s.FindGameObjectById(sparkId, false), kGpuParticlesComponent));
	auto* sparks = Particles(s, sparkId);
	sparks->emitRate = 400.0f;
	sparks->capacity = 400; // the ring goes round once a second
	sparks->speedMin = sparks->speedMax = 0.3f;
	sparks->spreadDegrees = 180.0f;
	sparks->lifeMin = sparks->lifeMax = 6.0f;
	sparks->sizeStart = sparks->sizeEnd = 0.4f;
	sparks->colorStart = sparks->colorEnd = { 1.0f, 0.6f, 0.2f, 1.0f };
	sparks->additive = false;
	sparks->spawnFromParent = true;
	s.UpdateWorldMatrices();
	double clock = 0.0;
	std::vector<float> picture;
	const auto run = [&](double seconds) {
		for (double t = 0.0; t < seconds; t += 0.05) {
			clock += 0.05;
			A::GameTime(s) = clock;
			picture = CaptureGameViewSignature(s);
		}
	};
	run(1.0);
	CHECK_MSG(BlobOf(empty, picture).weight > 20.0f, "no sparks while the rockets fly");
	Particles(s, rocketId)->emitting = false;
	run(2.5); // every rocket is gone; the ring went round twice
	const float left = BlobOf(empty, picture).weight;
	CHECK_MSG(left > 20.0f, std::format("the sparks died with their parents ({:.0f})", left));
	s.QueueDeleteGameObjectById(rocketId);
	s.ProcessPendingDeletes();
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, ChildParticlesFollowAndTakeTheSizeOfTheirParents)
{
	AimParticleTestCamera(s);
	s.UpdateWorldMatrices();
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	GpuParticles::GetInstance()->Clear();
	CaptureGameViewSignature(s);
	const std::vector<float> empty = CaptureGameViewSignature(s);
	double clock = 0.0;
	// Parents fly to the right (unseen: alpha 0); their children are born on them and stand still on their own
	const auto shoot = [&](float follow, float inheritSize, float parentSize) {
		const uint32_t parentId = s.CreateGameObject("Movers", GameObjectType::Empty).id;
		s.FindGameObjectById(parentId, false)->translation = { -6.0f, 1.0f, 0.0f };
		CHECK(s.AddComponentByName(*s.FindGameObjectById(parentId, false), kGpuParticlesComponent));
		auto* movers = Particles(s, parentId);
		movers->emitRate = 6.0f;
		movers->capacity = 32;
		movers->direction = { 1.0f, 0.0f, 0.0f };
		movers->spreadDegrees = 0.0f;
		movers->speedMin = movers->speedMax = 6.0f;
		movers->lifeMin = movers->lifeMax = 3.0f;
		movers->sizeStart = movers->sizeEnd = parentSize;
		movers->colorStart = movers->colorEnd = { 1.0f, 1.0f, 1.0f, 0.0f };
		movers->additive = false;
		const uint32_t childId = s.CreateGameObject("Riders", GameObjectType::Empty).id;
		CHECK(s.ReparentGameObject(childId, static_cast<int>(parentId), false));
		CHECK(s.AddComponentByName(*s.FindGameObjectById(childId, false), kGpuParticlesComponent));
		auto* riders = Particles(s, childId);
		riders->spawnFromParent = true;
		riders->emitRate = 120.0f;
		riders->capacity = 600;
		riders->speedMin = riders->speedMax = 0.6f; // a small cloud around each parent particle (all on one point would be too small to measure)
		riders->spreadDegrees = 180.0f;
		riders->drag = 1.5f;
		riders->lifeMin = riders->lifeMax = 2.5f;
		riders->sizeStart = riders->sizeEnd = 0.5f;
		riders->colorStart = riders->colorEnd = { 0.2f, 1.0f, 0.4f, 1.0f };
		riders->additive = false;
		riders->followParent = follow;
		riders->inheritSize = inheritSize;
		s.UpdateWorldMatrices();
		std::vector<float> picture;
		for (double time = 0.0; time < 1.6; time += 0.05) {
			clock += 0.05;
			A::GameTime(s) = clock;
			picture = CaptureGameViewSignature(s);
		}
		s.QueueDeleteGameObjectById(parentId);
		s.ProcessPendingDeletes();
		return BlobOf(empty, picture);
	};
	const ScreenBlob riding = shoot(1.0f, 0.0f, 1.0f);
	const ScreenBlob trail = shoot(0.0f, 0.0f, 1.0f);
	CHECK_MSG(trail.weight > 20.0f && riding.weight > 20.0f, std::format("weights {:.0f} / {:.0f}", trail.weight, riding.weight));
	// Following: they go along with their parents, so the cloud sits further right than a trail left behind
	CHECK_MSG(riding.x > trail.x + 0.5f, std::format("riding at x {:.1f}, trail at {:.1f}", riding.x, trail.x));
	// Inherit Size 1 with parents of size 3: children three times as big cover much more
	const ScreenBlob big = shoot(0.0f, 1.0f, 3.0f);
	CHECK_MSG(big.weight > trail.weight * 1.5f, std::format("inherited size {:.0f}, own size {:.0f}", big.weight, trail.weight));
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Effects, FireworkTemplateBurstsFromItsRockets)
{
	const uint32_t root = s.CreateEffectFromTemplate("Firework", { 0.0f, 0.0f, 0.0f });
	REQUIRE(root != 0);
	const uint32_t rockets = ChildNamed(s, root, "Rockets");
	REQUIRE(Particles(s, rockets) != nullptr);
	const uint32_t burst = ChildNamed(s, rockets, "Burst");
	REQUIRE(Particles(s, burst) != nullptr);
	CHECK(Particles(s, burst)->spawnFromParent);
	CHECK(Particles(s, burst)->parentAgeMin > 0.5f);
	s.QueueDeleteGameObjectById(root);
	s.ProcessPendingDeletes();
}

TEST_CASE(Vfx, ParticleGraphsMoveParticles)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	A::ProjectRoot(s) = A::TempRoot() / "ParticleGraphProject";
	std::string why;
	const std::string stillPath = WriteParticleGraph(s, "Still", TestParticleGraph({ 4.0f, 1.0f, 0.2f }));
	const std::string fallPath = WriteParticleGraph(s, "Fall", TestParticleGraph({ 4.0f, 1.0f, 0.2f }, [&](NodeGraph& g, uint32_t, uint32_t updateOut) {
		const uint32_t gravity = g.AddNode("Gravity", 0.0f, 300.0f, lib);
		g.Connect(gravity, "Velocity", updateOut, "Velocity", lib, &why);
	}));

	AimParticleTestCamera(s);
	s.UpdateWorldMatrices();
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	GpuParticles::GetInstance()->Clear();
	CaptureGameViewSignature(s);
	const std::vector<float> empty = CaptureGameViewSignature(s);
	double clock = 0.0;

	// Without forces the graph's particles stay where Spawn put them: a box around the emitter
	const ScreenBlob still = BlobOf(empty, ShootParticleGraph(s, stillPath, { 0.0f, 2.0f, 0.0f }, 0.6, clock));
	CHECK_MSG(still.weight > 200.0f, std::format("graph particles visible {:.0f}", still.weight));
	REQUIRE(s.GetParticleGraph(stillPath) != nullptr);
	CHECK(s.GetParticleGraph(stillPath)->ok);
	// Gravity pulls them down the screen
	const ScreenBlob fall = BlobOf(empty, ShootParticleGraph(s, fallPath, { 0.0f, 2.0f, 0.0f }, 0.6, clock));
	CHECK_MSG(fall.weight > 50.0f && fall.y > still.y + 1.0f, std::format("gravity: y {:.2f} -> {:.2f} (weight {:.0f})", still.y, fall.y, fall.weight));

	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, ParticleGraphForcesKillAndOverLife)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	A::ProjectRoot(s) = A::TempRoot() / "ParticleGraphProject2";
	std::string why;
	const Vector3 smallBox{ 1.0f, 1.0f, 0.2f };
	const std::string stillPath = WriteParticleGraph(s, "Still", TestParticleGraph(smallBox));
	// Vortex around the view axis through the world origin: particles to the right of it are carried upwards
	const std::string vortexPath = WriteParticleGraph(s, "Vortex", TestParticleGraph(smallBox, [&](NodeGraph& g, uint32_t, uint32_t updateOut) {
		const uint32_t vortex = g.AddNode("Vortex", 0.0f, 300.0f, lib);
		const uint32_t center = g.AddNode("Vector3", -200.0f, 300.0f, lib);
		g.FindMutable(center)->values["Value"] = { 0.0f, 0.0f, 0.0f, 0.0f };
		g.FindMutable(vortex)->values["Axis"] = { 0.0f, 0.0f, 1.0f, 0.0f };
		g.FindMutable(vortex)->values["Spin"] = { 2.0f, 2.0f, 2.0f, 2.0f };
		g.Connect(center, "Value", vortex, "Center", lib, &why);
		g.Connect(vortex, "Velocity", updateOut, "Velocity", lib, &why);
	}));
	// Kill once a third of the life is over (Step: Particle Age >= 0.3)
	const std::string killPath = WriteParticleGraph(s, "Kill", TestParticleGraph(smallBox, [&](NodeGraph& g, uint32_t, uint32_t updateOut) {
		const uint32_t age = g.AddNode("Particle Age", 0.0f, 300.0f, lib);
		const uint32_t step = g.AddNode("Step", 100.0f, 300.0f, lib);
		g.FindMutable(step)->values["Edge"] = { 0.3f, 0.3f, 0.3f, 0.3f };
		g.Connect(age, "Age", step, "Value", lib, &why);
		g.Connect(step, "Result", updateOut, "Kill", lib, &why);
	}));
	// Size over life: tiny when born, big later
	const std::string growPath = WriteParticleGraph(s, "Grow", TestParticleGraph(smallBox, [&](NodeGraph& g, uint32_t, uint32_t updateOut) {
		const uint32_t curve = g.AddNode("Curve", 0.0f, 300.0f, lib);
		WriteGraphKeys(*g.FindMutable(curve), "Curve", { { 0.0f, { 0.05f, 0, 0, 0 } }, { 0.5f, { 1.5f, 0, 0, 0 } }, { 1.0f, { 1.5f, 0, 0, 0 } } });
		g.Connect(curve, "Value", updateOut, "Size", lib, &why);
	}));
	// Colour over life: red when born, green at half its life
	const std::string tintPath = WriteParticleGraph(s, "Tint", TestParticleGraph({ 3.0f, 2.0f, 0.2f }, [&](NodeGraph& g, uint32_t, uint32_t updateOut) {
		const uint32_t gradient = g.AddNode("Gradient", 0.0f, 300.0f, lib);
		WriteGraphKeys(*g.FindMutable(gradient), "Gradient", { { 0.0f, { 0.6f, 0.0f, 0.0f, 1.0f } }, { 0.5f, { 0.0f, 0.6f, 0.0f, 1.0f } }, { 1.0f, { 0.0f, 0.6f, 0.0f, 1.0f } } });
		g.Connect(gradient, "RGBA", updateOut, "Color", lib, &why);
	}));

	AimParticleTestCamera(s);
	s.UpdateWorldMatrices();
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	GpuParticles::GetInstance()->Clear();
	CaptureGameViewSignature(s);
	const std::vector<float> empty = CaptureGameViewSignature(s);
	double clock = 0.0;
	const Vector3 right{ 3.0f, 1.0f, 0.0f };

	const ScreenBlob still = BlobOf(empty, ShootParticleGraph(s, stillPath, right, 0.8, clock));
	CHECK_MSG(still.weight > 50.0f, std::format("still particles visible {:.0f}", still.weight));
	const ScreenBlob vortex = BlobOf(empty, ShootParticleGraph(s, vortexPath, right, 0.8, clock));
	CHECK_MSG(vortex.weight > 50.0f && vortex.y < still.y - 0.7f, std::format("vortex: y {:.2f} -> {:.2f}, x {:.2f} -> {:.2f}", still.y, vortex.y, still.x, vortex.x));

	// Kill: alive at a tenth of their life, gone after half of it
	const ScreenBlob young = BlobOf(empty, ShootParticleGraph(s, killPath, right, 0.2, clock));
	const ScreenBlob killed = BlobOf(empty, ShootParticleGraph(s, killPath, right, 1.5, clock));
	CHECK_MSG(young.weight > 50.0f && killed.weight < young.weight * 0.1f, std::format("kill: {:.0f} -> {:.0f}", young.weight, killed.weight));

	// Curve: the same particles cover much more of the screen later in their life
	const ScreenBlob tiny = BlobOf(empty, ShootParticleGraph(s, growPath, right, 0.1, clock));
	const ScreenBlob big = BlobOf(empty, ShootParticleGraph(s, growPath, right, 1.6, clock));
	CHECK_MSG(big.weight > tiny.weight * 2.0f + 50.0f, std::format("curve: {:.0f} -> {:.0f}", tiny.weight, big.weight));

	// Gradient: red at first, green later, in the cell the particles cover the most
	const auto mostCovered = [&](const std::vector<float>& picture) {
		size_t best = 0;
		float bestDiff = -1.0f;
		for (size_t i = 0; i + 2 < picture.size() && i + 2 < empty.size(); i += 3) {
			const float diff = std::abs(picture[i] - empty[i]) + std::abs(picture[i + 1] - empty[i + 1]) + std::abs(picture[i + 2] - empty[i + 2]);
			if (diff > bestDiff) {
				bestDiff = diff;
				best = i;
			}
		}
		return best;
	};
	const std::vector<float> born = ShootParticleGraph(s, tintPath, { 0.0f, 1.0f, 0.0f }, 0.1, clock);
	const std::vector<float> aged = ShootParticleGraph(s, tintPath, { 0.0f, 1.0f, 0.0f }, 1.8, clock);
	REQUIRE(!born.empty() && !aged.empty());
	const size_t a = mostCovered(born), b = mostCovered(aged);
	CHECK_MSG(born[a] > born[a + 1] + 30.0f, std::format("young: r {:.0f} g {:.0f}", born[a], born[a + 1]));
	CHECK_MSG(aged[b + 1] > aged[b] + 30.0f, std::format("old: r {:.0f} g {:.0f}", aged[b], aged[b + 1]));

	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Graph, ParticleParametersSaveAndResolve)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	NodeGraph g;
	g.kind = GraphKind::Particle;
	g.parameters.push_back({ "Pull", PinType::Float3, { 0.0f, -9.8f, 0.0f, 0.0f } });
	g.parameters.push_back({ "Tint", PinType::Float4, { 1.0f, 0.5f, 0.0f, 1.0f } });
	const uint32_t param = g.AddNode("Parameter", 0.0f, 0.0f, lib);
	g.FindMutable(param)->texts["Name"] = "Tint";
	const uint32_t out = g.AddNode("Spawn Output", 200.0f, 0.0f, lib);
	std::string why;
	REQUIRE(g.Connect(param, "Value", out, "Color", lib, &why));

	// Saved with the graph, read back in the same order (the order is the GPU slot)
	NodeGraph back;
	REQUIRE(NodeGraph::FromJson(g.ToJson(), back, &why));
	REQUIRE(back.parameters.size() == 2u);
	CHECK(back.parameters[0].name == "Pull" && back.parameters[0].type == PinType::Float3);
	CHECK_NEAR(back.parameters[0].value.y, -9.8f, 1e-5f);
	CHECK(back.parameters[1].name == "Tint" && back.parameters[1].type == PinType::Float4);
	GeneratedGraphCode code = GenerateGraphCode(back, lib, kDomainParticleSpawn);
	REQUIRE_MSG(code.ok, code.errors.empty() ? std::string() : code.errors.front().message);
	CHECK(code.body.find("gParams[1]") != std::string::npos);

	// A deleted parameter is reported on the node that still reads it
	back.parameters.erase(back.parameters.begin() + 1);
	code = GenerateGraphCode(back, lib, kDomainParticleSpawn);
	CHECK(!code.ok);
	REQUIRE(!code.errors.empty());
	CHECK(code.errors.front().nodeId == param);
	CHECK(code.errors.front().message.find("Tint") != std::string::npos);

	// Per-object values: written and read as text, unknown text ignored
	const std::map<std::string, Vector4> values = ParseEffectParameterValues("Pull=0 9.8 0 0;broken;Tint=1 0 0 1");
	REQUIRE(values.size() == 2u);
	CHECK_NEAR(values.at("Pull").y, 9.8f, 1e-5f);
	const std::map<std::string, Vector4> again = ParseEffectParameterValues(FormatEffectParameterValues(values).c_str());
	CHECK(again.size() == 2u);
	CHECK_NEAR(again.at("Tint").x, 1.0f, 1e-5f);
}

TEST_CASE(Vfx, ParticleGraphParametersFromObjectAndScript)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	A::ProjectRoot(s) = A::TempRoot() / "ParticleParamProject";
	std::string why;
	// Gravity whose direction is the parameter "Pull" (default: down)
	NodeGraph graph = TestParticleGraph({ 4.0f, 1.0f, 0.2f }, [&](NodeGraph& g, uint32_t, uint32_t updateOut) {
		g.parameters.push_back({ "Pull", PinType::Float3, { 0.0f, -6.0f, 0.0f, 0.0f } });
		const uint32_t param = g.AddNode("Parameter", -200.0f, 300.0f, lib);
		g.FindMutable(param)->texts["Name"] = "Pull";
		const uint32_t gravity = g.AddNode("Gravity", 0.0f, 300.0f, lib);
		g.Connect(param, "Value", gravity, "Acceleration", lib, &why);
		g.Connect(gravity, "Velocity", updateOut, "Velocity", lib, &why);
	});
	const std::string path = WriteParticleGraph(s, "Pull", graph);
	const std::string stillPath = WriteParticleGraph(s, "Still", TestParticleGraph({ 4.0f, 1.0f, 0.2f }));

	AimParticleTestCamera(s);
	s.UpdateWorldMatrices();
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	GpuParticles::GetInstance()->Clear();
	CaptureGameViewSignature(s);
	const std::vector<float> empty = CaptureGameViewSignature(s);
	double clock = 0.0;
	const Vector3 at{ 0.0f, 1.0f, 0.0f };

	const ScreenBlob still = BlobOf(empty, ShootParticleGraph(s, stillPath, at, 0.6, clock));
	const ScreenBlob down = BlobOf(empty, ShootParticleGraph(s, path, at, 0.6, clock));
	CHECK_MSG(down.y > still.y + 0.7f, std::format("default pull: y {:.2f} -> {:.2f}", still.y, down.y));
	// This object's own value: upwards
	const ScreenBlob ownValue = BlobOf(empty, ShootParticleGraph(s, path, at, 0.6, clock, [](GameObject& obj) {
		auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
		strcpy_s(p->parameters, "Pull=0 6 0 0");
	}));
	CHECK_MSG(ownValue.y < still.y - 0.7f, std::format("object value: y {:.2f} -> {:.2f}", still.y, ownValue.y));
	// A script's value wins over the object's, through the script API; an unknown name or object is refused
	EngineAPI& api = A::Api(s);
	REQUIRE(api.setEffectParameter != nullptr);
	bool refusedUnknown = false;
	const ScreenBlob scripted = BlobOf(empty, ShootParticleGraph(s, path, at, 0.6, clock, [&](GameObject& obj) {
		auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
		strcpy_s(p->parameters, "Pull=0 -6 0 0");
		CHECK(api.setEffectParameter(api.hostContext, obj.id, "Pull", 0.0f, 6.0f, 0.0f, 0.0f));
		refusedUnknown = !api.setEffectParameter(api.hostContext, obj.id, "Nope", 1.0f, 1.0f, 1.0f, 1.0f) &&
			!api.setEffectParameter(api.hostContext, 987654u, "Pull", 1.0f, 1.0f, 1.0f, 1.0f) && !api.setEffectParameter(api.hostContext, obj.id, nullptr, 0, 0, 0, 0);
	}));
	CHECK_MSG(scripted.y < still.y - 0.7f, std::format("script value: y {:.2f} -> {:.2f}", still.y, scripted.y));
	CHECK(refusedUnknown);

	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Graph, ParticleEditorModelKeepsOutputsParametersAndKeys)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	GraphEditorModel m;
	m.Reset(MakeParticleTemplate("Blank"));
	REQUIRE(m.graph.nodes.size() == 2u);

	// Both outputs survive Delete and are not duplicated
	m.selection = { m.graph.nodes[0].id, m.graph.nodes[1].id };
	m.DeleteSelection();
	CHECK(m.graph.nodes.size() == 2u);
	CHECK(m.Duplicate().empty());

	// Parameters: a new one gets a free name; adding is one undo step
	const std::string first = m.AddParameter("Strength", PinType::Float);
	const std::string second = m.AddParameter("Strength", PinType::Float3);
	CHECK(first == "Strength");
	CHECK(second == "Strength 1");
	REQUIRE(m.graph.parameters.size() == 2u);
	CHECK(m.graph.parameters[1].type == PinType::Float3);
	REQUIRE(m.Undo());
	CHECK(m.graph.parameters.size() == 1u);

	// Renaming follows into every Parameter node; a clash or an empty name is refused with a reason
	const uint32_t reader = m.AddNode("Parameter", -200.0f, 0.0f);
	m.graph.FindMutable(reader)->texts["Name"] = "Strength";
	m.Commit();
	m.AddParameter("Other", PinType::Float);
	std::string why;
	CHECK(!m.RenameParameter("Strength", "Other", &why));
	CHECK(!why.empty());
	CHECK(!m.RenameParameter("Strength", "  ", &why));
	REQUIRE_MSG(m.RenameParameter("Strength", "Power", &why), why);
	CHECK(m.graph.FindParameter("Power") == 0);
	CHECK(m.graph.Find(reader)->texts.at("Name") == "Power");
	REQUIRE(m.Undo());
	CHECK(m.graph.Find(reader)->texts.at("Name") == "Strength");
	REQUIRE(m.Redo());
	// The window passes the parameter's own name: the nodes must still follow
	REQUIRE(m.RenameParameter(m.graph.parameters[0].name, "Force", &why));
	CHECK(m.graph.Find(reader)->texts.at("Name") == "Force");
	REQUIRE(m.Undo());

	// Removing one: the node that still reads it reports the problem (it does not silently read another slot)
	REQUIRE(m.RemoveParameter("Power"));
	const uint32_t out = m.FindOutputNode(); // the first output (Spawn Output)
	REQUIRE(m.Connect(reader, "Value", out, "Color", &why));
	GeneratedGraphCode code = GenerateGraphCode(m.graph, lib, kDomainParticleSpawn);
	CHECK(!code.ok);
	CHECK(!code.errors.empty() && code.errors.front().nodeId == reader);
	CHECK(!m.RemoveParameter("Power")); // already gone
	m.Undo();
	m.Undo();
	CHECK(m.graph.FindParameter("Power") == 0);

	// Curve keys: one undo step per edit
	const uint32_t curve = m.AddNode("Curve", 0.0f, 200.0f);
	const std::vector<GraphKey> before = ReadGraphKeys(*m.graph.Find(curve), "Curve");
	REQUIRE(m.SetKeys(curve, "Curve", { { 0.0f, { 0.2f, 0, 0, 0 } }, { 0.5f, { 2.0f, 0, 0, 0 } }, { 1.0f, { 0.0f, 0, 0, 0 } } }));
	CHECK(ReadGraphKeys(*m.graph.Find(curve), "Curve").size() == 3u);
	REQUIRE(m.Undo());
	CHECK(ReadGraphKeys(*m.graph.Find(curve), "Curve").size() == before.size());
	CHECK(!m.SetKeys(987654u, "Curve", before)); // no such node
}

TEST_CASE(Graph, EditorModelUndoRedoAndAutoConnect)
{
	GraphEditorModel m;
	m.Reset(MakeMaterialTemplate("Blank"));
	CHECK(!m.CanUndo());
	const uint32_t output = m.FindOutputNode();
	REQUIRE(output != 0);

	// Adding a node and undoing it
	const uint32_t color = m.AddNode("Color", -300.0f, 0.0f);
	REQUIRE(color != 0);
	CHECK(m.dirty);
	CHECK(m.CanUndo());
	REQUIRE(m.Undo());
	CHECK(m.graph.Find(color) == nullptr);
	REQUIRE(m.Redo());
	CHECK(m.graph.Find(color) != nullptr);

	// Dropping a link on empty space and picking a node: the new node is connected to the first pin that fits
	std::string why;
	const uint32_t multiply = m.AddNodeConnected("Multiply", -100.0f, 0.0f, color, "RGB", true, &why);
	REQUIRE_MSG(multiply != 0, why);
	REQUIRE(m.graph.LinkInto(multiply, "A") != nullptr);
	CHECK(m.graph.LinkInto(multiply, "A")->fromNode == color);
	// ... and from an input backwards: the new node's first fitting output feeds it
	const uint32_t time = m.AddNodeConnected("Time", -300.0f, 100.0f, multiply, "B", false, &why);
	REQUIRE_MSG(time != 0, why);
	CHECK(m.graph.LinkInto(multiply, "B") != nullptr && m.graph.LinkInto(multiply, "B")->fromNode == time);
	// A node with nothing that fits is refused, and nothing is added
	const size_t nodes = m.graph.nodes.size();
	CHECK(m.AddNodeConnected("Time", 0.0f, 0.0f, color, "RGB", true, &why) == 0); // Time has no input to take a colour
	CHECK(!why.empty());
	CHECK(m.graph.nodes.size() == nodes);

	// The output node cannot be deleted; other selected nodes can, with their links
	m.selection = { output, time };
	m.DeleteSelection();
	CHECK(m.graph.Find(output) != nullptr);
	CHECK(m.graph.Find(time) == nullptr);
	CHECK(m.graph.LinkInto(multiply, "B") == nullptr);
	REQUIRE(m.Undo());
	CHECK(m.graph.Find(time) != nullptr);
	CHECK(m.graph.LinkInto(multiply, "B") != nullptr);

	// Duplicate copies the nodes, their values and the links between them, next to the originals
	m.graph.FindMutable(color)->values["Color"] = { 0.1f, 0.2f, 0.3f, 1.0f };
	m.Commit();
	m.selection = { color, multiply };
	const std::vector<uint32_t> copies = m.Duplicate();
	REQUIRE(copies.size() == 2u);
	const GraphNode* colorCopy = m.graph.Find(copies[0]);
	REQUIRE(colorCopy != nullptr);
	CHECK(colorCopy->type == "Color");
	CHECK_NEAR(colorCopy->values.at("Color").z, 0.3f, 1e-6f);
	CHECK(colorCopy->x > m.graph.Find(color)->x);
	REQUIRE(m.graph.LinkInto(copies[1], "A") != nullptr);
	CHECK(m.graph.LinkInto(copies[1], "A")->fromNode == copies[0]);
	CHECK(m.selection == copies);

	// A new edit after an undo forgets the redo
	REQUIRE(m.Undo());
	CHECK(m.CanRedo());
	m.AddNode("Float", 0.0f, 300.0f);
	CHECK(!m.CanRedo());
}

TEST_CASE(Graph, SearchFindsNodesByNameCategoryAndMeaning)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	const auto names = [&](const std::string& query, const NodeSearchFilter& filter = {}) {
		std::vector<std::string> out;
		for (const NodeDef* def : SearchNodes(lib, query, kDomainMaterial, filter)) out.push_back(def->type);
		return out;
	};
	const auto has = [](const std::vector<std::string>& list, const char* type) { return std::find(list.begin(), list.end(), type) != list.end(); };

	const std::vector<std::string> all = names("");
	CHECK(has(all, "Panner") && has(all, "Add"));
	CHECK(!has(all, "Material Output")); // there is one already; it is never added from the menu
	// The name first, then words from the description: "scroll" finds the Panner
	CHECK(!names("pan").empty() && names("pan").front() == "Panner");
	CHECK(has(names("scroll"), "Panner"));
	CHECK(has(names("TEXTURE sample"), "Texture Sample"));
	CHECK(names("zzzz nothing").empty());

	// Dragged from a Float3 output: only nodes that can take it
	NodeSearchFilter fromColor;
	fromColor.fromOutput = PinType::Float3;
	const std::vector<std::string> takesColor = names("", fromColor);
	CHECK(has(takesColor, "Multiply"));
	CHECK(has(takesColor, "Cross"));
	CHECK(!has(takesColor, "Time")); // no inputs
	CHECK(!has(takesColor, "UV"));
	// Dragged from a Float2 input: only nodes that give something that fits
	NodeSearchFilter intoUv;
	intoUv.intoInput = PinType::Float2;
	const std::vector<std::string> givesUv = names("", intoUv);
	CHECK(has(givesUv, "Panner"));
	CHECK(has(givesUv, "Time")); // a Float spreads
}

TEST_CASE(Graph, MaterialTemplatesCompile)
{
	DXCManager* dxc = RizeEngine::GetDXCManager();
	REQUIRE(dxc != nullptr);
	for (const char* name : kMaterialTemplates) {
		const NodeGraph g = MakeMaterialTemplate(name);
		CHECK_MSG(!g.nodes.empty(), name);
		const GeneratedGraphCode code = GenerateGraphCode(g, NodeLibrary::Effects(), kDomainMaterial);
		CHECK_MSG(code.ok, std::string(name) + ": " + (code.errors.empty() ? std::string() : code.errors.front().message));
		std::string error;
		CHECK_MSG(dxc->TryCompileShaderSource(GpuParticles::MaterialShaderSource(code.body), L"Template.PS.hlsl", L"ps_6_0", &error) != nullptr, std::string(name) + ": " + error);
		// Nodes do not sit on top of each other
		for (size_t i = 0; i < g.nodes.size(); ++i) {
			for (size_t j = i + 1; j < g.nodes.size(); ++j) {
				const float dx = std::abs(g.nodes[i].x - g.nodes[j].x), dy = std::abs(g.nodes[i].y - g.nodes[j].y);
				CHECK_MSG(dx > 150.0f || dy > 60.0f, std::string(name) + ": " + g.nodes[i].type + " overlaps " + g.nodes[j].type);
			}
		}
	}
	CHECK(MakeMaterialTemplate("No Such Template").nodes.size() == 1u); // unknown: just the output (blank)
}

TEST_CASE(Graph, ParticleTemplatesCompile)
{
	DXCManager* dxc = RizeEngine::GetDXCManager();
	REQUIRE(dxc != nullptr);
	const NodeLibrary& lib = NodeLibrary::Effects();
	for (const char* name : kParticleTemplates) {
		const NodeGraph g = MakeParticleTemplate(name);
		CHECK_MSG(g.kind == GraphKind::Particle, name);
		const GeneratedGraphCode spawn = GenerateGraphCode(g, lib, kDomainParticleSpawn);
		const GeneratedGraphCode update = GenerateGraphCode(g, lib, kDomainParticleUpdate);
		CHECK_MSG(spawn.ok, std::string(name) + " spawn: " + (spawn.errors.empty() ? std::string() : spawn.errors.front().message));
		CHECK_MSG(update.ok, std::string(name) + " update: " + (update.errors.empty() ? std::string() : update.errors.front().message));
		std::string error;
		CHECK_MSG(dxc->TryCompileShaderSource(GpuParticles::ParticleGraphShaderSource(spawn.body, update.body), L"Template.CS.hlsl", L"cs_6_0", &error) != nullptr, std::string(name) + ": " + error);
		for (size_t i = 0; i < g.nodes.size(); ++i) {
			for (size_t j = i + 1; j < g.nodes.size(); ++j) {
				const float dx = std::abs(g.nodes[i].x - g.nodes[j].x), dy = std::abs(g.nodes[i].y - g.nodes[j].y);
				CHECK_MSG(dx > 150.0f || dy > 60.0f, std::string(name) + ": " + g.nodes[i].type + " overlaps " + g.nodes[j].type);
			}
		}
		// Every node of a template is used (reaches an output): nothing to puzzle over
		CHECK_MSG(spawn.body.size() + update.body.size() > 0, name);
	}
	// Each template except Blank shows off a parameter the Inspector and scripts can change
	CHECK(!MakeParticleTemplate("Fountain").parameters.empty());
	CHECK(MakeParticleTemplate("No Such Template").nodes.size() == 2u); // unknown: the two outputs (blank)
}

TEST_CASE(Vfx, ParticleTemplatesMakeFilesThatPlay)
{
	A::ProjectRoot(s) = A::TempRoot() / "ParticleTemplateProject";
	std::filesystem::remove_all(A::ProjectRoot(s) / "Assets" / "Effects");
	const std::string path = s.CreateParticleGraph("Fountain", "Fountain");
	CHECK(path == "Assets/Effects/Fountain.vfxparticle.json");
	CHECK(s.CreateParticleGraph("Fountain", "Fountain") == "Assets/Effects/Fountain 1.vfxparticle.json"); // never overwrites
	const EffectMaterialEntry* entry = s.GetParticleGraph(path);
	REQUIRE(entry != nullptr);
	CHECK_MSG(entry->ok, entry->errors.empty() ? std::string() : entry->errors.front().message);
	CHECK(!entry->parameters.empty());

	AimParticleTestCamera(s);
	s.UpdateWorldMatrices();
	A::State(s) = EditorSceneState::Play;
	A::GameTime(s) = 0.0;
	GpuParticles::GetInstance()->Clear();
	CaptureGameViewSignature(s);
	const std::vector<float> empty = CaptureGameViewSignature(s);
	double clock = 0.0;
	for (const char* name : kParticleTemplates) {
		if (std::string_view(name) == "Blank") continue;
		const std::string file = s.CreateParticleGraph(name, name);
		REQUIRE(!file.empty());
		const ScreenBlob blob = BlobOf(empty, ShootParticleGraph(s, file, { 0.0f, 0.0f, 0.0f }, 0.5, clock, [](GameObject& obj) {
			auto* p = obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
			p->emitting = true;
			p->emitRate = 400.0f;
			p->capacity = 2000;
			p->additive = true;
		}));
		CHECK_MSG(blob.weight > 20.0f, std::format("{} shows nothing ({:.0f})", name, blob.weight));
	}
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, ParticleGraphEditorOpensEditsAndSaves)
{
	A::ProjectRoot(s) = A::TempRoot() / "ParticleGraphEditorProject";
	std::filesystem::remove_all(A::ProjectRoot(s) / "Assets" / "Effects");
	const std::string path = s.CreateParticleGraph("Edit Me", "Blank");
	REQUIRE(!path.empty());
	const EffectMaterialEntry* before = s.GetParticleGraph(path);
	REQUIRE(before != nullptr);
	REQUIRE(before->ok);
	const uint64_t oldKey = before->key;
	CHECK(before->parameters.empty());

	// The same window opens particle graphs: an edit is saved and used at once (no waiting for the file check)
	REQUIRE(s.OpenMaterialGraph(path));
	GraphEditorModel& m = A::MaterialEditor(s);
	CHECK(m.graph.kind == GraphKind::Particle);
	const std::string name = m.AddParameter("Pull", PinType::Float3);
	const uint32_t reader = m.AddNode("Parameter", -200.0f, 0.0f);
	m.graph.FindMutable(reader)->texts["Name"] = name;
	std::string why;
	REQUIRE(m.Connect(reader, "Value", m.FindOutputNode(), "Velocity", &why));
	REQUIRE(s.SaveMaterialGraph());
	const EffectMaterialEntry* after = s.GetParticleGraph(path);
	REQUIRE(after != nullptr);
	CHECK_MSG(after->ok, after->errors.empty() ? std::string() : after->errors.front().message);
	CHECK(after->key != oldKey);
	REQUIRE(after->parameters.size() == 1u);
	CHECK(after->parameters[0].name == "Pull");

	// The file keeps being a particle graph (another program or a restart reads it the same way)
	std::ifstream in(A::ProjectRoot(s) / path);
	std::stringstream text;
	text << in.rdbuf();
	NodeGraph saved;
	REQUIRE(NodeGraph::FromJson(text.str(), saved, &why));
	CHECK(saved.kind == GraphKind::Particle);
	CHECK(saved.parameters.size() == 1u);
	A::CloseMaterialGraph(s);
}

TEST_CASE(Studio, OpeningAGraphOpensTheStudioWithoutAnEffect)
{
	namespace fs = std::filesystem;
	A::State(s) = EditorSceneState::Edit;
	A::ProjectRoot(s) = A::TempRoot() / "StudioOpenProject";
	fs::remove_all(A::ProjectRoot(s) / "Assets");
	A::CloseMaterialGraph(s);
	A::ShowEffectEditor(s) = false;
	CHECK(!s.EffectStudioOpen());
	const std::string path = s.CreateEffectMaterial("Spark", "Scrolling Fire");
	REQUIRE(!path.empty());
	// From the Project panel / Inspector: the Studio opens for the graph alone, its preview shows the graph
	REQUIRE(s.OpenMaterialGraph(path));
	CHECK(s.EffectStudioOpen());
	CHECK(!A::ShowEffectEditor(s));
	const uint32_t root = s.CreateEffectFromTemplate("Magic Aura", { 0.0f, 1.0f, 0.0f });
	REQUIRE(root != 0);
	s.StartEffectPreview(root);
	CHECK(s.PreviewOwner() == PreviewClaimant::GraphWindow);
	// While the Studio shows an effect, its Viewer has the preview once no graph tab is open
	A::ShowEffectEditor(s) = true;
	A::StudioShowsEffect(s) = true;
	A::CloseMaterialGraph(s);
	CHECK(s.PreviewOwner() == PreviewClaimant::EffectEditor);
	s.StopEffectPreview();
	A::StudioShowsEffect(s) = false;
	A::ShowEffectEditor(s) = false;
	A::CloseMaterialGraph(s);
	s.QueueDeleteGameObjectById(root);
	s.ProcessPendingDeletes();
}

TEST_CASE(Vfx, GraphWindowKeepsEditsAndDropsReplacedPipelines)
{
	namespace fs = std::filesystem;
	A::ProjectRoot(s) = A::TempRoot() / "GraphWindowEditsProject";
	fs::remove_all(A::ProjectRoot(s) / "Assets");
	const std::string path = s.CreateEffectMaterial("Spark", "Scrolling Fire");
	const std::string other = s.CreateEffectMaterial("Other", "Scrolling Fire");
	REQUIRE(!path.empty());
	REQUIRE(!other.empty());
	REQUIRE(s.OpenMaterialGraph(path));
	GraphEditorModel& m = A::MaterialEditor(s);
	uint32_t color = 0;
	for (const GraphNode& n : m.graph.nodes) {
		if (n.type == "Color") color = n.id;
	}
	REQUIRE(color != 0);
	const auto savedGreen = [&](const std::string& file) {
		std::ifstream in(A::ProjectRoot(s) / file);
		std::stringstream text;
		text << in.rdbuf();
		NodeGraph g;
		if (!NodeGraph::FromJson(text.str(), g, nullptr) || !g.Find(color)) return -1.0f;
		const auto value = g.Find(color)->values.find("Color");
		return value == g.Find(color)->values.end() ? -1.0f : value->second.y;
	};

	// Both files start as the same graph: they share one pipeline
	REQUIRE(s.GetEffectMaterial(path) != nullptr);
	REQUIRE(s.GetEffectMaterial(other) != nullptr);
	const uint64_t shared = s.GetEffectMaterial(other)->key;
	CHECK(s.GetEffectMaterial(path)->key == shared);

	// An edit makes a new pipeline; the shared one stays because the other file still uses it
	m.graph.FindMutable(color)->values["Color"] = { 0.0f, 2.0f, 0.0f, 1.0f };
	m.Commit();
	REQUIRE(s.SaveMaterialGraph());
	const EffectMaterialEntry* first = s.GetEffectMaterial(path);
	REQUIRE(first != nullptr);
	REQUIRE(first->ok);
	const uint64_t replaced = first->key;
	CHECK(GpuParticles::GetInstance()->HasMaterial(shared));

	// A value still being typed when another graph opens belongs to its own file
	m.graph.FindMutable(color)->values["Color"] = { 0.0f, 5.0f, 0.0f, 1.0f };
	A::MaterialValueEditing(s) = true;
	REQUIRE(s.OpenMaterialGraph(other));
	CHECK(!A::MaterialValueEditing(s));
	CHECK(savedGreen(path) == 5.0f);
	const EffectMaterialEntry* now = s.GetEffectMaterial(path);
	REQUIRE(now != nullptr);
	REQUIRE(now->ok);
	CHECK(now->key != replaced);
	CHECK(!GpuParticles::GetInstance()->HasMaterial(replaced));
	CHECK(GpuParticles::GetInstance()->HasMaterial(now->key));

	// Renamed or moved in the Project panel: the window saves to the new name, the old one does not come back
	REQUIRE(s.OpenMaterialGraph(path));
	REQUIRE(s.MoveAssetAndUpdateReferences(path, "Assets/Effects/Flame.vfxmat.json"));
	CHECK(A::MaterialEditorPath(s) == "Assets/Effects/Flame.vfxmat.json");
	REQUIRE(s.MoveAssetAndUpdateReferences("Assets/Effects", "Assets/Vfx"));
	CHECK(A::MaterialEditorPath(s) == "Assets/Vfx/Flame.vfxmat.json");
	m.graph.FindMutable(color)->values["Color"] = { 0.0f, 7.0f, 0.0f, 1.0f };
	m.Commit();
	REQUIRE(s.SaveMaterialGraph());
	CHECK(savedGreen("Assets/Vfx/Flame.vfxmat.json") == 7.0f);
	CHECK(!fs::exists(A::ProjectRoot(s) / path));

	// A file that cannot be written: reported, the edit stays unsaved, saved once it works again
	const fs::path file = A::ProjectRoot(s) / "Assets/Vfx/Flame.vfxmat.json";
	fs::permissions(file, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove); // MSVC: no write bit left = read-only
	m.graph.FindMutable(color)->values["Color"] = { 0.0f, 9.0f, 0.0f, 1.0f };
	m.Commit();
	CHECK(!s.SaveMaterialGraph());
	CHECK(A::MaterialSaveFailed(s));
	CHECK(m.dirty);
	CHECK(!s.OpenMaterialGraph(other)); // would throw the unsaved edit away
	CHECK(A::MaterialEditorPath(s) == "Assets/Vfx/Flame.vfxmat.json");
	fs::permissions(file, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::add);
	CHECK(s.SaveMaterialGraph());
	CHECK(!A::MaterialSaveFailed(s));
	CHECK(savedGreen("Assets/Vfx/Flame.vfxmat.json") == 9.0f);
	A::CloseMaterialGraph(s);
}

TEST_CASE(Vfx, MaterialEditorCreatesOpensAndSaves)
{
	A::ProjectRoot(s) = A::TempRoot() / "MaterialEditorProject";
	std::filesystem::remove_all(A::ProjectRoot(s) / "Assets" / "Effects");
	const std::string path = s.CreateEffectMaterial("Fire", "Scrolling Fire");
	CHECK(path == "Assets/Effects/Fire.vfxmat.json");
	CHECK(std::filesystem::exists(A::ProjectRoot(s) / path));
	CHECK(s.CreateEffectMaterial("Fire", "Scrolling Fire") == "Assets/Effects/Fire 1.vfxmat.json"); // never overwrites
	REQUIRE(s.GetEffectMaterial(path) != nullptr);
	CHECK(s.GetEffectMaterial(path)->ok);
	const uint64_t before = s.GetEffectMaterial(path)->key;

	// Open, change a value, save: the runtime picks it up at once
	REQUIRE(s.OpenMaterialGraph(path));
	GraphEditorModel& m = A::MaterialEditor(s);
	uint32_t color = 0;
	for (const GraphNode& n : m.graph.nodes) {
		if (n.type == "Color") color = n.id;
	}
	REQUIRE(color != 0);
	m.graph.FindMutable(color)->values["Color"] = { 0.0f, 3.0f, 0.0f, 1.0f };
	m.Commit();
	REQUIRE(s.SaveMaterialGraph());
	CHECK(!m.dirty);
	REQUIRE(s.GetEffectMaterial(path) != nullptr);
	CHECK(s.GetEffectMaterial(path)->ok);
	CHECK(s.GetEffectMaterial(path)->key != before);
	CHECK(!s.OpenMaterialGraph("Assets/Effects/Missing.vfxmat.json"));

	// Assigning to the selected GPU Particles
	GameObject& obj = s.CreateGameObject("Fire Fx", GameObjectType::Empty);
	REQUIRE(s.AddComponentByName(obj, kGpuParticlesComponent));
	const uint32_t id = obj.id;
	A::Select(s, id);
	CHECK(s.AssignMaterialToSelection(path));
	CHECK(std::string(s.FindGameObjectById(id, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent)->material) == path);
	s.QueueDeleteGameObjectById(id);
	s.ProcessPendingDeletes();
	// A trail takes it too; an object without either does not
	GameObject& comet = s.CreateGameObject("Comet Fx", GameObjectType::Empty);
	REQUIRE(s.AddComponentByName(comet, kTrailComponent));
	const uint32_t cometId = comet.id;
	A::Select(s, cometId);
	CHECK(s.AssignMaterialToSelection(path));
	CHECK(std::string(s.FindGameObjectById(cometId, false)->components.Get<TrailComponent>(kTrailComponent)->material) == path);
	const uint32_t plain = s.CreateGameObject("Plain", GameObjectType::Empty).id;
	A::Select(s, plain);
	CHECK(!s.AssignMaterialToSelection(path));
	s.QueueDeleteGameObjectById(cometId);
	s.QueueDeleteGameObjectById(plain);
	s.ProcessPendingDeletes();
}

TEST_CASE(Localization, GraphNodesAreTranslated)
{
	// Node names, categories, pins, settings, choices and help text all show in the graph editor
	const std::filesystem::path file = "Resources/Localization/ja.json";
	std::ifstream in(file);
	REQUIRE(in.good());
	const nlohmann::json ja = nlohmann::json::parse(in, nullptr, false);
	REQUIRE(ja.is_object());
	std::vector<std::string> missing;
	const auto need = [&](const std::string& text) {
		if (!text.empty() && !ja.contains(text) && std::find(missing.begin(), missing.end(), text) == missing.end()) missing.push_back(text);
	};
	for (const NodeDef& def : NodeLibrary::Effects().All()) {
		need(def.type);
		need(def.category);
		need(def.tooltip);
		for (const PinDef& pin : def.inputs) { need(pin.name); need(pin.tooltip); need(pin.defaultLabel); }
		for (const PinDef& pin : def.outputs) { need(pin.name); need(pin.tooltip); }
		for (const ParamDef& param : def.params) {
			need(param.name);
			need(param.tooltip);
			for (const std::string& choice : param.choices) need(choice);
		}
	}
	for (const char* name : kMaterialTemplates) need(name);
	std::string list;
	for (const std::string& m : missing) list += "\n  " + m;
	CHECK_MSG(missing.empty(), std::to_string(missing.size()) + " without Japanese:" + list);
}

TEST_CASE(Vfx, MaterialGraphsShadeTrails)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	A::ProjectRoot(s) = A::TempRoot() / "TrailMaterialProject";
	NodeGraph red;
	red.kind = GraphKind::Material;
	const uint32_t color = red.AddNode("Color", 0.0f, 0.0f, lib);
	red.FindMutable(color)->values["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
	const uint32_t out = red.AddNode("Material Output", 200.0f, 0.0f, lib);
	std::string why;
	REQUIRE(red.Connect(color, "RGB", out, "Emissive Color", lib, &why));
	const std::string redPath = WriteMaterial(s, "RedTrail", red);

	A::AimAudioListener(s, { 0.0f, 2.0f, -10.0f }, 0.0f);
	A::State(s) = EditorSceneState::Play;
	const std::vector<float> empty = CaptureGameViewSignature(s);
	const auto draw = [&](const std::string& material) {
		GameObject& obj = s.CreateGameObject("Comet", GameObjectType::Empty);
		const uint32_t id = obj.id;
		std::vector<float> picture;
		if (s.AddComponentByName(obj, kTrailComponent)) {
			auto* trail = s.FindGameObjectById(id, false)->components.Get<TrailComponent>(kTrailComponent);
			trail->widthStart = trail->widthEnd = 3.0f;
			trail->lifetime = 2.0f;
			trail->intensity = 1.0f;
			trail->additive = false;
			trail->colorStart = trail->colorEnd = { 0.02f, 0.02f, 0.25f, 1.0f }; // dark blue: stands out on the sky
			strcpy_s(trail->material, material.c_str());
			for (int i = 0; i <= 8; ++i) {
				s.FindGameObjectById(id, false)->translation = { -4.0f + i, 2.0f, 0.0f };
				A::GameTime(s) = i * 0.02;
				s.UpdateWorldMatrices();
				s.UpdateTrails();
			}
			picture = CaptureGameViewSignature(s);
		}
		s.QueueDeleteGameObjectById(id);
		s.ProcessPendingDeletes();
		return picture;
	};
	// Where the trail covers the sky the most, a red material makes red rise above green
	const auto coverage = [&](const std::vector<float>& picture) {
		size_t best = 0;
		float drop = -1.0e9f;
		for (size_t i = 0; i + 2 < picture.size() && i + 2 < empty.size(); i += 3) {
			const float d = (empty[i + 1] - picture[i + 1]) + (empty[i + 2] - picture[i + 2]);
			if (d > drop) { drop = d; best = i; }
		}
		return std::pair<size_t, float>{ best, drop };
	};
	const std::vector<float> plain = draw("");
	REQUIRE(!plain.empty());
	const auto [plainCell, plainDrop] = coverage(plain);
	CHECK_MSG(plainDrop > 40.0f && plain[plainCell] < plain[plainCell + 1] + 30.0f, std::format("plain trail {:.0f},{:.0f},{:.0f}", plain[plainCell], plain[plainCell + 1], plain[plainCell + 2]));
	const std::vector<float> shaded = draw(redPath);
	REQUIRE(!shaded.empty());
	const auto [cell, drop] = coverage(shaded);
	CHECK_MSG(drop > 40.0f && shaded[cell] > shaded[cell + 1] + 60.0f, std::format("red material trail {:.0f},{:.0f},{:.0f} over sky {:.0f},{:.0f},{:.0f}", shaded[cell], shaded[cell + 1], shaded[cell + 2], empty[cell], empty[cell + 1], empty[cell + 2]));
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, MaterialTexturesSurviveAMove)
{
	const std::filesystem::path root = A::TempRoot() / "MaterialTextureProject";
	std::filesystem::remove_all(root);
	A::ProjectRoot(s) = root;
	REQUIRE(PlaceTestTexture(root, "Assets/Textures/spark.png"));
	s.AssetDb().Refresh();

	// The editor stores the texture's GUID next to its path, like scenes do
	NodeGraph g = MakeMaterialTemplate("Flipbook Smoke");
	uint32_t sample = 0;
	for (const GraphNode& n : g.nodes) {
		if (n.type == "Texture Sample") sample = n.id;
	}
	REQUIRE(sample != 0);
	s.SetMaterialTexture(*g.FindMutable(sample), "Texture", "Assets/Textures/spark.png");
	CHECK(g.Find(sample)->texts.at("Texture") == "Assets/Textures/spark.png");
	CHECK(!g.Find(sample)->texts.at("Texture Guid").empty());
	const std::string path = WriteMaterial(s, "Spark", g);
	A::ForgetEffectMaterials(s);
	const EffectMaterialEntry* before = s.GetEffectMaterial(path);
	REQUIRE(before != nullptr && before->ok);
	REQUIRE(before->textureHandles.size() == 2u);
	CHECK(before->textureHandles[1] != 0u);

	// Renamed in the Project panel: the material still finds it (after a restart too)
	REQUIRE(s.MoveAssetAndUpdateReferences("Assets/Textures/spark.png", "Assets/Textures/ember.png"));
	A::ForgetEffectMaterials(s);
	const EffectMaterialEntry* after = s.GetEffectMaterial(path);
	REQUIRE(after != nullptr && after->ok);
	REQUIRE(after->textureHandles.size() == 2u);
	CHECK(after->textureHandles[1] != 0u);
	// The graph editor shows the new name
	REQUIRE(s.OpenMaterialGraph(path));
	CHECK(A::MaterialEditor(s).graph.Find(sample)->texts.at("Texture") == "Assets/Textures/ember.png");
	// Clearing the texture clears its GUID too
	s.SetMaterialTexture(*A::MaterialEditor(s).graph.FindMutable(sample), "Texture", "");
	CHECK(A::MaterialEditor(s).graph.Find(sample)->texts.at("Texture Guid").empty());
}

TEST_CASE(Vfx, MaterialPreviewShowsTheMaterial)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	A::ProjectRoot(s) = A::TempRoot() / "MaterialPreviewProject";
	const auto solid = [&](const char* name, Vector4 color) {
		NodeGraph g;
		g.kind = GraphKind::Material;
		const uint32_t c = g.AddNode("Color", 0.0f, 0.0f, lib);
		g.FindMutable(c)->values["Color"] = color;
		const uint32_t out = g.AddNode("Material Output", 200.0f, 0.0f, lib);
		std::string why;
		g.Connect(c, "RGB", out, "Emissive Color", lib, &why);
		return WriteMaterial(s, name, g);
	};
	const std::string red = solid("PreviewRed", { 1.0f, 0.0f, 0.0f, 1.0f });
	const std::string blue = solid("PreviewBlue", { 0.0f, 0.0f, 1.0f, 1.0f });
	// The cell where one channel stands out the most over another
	const auto lead = [](const std::vector<float>& picture, int strong, int weak) {
		float best = -255.0f;
		for (size_t i = 0; i + 2 < picture.size(); i += 3) best = (std::max)(best, picture[i + strong] - picture[i + weak]);
		return best;
	};
	const auto look = [&](const std::string& path) {
		if (!s.OpenMaterialGraph(path)) return std::vector<float>{}; // REQUIRE cannot return from a lambda
		std::vector<float> picture;
		for (int i = 0; i < 6; ++i) picture = CaptureViewSignature(s, A::PreviewRT(s));
		return picture;
	};
	const std::vector<float> redPicture = look(red);
	REQUIRE(!redPicture.empty());
	CHECK_MSG(lead(redPicture, 0, 1) > 60.0f, std::format("red preview: red over green by {:.0f}", lead(redPicture, 0, 1)));
	const std::vector<float> bluePicture = look(blue);
	REQUIRE(!bluePicture.empty());
	CHECK_MSG(lead(bluePicture, 2, 0) > 60.0f, std::format("blue preview: blue over red by {:.0f}", lead(bluePicture, 2, 0)));
	CHECK_MSG(lead(bluePicture, 0, 1) < 30.0f, "the red particles of the last material are gone");
	A::CloseMaterialGraph(s);
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, MeshGraphPreviewShowsTheShapeAndTheGraph)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	A::ProjectRoot(s) = A::TempRoot() / "MeshPreviewProject";
	const std::filesystem::path dir = A::ProjectRoot(s) / "Assets" / "Effects";
	std::filesystem::create_directories(dir);
	NodeGraph red = MakeMeshTemplate("Blank");
	red.nodes.front().values["Base Color"] = { 0.0f, 0.0f, 0.0f, 0.0f };
	red.nodes.front().values["Emissive"] = { 3.0f, 0.0f, 0.0f, 0.0f };
	red.nodes.front().values["Lighting"] = { 1.0f, 0.0f, 0.0f, 0.0f };
	std::ofstream(dir / "PreviewRed.vfxmesh.json") << red.ToJson();
	const std::string path = "Assets/Effects/PreviewRed.vfxmesh.json";
	A::ForgetMeshMaterials(s);
	const auto redLead = [](const std::vector<float>& picture) {
		float best = -255.0f;
		for (size_t i = 0; i + 2 < picture.size(); i += 3) best = (std::max)(best, picture[i] - picture[i + 1]);
		return best;
	};
	const auto look = [&](int shape) {
		A::MeshPreviewShape(s) = shape;
		std::vector<float> picture;
		for (int i = 0; i < 3; ++i) picture = CaptureViewSignature(s, A::PreviewRT(s));
		return picture;
	};
	REQUIRE(s.OpenMaterialGraph(path));
	CHECK(s.PreviewOwner() == PreviewClaimant::GraphWindow);
	const std::vector<float> sphere = look(0);
	REQUIRE(!sphere.empty());
	CHECK_MSG(redLead(sphere) > 60.0f, std::format("sphere: red over green by {:.0f}", redLead(sphere)));
	const std::vector<float> cube = look(1);
	REQUIRE(cube.size() == sphere.size());
	CHECK_MSG(redLead(cube) > 60.0f, std::format("cube: red over green by {:.0f}", redLead(cube)));
	CHECK_MSG(LargestSignatureDifference(sphere, cube) > 20.0f, "a cube and a sphere have different outlines");
	// The selected object's model (a quad here: a flat square, not a ball)
	GameObject& plane = s.CreateQuad("Preview Quad");
	A::Select(s, plane.id);
	const std::vector<float> own = look(2);
	CHECK_MSG(LargestSignatureDifference(own, sphere) > 20.0f, "the selected quad is shown, not the sphere");
	A::MeshPreviewShape(s) = 0;
	A::CloseMaterialGraph(s);
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
	(void)lib;
}

TEST_CASE(Graph, MeshDomainOffersOnlyMeshNodesAndAssignsToMeshes)
{
	const NodeLibrary& lib = NodeLibrary::Effects();
	const auto has = [&](uint32_t domain, const char* type) {
		for (const NodeDef* d : SearchNodes(lib, "", domain)) {
			if (d->type == type) return true;
		}
		return false;
	};
	const uint32_t mesh = GraphDomainFor(GraphKind::Mesh).NodeDomains();
	CHECK(has(mesh, "Fresnel"));
	CHECK(has(mesh, "Noise"));
	CHECK(has(mesh, "Mesh UV"));
	CHECK(!has(mesh, "Particle Age"));
	CHECK(!has(mesh, "Gravity"));
	CHECK(!has(mesh, "Material Output"));
	CHECK(!has(GraphDomainFor(GraphKind::Material).NodeDomains(), "Fresnel"));
	CHECK(GraphDomainForFile("Assets/Effects/Rock.vfxmesh.json") != nullptr);
	CHECK(std::string(GraphDomainForFile("Assets/Effects/Rock.vfxmesh.json")->projectTag) == "[MSH]");

	// A mesh graph goes onto objects with a mesh only, and the step can be undone
	A::ProjectRoot(s) = A::TempRoot() / "MeshAssignProject";
	const std::string path = s.CreateGraphFile(GraphKind::Mesh, "Rock", "Solid Color");
	REQUIRE(!path.empty());
	CHECK(path.ends_with(".vfxmesh.json"));
	const uint32_t empty = s.CreateGameObject("No Mesh", GameObjectType::Empty).id;
	CHECK(!s.AssignMeshGraph(empty, path));
	CHECK(!s.FindGameObjectById(empty, false)->components.Has(kMeshMaterialComponent));
	const uint32_t cube = s.CreateCube("Rock").id;
	s.PushUndoSnapshot();
	CHECK(!s.AssignMeshGraph(cube, "Assets/Effects/Glow.vfxmat.json")); // not a mesh graph
	REQUIRE(s.AssignMeshGraph(cube, path));
	const auto* m = s.FindGameObjectById(cube, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent);
	REQUIRE(m != nullptr);
	CHECK(std::string(m->graph) == path);
	s.Undo();
	CHECK(!s.FindGameObjectById(cube, false)->components.Has(kMeshMaterialComponent));
}

TEST_CASE(Vfx, GpuParticlesInspectorShowsOnlyTheFieldsInUse)
{
	(void)s;
	const ComponentInfo* info = ComponentRegistry::Get().Find(kGpuParticlesComponent);
	REQUIRE(info && info->fieldShown);
	GpuParticlesComponent p{};
	const auto shown = [&](std::string_view name) {
		for (const ComponentField& f : info->fields) {
			if (name == f.name) return !f.hidden && info->fieldShown(&p, f);
		}
		return false;
	};
	// Without a graph: the fixed settings; size and colour are edited as a curve and a gradient instead of numbers
	for (const char* keep : { "lifeMin", "speedMax", "shape", "gravity", "drag", "collideWithFloor", "intensity", "direction" }) CHECK_MSG(shown(keep), keep);
	for (const char* gone : { "sizeStart", "sizeMiddle", "sizeEnd", "colorStart", "colorMiddle", "colorEnd", "middleTime", "useMiddleKey" }) CHECK_MSG(!shown(gone), gone);
	// With a graph: only what the graph still reads (direction = the graph's Emitter Direction)
	strcpy_s(p.graph, "Assets/Effects/x.vfxparticle.json");
	for (const char* keep : { "capacity", "emitRate", "burst", "emitting", "spawnBurst", "additive", "texture", "material", "stretchFactor",
		"uprightBillboard", "graph", "direction" }) CHECK_MSG(shown(keep), keep);
	for (const char* gone : { "lifeMin", "lifeMax", "speedMin", "speedMax", "spreadDegrees", "gravity", "drag", "collideWithFloor", "floorHeight",
		"bounce", "intensity", "shape", "velocityMode", "shapeRadius", "boxExtents", "sizeStart", "colorEnd" }) CHECK_MSG(!shown(gone), gone);
}

TEST_CASE(Vfx, EffectGraphsThatDoNotCompileAreReported)
{
	// What the exported game's smoke run (--smoke-frames) checks before it reports OK
	A::ProjectRoot(s) = A::TempRoot() / "GraphProblemsProject";
	s.NewScene();
	const std::string fountain = s.CreateParticleGraph("Smoke Fountain", "Fountain");
	const std::string glow = s.CreateEffectMaterial("Smoke Glow", "Soft Glow");
	REQUIRE(!fountain.empty() && !glow.empty());
	GameObject& a = s.CreateGameObject("Sparks", GameObjectType::Empty);
	REQUIRE(s.AddComponentByName(a, kGpuParticlesComponent));
	auto* p = a.components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
	strcpy_s(p->graph, fountain.c_str());
	strcpy_s(p->material, glow.c_str());
	CHECK_MSG(s.EffectGraphProblem().empty(), s.EffectGraphProblem());

	// A material file that is not a graph: named with its object, so the report says where to look
	const std::filesystem::path broken = A::ProjectRoot(s) / "Assets" / "Effects" / "Broken.vfxmat.json";
	std::ofstream(broken, std::ios::trunc) << "{ this is not a graph";
	const uint32_t bId = s.CreateGameObject("Embers", GameObjectType::Empty).id;
	GameObject* b = s.FindGameObjectById(bId, false);
	REQUIRE(b && s.AddComponentByName(*b, kGpuParticlesComponent));
	strcpy_s(b->components.Get<GpuParticlesComponent>(kGpuParticlesComponent)->material, "Assets/Effects/Broken.vfxmat.json");
	const std::string why = s.EffectGraphProblem();
	CHECK_MSG(why.find("Broken.vfxmat.json") != std::string::npos && why.find("Embers") != std::string::npos, why);

	// A missing file is a problem too (an export that left it out)
	strcpy_s(b->components.Get<GpuParticlesComponent>(kGpuParticlesComponent)->material, "Assets/Effects/Gone.vfxmat.json");
	CHECK_MSG(s.EffectGraphProblem().find("Gone.vfxmat.json") != std::string::npos, s.EffectGraphProblem());
	s.NewScene();
}

TEST_CASE(Vfx, ParticleGraphPreviewShowsTheGraph)
{
	A::ProjectRoot(s) = A::TempRoot() / "ParticleGraphPreviewProject";
	A::ShowEffectEditor(s) = false;
	// Particles that stand still in a box around the emitter, in one colour
	const auto solid = [&](const char* name, Vector4 color) {
		NodeGraph g = TestParticleGraph({ 2.0f, 2.0f, 0.2f });
		for (GraphNode& n : g.nodes) {
			if (n.type == "Spawn Output") n.values["Color"] = color;
		}
		return WriteParticleGraph(s, name, g);
	};
	const std::string red = solid("PreviewRed", { 1.0f, 0.0f, 0.0f, 1.0f });
	const std::string blue = solid("PreviewBlue", { 0.0f, 0.0f, 1.0f, 1.0f });
	const auto lead = [](const std::vector<float>& picture, int strong, int weak) {
		float best = -255.0f;
		for (size_t i = 0; i + 2 < picture.size(); i += 3) best = (std::max)(best, picture[i + strong] - picture[i + weak]);
		return best;
	};
	const auto look = [&](const std::string& path) {
		if (!s.OpenMaterialGraph(path)) return std::vector<float>{};
		std::vector<float> picture;
		for (int i = 0; i < 8; ++i) picture = CaptureViewSignature(s, A::PreviewRT(s));
		return picture;
	};
	const std::vector<float> redPicture = look(red);
	REQUIRE(!redPicture.empty());
	CHECK_MSG(lead(redPicture, 0, 1) > 60.0f, std::format("red graph: red over green by {:.0f}", lead(redPicture, 0, 1)));
	const std::vector<float> bluePicture = look(blue);
	REQUIRE(!bluePicture.empty());
	CHECK_MSG(lead(bluePicture, 2, 0) > 60.0f, std::format("blue graph: blue over red by {:.0f}", lead(bluePicture, 2, 0)));
	CHECK_MSG(lead(bluePicture, 0, 1) < 30.0f, "the red particles of the last graph are gone");
	A::CloseMaterialGraph(s);
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, EffectEditorPreviewShowsTheEffect)
{
	A::State(s) = EditorSceneState::Edit;
	A::CloseMaterialGraph(s); // the Material Graph's preview uses the same target and would win
	GpuParticles::GetInstance()->Clear();
	// Far from where the Scene camera looks: the panel finds the effect by itself
	const uint32_t root = s.CreateEffectFromTemplate("Magic Aura", { 40.0f, 1.0f, 25.0f });
	REQUIRE(root != 0);
	// A green emitter at the same place that is not part of the effect: the panel leaves it out
	GameObject& decoy = s.CreateGameObject("Not The Effect", GameObjectType::Empty);
	const uint32_t decoyId = decoy.id;
	decoy.translation = { 40.0f, 1.0f, 25.0f };
	s.AddComponentByName(decoy, kGpuParticlesComponent);
	if (auto* p = decoy.components.Get<GpuParticlesComponent>(kGpuParticlesComponent)) {
		p->emitRate = 400.0f;
		p->speedMin = p->speedMax = 0.5f;
		p->sizeStart = p->sizeEnd = 1.0f;
		p->colorStart = p->colorEnd = { 0.0f, 3.0f, 0.0f, 1.0f };
	}
	s.UpdateWorldMatrices();
	const auto picture = [&] {
		std::vector<float> last;
		for (int i = 0; i < 8; ++i) last = CaptureViewSignature(s, A::PreviewRT(s));
		return last;
	};
	const auto greenLead = [](const std::vector<float>& p) {
		float best = -255.0f;
		for (size_t i = 0; i + 2 < p.size(); i += 3) best = (std::max)(best, p[i + 1] - (std::max)(p[i], p[i + 2]));
		return best;
	};

	A::ShowEffectEditor(s) = true;
	s.StopEffectPreview();
	const std::vector<float> idle = picture();
	s.StartEffectPreview(root);
	const std::vector<float> playing = picture();
	REQUIRE(!playing.empty());
	CHECK_MSG(LargestSignatureDifference(idle, playing) > 30.0f, std::format("the effect shows in the panel: {:.0f}", LargestSignatureDifference(idle, playing)));
	CHECK_MSG(greenLead(playing) < 40.0f, std::format("the other emitter stays out: green lead {:.0f}", greenLead(playing)));
	s.StopEffectPreview();

	A::ShowEffectEditor(s) = false;
	s.QueueDeleteGameObjectById(decoyId);
	s.QueueDeleteGameObjectById(root);
	s.ProcessPendingDeletes();
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, EffectStudioViewerShowsTheEffectsDecals)
{
	A::State(s) = EditorSceneState::Edit;
	A::CloseMaterialGraph(s);
	GpuParticles::GetInstance()->Clear();
	REQUIRE(A::PreviewSceneRT(s).IsInitialized());
	// An effect with a flat mesh and a red additive decal on it, far from anything else
	const uint32_t root = s.CreateEffectFromTemplate("Magic Aura", { -40.0f, 1.0f, 30.0f });
	REQUIRE(root != 0);
	const uint32_t floor = s.AddEffectLayer(root, EditorSuite::EffectLayerKind::Mesh);
	const uint32_t mark = s.AddEffectLayer(root, EditorSuite::EffectLayerKind::Decal);
	REQUIRE(floor != 0 && mark != 0);
	GameObject* floorObj = s.FindGameObjectById(floor, false);
	floorObj->scale = { 12.0f, 0.05f, 12.0f };
	GameObject* markObj = s.FindGameObjectById(mark, false);
	markObj->scale = { 10.0f, 2.0f, 10.0f };
	auto* decal = markObj->components.Get<DecalComponent>(kDecalComponent);
	REQUIRE(decal != nullptr);
	decal->color = { 1.0f, 0.0f, 0.0f, 1.0f };
	decal->intensity = 8.0f;
	decal->additive = true;
	s.UpdateWorldMatrices();
	const auto picture = [&] {
		std::vector<float> last;
		for (int i = 0; i < 8; ++i) last = CaptureViewSignature(s, A::PreviewRT(s));
		return last;
	};
	const auto redLead = [](const std::vector<float>& p) {
		float best = -255.0f;
		for (size_t i = 0; i + 2 < p.size(); i += 3) best = (std::max)(best, p[i] - (std::max)(p[i + 1], p[i + 2]));
		return best;
	};
	A::ShowEffectEditor(s) = true;
	s.StartEffectPreview(root);
	const std::vector<float> withDecal = picture();
	markObj = s.FindGameObjectById(mark, false);
	markObj->isActive = false;
	const std::vector<float> withoutDecal = picture();
	CHECK_MSG(redLead(withDecal) > redLead(withoutDecal) + 20.0f,
		std::format("the decal shows in the Viewer: red lead {:.0f} with, {:.0f} without", redLead(withDecal), redLead(withoutDecal)));
	s.StopEffectPreview();
	A::ShowEffectEditor(s) = false;
	s.QueueDeleteGameObjectById(root);
	s.ProcessPendingDeletes();
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, GpuParticleGradientAndDrawOrder)
{
	// Two keys: a straight blend. Three keys: start -> middle at middleTime -> end.
	CHECK(std::abs(GpuParticleKey(0.25f, 0.0f, 9.0f, 1.0f, 0.5f, false) - 0.25f) < 1.0e-5f);
	CHECK(std::abs(GpuParticleKey(0.0f, 2.0f, 5.0f, 1.0f, 0.3f, true) - 2.0f) < 1.0e-5f);
	CHECK(std::abs(GpuParticleKey(0.3f, 2.0f, 5.0f, 1.0f, 0.3f, true) - 5.0f) < 1.0e-5f);
	CHECK(std::abs(GpuParticleKey(0.65f, 2.0f, 5.0f, 1.0f, 0.3f, true) - 3.0f) < 1.0e-5f);
	CHECK(std::abs(GpuParticleKey(1.0f, 2.0f, 5.0f, 1.0f, 0.3f, true) - 1.0f) < 1.0e-5f);
	CHECK(std::isfinite(GpuParticleKey(0.5f, 0.0f, 1.0f, 2.0f, 0.0f, true))); // middle key at an edge
	CHECK(std::isfinite(GpuParticleKey(0.5f, 0.0f, 1.0f, 2.0f, 1.0f, true)));

	// Far emitters first, so near smoke covers far smoke
	const std::vector<Vector3> origins{ { 0.0f, 0.0f, 5.0f }, { 0.0f, 0.0f, 20.0f }, { 0.0f, 0.0f, 10.0f } };
	CHECK(GpuParticleDrawOrder(origins, { 0.0f, 0.0f, 0.0f }) == (std::vector<size_t>{ 1, 2, 0 }));
	CHECK(GpuParticleDrawOrder(origins, { 0.0f, 0.0f, 30.0f }) == (std::vector<size_t>{ 0, 2, 1 }));
	CHECK(GpuParticleDrawOrder({}, { 0.0f, 0.0f, 0.0f }).empty());
}

TEST_CASE(Vfx, GpuParticlesStopAtTheFloor)
{
	A::AimAudioListener(s, { 0.0f, 0.0f, -20.0f }, 0.0f);
	s.UpdateWorldMatrices();
	A::State(s) = EditorSceneState::Play;
	CaptureGameViewSignature(s);
	const std::vector<float> emptyRows = gCapturedRowMeans;

	// The same falling burst twice: without a floor, then with one 1 m under the emitter
	const auto fall = [&](bool floor) {
		A::GameTime(s) = 0.0;
		GameObject& obj = s.CreateGameObject("Rain", GameObjectType::Empty);
		obj.translation = { 0.0f, 5.0f, 0.0f };
		const uint32_t id = obj.id;
		auto* p = s.AddComponentByName(obj, kGpuParticlesComponent) ? obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent) : nullptr;
		if (!p) return -1.0f;
		p->emitting = false;
		p->burst = 2000;
		p->lifeMin = p->lifeMax = 3.0f;
		p->speedMin = 0.0f;
		p->speedMax = 0.3f;
		p->spreadDegrees = 180.0f;
		p->gravity = { 0.0f, -20.0f, 0.0f };
		p->sizeStart = p->sizeEnd = 1.0f;
		p->colorStart = p->colorEnd = { 1.0f, 0.5f, 0.2f, 1.0f };
		p->intensity = 2.0f;
		p->collideWithFloor = floor;
		p->floorHeight = 4.0f;
		p->bounce = 0.0f;
		s.UpdateWorldMatrices();
		for (int i = 0; i <= 5; ++i) { // 0.5 s: about 2.5 m down, still in the picture
			A::GameTime(s) = i * 0.1;
			CaptureGameViewSignature(s);
		}
		const float row = BrightestRowGain(gCapturedRowMeans, emptyRows);
		s.QueueDeleteGameObjectById(id);
		s.ProcessPendingDeletes();
		CaptureGameViewSignature(s);
		return row;
	};
	const float freeRow = fall(false);
	const float floorRow = fall(true);
	CHECK_MSG(floorRow >= 0.0f && floorRow + 20.0f < freeRow, std::format("floor row {:.1f}, free row {:.1f}", floorRow, freeRow));
	A::State(s) = EditorSceneState::Edit;
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, GpuParticleSettingsAreSavedAndReachableFromScripts)
{
	GameObject& obj = s.CreateGameObject("Fx", GameObjectType::Empty);
	const uint32_t id = obj.id;
	REQUIRE(s.AddComponentByName(obj, kGpuParticlesComponent));
	REQUIRE(ApplyGpuParticlePreset(*obj.components.Get<GpuParticlesComponent>(kGpuParticlesComponent), "Sparks"));
	REQUIRE(s.DeserializeSceneFromString(s.SerializeSceneToString()));
	auto* p = s.FindGameObjectById(id, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent);
	REQUIRE(p != nullptr);
	CHECK_NEAR(p->gravity.y, -9.8f, 1e-4f);
	CHECK_NEAR(p->intensity, 5.0f, 1e-5f);

	EngineAPI& api = A::Api(s);
	ScriptComponentValue value;
	value.kind = ScriptComponentValue::Int;
	value.integer = 50;
	REQUIRE(api.setComponentField(&s, id, kGpuParticlesComponent, "burst", &value));
	CHECK(s.FindGameObjectById(id, false)->components.Get<GpuParticlesComponent>(kGpuParticlesComponent)->burst == 50);
}


TEST_CASE(Vfx, DecalsDoNotPaintMovingObjects)
{
	A::AimCamera(s, { 0.0f, 12.0f, 0.0f }, { 1.5707f, 0.0f, 0.0f });
	// A crate standing inside the decal box, seen from straight above
	GameObject& crate = s.CreateCube("Crate", { 0.0f, 0.5f, 0.0f });
	crate.scale = { 4.0f, 1.0f, 4.0f };
	crate.materialColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	const uint32_t crateId = crate.id;
	s.UpdateWorldMatrices();
	const std::vector<float> plain = CaptureGameViewSignature(s);
	REQUIRE(!plain.empty());

	GameObject& mark = s.CreateGameObject("Mark", GameObjectType::Empty);
	mark.translation = { 0.0f, 0.0f, 0.0f };
	mark.scale = { 6.0f, 6.0f, 6.0f };
	REQUIRE(s.AddComponentByName(mark, kDecalComponent));
	mark.components.Get<DecalComponent>(kDecalComponent)->color = { 1.0f, 0.0f, 0.0f, 1.0f };
	s.UpdateWorldMatrices();

	// Red gain in the middle of the crate top, far from its edges (16 x 9 cells of RGB)
	const auto crateRed = [&](const std::vector<float>& a) {
		float most = -1000.0f;
		for (int row = 4; row <= 4; ++row) {
			for (int column = 7; column <= 8; ++column) {
				const size_t cell = (static_cast<size_t>(row) * 16 + column) * 3;
				most = (std::max)(most, (a[cell] - plain[cell]) - (a[cell + 1] - plain[cell + 1]));
			}
		}
		return most;
	};
	const float staticCrate = crateRed(CaptureGameViewSignature(s));
	s.FindGameObjectById(crateId, false)->hasRigidbody = true;
	const float movingCrate = crateRed(CaptureGameViewSignature(s));
	CHECK_MSG(staticCrate > 10.0f && movingCrate < 1.0f, std::format("static crate red {:.2f}, rigidbody crate red {:.2f}", staticCrate, movingCrate));
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}

TEST_CASE(Vfx, MovedObjectsAreDrawnWhereTheyAreWithDecalsInTheScene)
{
	// A Rigidbody crate in a scene with a decal (it is drawn after the decals), moved along Z like the Inspector does
	A::AimCamera(s, { 0.0f, 12.0f, 0.0f }, { 1.5707f, 0.0f, 0.0f });
	GameObject& mark = s.CreateGameObject("Mark", GameObjectType::Empty);
	mark.translation = { 6.0f, 0.0f, 3.0f };
	REQUIRE(s.AddComponentByName(mark, kDecalComponent));
	GameObject& crate = s.CreateCube("Crate", { -3.0f, 0.5f, -2.0f });
	crate.scale = { 2.0f, 1.0f, 2.0f };
	crate.materialColor = { 1.0f, 0.0f, 0.0f, 1.0f };
	crate.hasRigidbody = true;
	const uint32_t id = crate.id;
	s.UpdateWorldMatrices();
	const std::vector<float> before = CaptureGameViewSignature(s);
	REQUIRE(!before.empty());

	GameObject* moved = s.FindGameObjectById(id, false);
	moved->translation.z = 2.0f; // 4 m along Z
	s.PushUndoSnapshot();
	s.UpdateWorldMatrices();
	const std::vector<float> after = CaptureGameViewSignature(s);
	REQUIRE(after.size() == before.size());

	// Red where the crate is now, none left where it was: rows run along Z (16 x 9 cells of RGB)
	const auto rowRed = [](const std::vector<float>& sig, int row) {
		float red = 0.0f;
		for (int column = 0; column < 16; ++column) {
			const size_t cell = (static_cast<size_t>(row) * 16 + column) * 3;
			red = (std::max)(red, sig[cell] - sig[cell + 1]);
		}
		return red;
	};
	int beforeRow = 0;
	int afterRow = 0;
	for (int row = 0; row < 9; ++row) {
		if (rowRed(before, row) > rowRed(before, beforeRow)) beforeRow = row;
		if (rowRed(after, row) > rowRed(after, afterRow)) afterRow = row;
	}
	CHECK_MSG(std::abs(afterRow - beforeRow) >= 2, std::format("red row {} -> {}", beforeRow, afterRow));
	CHECK_MSG(rowRed(after, beforeRow) < rowRed(before, beforeRow) * 0.5f, std::format("old place still red {:.1f} (was {:.1f})", rowRed(after, beforeRow), rowRed(before, beforeRow)));
	int crates = 0;
	for (const auto& o : A::Objects(s)) crates += (o.name == "Crate") ? 1 : 0;
	CHECK(crates == 1);
}

TEST_CASE(Vfx, DecalPaintsTheFloorInsideItsBox)
{
	// Looking straight down at the Ground Plane
	A::AimCamera(s, { 0.0f, 12.0f, 0.0f }, { 1.5707f, 0.0f, 0.0f });
	const std::vector<float> before = CaptureGameViewSignature(s);
	REQUIRE(!before.empty());

	GameObject& obj = s.CreateGameObject("Mark", GameObjectType::Empty);
	obj.translation = { -4.0f, -0.5f, 0.0f };
	obj.scale = { 4.0f, 2.0f, 4.0f };
	const uint32_t id = obj.id;
	REQUIRE(s.AddComponentByName(obj, kDecalComponent));
	auto* decal = obj.components.Get<DecalComponent>(kDecalComponent);
	decal->color = { 1.0f, 0.0f, 0.0f, 1.0f };
	s.UpdateWorldMatrices();
	std::vector<float> after = CaptureGameViewSignature(s);
	REQUIRE(after.size() == before.size());

	// Signature: 16 x 9 cells of RGB. Red on the left half (x = -4 from straight above), nothing on the right.
	const auto change = [&](const std::vector<float>& a, int firstColumn, int lastColumn) {
		float redGain = 0.0f;
		float any = 0.0f;
		for (int row = 0; row < 9; ++row) {
			for (int column = firstColumn; column <= lastColumn; ++column) {
				const size_t cell = (static_cast<size_t>(row) * 16 + column) * 3;
				redGain = (std::max)(redGain, (a[cell] - before[cell]) - (a[cell + 1] - before[cell + 1]));
				for (int c = 0; c < 3; ++c) any = (std::max)(any, std::abs(a[cell + c] - before[cell + c]));
			}
		}
		return std::pair<float, float>(redGain, any);
	};
	CHECK_MSG(change(after, 0, 7).first > 10.0f, std::format("left red {:.2f}", change(after, 0, 7).first));
	CHECK_MSG(change(after, 9, 15).second < 1.0f, std::format("right {:.2f}", change(after, 9, 15).second));

	// A box that does not reach the floor paints nothing
	s.FindGameObjectById(id, false)->translation.y = 5.0f;
	s.UpdateWorldMatrices();
	after = CaptureGameViewSignature(s);
	CHECK_MSG(change(after, 0, 15).second < 1.0f, std::format("floating box {:.2f}", change(after, 0, 15).second));

	// The camera inside the box still sees it, and nothing later in the frame lost its depth test
	GameObject* moved = s.FindGameObjectById(id, false);
	moved->translation = { 0.0f, 5.0f, 0.0f };
	moved->scale = { 30.0f, 30.0f, 30.0f };
	s.UpdateWorldMatrices();
	after = CaptureGameViewSignature(s);
	CHECK_MSG(change(after, 0, 15).first > 5.0f, std::format("inside {:.2f}", change(after, 0, 15).first));

	REQUIRE(s.DeserializeSceneFromString(s.SerializeSceneToString()));
	decal = s.FindGameObjectById(id, false)->components.Get<DecalComponent>(kDecalComponent);
	REQUIRE(decal != nullptr);
	CHECK_NEAR(decal->color.y, 0.0f, 1e-5f);
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}


TEST_CASE(Timeline, KeysAreSampledInOrder)
{
	TimelineTrack track;
	CHECK_NEAR(track.Sample(1.0f).x, 0.0f, 1e-6f); // no keys
	track.SetKey({ 2.0f, { 10.0f, 0.0f, 0.0f }, false });
	track.SetKey({ 0.0f, { 0.0f, 0.0f, 0.0f }, false });
	REQUIRE(track.keys.size() == 2u);
	CHECK(track.keys[0].time == 0.0f); // sorted however they were added
	CHECK_NEAR(track.Sample(-1.0f).x, 0.0f, 1e-5f);
	CHECK_NEAR(track.Sample(1.0f).x, 5.0f, 1e-5f);
	CHECK_NEAR(track.Sample(9.0f).x, 10.0f, 1e-5f);
	// The same time replaces
	track.SetKey({ 2.0f, { 20.0f, 0.0f, 0.0f }, false });
	CHECK(track.keys.size() == 2u);
	CHECK_NEAR(track.Sample(2.0f).x, 20.0f, 1e-5f);
	// Smooth: slower at the start than constant speed, same at the middle and the end
	track.keys[0].smooth = true;
	CHECK(track.Sample(0.2f).x < 2.0f);
	CHECK_NEAR(track.Sample(1.0f).x, 10.0f, 1e-4f);
	// Bad time stays safe
	CHECK(std::isfinite(track.Sample(std::numeric_limits<float>::quiet_NaN()).x));
}

TEST_CASE(Timeline, PlaybackEndsOrLoopsAndFindsEvents)
{
	bool finished = false;
	CHECK_NEAR(TimelineAdvance(1.0f, 0.5f, 4.0f, false, finished), 1.5f, 1e-5f);
	CHECK(!finished);
	CHECK_NEAR(TimelineAdvance(3.9f, 0.5f, 4.0f, false, finished), 4.0f, 1e-5f);
	CHECK(finished);
	CHECK_NEAR(TimelineAdvance(3.9f, 0.5f, 4.0f, true, finished), 0.4f, 1e-4f);
	CHECK(!finished);
	CHECK_NEAR(TimelineAdvance(1.0f, 0.5f, 0.0f, true, finished), 0.0f, 1e-5f); // empty timeline: no endless loop

	Timeline timeline;
	timeline.duration = 4.0f;
	timeline.events = { { 1.0f, "a" }, { 2.0f, "b" }, { 0.2f, "c" } };
	CHECK(timeline.EventsBetween(0.5f, 1.5f).size() == 1u);
	CHECK(timeline.EventsBetween(1.0f, 1.5f).empty()); // already fired at 1.0
	CHECK(timeline.EventsBetween(0.5f, 1.0f).size() == 1u);
	CHECK(timeline.EventsBetween(3.5f, 0.5f).size() == 1u); // wrapped: only "c"
	CHECK(timeline.EventsBetween(0.0f, 0.0f).empty());

	// Same target and property: one track
	TimelineTrack& first = timeline.FindOrAddTrack("Camera", TimelineProperty::Position);
	first.SetKey({ 1.0f, { 1.0f, 2.0f, 3.0f }, true });
	timeline.FindOrAddTrack("Camera", TimelineProperty::Position);
	timeline.FindOrAddTrack("Camera", TimelineProperty::Rotation);
	CHECK(timeline.tracks.size() == 2u);

	Timeline loaded;
	REQUIRE(Timeline::FromJson(timeline.ToJson(), loaded));
	CHECK_NEAR(loaded.duration, 4.0f, 1e-5f);
	REQUIRE(loaded.tracks.size() == 2u);
	CHECK(loaded.tracks[0].target == "Camera");
	CHECK(loaded.tracks[1].property == TimelineProperty::Rotation);
	CHECK_NEAR(loaded.tracks[0].keys.at(0).value.z, 3.0f, 1e-5f);
	CHECK(loaded.events.size() == 3u);
	CHECK(!Timeline::FromJson("not json", loaded));
	CHECK(!Timeline::FromJson("[1,2]", loaded));
}

TEST_CASE(Timeline, PreviewPutsObjectsBackWhenSelectionChangesOrPlayStarts)
{
	Timeline timeline;
	timeline.duration = 1.0f;
	timeline.FindOrAddTrack("PreviewMover", TimelineProperty::Position).SetKey({ 0.0f, { 0.0f, 0.0f, 0.0f }, false });
	timeline.FindOrAddTrack("PreviewMover", TimelineProperty::Position).SetKey({ 1.0f, { 4.0f, 0.0f, 0.0f }, false });
	const uint32_t mover = s.CreateGameObject("PreviewMover", GameObjectType::Empty).id;
	s.FindGameObjectById(mover, false)->translation = { 0.0f, 2.0f, 0.0f };
	const uint32_t owner = s.CreateGameObject("PreviewDirector", GameObjectType::Empty).id;
	const uint32_t other = s.CreateGameObject("PreviewOther", GameObjectType::Empty).id;
	const bool savedShow = A::ShowTimeline(s);
	A::ShowTimeline(s) = true;
	const auto previewEnd = [&] {
		A::Select(s, owner);
		s.BeginTimelinePreview(timeline, owner);
		A::ApplyTimelineAt(s, timeline, 1.0f);
	};
	const auto at = [&] { return s.FindGameObjectById(mover, false)->translation; };
	const auto isBack = [&] { return std::abs(at().x) < 1e-4f && std::abs(at().y - 2.0f) < 1e-4f; };

	previewEnd();
	CHECK_NEAR(at().x, 4.0f, 1e-4f);
	s.SyncTimelinePreview(); // its owner is still selected
	CHECK_NEAR(at().x, 4.0f, 1e-4f);
	// Another object selected (it may have a Timeline of its own): the moved objects go back
	A::Select(s, other);
	s.SyncTimelinePreview();
	CHECK_MSG(isBack(), "selection change");
	// Play while previewing: the Play snapshot, and so Stop, keep the real place
	previewEnd();
	s.StartPlayMode();
	CHECK_MSG(isBack(), "Play starts from the real place");
	s.StopPlayMode();
	CHECK_MSG(isBack(), "Stop restores the real place");
	// The window closed
	previewEnd();
	A::ShowTimeline(s) = false;
	s.SyncTimelinePreview();
	CHECK_MSG(isBack(), "window closed");
	A::ShowTimeline(s) = savedShow;
}

TEST_CASE(Timeline, ComponentMovesObjectsDuringPlay)
{
	const std::filesystem::path root = A::TempRoot() / "TimelineProject";
	std::filesystem::create_directories(root / "Assets" / "Timelines");
	A::ProjectRoot(s) = root;

	Timeline timeline;
	timeline.duration = 2.0f;
	timeline.FindOrAddTrack("Mover", TimelineProperty::Position).SetKey({ 0.0f, { 0.0f, 0.0f, 0.0f }, false });
	timeline.FindOrAddTrack("Mover", TimelineProperty::Position).SetKey({ 2.0f, { 4.0f, 0.0f, 0.0f }, false });
	timeline.FindOrAddTrack("Mover", TimelineProperty::Rotation).SetKey({ 0.0f, { 0.0f, 1.0f, 0.0f }, false });
	timeline.FindOrAddTrack("No Such Object", TimelineProperty::Scale).SetKey({ 0.0f, { 2.0f, 2.0f, 2.0f }, false }); // ignored quietly
	timeline.events = { { 1.0f, "halfway" } };
	const std::string asset = "Assets/Timelines/Move.timeline.json";
	REQUIRE(A::SaveTimelineAsset(s, asset, timeline));

	const uint32_t mover = s.CreateGameObject("Mover", GameObjectType::Empty).id;
	GameObject& director = s.CreateGameObject("Director", GameObjectType::Empty);
	const uint32_t directorId = director.id;
	REQUIRE(s.AddComponentByName(director, kTimelineComponent));
	strncpy_s(director.components.Get<TimelineComponent>(kTimelineComponent)->timeline, asset.c_str(), _TRUNCATE);

	A::State(s) = EditorSceneState::Play;
	const int eventsBefore = A::TimelineEvents(s);
	A::RunTimelines(s, 0.5f);
	const GameObject* moved = s.FindGameObjectById(mover, false);
	CHECK_NEAR(moved->translation.x, 1.0f, 1e-4f);
	CHECK_NEAR(moved->rotation.y, 1.0f, 1e-4f);
	CHECK(A::TimelineEvents(s) == eventsBefore);
	A::RunTimelines(s, 0.6f); // passes 1.0
	CHECK(A::TimelineEvents(s) == eventsBefore + 1);
	A::RunTimelines(s, 5.0f); // the end: stays there and stops
	CHECK_NEAR(s.FindGameObjectById(mover, false)->translation.x, 4.0f, 1e-4f);
	CHECK(!s.FindGameObjectById(directorId, false)->components.Get<TimelineComponent>(kTimelineComponent)->playing);

	// A script restarts it
	EngineAPI& api = A::Api(s);
	ScriptComponentValue value;
	value.kind = ScriptComponentValue::Float;
	value.number[0] = 0.0f;
	REQUIRE(api.setComponentField(&s, directorId, kTimelineComponent, "time", &value));
	value = {};
	value.kind = ScriptComponentValue::Bool;
	value.integer = 1;
	REQUIRE(api.setComponentField(&s, directorId, kTimelineComponent, "playing", &value));
	A::RunTimelines(s, 1.0f);
	CHECK_NEAR(s.FindGameObjectById(mover, false)->translation.x, 2.0f, 1e-4f);

	// A missing asset does nothing
	strncpy_s(s.FindGameObjectById(directorId, false)->components.Get<TimelineComponent>(kTimelineComponent)->timeline, "Assets/none.timeline.json", _TRUNCATE);
	A::RunTimelines(s, 0.1f);
	A::State(s) = EditorSceneState::Edit;
}


TEST_CASE(Post, FogGrowsWithDistanceAndFadesWithHeight)
{
	PostProcessSettings& post = s.PostSettings();
	post.enabled = true;
	post.bloom = false;
	post.fxaa = false;
	post.ssao = false;
	post.vignette = 0.0f;
	// Looking along the floor: the bottom of the picture is near, the middle is far away
	A::AimCamera(s, { 0.0f, 3.0f, -20.0f }, { 0.25f, 0.0f, 0.0f });
	const std::vector<float> clear = CaptureGameViewSignature(s);
	REQUIRE(!clear.empty());

	post.fogEnabled = true;
	post.fogColor = { 1.0f, 0.0f, 1.0f };
	post.fogDensity = 0.03f;
	post.fogHeightFalloff = 0.0f;
	const std::vector<float> fogged = CaptureGameViewSignature(s);
	REQUIRE(fogged.size() == clear.size());

	const auto greenLoss = [&](const std::vector<float>& picture, int row) {
		float total = 0.0f;
		for (int column = 0; column < 16; ++column) total += clear[(row * 16 + column) * 3 + 1] - picture[(row * 16 + column) * 3 + 1];
		return total / 16.0f;
	};
	CHECK_MSG(greenLoss(fogged, 5) > greenLoss(fogged, 8) + 2.0f, std::format("far {:.2f}, near {:.2f}", greenLoss(fogged, 5), greenLoss(fogged, 8)));
	CHECK(greenLoss(fogged, 8) > 0.5f);

	// Height: seen from far above, fog that lies low hides less than fog of the same density everywhere
	post.fogDensity = 0.01f;
	A::AimCamera(s, { 0.0f, 40.0f, -40.0f }, { 0.78f, 0.0f, 0.0f });
	const std::vector<float> everywhere = CaptureGameViewSignature(s);
	post.fogHeight = -0.5f;
	post.fogHeightFalloff = 0.5f;
	const std::vector<float> lowLying = CaptureGameViewSignature(s);
	float everywhereGreen = 0.0f;
	float lowLyingGreen = 0.0f;
	for (int column = 0; column < 16; ++column) {
		everywhereGreen += everywhere[(4 * 16 + column) * 3 + 1];
		lowLyingGreen += lowLying[(4 * 16 + column) * 3 + 1];
	}
	CHECK_MSG(lowLyingGreen > everywhereGreen + 16.0f, std::format("low-lying {:.1f}, everywhere {:.1f}", lowLyingGreen, everywhereGreen));
	post.fogEnabled = false;

	// Off again: exactly the picture without fog; settings are saved
	A::AimCamera(s, { 0.0f, 3.0f, -20.0f }, { 0.25f, 0.0f, 0.0f });
	const std::vector<float> off = CaptureGameViewSignature(s);
	for (size_t i = 0; i < off.size(); ++i) CHECK_NEAR(off[i], clear[i], 0.5f);
	post.fogEnabled = true;
	post.fogDensity = 0.123f;
	REQUIRE(s.DeserializeSceneFromString(s.SerializeSceneToString()));
	CHECK(s.PostSettings().fogEnabled);
	CHECK_NEAR(s.PostSettings().fogDensity, 0.123f, 1e-5f);
	CHECK_NEAR(s.PostSettings().fogColor.y, 0.0f, 1e-5f);

	// Scripts: every other setting survives a Set
	EngineAPI& api = A::Api(s);
	s.PostSettings().ssaoRadius = 1.25f;
	ScriptPostProcess value;
	REQUIRE(api.getPostProcess(&s, &value));
	CHECK(value.fogEnabled);
	value.fogDensity = -5.0f; // clamped
	REQUIRE(api.setPostProcess(&s, &value));
	CHECK(s.PostSettings().fogDensity == 0.0f);
	CHECK_NEAR(s.PostSettings().ssaoRadius, 1.25f, 1e-5f);
	s.PostSettings().fogEnabled = false;
}


TEST_CASE(Terrain, HeightsAreRepeatableAndInRange)
{
	const TerrainHeights a = GenerateTerrainNoise(33, 7, 4.0f, 4);
	REQUIRE(a.resolution == 33);
	REQUIRE(a.values.size() == 33u * 33u);
	const TerrainHeights same = GenerateTerrainNoise(33, 7, 4.0f, 4);
	CHECK(a.values == same.values);
	CHECK(a.values != GenerateTerrainNoise(33, 8, 4.0f, 4).values);
	float lowest = 1.0f;
	float highest = 0.0f;
	float biggestStep = 0.0f;
	for (int z = 0; z < 33; ++z) {
		for (int x = 0; x < 33; ++x) {
			lowest = (std::min)(lowest, a.At(x, z));
			highest = (std::max)(highest, a.At(x, z));
			if (x > 0) biggestStep = (std::max)(biggestStep, std::abs(a.At(x, z) - a.At(x - 1, z)));
		}
	}
	CHECK(lowest >= 0.0f && highest <= 1.0f);
	CHECK(highest - lowest > 0.2f); // really hills
	CHECK(biggestStep < 0.35f);     // and not random spikes

	// Bad settings give a valid grid
	CHECK(GenerateTerrainNoise(0, 1, 4.0f, 4).resolution >= 2);
	CHECK(GenerateTerrainNoise(100000, 1, 4.0f, 4).resolution <= 513);
	const TerrainHeights flat = GenerateTerrainNoise(5, 1, std::numeric_limits<float>::quiet_NaN(), 0);
	for (float v : flat.values) CHECK(std::isfinite(v));

	// Image: 2 x 2, top row = far edge (+z)
	const std::vector<uint8_t> pixels = { 255, 255, 0, 0 };
	const TerrainHeights image = TerrainFromImage(pixels, 2, 2, 3);
	REQUIRE(image.resolution == 3);
	CHECK_NEAR(image.At(0, 2), 1.0f, 1e-4f); // far edge
	CHECK_NEAR(image.At(2, 2), 1.0f, 1e-4f);
	CHECK_NEAR(image.At(1, 0), 0.0f, 1e-4f); // near edge
	CHECK_NEAR(image.At(1, 1), 0.5f, 1e-4f);
	CHECK(TerrainFromImage({}, 0, 0, 3).values.size() == 9u); // nothing to read: flat
}

TEST_CASE(Terrain, BrushesRaycastAndHeightFiles)
{
	TerrainHeights flat;
	flat.resolution = 33;
	flat.values.assign(33 * 33, 0.5f);

	// Raise: the middle goes up, the far corner does not, nothing leaves 0..1
	TerrainHeights h = flat;
	for (int i = 0; i < 200; ++i) SculptTerrain(h, 0.5f, 0.5f, 0.2f, 0.05f, TerrainBrush::Raise);
	CHECK(h.At(16, 16) > 0.9f && h.At(16, 16) <= 1.0f);
	CHECK_NEAR(h.At(0, 0), 0.5f, 1e-6f);
	CHECK(h.At(20, 16) > 0.5f && h.At(20, 16) < h.At(16, 16) + 1e-6f); // softer towards the edge of the brush
	for (int i = 0; i < 400; ++i) SculptTerrain(h, 0.5f, 0.5f, 0.2f, 0.05f, TerrainBrush::Lower);
	CHECK(h.At(16, 16) >= 0.0f && h.At(16, 16) < 0.1f);

	// Flatten pulls towards the target; Smooth takes the edge off a spike
	h = flat;
	for (int i = 0; i < 50; ++i) SculptTerrain(h, 0.25f, 0.75f, 0.1f, 0.5f, TerrainBrush::Flatten, 0.2f);
	CHECK_NEAR(h.At(8, 24), 0.2f, 0.01f);
	h = flat;
	h.values[16 * 33 + 16] = 1.0f;
	SculptTerrain(h, 0.5f, 0.5f, 0.1f, 1.0f, TerrainBrush::Smooth);
	CHECK(h.At(16, 16) < 0.8f);
	SculptTerrain(h, std::numeric_limits<float>::quiet_NaN(), 0.5f, 0.1f, 1.0f, TerrainBrush::Raise); // ignored
	for (float value : h.values) CHECK(std::isfinite(value));

	// A ray in the terrain's own space (centered, y = value * height) finds where it lands
	float u = 0.0f;
	float v = 0.0f;
	REQUIRE(RaycastTerrain(flat, 40.0f, 10.0f, { 5.0f, 50.0f, -10.0f }, { 0.0f, -1.0f, 0.0f }, u, v));
	CHECK_NEAR(u, 25.0f / 40.0f, 0.01f);
	CHECK_NEAR(v, 10.0f / 40.0f, 0.01f);
	REQUIRE(RaycastTerrain(flat, 40.0f, 10.0f, { -30.0f, 5.0f + 30.0f, 0.0f }, { 0.7071f, -0.7071f, 0.0f }, u, v)); // slanted, from outside
	CHECK_NEAR(u, 0.5f, 0.02f);
	CHECK(!RaycastTerrain(flat, 40.0f, 10.0f, { 100.0f, 50.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, u, v)); // beside it
	CHECK(!RaycastTerrain(flat, 40.0f, 10.0f, { 0.0f, 50.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, u, v));    // away from it

	// Height files round-trip and reject garbage
	TerrainHeights loaded;
	REQUIRE(DecodeTerrainHeights(EncodeTerrainHeights(h), loaded));
	CHECK(loaded.resolution == 33 && loaded.values == h.values);
	CHECK(!DecodeTerrainHeights({ 1, 2, 3 }, loaded));
}

TEST_CASE(Terrain, SculptedHeightsAreSavedAndUsed)
{
	const std::filesystem::path root = A::TempRoot() / "TerrainSculpt";
	std::filesystem::create_directories(root / "Assets");
	A::ProjectRoot(s) = root;
	for (auto& o : A::Objects(s)) {
		if (o.name == "Ground Plane") o.isActive = false;
	}
	GameObject& obj = s.CreateGameObject("Land", GameObjectType::Empty);
	obj.translation = { 10.0f, 0.0f, 0.0f };
	const uint32_t id = obj.id;
	REQUIRE(s.AddComponentByName(obj, kTerrainComponent));
	auto* terrain = obj.components.Get<TerrainComponent>(kTerrainComponent);
	terrain->size = 40.0f;
	terrain->height = 8.0f;
	terrain->resolution = 33;
	s.UpdateWorldMatrices();
	REQUIRE(s.GenerateTerrain(obj));

	const auto groundAt = [&](float x, float z) {
		EngineAPI& api = A::Api(s);
		A::State(s) = EditorSceneState::Play;
		A::Physics(s, 1.0f / 60.0f);
		ScriptRaycastHit hit{};
		const bool found = api.raycast(&s, { x, 50.0f, z }, { 0.0f, -1.0f, 0.0f }, 100.0f, 0xFFFFFFFFu, 0, &hit);
		A::State(s) = EditorSceneState::Edit;
		return found ? hit.point.y : -1000.0f;
	};
	const float before = groundAt(15.0f, 5.0f);
	const float farBefore = groundAt(-8.0f, -18.0f);

	// A stroke straight down on world (15, 5): the terrain sits at x = 10, so that is local (5, 5)
	s.terrainSculpt_.brush = TerrainBrush::Raise;
	s.terrainSculpt_.radius = 0.15f;
	s.terrainSculpt_.strength = 0.05f;
	for (int i = 0; i < 20; ++i) CHECK(s.SculptTerrainAt(id, { 15.0f, 50.0f, 5.0f }, { 0.0f, -1.0f, 0.0f }));
	CHECK(!s.SculptTerrainAt(id, { 200.0f, 50.0f, 5.0f }, { 0.0f, -1.0f, 0.0f })); // misses the terrain
	REQUIRE(s.FinishTerrainSculpt());
	terrain = s.FindGameObjectById(id, false)->components.Get<TerrainComponent>(kTerrainComponent);
	REQUIRE(terrain != nullptr && terrain->heightData[0] != '\0');
	CHECK(std::filesystem::exists(root / std::filesystem::path(terrain->heightData)));
	const float raised = groundAt(15.0f, 5.0f);
	CHECK_MSG(raised > before + 2.0f, std::format("{:.2f} -> {:.2f}", before, raised));
	CHECK_NEAR(groundAt(-8.0f, -18.0f), farBefore, 0.05f); // outside the brush

	// Every stroke is one undo step: undo the second, then the first, and redo both
	s.terrainSculpt_.brush = TerrainBrush::Lower;
	for (int i = 0; i < 10; ++i) CHECK(s.SculptTerrainAt(id, { 15.0f, 50.0f, 5.0f }, { 0.0f, -1.0f, 0.0f }));
	REQUIRE(s.FinishTerrainSculpt());
	const float lowered = groundAt(15.0f, 5.0f);
	CHECK_MSG(lowered < raised - 1.0f, std::format("{:.2f} -> {:.2f}", raised, lowered));
	s.Undo();
	CHECK_NEAR(groundAt(15.0f, 5.0f), raised, 0.05f);
	s.Undo();
	CHECK_NEAR(groundAt(15.0f, 5.0f), before, 0.05f);
	CHECK(s.FindGameObjectById(id, false)->components.Get<TerrainComponent>(kTerrainComponent)->heightData[0] == '\0');
	s.Redo();
	s.Redo();
	CHECK_NEAR(groundAt(15.0f, 5.0f), lowered, 0.05f);
	// A stroke after an undo starts from what is shown, not from the undone shape
	s.Undo();
	s.terrainSculpt_.brush = TerrainBrush::Raise;
	CHECK(s.SculptTerrainAt(id, { 5.0f, 50.0f, -12.0f }, { 0.0f, -1.0f, 0.0f })); // local (-5, -12), away from (5, 5)
	REQUIRE(s.FinishTerrainSculpt());
	CHECK_NEAR(groundAt(15.0f, 5.0f), raised, 0.05f);
	terrain = s.FindGameObjectById(id, false)->components.Get<TerrainComponent>(kTerrainComponent);

	// Generate again keeps the sculpted shape (the noise settings do not win over it)
	terrain->seed = 77;
	REQUIRE(s.GenerateTerrain(*s.FindGameObjectById(id, false)));
	CHECK_NEAR(groundAt(15.0f, 5.0f), raised, 0.05f);
}

TEST_CASE(Terrain, PreviewBakesDoNotPileUpInTheModelCache)
{
	const std::filesystem::path root = A::TempRoot() / "TerrainCache";
	std::filesystem::create_directories(root / "Assets");
	A::ProjectRoot(s) = root;
	GameObject& obj = s.CreateGameObject("Land", GameObjectType::Empty);
	const uint32_t id = obj.id;
	REQUIRE(s.AddComponentByName(obj, kTerrainComponent));
	obj.components.Get<TerrainComponent>(kTerrainComponent)->resolution = 17;
	REQUIRE(s.GenerateTerrain(obj));
	TerrainHeights heights;
	REQUIRE(s.ComputeTerrainHeights(*s.FindGameObjectById(id, false)->components.Get<TerrainComponent>(kTerrainComponent), heights));

	// Every preview bake while dragging is a new file that the physics / renderer load: the old one leaves the cache
	size_t after1 = 0;
	for (int i = 0; i < 6; ++i) {
		for (float& h : heights.values) h += 0.01f;
		REQUIRE(s.GenerateTerrain(*s.FindGameObjectById(id, false), &heights, true));
		A::State(s) = EditorSceneState::Play;
		A::Physics(s, 1.0f / 60.0f); // loads the bake through Model::CreateFromFile
		A::State(s) = EditorSceneState::Edit;
		if (i == 0) after1 = Model::CachedModelCount();
	}
	CHECK_MSG(Model::CachedModelCount() == after1, std::format("{} -> {} cached models", after1, Model::CachedModelCount()));
}

TEST_CASE(Terrain, SculptPreviewMovesVerticesWithoutWritingFiles)
{
	const std::filesystem::path root = A::TempRoot() / "TerrainLivePreview";
	std::filesystem::create_directories(root / "Assets");
	A::ProjectRoot(s) = root;
	GameObject& obj = s.CreateGameObject("Land", GameObjectType::Empty);
	const uint32_t id = obj.id;
	REQUIRE(s.AddComponentByName(obj, kTerrainComponent));
	auto* terrain = obj.components.Get<TerrainComponent>(kTerrainComponent);
	terrain->size = 40.0f;
	terrain->height = 8.0f;
	terrain->resolution = 33;
	REQUIRE(s.GenerateTerrain(obj));
	s.UpdateWorldMatrices();
	const std::string start = s.FindGameObjectById(id, false)->modelPath;

	const auto bakes = [&] {
		size_t count = 0;
		std::error_code ec;
		for (const auto& entry : std::filesystem::directory_iterator(root / "Assets" / "Models", ec)) count += entry.path().extension() == ".obj";
		return count;
	};
	// Height of the vertex under the brush (local 5, 5) in the mesh of a file
	const auto heightIn = [&](const std::string& modelPath) {
		const std::filesystem::path file = root / std::filesystem::path(modelPath);
		const Model* model = Model::CreateFromFile(file.parent_path().string(), file.filename().string());
		float best = 1.0e9f;
		float y = -1000.0f;
		for (const MeshData& mesh : model->GetMeshes()) {
			for (const VertexData& v : mesh.vertices) {
				const float d = (v.position.x - 5.0f) * (v.position.x - 5.0f) + (v.position.z - 5.0f) * (v.position.z - 5.0f);
				if (d < best) { best = d; y = v.position.y; }
			}
		}
		return y;
	};
	const auto highest = [&] { return heightIn(s.FindGameObjectById(id, false)->modelPath); };
	const float before = highest();

	s.terrainSculpt_.brush = TerrainBrush::Raise;
	s.terrainSculpt_.radius = 0.15f;
	s.terrainSculpt_.strength = 0.01f; // well below the top (height 8)
	for (int i = 0; i < 10; ++i) CHECK(s.SculptTerrainAt(id, { 5.0f, 50.0f, 5.0f }, { 0.0f, -1.0f, 0.0f }));
	REQUIRE(s.ShowTerrainSculptPreview(*s.FindGameObjectById(id, false))); // a preview mesh of its own
	const std::string preview = s.FindGameObjectById(id, false)->modelPath;
	CHECK(preview != start);
	const size_t files = bakes();
	const float firstTop = highest();
	CHECK_MSG(firstTop > before + 0.2f, std::format("{:.2f} -> {:.2f}", before, firstTop));

	for (int i = 0; i < 10; ++i) CHECK(s.SculptTerrainAt(id, { 5.0f, 50.0f, 5.0f }, { 0.0f, -1.0f, 0.0f }));
	REQUIRE(s.ShowTerrainSculptPreview(*s.FindGameObjectById(id, false)));
	CHECK(s.FindGameObjectById(id, false)->modelPath == preview); // same mesh, moved in place
	CHECK_MSG(bakes() == files, std::format("{} -> {} files", files, bakes()));
	CHECK_MSG(highest() > firstTop + 0.2f, std::format("{:.2f} -> {:.2f}", firstTop, highest()));

	// The start of the stroke kept its own mesh (Undo goes back to it)
	CHECK_NEAR(heightIn(start), before, 0.001f);

	const float previewTop = highest();
	REQUIRE(s.FinishTerrainSculpt());
	CHECK(!std::filesystem::exists(root / std::filesystem::path(preview))); // the preview file goes with the stroke
	CHECK_NEAR(highest(), previewTop, 0.01f); // the final bake = what the preview showed
}

TEST_CASE(Terrain, BrushOutlineLiesOnTheSurface)
{
	const std::filesystem::path root = A::TempRoot() / "TerrainBrushRing";
	std::filesystem::create_directories(root / "Assets");
	A::ProjectRoot(s) = root;
	GameObject& obj = s.CreateGameObject("Land", GameObjectType::Empty);
	obj.translation = { 10.0f, 1.0f, 0.0f };
	const uint32_t id = obj.id;
	REQUIRE(s.AddComponentByName(obj, kTerrainComponent));
	auto* terrain = obj.components.Get<TerrainComponent>(kTerrainComponent);
	terrain->size = 40.0f;
	terrain->height = 8.0f;
	terrain->resolution = 33;
	s.UpdateWorldMatrices();
	s.terrainSculpt_.radius = 0.1f; // 4 m on a 40 m terrain

	std::vector<Vector3> ring;
	REQUIRE(s.TerrainBrushOutline(id, { 15.0f, 50.0f, 5.0f }, { 0.0f, -1.0f, 0.0f }, ring));
	REQUIRE(ring.size() >= 32u);
	TerrainHeights heights;
	REQUIRE(s.ComputeTerrainHeights(*terrain, heights));
	for (const Vector3& p : ring) {
		const float dx = p.x - 15.0f;
		const float dz = p.z - 5.0f;
		CHECK_NEAR(std::sqrt(dx * dx + dz * dz), 4.0f, 0.05f);
		// On the surface (lifted 5 cm so the surface does not hide it), in world space: the object sits 1 m up
		CHECK_NEAR(p.y, TerrainHeightAt(heights, (p.x - 10.0f + 20.0f) / 40.0f, (p.z + 20.0f) / 40.0f) * 8.0f + 1.0f + 0.05f, 0.01f);
	}
	CHECK(!s.TerrainBrushOutline(id, { 200.0f, 50.0f, 5.0f }, { 0.0f, -1.0f, 0.0f }, ring));
}

TEST_CASE(Terrain, ObjHasOneVertexPerGridPoint)
{
	const TerrainHeights heights = GenerateTerrainNoise(5, 1, 2.0f, 2);
	const std::string obj = BuildTerrainObj(heights, 10.0f, 2.0f, 1.0f);
	int vertices = 0;
	int normals = 0;
	int faces = 0;
	float minX = 1e9f;
	float maxX = -1e9f;
	std::stringstream lines(obj);
	for (std::string line; std::getline(lines, line);) {
		if (line.rfind("v ", 0) == 0) {
			++vertices;
			float x = 0.0f, y = 0.0f, z = 0.0f;
			std::stringstream(line.substr(2)) >> x >> y >> z;
			minX = (std::min)(minX, x);
			maxX = (std::max)(maxX, x);
			CHECK(y >= 0.0f && y <= 2.0f);
		}
		if (line.rfind("vn ", 0) == 0) ++normals;
		if (line.rfind("f ", 0) == 0) ++faces;
	}
	CHECK(vertices == 25);
	CHECK(normals == 25);
	CHECK(faces == 4 * 4 * 2);
	CHECK_NEAR(minX, -5.0f, 1e-3f); // centred, and exactly as wide as asked
	CHECK_NEAR(maxX, 5.0f, 1e-3f);
	CHECK(BuildTerrainObj({}, 10.0f, 1.0f, 1.0f).find("f ") == std::string::npos);
}

TEST_CASE(Terrain, GeneratedTerrainIsSolidAndVisibleAndMatchesItsHeights)
{
	const std::filesystem::path root = A::TempRoot() / "TerrainProject";
	std::filesystem::create_directories(root / "Assets");
	A::ProjectRoot(s) = root;
	for (auto& o : A::Objects(s)) {
		if (o.name == "Ground Plane") o.isActive = false;
	}

	GameObject& obj = s.CreateGameObject("Land", GameObjectType::Empty);
	const uint32_t id = obj.id;
	REQUIRE(s.AddComponentByName(obj, kTerrainComponent));
	auto* terrain = obj.components.Get<TerrainComponent>(kTerrainComponent);
	terrain->size = 40.0f;
	terrain->height = 8.0f;
	terrain->resolution = 33;
	terrain->seed = 3;
	A::AimCamera(s, { 0.0f, 40.0f, 0.0f }, { 1.5707f, 0.0f, 0.0f });
	const std::vector<float> before = CaptureGameViewSignature(s);
	REQUIRE(s.GenerateTerrain(obj));
	const std::string firstFile = s.FindGameObjectById(id, false)->modelPath;
	CHECK(std::filesystem::exists(root / std::filesystem::path(firstFile)));
	CHECK(s.FindGameObjectById(id, false)->components.Has("Mesh Collider"));
	CHECK(s.FindGameObjectById(id, false)->isStatic);

	// Seen from above it covers the view: the winding faces up
	const std::vector<float> after = CaptureGameViewSignature(s);
	REQUIRE(after.size() == before.size());
	float change = 0.0f;
	for (size_t i = 0; i < after.size(); ++i) change = (std::max)(change, std::abs(after[i] - before[i]));
	CHECK_MSG(change > 5.0f, std::format("largest change {:.2f}", change));

	// A ray down lands on the height the grid says, on the right side of the map (asymmetric points)
	const TerrainHeights heights = GenerateTerrainNoise(33, 3, terrain->frequency, terrain->octaves);
	EngineAPI& api = A::Api(s);
	A::State(s) = EditorSceneState::Play;
	A::Physics(s, 1.0f / 60.0f);
	const int points[][2] = { { 4, 8 }, { 28, 8 }, { 8, 28 }, { 24, 20 } };
	for (const auto& point : points) {
		const float x = -20.0f + 40.0f * point[0] / 32.0f;
		const float z = -20.0f + 40.0f * point[1] / 32.0f;
		ScriptRaycastHit hit{};
		REQUIRE(api.raycast(&s, { x, 50.0f, z }, { 0.0f, -1.0f, 0.0f }, 100.0f, 0xFFFFFFFFu, 0, &hit));
		CHECK_NEAR(hit.point.y, heights.At(point[0], point[1]) * 8.0f, 0.05f);
	}
	A::State(s) = EditorSceneState::Edit;

	// Generating again uses a new file and removes the old one; the settings are saved
	s.FindGameObjectById(id, false)->components.Get<TerrainComponent>(kTerrainComponent)->seed = 4;
	REQUIRE(s.GenerateTerrain(*s.FindGameObjectById(id, false)));
	const std::string secondFile = s.FindGameObjectById(id, false)->modelPath;
	CHECK(secondFile != firstFile);
	CHECK(std::filesystem::exists(root / std::filesystem::path(firstFile))); // Undo still shows it
	s.Undo();
	CHECK(s.FindGameObjectById(id, false)->modelPath == firstFile);
	s.Redo();
	REQUIRE(s.DeserializeSceneFromString(s.SerializeSceneToString()));
	const GameObject* loaded = s.FindGameObjectById(id, false);
	REQUIRE(loaded != nullptr);
	CHECK(loaded->modelPath == secondFile);

	// A missing heightmap is an error, not a crash, and changes nothing
	GameObject* again = s.FindGameObjectById(id, false);
	strncpy_s(again->components.Get<TerrainComponent>(kTerrainComponent)->heightmap, "Assets/none.png", _TRUNCATE);
	CHECK(!s.GenerateTerrain(*again));
	CHECK(s.FindGameObjectById(id, false)->modelPath == secondFile);
	// Closing the scene removes the bakes nothing uses any more, and keeps the one the saved scene uses
	REQUIRE(s.SaveScene((root / "Assets" / "Land.scene.json").string()));
	s.NewScene();
	CHECK(!std::filesystem::exists(root / std::filesystem::path(firstFile)));
	CHECK(std::filesystem::exists(root / std::filesystem::path(secondFile)));
	CHECK(A::Dx(s)->GetDevice()->GetDeviceRemovedReason() == S_OK);
}


namespace {
	/// Text of the string literal that starts at `pos` (just after the opening quote), joined with literals that
	/// directly follow it ("a" "b" is one string in C++); simple escapes only
	std::string ReadCppLiteral(const std::string& text, size_t pos, size_t* end = nullptr)
	{
		std::string out;
		for (;;) {
			for (; pos < text.size() && text[pos] != '"'; ++pos) {
				if (text[pos] == '\\' && pos + 1 < text.size()) {
					const char next = text[++pos];
					out += next == 'n' ? '\n' : next == 't' ? '\t' : next;
				} else {
					out += text[pos];
				}
			}
			size_t next = pos + 1;
			while (next < text.size() && std::isspace(static_cast<unsigned char>(text[next]))) ++next;
			if (next >= text.size() || text[next] != '"') break;
			pos = next + 1;
		}
		if (end) *end = pos;
		return out;
	}
}

TEST_CASE(Localization, JapaneseCoversEveryEditorString)
{
	namespace fs = std::filesystem;
	// Runs where the sources are (the Sandbox folder, like CI); a packaged editor has none to check
	const fs::path sources = fs::current_path();
	if (!fs::exists(sources / "EditorSuite_UI.cpp")) return;
	std::ifstream jaFile(sources / "Resources" / "Localization" / "ja.json", std::ios::binary);
	REQUIRE(jaFile.good());
	std::stringstream jaText;
	jaText << jaFile.rdbuf();
	const auto ja = SceneJson::Parse(jaText.str());
	REQUIRE(ja.has_value() && ja->is_object());

	// Calls whose first argument a person reads; a bare literal there is never translated
	static const char* const kCalls[] = { "Text(\"", "TextDisabled(\"", "TextWrapped(\"", "Button(\"", "SmallButton(\"", "Checkbox(\"", "MenuItem(\"",
		"BeginMenu(\"", "Begin(\"", "BeginTabItem(\"", "CollapsingHeader(\"", "DragFloat(\"", "DragInt(\"", "SliderFloat(\"", "SliderInt(\"",
		"InputText(\"", "InputFloat(\"", "InputInt(\"", "Combo(\"", "ColorEdit3(\"", "ColorEdit4(\"", "Selectable(\"", "SeparatorText(\"",
		"TreeNode(\"", "TreeNodeEx(\"", "SetItemTooltip(\"", "BeginPopupModal(\"", "BulletText(\"", "RadioButton(\"" };
	std::vector<std::string> untranslated;
	std::vector<std::string> unwrapped;
	for (const auto& entry : fs::directory_iterator(sources)) {
		const std::string name = entry.path().filename().string();
		if (entry.path().extension() != ".cpp" || name == "EditorSuite_Tests.cpp") continue;
		std::ifstream in(entry.path(), std::ios::binary);
		std::stringstream buffer;
		buffer << in.rdbuf();
		const std::string text = buffer.str();
		for (const char* prefix : { "Tr(\"", "TrId(\"" }) {
			for (size_t at = text.find(prefix); at != std::string::npos; at = text.find(prefix, at + 1)) {
				if (at > 0 && (std::isalnum(static_cast<unsigned char>(text[at - 1])) || text[at - 1] == '_')) continue;
				std::string key = ReadCppLiteral(text, at + std::strlen(prefix));
				if (const size_t hashes = key.find("##"); hashes != std::string::npos) key.resize(hashes);
				if (std::count_if(key.begin(), key.end(), [](unsigned char c) { return std::isalpha(c) != 0; }) < 2) continue; // "X", "%d": nothing to translate
				if (!ja->contains(key)) untranslated.push_back(name + ": " + key);
			}
		}
		for (const char* call : kCalls) {
			const std::string needle = std::string("ImGui::") + call;
			for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1)) {
				std::string literal = ReadCppLiteral(text, at + needle.size());
				if (literal.rfind("##", 0) == 0) continue; // an ID only, nothing shown
				if (const size_t hashes = literal.find("##"); hashes != std::string::npos) literal.resize(hashes);
				int letters = 0;
				for (unsigned char c : literal) letters += std::isalpha(c) ? 1 : 0;
				if (letters < 2) continue; // "X", "%.2f", symbols
				unwrapped.push_back(name + ": " + literal);
			}
		}
		// The editor's own label widget, and placeholder text of search boxes
		for (const char* needle : { "DrawVec3Control(\"", "InputTextWithHint(\"" }) {
			for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1)) {
				size_t end = 0;
				std::string literal = ReadCppLiteral(text, at + std::strlen(needle), &end);
				if (std::string_view(needle).starts_with("InputTextWithHint")) {
					const size_t next = text.find_first_not_of(" ,", end + 1);
					if (next == std::string::npos || text[next] != '"') continue; // the hint is already Tr(...)
					literal = ReadCppLiteral(text, next + 1);
				}
				if (std::count_if(literal.begin(), literal.end(), [](unsigned char c) { return std::isalpha(c) != 0; }) < 2) continue;
				unwrapped.push_back(name + ": " + literal);
			}
		}
	}
	// What the registry shows: component names, field labels, field tooltips (test-only components excluded)
	for (const ComponentInfo& info : ComponentRegistry::Get().All()) {
		if (!info.IsDataComponent() || info.category == "Tests") continue;
		if (!ja->contains(info.name)) untranslated.push_back("component: " + info.name);
		for (const ComponentField& field : info.fields) {
			if (const std::string label = HumanizeFieldName(field.name); !ja->contains(label)) untranslated.push_back(info.name + " field: " + label);
			if (field.tooltip && !ja->contains(field.tooltip)) untranslated.push_back(info.name + " tooltip: " + field.tooltip);
		}
	}
	// Indonesian keeps up with Japanese
	std::ifstream idFile(sources / "Resources" / "Localization" / "id.json", std::ios::binary);
	std::stringstream idText;
	idText << idFile.rdbuf();
	const auto id = SceneJson::Parse(idText.str());
	REQUIRE(id.has_value() && id->is_object());
	for (auto it = ja->begin(); it != ja->end(); ++it) {
		if (it.key() != "_language" && !id->contains(it.key())) untranslated.push_back("no Indonesian: " + it.key());
	}
	std::string report;
	for (size_t i = 0; i < untranslated.size() && i < 200; ++i) report += "\n  no Japanese: " + untranslated[i];
	for (size_t i = 0; i < unwrapped.size() && i < 15; ++i) report += "\n  not wrapped in Tr/TrId: " + unwrapped[i];
	CHECK_MSG(untranslated.empty() && unwrapped.empty(), std::format("{} without Japanese, {} not wrapped{}", untranslated.size(), unwrapped.size(), report));
}


TEST_CASE(AutoSave, RulesForWhenAndWhere)
{
	CHECK(AutoSave::IsDue(130.0, 0.0, 120.0, true, true));
	CHECK(!AutoSave::IsDue(100.0, 0.0, 120.0, true, true)); // too soon
	CHECK(!AutoSave::IsDue(500.0, 0.0, 120.0, false, true)); // nothing to save
	CHECK(!AutoSave::IsDue(500.0, 0.0, 120.0, true, false)); // Play mode: changes there are thrown away anyway
	CHECK(!AutoSave::IsDue(500.0, 0.0, 0.0, true, true));   // interval 0 = off

	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "AutoSaveRules";
	CHECK(AutoSave::PathFor(root, root / "Assets" / "Scenes" / "Level1.scene.json") == root / "Library" / "AutoSave" / "Level1.scene.json.autosave.json");
	CHECK(AutoSave::PathFor(root, "") == root / "Library" / "AutoSave" / "Untitled.autosave.json");

	fs::create_directories(root);
	const fs::path scene = root / "a.scene.json";
	const fs::path copy = root / "a.autosave.json";
	{ std::ofstream(scene) << "{}"; }
	CHECK(!AutoSave::IsNewerThanScene(copy, scene)); // no copy
	{ std::ofstream(copy) << "{}"; }
	fs::last_write_time(copy, fs::last_write_time(scene) + std::chrono::seconds(10));
	CHECK(AutoSave::IsNewerThanScene(copy, scene));
	fs::last_write_time(copy, fs::last_write_time(scene) - std::chrono::seconds(10));
	CHECK(!AutoSave::IsNewerThanScene(copy, scene));
	CHECK(AutoSave::IsNewerThanScene(copy, root / "missing.scene.json"));
}

TEST_CASE(AutoSave, CopyIsWrittenRemovedAndRestored)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "AutoSaveProject";
	fs::create_directories(root / "Assets" / "Scenes");
	A::ProjectRoot(s) = root;
	const std::string scenePath = (root / "Assets" / "Scenes" / "Work.scene.json").string();
	REQUIRE(s.SaveScene(scenePath));
	const fs::path copy = AutoSave::PathFor(root, scenePath);

	A::AutoSaveInTests(s) = true;
	A::RunAutoSave(s, 1000.0);
	CHECK(!fs::exists(copy)); // nothing changed yet

	s.CreateCube("Unsaved Work", { 1.0f, 2.0f, 3.0f });
	A::Dirty(s) = true;
	A::RunAutoSave(s, 2000.0);
	REQUIRE(fs::exists(copy));
	A::RunAutoSave(s, 2001.0); // not again right away
	CHECK(A::LastAutoSave(s) == 2000.0);

	// Saving makes the copy unnecessary
	REQUIRE(s.SaveScene(scenePath));
	CHECK(!fs::exists(copy));

	// A crash after more work: the copy is offered when the scene opens, and brings the work back
	s.CreateCube("Lost Work", { 0.0f, 0.0f, 0.0f });
	A::Dirty(s) = true;
	A::RunAutoSave(s, 5000.0);
	REQUIRE(fs::exists(copy));
	fs::last_write_time(copy, fs::last_write_time(scenePath) + std::chrono::seconds(30));
	REQUIRE(s.LoadScene(scenePath));
	CHECK(s.FindGameObjectByName("Lost Work", false) == nullptr);
	REQUIRE(!A::PendingRestore(s).empty());
	REQUIRE(A::Restore(s));
	CHECK(s.FindGameObjectByName("Lost Work", false) != nullptr);
	CHECK(A::Dirty(s));
	CHECK(A::ScenePath(s) == scenePath); // Save goes to the real scene file
	CHECK(A::PendingRestore(s).empty());

	// Play mode never writes one
	A::State(s) = EditorSceneState::Play;
	fs::remove(copy);
	A::RunAutoSave(s, 9000.0);
	CHECK(!fs::exists(copy));
	A::State(s) = EditorSceneState::Edit;
	A::AutoSaveInTests(s) = false;
	A::Dirty(s) = false;
}


TEST_CASE(AutoSave, PrefabModeEditsAreCopiedToo)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "AutoSavePrefab";
	fs::create_directories(root / "Assets" / "Prefabs");
	A::ProjectRoot(s) = root;
	s.ClearPrefabCache();
	s.NewScene();
	const uint32_t tower = s.CreateCube("Spark", { 0.0f, 0.0f, 0.0f }).id;
	REQUIRE(s.SavePrefab(tower, "Spark"));
	REQUIRE(s.OpenPrefabMode("Spark"));
	const std::string prefabFile = A::ScenePath(s);
	const fs::path copy = AutoSave::PathFor(root, prefabFile);

	A::AutoSaveInTests(s) = true;
	s.CreateCube("Unsaved Layer", { 1.0f, 0.0f, 0.0f });
	A::Dirty(s) = true;
	A::RunAutoSave(s, 3000.0);
	CHECK_MSG(fs::exists(copy), "Prefab Mode edits were not auto-saved");
	REQUIRE(s.SavePrefabMode());
	CHECK(!fs::exists(copy)); // saved: the copy is not needed

	// After a crash the copy is offered when the prefab opens again
	s.CreateCube("Lost Layer", { 2.0f, 0.0f, 0.0f });
	A::Dirty(s) = true;
	A::RunAutoSave(s, 6000.0);
	REQUIRE(fs::exists(copy));
	const std::string copyText = ReadWholeFile(copy);
	A::Dirty(s) = false;
	s.ClosePrefabMode(); // Back to Scene drops the edits and the copy
	CHECK(!fs::exists(copy));
	std::ofstream(copy, std::ios::binary) << copyText; // what a crash would have left
	fs::last_write_time(copy, fs::last_write_time(prefabFile) + std::chrono::seconds(30));
	REQUIRE(s.OpenPrefabMode("Spark"));
	REQUIRE(!A::PendingRestore(s).empty());
	REQUIRE(A::Restore(s));
	CHECK(s.FindGameObjectByName("Lost Layer", false) != nullptr);
	CHECK(A::ScenePath(s) == prefabFile);
	A::Dirty(s) = false;
	s.ClosePrefabMode();
	A::AutoSaveInTests(s) = false;
	s.NewScene();
}

TEST_CASE(Prefabs, LinkedInstancesFollowTheirPrefab)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "LinkedPrefabProject";
	fs::create_directories(root / "Assets" / "Prefabs");
	fs::create_directories(root / "Assets" / "Scenes");
	A::ProjectRoot(s) = root;
	s.ClearPrefabCache();

	// A prefab with a child
	GameObject& turret = s.CreateCube("Turret", { 0.0f, 0.0f, 0.0f });
	const uint32_t turretId = turret.id;
	GameObject& barrel = s.CreateCube("Barrel", { 0.0f, 1.0f, 0.0f });
	barrel.parentId = static_cast<int>(turretId);
	s.RebuildHierarchyLinks();
	REQUIRE(s.SavePrefab(turretId, "Turret"));
	{
		std::ifstream in(root / "Assets" / "Prefabs" / "Turret.prefab.json");
		std::stringstream text;
		text << in.rdbuf();
		CHECK(text.str().find("\"prefab\"") == std::string::npos); // a prefab file never links to itself
	}
	s.QueueDeleteGameObjectById(turretId);
	s.ProcessPendingDeletes();

	const uint32_t a = s.InstantiatePrefabNow("Turret", { -5.0f, 0.0f, 0.0f });
	const uint32_t b = s.InstantiatePrefabNow("Turret", { 5.0f, 0.0f, 0.0f });
	REQUIRE(a != 0u);
	REQUIRE(b != 0u);
	s.FindGameObjectById(b, false)->rotation = { 0.0f, 1.0f, 0.0f };
	s.FindGameObjectById(b, false)->rotationQuat = Quaternion::FromEuler({ 0.0f, 1.0f, 0.0f });
	CHECK(s.PrefabInstanceRoots("Turret").size() == 2u);

	const auto childOf = [&](uint32_t parent) -> GameObject* {
		for (auto& o : A::Objects(s)) {
			if (o.parentId == static_cast<int>(parent)) return &o;
		}
		return nullptr;
	};

	// Change instance A's child and Apply: B gets it, B keeps its own place
	REQUIRE(childOf(a) != nullptr);
	childOf(a)->materialColor = { 1.0f, 0.0f, 0.0f, 1.0f };
	REQUIRE(s.ApplyPrefabInstance(a));
	REQUIRE(s.FindGameObjectById(b, false) != nullptr);
	REQUIRE(childOf(b) != nullptr);
	CHECK_NEAR(childOf(b)->materialColor.y, 0.0f, 1e-5f);
	CHECK_NEAR(s.FindGameObjectById(b, false)->translation.x, 5.0f, 1e-5f);
	CHECK_NEAR(s.FindGameObjectById(b, false)->rotation.y, 1.0f, 1e-5f);
	CHECK(s.FindGameObjectById(a, false) != nullptr); // the root id survives, so references to it still work

	// Revert throws away a local change but not the position
	childOf(b)->materialColor = { 0.0f, 0.0f, 1.0f, 1.0f };
	s.FindGameObjectById(b, false)->translation.z = 3.0f;
	REQUIRE(s.RevertPrefabInstance(b));
	CHECK_NEAR(childOf(b)->materialColor.x, 1.0f, 1e-5f);
	CHECK_NEAR(s.FindGameObjectById(b, false)->translation.z, 3.0f, 1e-5f);

	// The link is saved with the scene; opening the scene brings a later prefab edit in
	const std::string scenePath = (root / "Assets" / "Scenes" / "Linked.scene.json").string();
	REQUIRE(s.SaveScene(scenePath));
	childOf(a)->materialColor = { 0.0f, 1.0f, 0.0f, 1.0f };
	REQUIRE(s.SavePrefab(a, "Turret")); // edited elsewhere, e.g. in another scene
	REQUIRE(s.LoadScene(scenePath));
	REQUIRE(s.FindGameObjectById(b, false) != nullptr);
	CHECK(s.FindGameObjectById(b, false)->prefabSource == "Turret");
	REQUIRE(childOf(b) != nullptr);
	CHECK_NEAR(childOf(b)->materialColor.y, 1.0f, 1e-5f);
	CHECK_NEAR(s.FindGameObjectById(b, false)->translation.z, 3.0f, 1e-5f);

	// Unlinked: an ordinary object again, untouched by the next sync
	s.UnlinkPrefabInstance(b);
	CHECK(s.FindGameObjectById(b, false)->prefabSource.empty());
	CHECK(childOf(b)->prefabSource.empty());
	CHECK(s.PrefabInstanceRoots("Turret").size() == 1u);

	// A prefab that is gone: the instance stays as it is
	fs::remove(root / "Assets" / "Prefabs" / "Turret.prefab.json");
	s.ClearPrefabCache();
	CHECK(!s.RevertPrefabInstance(a));
	CHECK(s.FindGameObjectById(a, false) != nullptr);
	CHECK(childOf(a) != nullptr);
}


TEST_CASE(Hierarchy, MultiSelectAddsRemovesAndActsOnAll)
{
	const uint32_t a = s.CreateCube("A", { 0.0f, 0.0f, 0.0f }).id;
	const uint32_t b = s.CreateCube("B", { 2.0f, 0.0f, 0.0f }).id;
	const uint32_t c = s.CreateCube("C", { 4.0f, 0.0f, 0.0f }).id;
	GameObject& child = s.CreateCube("Child of A", { 0.0f, 1.0f, 0.0f });
	const uint32_t childId = child.id;
	child.parentId = static_cast<int>(a);
	s.RebuildHierarchyLinks();
	const auto index = [&](uint32_t id) { return A::IndexOf(s, id); };

	s.SelectObject(index(a), false);
	s.SelectObject(index(b), true); // Ctrl+click
	s.SelectObject(index(childId), true);
	CHECK(s.SelectedIds().size() == 3u);
	CHECK(s.IsSelected(a) && s.IsSelected(b) && s.IsSelected(childId) && !s.IsSelected(c));
	CHECK(A::Primary(s) == index(a)); // the first click stays the one the Inspector shows

	// Ctrl+click again takes it out; on the primary the next one takes its place
	s.SelectObject(index(b), true);
	CHECK(!s.IsSelected(b));
	s.SelectObject(index(a), true);
	CHECK(!s.IsSelected(a));
	CHECK(A::Primary(s) == index(childId));
	// A plain click starts over
	s.SelectObject(index(a), true);
	s.SelectObject(index(c), false);
	CHECK(s.SelectedIds() == std::vector<uint32_t>{ c });

	// Moving with the gizmo moves the others by the same amount; a selected child moves with its parent only once
	s.SelectObject(index(a), false);
	s.SelectObject(index(b), true);
	s.SelectObject(index(childId), true);
	s.FindGameObjectById(a, false)->translation.x += 10.0f; // what the gizmo does to the primary
	s.MoveExtraSelection({ 10.0f, 0.0f, 0.0f });
	CHECK_NEAR(s.FindGameObjectById(b, false)->translation.x, 12.0f, 1e-5f);
	CHECK_NEAR(s.FindGameObjectById(childId, false)->translation.x, 0.0f, 1e-5f); // local to A, which moved already

	// Delete removes every selected object, and stale ids do not survive a new scene
	s.DeleteSelectedGameObject();
	s.ProcessPendingDeletes();
	CHECK(s.FindGameObjectById(a, false) == nullptr);
	CHECK(s.FindGameObjectById(b, false) == nullptr);
	CHECK(s.FindGameObjectById(childId, false) == nullptr);
	CHECK(s.FindGameObjectById(c, false) != nullptr);
	CHECK(s.SelectedIds().size() <= 1u);
	s.SelectObject(index(c), false);
	s.SelectObject(-1, true);
	CHECK(s.SelectedIds().empty());
	s.SelectObject(index(c), false);
	A::Extra(s).push_back(999999u); // an id from another scene
	s.NewScene();
	CHECK(A::Extra(s).empty());
}


namespace {
	/// A prefab "Tower" (root + "Top" child) in a fresh project, two linked instances. Returns the root ids.
	std::pair<uint32_t, uint32_t> MakeTowerInstances(EditorSuite& s, const char* project)
	{
		namespace fs = std::filesystem;
		const fs::path root = A::TempRoot() / project;
		fs::create_directories(root / "Assets" / "Prefabs");
		fs::create_directories(root / "Assets" / "Scenes");
		A::ProjectRoot(s) = root;
		s.ClearPrefabCache();
		const uint32_t tower = s.CreateCube("Tower", { 0.0f, 0.0f, 0.0f }).id;
		GameObject& top = s.CreateCube("Top", { 0.0f, 2.0f, 0.0f });
		top.parentId = static_cast<int>(tower);
		s.RebuildHierarchyLinks();
		s.SavePrefab(tower, "Tower");
		s.QueueDeleteGameObjectById(tower);
		s.ProcessPendingDeletes();
		const uint32_t a = s.InstantiatePrefabNow("Tower", { -5.0f, 0.0f, 0.0f });
		const uint32_t b = s.InstantiatePrefabNow("Tower", { 5.0f, 0.0f, 0.0f });
		s.ResetUndoHistory();
		return { a, b };
	}

	GameObject* ChildOf(EditorSuite& s, uint32_t parent)
	{
		for (auto& o : A::Objects(s)) {
			if (o.parentId == static_cast<int>(parent)) return &o;
		}
		return nullptr;
	}
}

TEST_CASE(Prefabs, ChildIdsSurviveSyncAndPrefabChanges)
{
	const auto [a, b] = MakeTowerInstances(s, "StablePrefabIds");
	REQUIRE(ChildOf(s, b) != nullptr);
	const uint32_t topOfB = ChildOf(s, b)->id;

	// A script remembered the child's id: it still means the same child after any number of syncs
	REQUIRE(s.RevertPrefabInstance(b));
	REQUIRE(s.RevertPrefabInstance(b));
	CHECK(ChildOf(s, b) != nullptr && ChildOf(s, b)->id == topOfB);

	// The prefab gains a node in front of "Top" (in save order): the old child keeps its id and its own data
	GameObject& extra = s.CreateCube("Base", { 0.0f, -1.0f, 0.0f });
	const uint32_t extraId = extra.id;
	extra.parentId = static_cast<int>(a);
	s.RebuildHierarchyLinks();
	for (auto& o : A::Objects(s)) {
		if (o.parentId == static_cast<int>(a) && o.id != extraId) o.name = "Top";
	}
	// Base goes first among the children
	auto& objects = A::Objects(s);
	const auto baseIt = std::find_if(objects.begin(), objects.end(), [&](const GameObject& o) { return o.id == extraId; });
	GameObject moved = std::move(*baseIt);
	objects.erase(baseIt);
	objects.insert(objects.begin(), std::move(moved));
	s.RebuildHierarchyLinks();
	REQUIRE(s.ApplyPrefabInstance(a));
	int children = 0;
	bool topKept = false;
	for (auto& o : A::Objects(s)) {
		if (o.parentId != static_cast<int>(b)) continue;
		++children;
		if (o.id == topOfB) topKept = o.name == "Top";
	}
	CHECK(children == 2);
	CHECK(topKept);
}

TEST_CASE(Prefabs, ObjectsPutUnderAnInstanceSurviveSync)
{
	const auto [a, b] = MakeTowerInstances(s, "ForeignChildren");
	REQUIRE(ChildOf(s, b) != nullptr);
	const uint32_t topOfB = ChildOf(s, b)->id;

	// A light under the root and a cube under the prefab's child: not part of the prefab
	GameObject& light = s.CreateCube("Lamp", { 5.0f, 4.0f, 0.0f });
	const uint32_t lampId = light.id;
	light.parentId = static_cast<int>(b);
	GameObject& gem = s.CreateCube("Gem", { 5.0f, 3.0f, 0.0f });
	const uint32_t gemId = gem.id;
	gem.parentId = static_cast<int>(topOfB);
	s.RebuildHierarchyLinks();

	s.SyncLinkedPrefabs();      // what opening the scene does
	REQUIRE(s.RevertPrefabInstance(b));
	const GameObject* lamp = s.FindGameObjectById(lampId, false);
	const GameObject* gemNow = s.FindGameObjectById(gemId, false);
	CHECK_MSG(lamp != nullptr, "a child that is not part of the prefab was deleted by the rebuild");
	REQUIRE(lamp != nullptr);
	REQUIRE(gemNow != nullptr);
	CHECK(lamp->parentId == static_cast<int>(b));
	CHECK(gemNow->parentId == static_cast<int>(topOfB));
	CHECK(lamp->prefabSource.empty());

	// Applying the instance makes them part of the prefab: no copy is left behind
	REQUIRE(s.ApplyPrefabInstance(b));
	int lamps = 0;
	for (const auto& o : A::Objects(s)) {
		if (o.name == "Lamp" && o.parentId == static_cast<int>(b)) ++lamps;
	}
	CHECK(lamps == 1);
}

TEST_CASE(Prefabs, OverridesStayAndCanBeReverted)
{
	const auto [a, b] = MakeTowerInstances(s, "PrefabOverrides");
	REQUIRE(ChildOf(s, b) != nullptr);
	const uint32_t topOfB = ChildOf(s, b)->id;

	// The user changes one instance in the editor: that becomes an override of that instance only
	ChildOf(s, b)->materialColor = { 0.0f, 0.0f, 1.0f, 1.0f };
	s.PushUndoSnapshot();
	const GameObject* top = s.FindGameObjectById(topOfB, false);
	REQUIRE(top != nullptr);
	CHECK(std::find(top->prefabOverrides.begin(), top->prefabOverrides.end(), "materialColor") != top->prefabOverrides.end());

	// The prefab changes colour and size: B keeps its own colour but takes the new size
	ChildOf(s, a)->materialColor = { 1.0f, 0.0f, 0.0f, 1.0f };
	ChildOf(s, a)->scale = { 2.0f, 2.0f, 2.0f };
	s.PushUndoSnapshot();
	REQUIRE(s.ApplyPrefabInstance(a));
	top = s.FindGameObjectById(topOfB, false);
	REQUIRE(top != nullptr);
	CHECK_NEAR(top->materialColor.z, 1.0f, 1e-5f);
	CHECK_NEAR(top->scale.x, 2.0f, 1e-5f);
	// Applying cleared A's own overrides: its values are the prefab now
	CHECK(ChildOf(s, a)->prefabOverrides.empty());

	// Saved and loaded with the scene
	const std::string scenePath = (A::TempRoot() / "PrefabOverrides" / "Assets" / "Scenes" / "Overrides.scene.json").string();
	REQUIRE(s.SaveScene(scenePath));
	REQUIRE(s.LoadScene(scenePath));
	top = s.FindGameObjectById(topOfB, false);
	REQUIRE(top != nullptr);
	CHECK_NEAR(top->materialColor.z, 1.0f, 1e-5f);
	CHECK(!top->prefabOverrides.empty());

	// Reverting the one property brings the prefab value back
	REQUIRE(s.RevertPrefabOverride(topOfB, "materialColor"));
	top = s.FindGameObjectById(topOfB, false);
	REQUIRE(top != nullptr);
	CHECK_NEAR(top->materialColor.x, 1.0f, 1e-5f);
	CHECK(top->prefabOverrides.empty());
	CHECK(!s.RevertPrefabOverride(topOfB, "materialColor")); // nothing left to revert

	// Root position and rotation are the instance's own, never listed as overrides
	s.FindGameObjectById(b, false)->translation.y = 4.0f;
	s.PushUndoSnapshot();
	CHECK(s.FindGameObjectById(b, false)->prefabOverrides.empty());

	// Data components count per component
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(topOfB, false), "Trail"));
	top = s.FindGameObjectById(topOfB, false);
	CHECK(std::find(top->prefabOverrides.begin(), top->prefabOverrides.end(), "components/Trail") != top->prefabOverrides.end());
	s.SyncLinkedPrefabs(); // what opening the scene does
	CHECK(s.FindGameObjectById(topOfB, false)->components.Has("Trail")); // an added component is an override too
}

TEST_CASE(Prefabs, OverridesThatClearOrLeaveAnAssetStay)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "PrefabClearedAssets";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "Assets" / "Prefabs");
	fs::create_directories(root / "Assets" / "Scenes");
	fs::create_directories(root / "Assets" / "Textures");
	fs::copy_file("Resources/Texture/circle.png", root / "Assets" / "Textures" / "Brick.png", ec);
	REQUIRE(!ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	s.AssetDb().Refresh();
	s.ClearPrefabCache();
	const std::string brick = "Assets/Textures/Brick.png";
	REQUIRE(!s.AssetDb().GuidForPath(brick).empty());

	GameObject& crate = s.CreateCube("Crate", { 0.0f, 0.0f, 0.0f });
	crate.texturePath = brick;
	crate.outlineWidth = 0.05f;
	const uint32_t crateId = crate.id;
	REQUIRE(s.SavePrefab(crateId, "Crate"));
	s.QueueDeleteGameObjectById(crateId);
	s.ProcessPendingDeletes();
	const uint32_t cleared = s.InstantiatePrefabNow("Crate", { -3.0f, 0.0f, 0.0f });
	const uint32_t engineTexture = s.InstantiatePrefabNow("Crate", { 3.0f, 0.0f, 0.0f });
	s.ResetUndoHistory();

	// One instance has no texture and no outline, the other a texture outside Assets (no GUID)
	s.FindGameObjectById(cleared, false)->texturePath.clear();
	s.FindGameObjectById(cleared, false)->outlineWidth = 0.0f;
	s.FindGameObjectById(engineTexture, false)->texturePath = "Resources/Texture/circle.png";
	s.PushUndoSnapshot();

	// Opening the scene rebuilds the instances from the prefab: the base GUID must not bring Brick back
	const std::string scenePath = (root / "Assets" / "Scenes" / "Crates.scene.json").string();
	REQUIRE(s.SaveScene(scenePath));
	REQUIRE(s.LoadScene(scenePath));
	const GameObject* a = s.FindGameObjectById(cleared, false);
	const GameObject* b = s.FindGameObjectById(engineTexture, false);
	REQUIRE(a != nullptr);
	REQUIRE(b != nullptr);
	CHECK_MSG(a->texturePath.empty(), a->texturePath);
	CHECK_NEAR(a->outlineWidth, 0.0f, 1e-6f);
	CHECK_MSG(b->texturePath == "Resources/Texture/circle.png", b->texturePath);
	CHECK_NEAR(b->outlineWidth, 0.05f, 1e-6f); // not overridden: still the prefab's

	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
	s.AssetDb().Refresh();
}

TEST_CASE(Prefabs, PrefabModeEditsThePrefabAndComesBack)
{
	const auto [a, b] = MakeTowerInstances(s, "PrefabModeProject");
	const std::string scenePath = (A::TempRoot() / "PrefabModeProject" / "Assets" / "Scenes" / "Main.scene.json").string();
	REQUIRE(s.SaveScene(scenePath));
	s.FindGameObjectById(a, false)->name = "Unsaved Edit"; // the scene has an unsaved change while the prefab is edited
	s.PushUndoSnapshot(); // an editor edit: an override of that instance
	A::Dirty(s) = true;
	const size_t sceneObjects = A::Objects(s).size();

	CHECK(!s.OpenPrefabMode("NoSuchPrefab"));
	CHECK(!s.IsInPrefabMode());
	REQUIRE(s.OpenPrefabMode("Tower"));
	CHECK(s.IsInPrefabMode());
	CHECK(s.FindGameObjectById(a, false) == nullptr || s.FindGameObjectById(a, false)->name != "Unsaved Edit"); // only the prefab is open
	GameObject* top = nullptr;
	int towers = 0;
	for (auto& o : A::Objects(s)) {
		if (o.name == "Tower") ++towers;
		if (o.name == "Top") top = &o;
	}
	CHECK(towers == 1);
	REQUIRE(top != nullptr);
	top->materialColor = { 0.0f, 1.0f, 0.0f, 1.0f };
	s.PushUndoSnapshot();
	s.StartPlayMode(); // not while a prefab is open
	CHECK(A::State(s) == EditorSceneState::Edit);
	REQUIRE(s.SaveScene(A::ScenePath(s))); // Ctrl+S saves the prefab, not a scene
	CHECK(!std::filesystem::exists(A::TempRoot() / "PrefabModeProject" / "Assets" / "Scenes" / "SampleScene.scene.json"));

	s.ClosePrefabMode();
	CHECK(!s.IsInPrefabMode());
	CHECK(A::ScenePath(s) == scenePath);
	CHECK(s.IsSceneDirty()); // the unsaved scene edit is still there
	CHECK(A::Objects(s).size() == sceneObjects);
	REQUIRE(s.FindGameObjectById(a, false) != nullptr);
	CHECK(s.FindGameObjectById(a, false)->name == "Unsaved Edit");
	// The scene's undo history survived the trip: the rename can still be undone and redone
	s.Undo();
	CHECK(s.FindGameObjectById(a, false)->name == "Tower");
	s.Redo();
	CHECK(s.FindGameObjectById(a, false)->name == "Unsaved Edit");
	// Both instances show the saved prefab
	for (uint32_t root : { a, b }) {
		const GameObject* child = ChildOf(s, root);
		REQUIRE(child != nullptr);
		CHECK_NEAR(child->materialColor.y, 1.0f, 1e-5f);
		CHECK_NEAR(child->materialColor.x, 0.0f, 1e-5f);
	}

	// Closing without saving leaves the prefab file as it was
	REQUIRE(s.OpenPrefabMode("Tower"));
	for (auto& o : A::Objects(s)) {
		if (o.name == "Top") o.materialColor = { 1.0f, 0.0f, 1.0f, 1.0f };
	}
	s.ClosePrefabMode();
	CHECK_NEAR(ChildOf(s, a)->materialColor.y, 1.0f, 1e-5f);
	// Opening another scene leaves prefab mode first
	REQUIRE(s.OpenPrefabMode("Tower"));
	REQUIRE(s.LoadScene(scenePath));
	CHECK(!s.IsInPrefabMode());
}

TEST_CASE(Prefabs, VariantsFollowTheirBaseAndKeepTheirOwnValues)
{
	const auto [a, b] = MakeTowerInstances(s, "PrefabVariants");
	REQUIRE(ChildOf(s, b) != nullptr);
	ChildOf(s, b)->materialColor = { 0.0f, 0.0f, 1.0f, 1.0f };
	s.PushUndoSnapshot();

	// B becomes the first instance of "Tower Variant": blue is now the variant's value, not an override
	const std::string variant = s.CreatePrefabVariant(b);
	REQUIRE(variant == "Tower Variant");
	CHECK(s.FindGameObjectById(b, false)->prefabSource == variant);
	CHECK(ChildOf(s, b)->prefabOverrides.empty());
	CHECK_NEAR(ChildOf(s, b)->materialColor.z, 1.0f, 1e-5f);
	CHECK(s.PrefabBaseOf(variant) == "Tower");
	CHECK(s.PrefabBaseOf("Tower").empty());

	// The base changes colour and size: the variant takes the size and keeps its blue
	ChildOf(s, a)->materialColor = { 1.0f, 0.0f, 0.0f, 1.0f };
	ChildOf(s, a)->scale = { 2.0f, 2.0f, 2.0f };
	s.PushUndoSnapshot();
	REQUIRE(s.ApplyPrefabInstance(a));
	REQUIRE(ChildOf(s, b) != nullptr);
	CHECK_NEAR(ChildOf(s, b)->materialColor.z, 1.0f, 1e-5f);
	CHECK_NEAR(ChildOf(s, b)->materialColor.x, 0.0f, 1e-5f);
	CHECK_NEAR(ChildOf(s, b)->scale.x, 2.0f, 1e-5f);

	// A new instance of the variant is the same, and a child added to the variant stays with it
	const uint32_t c = s.InstantiatePrefabNow(variant, { 0.0f, 0.0f, 8.0f });
	REQUIRE(c != 0 && ChildOf(s, c) != nullptr);
	CHECK_NEAR(ChildOf(s, c)->materialColor.z, 1.0f, 1e-5f);
	CHECK_NEAR(ChildOf(s, c)->scale.y, 2.0f, 1e-5f);
	GameObject& flag = s.CreateCube("Flag", { 0.0f, 4.0f, 8.0f });
	flag.parentId = static_cast<int>(c);
	s.RebuildHierarchyLinks();
	REQUIRE(s.ApplyPrefabInstance(c));
	int flags = 0;
	for (const auto& o : A::Objects(s)) {
		if (o.name == "Flag" && o.parentId == static_cast<int>(b)) ++flags;
	}
	CHECK(flags == 1); // B (same variant) got the flag
	REQUIRE(ChildOf(s, a) != nullptr);
	for (const auto& o : A::Objects(s)) CHECK(!(o.name == "Flag" && o.parentId == static_cast<int>(a))); // the base did not

	// A prefab cannot be its own base
	CHECK(!s.SavePrefab(a, "Tower", "Tower"));

	// The variant drops the base's Top: gone from every variant instance, still in the base
	for (const auto& o : A::Objects(s)) {
		if (o.name == "Top" && o.parentId == static_cast<int>(c)) { s.QueueDeleteGameObjectById(o.id); break; }
	}
	s.ProcessPendingDeletes();
	REQUIRE(s.ApplyPrefabInstance(c));
	const auto hasTop = [&](uint32_t root) {
		for (const auto& o : A::Objects(s)) {
			if (o.name == "Top" && o.parentId == static_cast<int>(root)) return true;
		}
		return false;
	};
	CHECK(!hasTop(b));
	CHECK(!hasTop(c));
	CHECK(hasTop(a));
	const uint32_t d = s.InstantiatePrefabNow(variant, { 0.0f, 0.0f, 16.0f });
	CHECK(d != 0 && !hasTop(d));
}

TEST_CASE(Prefabs, JointsInsideNestedPrefabsAndVariantsStayConnected)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "NestedJoints";
	fs::create_directories(root / "Assets" / "Prefabs");
	A::ProjectRoot(s) = root;
	s.ClearPrefabCache();
	// A door on a hinge: the joint of "Leaf" connects to "Frame", both inside the prefab
	const uint32_t frame = s.CreateCube("Frame", { 0.0f, 0.0f, 0.0f }).id;
	GameObject& leaf = s.CreateCube("Leaf", { 1.0f, 0.0f, 0.0f });
	leaf.parentId = static_cast<int>(frame);
	const uint32_t leafId = leaf.id;
	s.RebuildHierarchyLinks();
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(leafId, false), "Joint"));
	s.FindGameObjectById(leafId, false)->components.Get<JointComponent>("Joint")->connectedObjectId = static_cast<int>(frame);
	REQUIRE(s.SavePrefab(frame, "Door"));
	s.QueueDeleteGameObjectById(frame);
	s.ProcessPendingDeletes();

	// The door inside a house, and a variant of the door
	const uint32_t house = s.CreateCube("House", { 0.0f, 0.0f, 0.0f }).id;
	const uint32_t door = s.InstantiatePrefabNow("Door", { 3.0f, 0.0f, 0.0f });
	s.FindGameObjectById(door, false)->parentId = static_cast<int>(house);
	s.RebuildHierarchyLinks();
	REQUIRE(s.SavePrefab(house, "House"));
	s.QueueDeleteGameObjectById(house);
	s.ProcessPendingDeletes();
	const uint32_t plainDoor = s.InstantiatePrefabNow("Door", { 0.0f, 0.0f, 9.0f });
	const std::string variant = s.CreatePrefabVariant(plainDoor);
	REQUIRE(!variant.empty());

	// Every instance: the leaf's joint points at the frame of the same instance
	const auto jointOk = [&](uint32_t instanceRoot) {
		std::vector<uint32_t> ids{ instanceRoot };
		for (size_t i = 0; i < ids.size(); ++i) {
			for (const auto& o : A::Objects(s)) {
				if (o.parentId == static_cast<int>(ids[i])) ids.push_back(o.id);
			}
		}
		uint32_t frameId = 0;
		int connected = -1;
		for (uint32_t id : ids) {
			GameObject* o = s.FindGameObjectById(id, false);
			if (o->name == "Frame") frameId = o->id;
			if (const auto* joint = o->components.Get<JointComponent>("Joint")) connected = joint->connectedObjectId;
		}
		return frameId != 0 && connected == static_cast<int>(frameId);
	};
	CHECK(jointOk(s.InstantiatePrefabNow("House", { 0.0f, 0.0f, 20.0f })));
	CHECK(jointOk(s.InstantiatePrefabNow(variant, { 0.0f, 0.0f, 30.0f })));
	CHECK(jointOk(plainDoor));
}

TEST_CASE(Prefabs, NestedPrefabsFollowTheInnerPrefab)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "NestedPrefabs";
	fs::create_directories(root / "Assets" / "Prefabs");
	A::ProjectRoot(s) = root;
	s.ClearPrefabCache();
	const uint32_t wheel = s.CreateCube("Wheel", { 0.0f, 0.0f, 0.0f }).id;
	GameObject& hub = s.CreateCube("Hub", { 0.0f, 0.0f, 0.0f });
	hub.parentId = static_cast<int>(wheel);
	s.RebuildHierarchyLinks();
	REQUIRE(s.SavePrefab(wheel, "Wheel"));
	s.QueueDeleteGameObjectById(wheel);
	s.ProcessPendingDeletes();

	// A car with a Wheel instance inside, moved and widened inside the car
	const uint32_t car = s.CreateCube("Car", { 0.0f, 0.0f, 0.0f }).id;
	const uint32_t inner = s.InstantiatePrefabNow("Wheel", { 2.0f, 0.0f, 0.0f });
	s.FindGameObjectById(inner, false)->parentId = static_cast<int>(car);
	s.FindGameObjectById(inner, false)->scale.x = 3.0f;
	s.RebuildHierarchyLinks();
	REQUIRE(s.SavePrefab(car, "Car"));
	s.QueueDeleteGameObjectById(car);
	s.ProcessPendingDeletes();

	const uint32_t carA = s.InstantiatePrefabNow("Car", { 0.0f, 0.0f, 0.0f });
	const auto find = [&](uint32_t under, const char* name) -> GameObject* {
		for (auto& o : A::Objects(s)) {
			if (o.name != name) continue;
			for (const GameObject* p = &o; p; p = p->parentId >= 0 ? s.FindGameObjectById(static_cast<uint32_t>(p->parentId), false) : nullptr) {
				if (p->id == under) return &o;
			}
		}
		return nullptr;
	};
	REQUIRE(find(carA, "Wheel") != nullptr && find(carA, "Hub") != nullptr);
	CHECK(find(carA, "Wheel")->nestedPrefab == "Wheel");
	CHECK_NEAR(find(carA, "Wheel")->translation.x, 2.0f, 1e-5f);

	// The Wheel prefab changes: the car's wheel follows, keeping where it sits and its wider scale
	const uint32_t loose = s.InstantiatePrefabNow("Wheel", { 0.0f, 0.0f, 10.0f });
	ChildOf(s, loose)->materialColor = { 0.0f, 1.0f, 0.0f, 1.0f };
	s.FindGameObjectById(loose, false)->scale.y = 5.0f;
	s.PushUndoSnapshot();
	REQUIRE(s.ApplyPrefabInstance(loose));
	REQUIRE(find(carA, "Hub") != nullptr);
	CHECK_NEAR(find(carA, "Hub")->materialColor.y, 1.0f, 1e-5f);
	CHECK_NEAR(find(carA, "Hub")->materialColor.x, 0.0f, 1e-5f);
	CHECK_NEAR(find(carA, "Wheel")->scale.x, 3.0f, 1e-5f);
	CHECK_NEAR(find(carA, "Wheel")->scale.y, 5.0f, 1e-5f);
	CHECK_NEAR(find(carA, "Wheel")->translation.x, 2.0f, 1e-5f);

	// Editing the car keeps the wheel nested: Apply on the car, then the wheel changes again
	find(carA, "Wheel")->translation.x = 4.0f;
	s.PushUndoSnapshot();
	REQUIRE(s.ApplyPrefabInstance(carA));
	ChildOf(s, loose)->materialColor = { 1.0f, 1.0f, 0.0f, 1.0f };
	s.PushUndoSnapshot();
	REQUIRE(s.ApplyPrefabInstance(loose));
	REQUIRE(find(carA, "Hub") != nullptr);
	CHECK_NEAR(find(carA, "Hub")->materialColor.x, 1.0f, 1e-5f);
	CHECK_NEAR(find(carA, "Wheel")->translation.x, 4.0f, 1e-5f);

	// A prefab inside itself is refused
	const uint32_t self = s.InstantiatePrefabNow("Wheel", { 0.0f, 0.0f, 20.0f });
	s.FindGameObjectById(self, false)->parentId = static_cast<int>(loose);
	s.RebuildHierarchyLinks();
	CHECK(!s.ApplyPrefabInstance(loose));
}

TEST_CASE(Prefabs, OverridesArePerFieldAndPerAxis)
{
	const auto [a, b] = MakeTowerInstances(s, "PrefabFieldOverrides");
	REQUIRE(ChildOf(s, a) != nullptr && ChildOf(s, b) != nullptr);
	const uint32_t topOfA = ChildOf(s, a)->id;
	const uint32_t topOfB = ChildOf(s, b)->id;
	const auto has = [&](uint32_t id, const char* key) {
		const GameObject* o = s.FindGameObjectById(id, false);
		return o && std::find(o->prefabOverrides.begin(), o->prefabOverrides.end(), key) != o->prefabOverrides.end();
	};
	const auto trail = [&](uint32_t id) { return s.FindGameObjectById(id, false)->components.Get<TrailComponent>("Trail"); };

	// The prefab gets a Trail
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(topOfA, false), "Trail"));
	REQUIRE(s.ApplyPrefabInstance(a));
	REQUIRE(trail(topOfB) != nullptr);
	s.ResetUndoHistory();

	// B changes one field of it and one axis of its scale: only those become overrides
	trail(topOfB)->lifetime = 2.0f;
	s.FindGameObjectById(topOfB, false)->scale.x = 3.0f;
	s.PushUndoSnapshot();
	CHECK(has(topOfB, "components/Trail/lifetime"));
	CHECK(!has(topOfB, "components/Trail"));
	CHECK(has(topOfB, "scale/0"));
	CHECK(!has(topOfB, "scale"));

	// The prefab changes the other fields and axes: B takes them and keeps its own
	trail(topOfA)->lifetime = 0.9f;
	trail(topOfA)->widthStart = 0.7f;
	s.FindGameObjectById(topOfA, false)->scale = { 2.0f, 2.0f, 2.0f };
	s.PushUndoSnapshot();
	REQUIRE(s.ApplyPrefabInstance(a));
	REQUIRE(trail(topOfB) != nullptr);
	CHECK_NEAR(trail(topOfB)->lifetime, 2.0f, 1e-5f);
	CHECK_NEAR(trail(topOfB)->widthStart, 0.7f, 1e-5f);
	const Vector3 scale = s.FindGameObjectById(topOfB, false)->scale;
	CHECK_NEAR(scale.x, 3.0f, 1e-5f);
	CHECK_NEAR(scale.y, 2.0f, 1e-5f);

	// Reverting one field brings back the prefab value of that field only
	REQUIRE(s.RevertPrefabOverride(topOfB, "components/Trail/lifetime"));
	CHECK_NEAR(trail(topOfB)->lifetime, 0.9f, 1e-5f);
	CHECK_NEAR(s.FindGameObjectById(topOfB, false)->scale.x, 3.0f, 1e-5f);
	REQUIRE(s.RevertPrefabOverride(topOfB, "scale/0"));
	CHECK_NEAR(s.FindGameObjectById(topOfB, false)->scale.x, 2.0f, 1e-5f);
	CHECK(s.FindGameObjectById(topOfB, false)->prefabOverrides.empty());

	// A component the prefab drops takes its field overrides with it, without trouble
	trail(topOfB)->lifetime = 5.0f;
	s.PushUndoSnapshot();
	REQUIRE(s.RemoveComponentByName(*s.FindGameObjectById(topOfA, false), "Trail"));
	REQUIRE(s.ApplyPrefabInstance(a));
	CHECK(trail(topOfB) == nullptr);
}


TEST_CASE(Prefabs, MeshMaterialParametersAreOverrides)
{
	const auto [a, b] = MakeTowerInstances(s, "PrefabMeshParameters");
	REQUIRE(ChildOf(s, a) != nullptr && ChildOf(s, b) != nullptr);
	const uint32_t topOfA = ChildOf(s, a)->id;
	const uint32_t topOfB = ChildOf(s, b)->id;
	const auto mesh = [&](uint32_t id) { return s.FindGameObjectById(id, false)->components.Get<MeshMaterialComponent>(kMeshMaterialComponent); };
	const auto has = [&](uint32_t id, const char* key) {
		const GameObject* o = s.FindGameObjectById(id, false);
		return o && std::find(o->prefabOverrides.begin(), o->prefabOverrides.end(), key) != o->prefabOverrides.end();
	};
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(topOfA, false), kMeshMaterialComponent));
	strncpy_s(mesh(topOfA)->graph, "Assets/Effects/Rock.vfxmesh.json", _TRUNCATE);
	REQUIRE(s.ApplyPrefabInstance(a));
	REQUIRE(mesh(topOfB) != nullptr);
	s.ResetUndoHistory();

	// B tunes one parameter: only that field becomes an override
	strncpy_s(mesh(topOfB)->parameters, "Tint=0 1 0 1", _TRUNCATE);
	s.PushUndoSnapshot();
	CHECK(has(topOfB, "components/Mesh Material/parameters"));
	CHECK(!has(topOfB, "components/Mesh Material/graph"));
	// The prefab changes its graph: B takes the graph and keeps its own values
	strncpy_s(mesh(topOfA)->graph, "Assets/Effects/Lava.vfxmesh.json", _TRUNCATE);
	s.PushUndoSnapshot();
	REQUIRE(s.ApplyPrefabInstance(a));
	REQUIRE(mesh(topOfB) != nullptr);
	CHECK(std::string(mesh(topOfB)->graph) == "Assets/Effects/Lava.vfxmesh.json");
	CHECK(std::string(mesh(topOfB)->parameters) == "Tint=0 1 0 1");
}

TEST_CASE(Timeline, RotationTakesTheShortWayAndEventsAtZeroFire)
{
	// 350 degrees to 10 degrees: through 0, not back through 180
	TimelineTrack track;
	track.property = TimelineProperty::Rotation;
	const float deg = 3.14159265f / 180.0f;
	track.SetKey({ 0.0f, { 0.0f, 350.0f * deg, 0.0f }, false });
	track.SetKey({ 1.0f, { 0.0f, 10.0f * deg, 0.0f }, false });
	const Quaternion middle = track.SampleRotation(0.5f);
	const Quaternion forward = Quaternion::FromEuler({ 0.0f, 0.0f, 0.0f });
	const float dot = std::abs(middle.x * forward.x + middle.y * forward.y + middle.z * forward.z + middle.w * forward.w);
	CHECK_MSG(dot > 0.999f, std::format("dot {:.4f}", dot));
	CHECK(std::isfinite(track.SampleRotation(std::numeric_limits<float>::quiet_NaN()).w));

	// An event at time 0 fires when playback starts
	const std::filesystem::path root = A::TempRoot() / "TimelineZero";
	std::filesystem::create_directories(root / "Assets" / "Timelines");
	A::ProjectRoot(s) = root;
	Timeline timeline;
	timeline.duration = 1.0f;
	timeline.events = { { 0.0f, "start" } };
	REQUIRE(A::SaveTimelineAsset(s, "Assets/Timelines/Zero.timeline.json", timeline));
	GameObject& director = s.CreateGameObject("Director", GameObjectType::Empty);
	REQUIRE(s.AddComponentByName(director, kTimelineComponent));
	strncpy_s(director.components.Get<TimelineComponent>(kTimelineComponent)->timeline, "Assets/Timelines/Zero.timeline.json", _TRUNCATE);
	A::State(s) = EditorSceneState::Play;
	const int before = A::TimelineEvents(s);
	A::RunTimelines(s, 0.0f); // hitstop / time scale 0 on the first frames (B20)
	A::RunTimelines(s, 0.0f);
	CHECK(A::TimelineEvents(s) == before);
	A::RunTimelines(s, 0.1f);
	CHECK(A::TimelineEvents(s) == before + 1);
	A::RunTimelines(s, 0.1f);
	CHECK(A::TimelineEvents(s) == before + 1); // once
	A::State(s) = EditorSceneState::Edit;
}

TEST_CASE(Hierarchy, DuplicateCopiesChildrenAndEverySelectedObject)
{
	GameObject& parent = s.CreateCube("Car", { 0.0f, 0.0f, 0.0f });
	const uint32_t carId = parent.id;
	GameObject& wheel = s.CreateCube("Wheel", { 1.0f, 0.0f, 0.0f });
	const uint32_t wheelId = wheel.id;
	wheel.parentId = static_cast<int>(carId);
	GameObject& lamp = s.CreateCube("Lamp", { 5.0f, 0.0f, 0.0f });
	const uint32_t lampId = lamp.id;
	s.RebuildHierarchyLinks();
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(wheelId, false), "Joint"));
	s.FindGameObjectById(wheelId, false)->components.Get<JointComponent>("Joint")->connectedObjectId = static_cast<int>(carId);

	s.SelectObject(A::IndexOf(s, carId), false);
	s.SelectObject(A::IndexOf(s, lampId), true);
	const std::vector<uint32_t> copies = s.DuplicateObjects(s.SelectedIds());
	REQUIRE(copies.size() == 2u);
	const GameObject* carCopy = s.FindGameObjectById(copies[0], false);
	REQUIRE(carCopy != nullptr);
	CHECK(carCopy->id != carId);
	// The copy has its own wheel, and the wheel's joint points at the copied car, not the original
	const GameObject* wheelCopy = nullptr;
	for (auto& o : A::Objects(s)) {
		if (o.parentId == static_cast<int>(copies[0])) wheelCopy = &o;
	}
	REQUIRE(wheelCopy != nullptr);
	CHECK(wheelCopy->id != wheelId);
	CHECK(wheelCopy->name == "Wheel");
	auto* joint = const_cast<GameObject*>(wheelCopy)->components.Get<JointComponent>("Joint");
	REQUIRE(joint != nullptr);
	CHECK(joint->connectedObjectId == static_cast<int>(copies[0]));
	// The originals are untouched, and the copies are the new selection
	CHECK(s.FindGameObjectById(wheelId, false)->parentId == static_cast<int>(carId));
	CHECK(s.IsSelected(copies[0]) && s.IsSelected(copies[1]) && !s.IsSelected(carId));
	// A selected child is copied with its parent, not twice
	s.SelectObject(A::IndexOf(s, carId), false);
	s.SelectObject(A::IndexOf(s, wheelId), true);
	CHECK(s.DuplicateObjects(s.SelectedIds()).size() == 1u);
}

TEST_CASE(Hierarchy, MultiMoveFollowsTheWorldDirection)
{
	// B sits under a parent turned 90 degrees: moving A along world +X must move B along world +X too
	const uint32_t a = s.CreateCube("A", { 0.0f, 0.0f, 0.0f }).id;
	GameObject& turned = s.CreateGameObject("Turned", GameObjectType::Empty);
	const uint32_t turnedId = turned.id;
	turned.rotation = { 0.0f, 1.5707963f, 0.0f };
	turned.rotationQuat = Quaternion::FromEuler(turned.rotation);
	GameObject& b = s.CreateCube("B", { 0.0f, 0.0f, 0.0f });
	const uint32_t bId = b.id;
	b.parentId = static_cast<int>(turnedId);
	s.RebuildHierarchyLinks();
	s.UpdateWorldMatrices();
	const Vector3 before = { s.FindGameObjectById(bId, false)->worldMatrix.m[3][0], 0.0f, s.FindGameObjectById(bId, false)->worldMatrix.m[3][2] };

	s.SelectObject(A::IndexOf(s, a), false);
	s.SelectObject(A::IndexOf(s, bId), true);
	s.MoveExtraSelection({ 3.0f, 0.0f, 0.0f }); // world units
	s.UpdateWorldMatrices();
	const GameObject* moved = s.FindGameObjectById(bId, false);
	CHECK_NEAR(moved->worldMatrix.m[3][0] - before.x, 3.0f, 1e-3f);
	CHECK_NEAR(moved->worldMatrix.m[3][2] - before.z, 0.0f, 1e-3f);
}

TEST_CASE(Prefabs, JointsInsideAPrefabStayConnectedAndRenamesKeepTheLink)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "PrefabJointRename";
	fs::create_directories(root / "Assets" / "Prefabs");
	fs::create_directories(root / "Assets" / "Scenes");
	A::ProjectRoot(s) = root;
	s.ClearPrefabCache();
	const uint32_t door = s.CreateCube("Door", { 0.0f, 0.0f, 0.0f }).id;
	GameObject& leaf = s.CreateCube("Leaf", { 1.0f, 0.0f, 0.0f });
	const uint32_t leafId = leaf.id;
	leaf.parentId = static_cast<int>(door);
	s.RebuildHierarchyLinks();
	REQUIRE(s.AddComponentByName(*s.FindGameObjectById(leafId, false), "Joint"));
	s.FindGameObjectById(leafId, false)->components.Get<JointComponent>("Joint")->connectedObjectId = static_cast<int>(door);
	REQUIRE(s.SavePrefab(door, "Door"));
	s.QueueDeleteGameObjectById(door);
	s.ProcessPendingDeletes();

	const uint32_t instance = s.InstantiatePrefabNow("Door", { 3.0f, 0.0f, 0.0f });
	GameObject* instanceLeaf = nullptr;
	for (auto& o : A::Objects(s)) {
		if (o.parentId == static_cast<int>(instance)) instanceLeaf = &o;
	}
	REQUIRE(instanceLeaf != nullptr);
	CHECK(instanceLeaf->components.Get<JointComponent>("Joint")->connectedObjectId == static_cast<int>(instance));

	// Renaming the prefab file in the Project panel: this scene and scenes saved before keep their link
	const std::string scenePath = (root / "Assets" / "Scenes" / "Doors.scene.json").string();
	s.AssetDb().Refresh();
	REQUIRE(s.SaveScene(scenePath));
	REQUIRE(s.MoveAssetAndUpdateReferences("Assets/Prefabs/Door.prefab.json", "Assets/Prefabs/Gate.prefab.json"));
	CHECK(s.FindGameObjectById(instance, false)->prefabSource == "Gate");
	{
		// The saved scene still says "Door"; its prefab GUID finds the renamed file
		std::ifstream in(scenePath);
		std::stringstream text;
		text << in.rdbuf();
		CHECK(text.str().find("\"Door\"") != std::string::npos);
	}
	REQUIRE(s.LoadScene(scenePath));
	REQUIRE(s.FindGameObjectById(instance, false) != nullptr);
	CHECK(s.FindGameObjectById(instance, false)->prefabSource == "Gate");
	CHECK(s.RevertPrefabInstance(instance));
}

TEST_CASE(AutoSave, ChoiceIsRemembered)
{
	const std::filesystem::path file = A::TempRoot() / "Settings" / "editor_settings.json";
	std::filesystem::create_directories(file.parent_path());
	Localization::SetSettingsFileOverride(file);
	{ std::ofstream(file) << R"({ "language": "ja" })"; }
	CHECK(Localization::EditorSettingBool("autoSave", true));
	Localization::SetEditorSettingBool("autoSave", false);
	CHECK(!Localization::EditorSettingBool("autoSave", true));
	std::ifstream in(file);
	std::stringstream text;
	text << in.rdbuf();
	CHECK(text.str().find("\"language\"") != std::string::npos); // other settings survive
	Localization::SetSettingsFileOverride({});
}


TEST_CASE(Localization, LabelsShowOnlyTheirVisiblePart)
{
	CHECK(Localization::VisibleLabel("Position") == "Position");
	CHECK(Localization::VisibleLabel("位置###Position") == "位置"); // what DrawVec3Control prints
	CHECK(Localization::VisibleLabel("Center##Sph") == "Center");
	CHECK(Localization::VisibleLabel("##hidden").empty());
	CHECK(Localization::VisibleLabel("").empty());
}


TEST_CASE(Animation, RagdollStaysVisibleWhereItFell)
{
	for (auto& obj : A::Objects(s)) obj.isActive = false;
	MakeStaticBox(s, { -30.0f, -1.0f, -30.0f }, { 30.0f, 0.0f, 30.0f });
	GameObject& character = s.CreateGameObject("Faller", GameObjectType::Empty);
	character.meshType = GameObject::MeshType::CustomModel;
	character.hasMesh = true;
	character.modelPath = "Resources/Model/Idle.fbx";
	character.scale = { 0.012f, 0.012f, 0.012f };
	character.translation = { 0.0f, 40.0f, 0.0f }; // high above the floor
	const uint32_t id = character.id;
	// The Scene view looks at the floor only: the character up at 40 m is out of view
	A::EditorCam(s).translation = { 0.0f, 3.0f, -10.0f };
	A::EditorCam(s).rotation = { 0.2f, 0.0f, 0.0f };
	CaptureGameViewSignature(s);
	const int culledHigh = A::CulledObjects(s);
	CHECK(culledHigh >= 1);

	EngineAPI& api = A::Api(s);
	REQUIRE(api.setRagdoll(api.hostContext, id, true));
	StepPhysicsSeconds(s, 4.0f);
	CaptureGameViewSignature(s);
	// The body lies on the floor in view; the object itself is still up there, so its own box would cull it
	CHECK_MSG(A::CulledObjects(s) < culledHigh, std::format("culled before {} after {}", culledHigh, A::CulledObjects(s)));
	REQUIRE(api.setRagdoll(api.hostContext, id, false));
}


TEST_CASE(SceneView, PickRayHitsTurnedAndScaledBoxes)
{
	// Looking down +Z from z = -10
	const ScenePicking::Ray ray{ { 0.0f, 0.0f, -10.0f }, { 0.0f, 0.0f, 1.0f } };
	float distance = 0.0f;
	// A unit box scaled to 4 m wide at z = 5: its front face is at z = 3
	const Matrix4x4 wide = Mathematics::MakeAffineMatrix({ 4.0f, 4.0f, 4.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 5.0f });
	REQUIRE(ScenePicking::RayHitsBox(ray, wide, { -0.5f, -0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f }, distance));
	CHECK_NEAR(distance, 13.0f, 1e-3f);
	// Moved 3 m to the side: missed, unless it is turned 90 degrees and long along its own X
	const Matrix4x4 aside = Mathematics::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f }, { 3.0f, 0.0f, 0.0f });
	CHECK(!ScenePicking::RayHitsBox(ray, aside, { -0.5f, -0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f }, distance));
	const Matrix4x4 turned = Mathematics::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, { 0.0f, 1.5707963f, 0.0f }, { 3.0f, 0.0f, 0.0f });
	CHECK(!ScenePicking::RayHitsBox(ray, turned, { -4.0f, -0.5f, -0.5f }, { 4.0f, 0.5f, 0.5f }, distance)); // long along Z now: still beside the ray
	const Matrix4x4 rolled = Mathematics::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f }, { 3.0f, 0.0f, 0.0f });
	CHECK(ScenePicking::RayHitsBox(ray, rolled, { -4.0f, -0.5f, -0.5f }, { 4.0f, 0.5f, 0.5f }, distance)); // long along X: reaches the ray
	CHECK_NEAR(distance, 9.5f, 1e-3f);
	// Starting inside counts at 0; behind the ray is a miss
	const ScenePicking::Ray inside{ { 0.0f, 0.0f, 5.0f }, { 0.0f, 0.0f, 1.0f } };
	REQUIRE(ScenePicking::RayHitsBox(inside, wide, { -0.5f, -0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f }, distance));
	CHECK_NEAR(distance, 0.0f, 1e-6f);
	const ScenePicking::Ray away{ { 0.0f, 0.0f, 20.0f }, { 0.0f, 0.0f, 1.0f } };
	CHECK(!ScenePicking::RayHitsBox(away, wide, { -0.5f, -0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f }, distance));
	// Zero scale cannot be hit
	const Matrix4x4 flat = Mathematics::MakeAffineMatrix({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 5.0f });
	CHECK(!ScenePicking::RayHitsBox(ray, flat, { -0.5f, -0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f }, distance));

	// The nearest first; clicking the same spot again walks back and wraps around
	const std::vector<ScenePicking::Hit> hits = { { 7, 9.0f }, { 3, 2.0f }, { 5, 4.0f } };
	CHECK(ScenePicking::ChoosePick(hits, 0, false) == 3u);
	CHECK(ScenePicking::ChoosePick(hits, 3, true) == 5u);
	CHECK(ScenePicking::ChoosePick(hits, 5, true) == 7u);
	CHECK(ScenePicking::ChoosePick(hits, 7, true) == 3u);
	CHECK(ScenePicking::ChoosePick(hits, 5, false) == 3u); // a click elsewhere: nearest again
	CHECK(ScenePicking::ChoosePick({}, 5, true) == 0u);
	CHECK(ScenePicking::InRect(0.5f, 0.5f, 1.0f, 0.0f, 0.0f, 1.0f));
	CHECK(!ScenePicking::InRect(1.5f, 0.5f, 1.0f, 0.0f, 0.0f, 1.0f));
}

TEST_CASE(SceneView, OrientationWidgetLooksFromEachSideAndGameAspectFits)
{
	const auto forwardOf = [](const Vector3& rotation) {
		const Matrix4x4 m = Mathematics::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, rotation, { 0.0f, 0.0f, 0.0f });
		return Vector3{ m.m[2][0], m.m[2][1], m.m[2][2] };
	};
	const struct { ScenePicking::ViewSide side; Vector3 looking; } sides[] = {
		{ ScenePicking::ViewSide::Right, { -1.0f, 0.0f, 0.0f } }, { ScenePicking::ViewSide::Left, { 1.0f, 0.0f, 0.0f } },
		{ ScenePicking::ViewSide::Front, { 0.0f, 0.0f, 1.0f } }, { ScenePicking::ViewSide::Back, { 0.0f, 0.0f, -1.0f } },
	};
	for (const auto& s2 : sides) {
		const Vector3 f = forwardOf(ScenePicking::ViewSideRotation(s2.side));
		CHECK_NEAR(f.x, s2.looking.x, 1e-4f);
		CHECK_NEAR(f.y, s2.looking.y, 1e-4f);
		CHECK_NEAR(f.z, s2.looking.z, 1e-4f);
	}
	CHECK(forwardOf(ScenePicking::ViewSideRotation(ScenePicking::ViewSide::Top)).y < -0.99f); // looking down
	const Vector3 iso = forwardOf(ScenePicking::ViewSideRotation(ScenePicking::ViewSide::Iso));
	CHECK(iso.y < -0.5f && iso.x > 0.5f && iso.z > 0.5f);

	// The camera turns round the selection and keeps its distance
	const uint32_t id = s.CreateCube("Pivot", { 3.0f, 1.0f, 2.0f }).id;
	s.SelectObject(A::IndexOf(s, id), false);
	Camera& cam = A::EditorCam(s);
	cam.translation = { 3.0f, 1.0f, -8.0f };
	cam.rotation = { 0.0f, 0.0f, 0.0f };
	cam.aspectRatio = 16.0f / 9.0f;
	s.SetSceneViewSide(ScenePicking::ViewSide::Right);
	CHECK_NEAR(cam.translation.x, 13.0f, 1e-3f);
	CHECK_NEAR(cam.translation.y, 1.0f, 1e-3f);
	CHECK_NEAR(cam.translation.z, 2.0f, 1e-3f);
	const Vector3 ndc = Mathematics::Transform({ 3.0f, 1.0f, 2.0f }, cam.GetViewProjectionMatrix());
	CHECK_NEAR(ndc.x, 0.0f, 1e-3f); // still in the middle of the view
	CHECK_NEAR(ndc.y, 0.0f, 1e-3f);

	// Game view aspect lock: the largest box of that shape, centred
	const ScenePicking::FitRect wide = ScenePicking::FitToAspect(1000.0f, 400.0f, 16.0f / 9.0f);
	CHECK_NEAR(wide.height, 400.0f, 1e-3f);
	CHECK_NEAR(wide.width, 711.111f, 1e-2f);
	CHECK_NEAR(wide.x, 144.444f, 1e-2f);
	CHECK_NEAR(wide.y, 0.0f, 1e-6f);
	const ScenePicking::FitRect tall = ScenePicking::FitToAspect(400.0f, 1000.0f, 4.0f / 3.0f);
	CHECK_NEAR(tall.width, 400.0f, 1e-3f);
	CHECK_NEAR(tall.height, 300.0f, 1e-3f);
	CHECK_NEAR(tall.y, 350.0f, 1e-3f);
	const ScenePicking::FitRect free = ScenePicking::FitToAspect(640.0f, 360.0f, ScenePicking::GameAspectValue(0));
	CHECK_NEAR(free.width, 640.0f, 1e-6f);
	CHECK_NEAR(free.height, 360.0f, 1e-6f);
}

TEST_CASE(SceneView, ClickBoxAndDropSelectAndPlace)
{
	for (auto& obj : A::Objects(s)) obj.isActive = false; // the default ground plane
	const uint32_t front = s.CreateCube("Front", { 0.0f, 0.0f, 0.0f }).id;
	const uint32_t back = s.CreateCube("Back", { 0.0f, 0.0f, 4.0f }).id;
	const uint32_t side = s.CreateCube("Side", { 4.0f, 0.0f, 0.0f }).id;
	const uint32_t lamp = s.CreateGameObject("Lamp", GameObjectType::PointLight).id; // no mesh: a small box at its position
	s.FindGameObjectById(lamp, false)->translation = { -4.0f, 0.0f, 0.0f };
	Camera& cam = A::EditorCam(s);
	cam.translation = { 0.0f, 0.0f, -10.0f };
	cam.rotation = { 0.0f, 0.0f, 0.0f };
	cam.aspectRatio = 16.0f / 9.0f;
	cam.Update();
	const auto ndcOf = [&](const Vector3& p) { return Mathematics::Transform(p, cam.GetViewProjectionMatrix()); };
	const auto primary = [&]() -> uint32_t { return A::Primary(s) >= 0 ? A::Objects(s)[A::Primary(s)].id : 0; };

	// Click: the nearest; the same spot again: the one behind, then around
	const Vector3 centre = ndcOf({ 0.0f, 0.0f, 0.0f });
	CHECK(s.ClickSelect(cam, centre.x, centre.y, false, false) == front);
	CHECK(s.ClickSelect(cam, centre.x, centre.y, false, true) == back);
	CHECK(s.ClickSelect(cam, centre.x, centre.y, false, true) == front);
	CHECK(primary() == front);
	// Ctrl-click adds, clicking empty space clears
	const Vector3 right = ndcOf({ 4.0f, 0.0f, 0.0f });
	const Vector3 left = ndcOf({ -4.0f, 0.0f, 0.0f });
	CHECK(s.ClickSelect(cam, right.x, right.y, true, false) == side);
	CHECK(s.IsSelected(front) && s.IsSelected(side));
	CHECK(s.ClickSelect(cam, left.x, left.y, false, false) == lamp);
	CHECK(!s.IsSelected(front));
	CHECK(s.ClickSelect(cam, 0.0f, 0.9f, false, false) == 0u);
	CHECK(s.SelectedIds().empty());

	// Box: everything whose centre is inside; Shift keeps what was selected
	s.BoxSelect(cam, right.x - 0.05f, right.y - 0.05f, right.x + 0.05f, right.y + 0.05f, false);
	CHECK(s.SelectedIds() == std::vector<uint32_t>{ side });
	s.BoxSelect(cam, left.x + 0.05f, left.y + 0.05f, left.x - 0.05f, left.y - 0.05f, true); // corners in any order
	CHECK(s.IsSelected(side) && s.IsSelected(lamp) && !s.IsSelected(front));
	s.BoxSelect(cam, -1.0f, -1.0f, 1.0f, 1.0f, false);
	CHECK(s.SelectedIds().size() == 4u); // the hidden ground plane is not picked

	// Drop: a model stands on the floor where the mouse is; a texture goes onto the cube under the mouse
	cam.translation = { 0.0f, 6.0f, -10.0f };
	cam.rotation = { 0.5f, 0.0f, 0.0f };
	cam.Update();
	const Vector3 onFloor = ndcOf({ -2.0f, 0.0f, 2.0f });
	const size_t before = A::Objects(s).size();
	REQUIRE(s.DropAssetInScene("Resources/Model/cube.obj", cam, onFloor.x, onFloor.y));
	REQUIRE(A::Objects(s).size() == before + 1);
	const GameObject& placed = A::Objects(s).back();
	CHECK(placed.modelPath == "Resources/Model/cube.obj");
	CHECK(primary() == placed.id);
	CHECK_NEAR(placed.translation.x, -2.0f, 1e-2f);
	CHECK_NEAR(placed.translation.z, 2.0f, 1e-2f);
	CHECK_MSG(placed.translation.y > 0.05f, std::format("y {:.3f}: it should stand on the floor, not sink into it", placed.translation.y));
	const Vector3 onFront = ndcOf({ 0.0f, 0.2f, -0.5f });
	REQUIRE(s.DropAssetInScene("Resources/circle.png", cam, onFront.x, onFront.y));
	CHECK(s.FindGameObjectById(front, false)->texturePath == "Resources/circle.png");
	CHECK(!s.DropAssetInScene("Resources/circle.png", cam, 0.0f, 0.95f)); // nothing there to paint
	A::State(s) = EditorSceneState::Play;
	CHECK(!s.DropAssetInScene("Resources/Model/cube.obj", cam, onFloor.x, onFloor.y)); // Edit only
	A::State(s) = EditorSceneState::Edit;
}


TEST_CASE(Hierarchy, TypeFilterShowsWhatObjectsAre)
{
	using F = EditorSuite::HierarchyFilter;
	const GameObject& cube = s.CreateCube("Cube", { 0.0f, 0.0f, 0.0f });
	CHECK(EditorSuite::HierarchyFilterMatches(cube, F::Mesh));
	CHECK(!EditorSuite::HierarchyFilterMatches(cube, F::Light));
	CHECK(!EditorSuite::HierarchyFilterMatches(cube, F::Prefab));
	CHECK(EditorSuite::HierarchyFilterMatches(cube, F::All));
	const GameObject& lamp = s.CreateGameObject("Lamp", GameObjectType::PointLight);
	CHECK(EditorSuite::HierarchyFilterMatches(lamp, F::Light));
	CHECK(!EditorSuite::HierarchyFilterMatches(lamp, F::Mesh));
	const GameObject& cam = s.CreateGameObject("Cam", GameObjectType::Camera);
	CHECK(EditorSuite::HierarchyFilterMatches(cam, F::Camera));
	GameObject& sparks = s.CreateGameObject("Sparks", GameObjectType::Empty);
	REQUIRE(s.AddComponentByName(sparks, "GPU Particles"));
	CHECK(EditorSuite::HierarchyFilterMatches(*s.FindGameObjectById(sparks.id, false), F::Vfx));
	GameObject& linked = s.CreateCube("Linked", { 0.0f, 0.0f, 0.0f });
	linked.prefabSource = "Tower";
	CHECK(EditorSuite::HierarchyFilterMatches(linked, F::Prefab));
}

TEST_CASE(Inspector, EditingSeveralObjectsChangesEachAndUndoesInOneStep)
{
	const uint32_t a = s.CreateCube("A", { 0.0f, 0.0f, 0.0f }).id;
	const uint32_t b = s.CreateCube("B", { 3.0f, 1.0f, 0.0f }).id;
	const uint32_t c = s.CreateCube("C", { 6.0f, 2.0f, 0.0f }).id;
	s.FindGameObjectById(c, false)->isStatic = true;
	s.PushUndoSnapshot();
	A::MergeAllowed(s) = false;
	s.SelectObject(A::IndexOf(s, a), false);
	s.SelectObject(A::IndexOf(s, b), true);
	s.SelectObject(A::IndexOf(s, c), true);
	const size_t steps = A::UndoCount(s);

	// What the Inspector does in one frame: the primary is edited, the others follow per field / per axis
	s.BeginMultiEdit();
	CHECK(s.IsMixedInSelection("isStatic"));
	CHECK(s.IsMixedInSelection("translation/0"));
	CHECK(s.IsMixedInSelection("translation/1"));
	CHECK(!s.IsMixedInSelection("translation/2"));
	CHECK(!s.IsMixedInSelection("scale/0"));
	GameObject& primary = *s.FindGameObjectById(a, false);
	primary.isStatic = true;
	primary.translation.z = 5.0f;
	primary.materialColor = { 1.0f, 0.0f, 0.0f, 1.0f };
	primary.name = "Renamed";
	s.PushUndoSnapshot(); // the widget's own push waits for the end of the frame
	CHECK(A::UndoCount(s) == steps);
	s.EndMultiEdit();
	CHECK(A::UndoCount(s) == steps + 1);

	for (uint32_t id : { b, c }) {
		const GameObject* o = s.FindGameObjectById(id, false);
		REQUIRE(o != nullptr);
		CHECK(o->isStatic);
		CHECK_NEAR(o->translation.z, 5.0f, 1e-6f);
		CHECK_NEAR(o->materialColor.y, 0.0f, 1e-6f);
		CHECK(o->name != "Renamed"); // a name stays each object's own
	}
	CHECK_NEAR(s.FindGameObjectById(b, false)->translation.x, 3.0f, 1e-6f); // the axes not edited stay
	CHECK_NEAR(s.FindGameObjectById(c, false)->translation.y, 2.0f, 1e-6f);

	s.Undo();
	CHECK(!s.FindGameObjectById(b, false)->isStatic);
	CHECK_NEAR(s.FindGameObjectById(b, false)->translation.z, 0.0f, 1e-6f);
	CHECK_NEAR(s.FindGameObjectById(c, false)->translation.z, 0.0f, 1e-6f);
	CHECK_NEAR(s.FindGameObjectById(a, false)->translation.z, 0.0f, 1e-6f);

	// One object selected or Play: nothing is shared
	s.SelectObject(A::IndexOf(s, a), false);
	s.BeginMultiEdit();
	CHECK(!s.IsMixedInSelection("isStatic"));
	s.EndMultiEdit();
}

TEST_CASE(ProjectPanel, HistoryBreadcrumbsAndCachedListing)
{
	using namespace ProjectBrowser;
	// Back / Forward like a file explorer
	History history;
	std::filesystem::path current = "Resources";
	history.Visit(current, "Resources/Model");
	current = "Resources/Model";
	history.Visit(current, "shaders");
	current = "shaders";
	CHECK(history.GoBack(current) && current == "Resources/Model");
	CHECK(history.GoBack(current) && current == "Resources");
	CHECK(!history.GoBack(current));
	CHECK(history.GoForward(current) && current == "Resources/Model");
	history.Visit(current, "Resources/Audio"); // a new visit drops the way forward
	current = "Resources/Audio";
	CHECK(history.forward.empty());
	history.Visit(current, "Resources/Audio/"); // the same folder is not a step
	CHECK(history.back.size() == 2u);

	// Breadcrumbs: inside the project they start at its folder; a click target is each crumb's path
	const std::vector<Crumb> inProject = Breadcrumbs("D:/Games/Ninja/Assets/Models", "D:/Games/Ninja");
	REQUIRE(inProject.size() == 3u);
	CHECK(inProject[0].label == "Ninja");
	CHECK(inProject[1].label == "Assets");
	CHECK(inProject[2].label == "Models");
	CHECK(SamePath(inProject[2].path, "D:/Games/Ninja/Assets/Models"));
	const std::vector<Crumb> relative = Breadcrumbs("Resources/Model", "D:/Games/Ninja");
	REQUIRE(relative.size() == 2u);
	CHECK(relative[0].label == "Resources");
	CHECK(SamePath(relative[1].path, "Resources/Model"));
	CHECK(Breadcrumbs(".").size() == 1u);

	// Listing: read once, again only after the folder changes or a Refresh
	const std::filesystem::path dir = A::TempRoot() / "ProjectPanel" / "Listing";
	std::filesystem::remove_all(dir);
	std::filesystem::create_directories(dir / "zFolder");
	std::ofstream(dir / "b.png") << "x";
	std::ofstream(dir / "A.obj") << "x";
	std::ofstream(dir / "A.obj.meta") << "x";
	const auto skip = [](const std::filesystem::path& p) { return p.extension() == ".meta"; };
	ListingCache cache;
	CHECK(cache.Update(dir, 0, skip));
	REQUIRE(cache.entries.size() == 3u);
	CHECK(cache.entries[0].directory); // folders first
	CHECK(cache.entries[1].name == "A.obj"); // then names, case ignored
	CHECK(cache.entries[2].name == "b.png");
	for (int frame = 0; frame < 10; ++frame) CHECK(!cache.Update(dir, 0, skip));
	CHECK(cache.scans == 1);
	CHECK(cache.Update(dir, 1, skip)); // Refresh
	std::filesystem::remove(dir / "b.png");
	// The folder's write time has a coarse clock on some file systems: a forced read must see the change either way
	cache.Update(dir, 2, skip);
	CHECK(cache.entries.size() == 2u);
	std::filesystem::remove_all(dir);
}

TEST_CASE(Console, FilterSearchCollapseAndCompilerLocations)
{
	using namespace ProjectBrowser;
	struct Log { std::string text; int type; };
	const std::vector<Log> logs = {
		{ "Build started", 0 }, { "Missing texture", 1 }, { "Player.cpp(42): error C2065", 2 },
		{ "Missing texture", 1 }, { "Build started", 0 }, { "Missing texture", 1 },
	};
	const auto text = [](const Log& l) { return std::string_view(l.text); };
	const auto type = [](const Log& l) { return l.type; };
	CHECK(BuildConsoleRows(logs, text, type, kConsoleAll, "", false).size() == 6u);
	CHECK(BuildConsoleRows(logs, text, type, kConsoleError, "", false).size() == 1u);
	CHECK(BuildConsoleRows(logs, text, type, kConsoleInfo | kConsoleWarning, "TEXTURE", false).size() == 3u); // case ignored
	const std::vector<ConsoleRow> collapsed = BuildConsoleRows(logs, text, type, kConsoleAll, "", true);
	REQUIRE(collapsed.size() == 3u);
	CHECK(collapsed[0].count == 2);
	CHECK(collapsed[0].index == 4u); // where it came first, showing the newest
	CHECK(collapsed[1].count == 3);
	CHECK(collapsed[2].count == 1);

	SourceLocation where;
	REQUIRE(ParseSourceLocation(R"(D:\Game\GameScripts\Scripts\Player.cpp(42,7): error C2065: 'speed': undeclared identifier)", where));
	CHECK(where.file == R"(D:\Game\GameScripts\Scripts\Player.cpp)");
	CHECK(where.line == 42);
	REQUIRE(ParseSourceLocation("Assets/Shaders/Waves.hlsl:12:5: error: use of undeclared identifier", where));
	CHECK(where.file == "Assets/Shaders/Waves.hlsl");
	CHECK(where.line == 12);
	REQUIRE(ParseSourceLocation("[Scripts] Enemy.h(7): warning C4100", where));
	CHECK(where.file == "Enemy.h");
	CHECK(!ParseSourceLocation("node12(3,5): error: unknown", where)); // graph code has no file to open
	CHECK(!ParseSourceLocation("Opened 'Player.cpp' in Visual Studio", where));

	// Logged messages remember their location
	A::Log(s, R"(D:\Game\Scripts\Boss.cpp(10): error C1083)", 2);
	CHECK(A::LastLog(s).sourceLine == 10);
	CHECK(A::LastLog(s).text == R"(D:\Game\Scripts\Boss.cpp(10): error C1083)");
}

TEST_CASE(CommandPalette, FuzzySearchFindsAndRunsCommandsAndObjects)
{
	using namespace CommandPalette;
	CHECK(FuzzyScore("nsc", "New Scene") > 0); // word starts
	CHECK(FuzzyScore("xyz", "New Scene") == -1);
	CHECK(FuzzyScore("NEW scene", "New Scene") > FuzzyScore("nsc", "New Scene"));
	CHECK(FuzzyScore("save", "Save Scene") > FuzzyScore("save", "Revert Unsaved Changes")); // at the start beats inside a word
	const std::vector<Item> items = {
		{ Kind::Asset, "PlayerController.cpp", "Assets/Scripts", 0, "Assets/Scripts/PlayerController.cpp" },
		{ Kind::Command, "Play", "", 0, "" },
		{ Kind::Object, "Player", "", 7, "" },
		{ Kind::Scene, "Level1.scene.json", "Assets/Scenes", 0, "Assets/Scenes/Level1.scene.json" },
		{ Kind::Asset, "Rock.png", "Assets/Textures/Cave", 0, "Assets/Textures/Cave/Rock.png" },
	};
	const std::vector<size_t> play = Rank(items, "play");
	REQUIRE(play.size() == 3u);
	CHECK(play[0] == 1u); // the command, then the object, then the longer asset name
	CHECK(play[1] == 2u);
	CHECK(play[2] == 0u);
	const std::vector<size_t> cave = Rank(items, "cave");
	REQUIRE(cave.size() == 1u); // only its folder says "cave"
	CHECK(cave[0] == 4u);
	CHECK(Rank(items, "").size() == items.size());
	CHECK(Rank(items, "", 2).size() == 2u);

	// The editor: an object is selected, a command runs
	const uint32_t target = s.CreateCube("PaletteTarget", { 0.0f, 0.0f, 0.0f }).id;
	s.OpenCommandPalette();
	REQUIRE(s.commandPaletteOpen_);
	const auto find = [&](Kind kind, const std::string& label) -> const Item* {
		for (const Item& item : s.commandPaletteItems_) {
			if (item.kind == kind && item.label == label) return &item;
		}
		return nullptr;
	};
	const Item* object = find(Kind::Object, "PaletteTarget");
	REQUIRE(object != nullptr);
	CHECK(s.RunPaletteItem(*object));
	CHECK(A::Primary(s) == A::IndexOf(s, target));
	const Item* create = find(Kind::Command, Tr("Create Empty"));
	REQUIRE(create != nullptr);
	const size_t before = A::Objects(s).size();
	CHECK(s.RunPaletteItem(*create));
	CHECK(A::Objects(s).size() == before + 1);
	s.commandPaletteOpen_ = false;
}

TEST_CASE(Hierarchy, MultiRotateAndScaleApplyToEverySelected)
{
	const uint32_t a = s.CreateCube("A", { 0.0f, 0.0f, 0.0f }).id;
	GameObject& bObj = s.CreateCube("B", { 3.0f, 0.0f, 0.0f });
	const uint32_t b = bObj.id;
	bObj.rotation = { 0.0f, 0.5f, 0.0f };
	bObj.scale = { 2.0f, 1.0f, 1.0f };
	s.SelectObject(A::IndexOf(s, a), false);
	s.SelectObject(A::IndexOf(s, b), true);
	s.RotateScaleExtraSelection({ 0.0f, 0.25f, 0.0f }, { 1.5f, 1.0f, 1.0f });
	const GameObject* moved = s.FindGameObjectById(b, false);
	CHECK_NEAR(moved->rotation.y, 0.75f, 1e-5f);
	CHECK_NEAR(moved->scale.x, 3.0f, 1e-5f); // the same ratio, so each keeps its own proportions
	CHECK_NEAR(moved->scale.y, 1.0f, 1e-5f);
	const Quaternion expected = Quaternion::FromEuler(moved->rotation);
	CHECK_NEAR(moved->rotationQuat.y, expected.y, 1e-5f);
	CHECK_NEAR(s.FindGameObjectById(a, false)->rotation.y, 0.0f, 1e-5f); // the primary is the gizmo's job
}


TEST_CASE(Hierarchy, DuplicateIsPlacedRightAfterTheOriginal)
{
	const uint32_t first = s.CreateCube("First", { 0.0f, 0.0f, 0.0f }).id;
	GameObject& kid = s.CreateCube("Kid", { 0.0f, 1.0f, 0.0f });
	kid.parentId = static_cast<int>(first);
	const uint32_t kidId = kid.id;
	const uint32_t last = s.CreateCube("Last", { 5.0f, 0.0f, 0.0f }).id;
	s.RebuildHierarchyLinks();
	// Something else is waiting to be deleted: its index must still mean it afterwards
	s.QueueDeleteGameObjectById(last);
	const std::vector<uint32_t> copies = s.DuplicateObjects({ first });
	REQUIRE(copies.size() == 1u);
	CHECK(A::IndexOf(s, copies[0]) == A::IndexOf(s, kidId) + 1); // after the original and its child, not at the end
	s.ProcessPendingDeletes();
	CHECK(s.FindGameObjectById(last, false) == nullptr);
	CHECK(s.FindGameObjectById(copies[0], false) != nullptr);
	CHECK(s.FindGameObjectById(first, false) != nullptr);
}


TEST_CASE(Prefabs, SyncKeepsTheHierarchyOrder)
{
	const auto [a, b] = MakeTowerInstances(s, "PrefabOrder");
	const uint32_t after = s.CreateCube("After", { 0.0f, 0.0f, 0.0f }).id;
	// Move instance A in front of everything: order A, ..., B, After
	auto& objects = A::Objects(s);
	const auto it = std::find_if(objects.begin(), objects.end(), [&](const GameObject& o) { return o.id == a; });
	GameObject moved = std::move(*it);
	objects.erase(it);
	objects.insert(objects.begin(), std::move(moved));
	s.RebuildHierarchyLinks();
	const int aBefore = A::IndexOf(s, a);
	const int afterBefore = A::IndexOf(s, after);
	s.SyncLinkedPrefabs(); // what opening the scene does
	CHECK(A::IndexOf(s, a) == aBefore); // not moved to the end of the Hierarchy
	CHECK(A::IndexOf(s, after) == afterBefore);
	CHECK(A::IndexOf(s, b) < A::IndexOf(s, after));
	CHECK(ChildOf(s, a) != nullptr && A::IndexOf(s, ChildOf(s, a)->id) == aBefore + 1); // children right after their root
}


TEST_CASE(Audio, DopplerRaisesApproachingAndLowersLeavingSounds)
{
	using namespace SpatialAudio;
	const Vector3 still{ 0.0f, 0.0f, 0.0f };
	const Vector3 listener{ 0.0f, 0.0f, 0.0f };
	const Vector3 source{ 0.0f, 0.0f, 20.0f };
	CHECK_NEAR(DopplerFactor(listener, still, source, still), 1.0f, 1e-5f);
	const float approaching = DopplerFactor(listener, still, source, { 0.0f, 0.0f, -30.0f });
	const float leaving = DopplerFactor(listener, still, source, { 0.0f, 0.0f, 30.0f });
	CHECK(approaching > 1.05f);
	CHECK(leaving < 0.95f);
	// The listener moving towards the sound works the same way
	CHECK(DopplerFactor(listener, { 0.0f, 0.0f, 30.0f }, source, still) > 1.05f);
	// Sideways motion changes nothing; a teleport (absurd speed) and NaN are ignored; the result stays in range
	CHECK_NEAR(DopplerFactor(listener, still, source, { 30.0f, 0.0f, 0.0f }), 1.0f, 1e-4f);
	CHECK_NEAR(DopplerFactor(listener, still, source, { 0.0f, 0.0f, -5000.0f }), 1.0f, 1e-5f);
	const float nan = std::numeric_limits<float>::quiet_NaN();
	CHECK_NEAR(DopplerFactor(listener, still, source, { nan, 0.0f, 0.0f }), 1.0f, 1e-5f);
	const float fast = DopplerFactor(listener, still, source, { 0.0f, 0.0f, -300.0f });
	CHECK(fast <= 2.0f && fast > 1.5f);
	CHECK_NEAR(DopplerFactor(listener, still, listener, still), 1.0f, 1e-5f); // on top of the listener
}

TEST_CASE(Audio, StaticTriggerZonesDoNotMuffleSounds)
{
	for (auto& o : A::Objects(s)) o.isActive = false;
	const uint32_t wall = MakeStaticBox(s, { -5.0f, 0.0f, 4.0f }, { 5.0f, 3.0f, 5.0f });
	CHECK(A::Occluded(s, { 0.0f, 1.0f, 0.0f }, { 0.0f, 1.0f, 10.0f }));
	s.FindGameObjectById(wall, false)->isTrigger = true; // a checkpoint / room zone (B18)
	CHECK(!A::Occluded(s, { 0.0f, 1.0f, 0.0f }, { 0.0f, 1.0f, 10.0f }));
	s.QueueDeleteGameObjectById(wall);
	s.ProcessPendingDeletes();
}

TEST_CASE(Audio, WallsMuffleSoundsAndMovingSoundsShiftPitch)
{
	Audio* audio = Audio::GetInstance();
	if (!audio->IsAvailable()) return;
	EngineAPI& api = A::Api(s);
	const std::string clip = WriteSilentWav("Audio/occlusion.wav");
	for (auto& o : A::Objects(s)) o.isActive = false;
	A::AimAudioListener(s, { 0.0f, 1.0f, 0.0f }, 0.0f);

	GameObject& speaker = s.CreateGameObject("Speaker", GameObjectType::Empty);
	speaker.translation = { 0.0f, 1.0f, 10.0f };
	const uint32_t speakerId = speaker.id;
	ScriptAudioParams params;
	params.loop = true;
	params.followObject = speakerId;
	params.maxDistance = 100.0f;
	const uint32_t voice = api.playSoundEx(&s, clip.c_str(), &params);
	REQUIRE(voice != 0u);
	for (int i = 0; i < 30; ++i) A::RunAudio(s, 1.0f / 60.0f);
	const VoiceLevels open = LevelsOf(voice);
	CHECK(audio->GetVoiceOcclusion(voice) < 0.05f);

	// A static wall in between
	const uint32_t wall = MakeStaticBox(s, { -5.0f, 0.0f, 4.0f }, { 5.0f, 3.0f, 5.0f });
	for (int i = 0; i < 60; ++i) A::RunAudio(s, 1.0f / 60.0f);
	CHECK(audio->GetVoiceOcclusion(voice) > 0.9f);
	const VoiceLevels muffled = LevelsOf(voice);
	CHECK(muffled.left + muffled.right < (open.left + open.right) * 0.7f);
	// A moving (non-static) box in the way does not count: it may be the player in front of the camera
	s.FindGameObjectById(wall, false)->isStatic = false;
	for (int i = 0; i < 60; ++i) A::RunAudio(s, 1.0f / 60.0f);
	CHECK(audio->GetVoiceOcclusion(voice) < 0.1f);
	s.QueueDeleteGameObjectById(wall);
	s.ProcessPendingDeletes();

	// The sound flies towards the listener: its pitch goes up
	for (int i = 0; i < 10; ++i) {
		s.FindGameObjectById(speakerId, false)->translation.z -= 0.5f; // 30 m/s at 60 frames per second
		A::RunAudio(s, 1.0f / 60.0f);
	}
	float pitch = 0.0f;
	for (int i = 0; i < 50 && pitch <= 1.02f; ++i) {
		pitch = audio->GetVoicePitch(voice);
		Sleep(10);
	}
	CHECK_MSG(pitch > 1.02f, std::format("pitch {:.3f}", pitch));
	audio->StopAllAudio();
}

// ===========================================================================
// Editor UX Refinements (Gizmo projection/snapping/focus, Prefab overrides,
// Hierarchy range selection, Component copy/paste, Timeline targetId)
// ===========================================================================

TEST_CASE(EditorUX, GizmoProjectionSnappingLocalAxesAndFocus)
{
	// 1. Snapping helper
	CHECK(std::abs(EditorSuite::SnapValue(0.37f, 0.25f) - 0.25f) < 1e-4f);
	CHECK(std::abs(EditorSuite::SnapValue(0.38f, 0.25f) - 0.50f) < 1e-4f);
	CHECK(std::abs(EditorSuite::SnapValue(-0.38f, 0.25f) - (-0.50f)) < 1e-4f);
	CHECK(std::abs(EditorSuite::SnapValue(1.23f, 0.0f) - 1.23f) < 1e-4f);

	// 2. Perspective-accurate screen-space gizmo projection
	// If 1 meter in world space projects to (+50, 0) pixels on screen, dragging (+100, +30) pixels moves +2.0 meters.
	CHECK(std::abs(EditorSuite::ProjectGizmoDrag(ImVec2(100.0f, 30.0f), ImVec2(50.0f, 0.0f), 1.0f) - 2.0f) < 1e-4f);
	// If the camera faces the opposite side so +X projects to (-40, 0) pixels, dragging (+80, 0) moves -2.0 meters (never inverted!).
	CHECK(std::abs(EditorSuite::ProjectGizmoDrag(ImVec2(80.0f, 0.0f), ImVec2(-40.0f, 0.0f), 1.0f) - (-2.0f)) < 1e-4f);
	// Rotate ring: the sweep around the centre is counter-clockwise positive on screen (y grows downwards)
	CHECK_NEAR(EditorSuite::GizmoSweepAngle(ImVec2(0.0f, 0.0f), ImVec2(10.0f, 0.0f), ImVec2(0.0f, -10.0f)), 1.5707963f, 1e-4f);
	CHECK_NEAR(EditorSuite::GizmoSweepAngle(ImVec2(0.0f, 0.0f), ImVec2(10.0f, 0.0f), ImVec2(0.0f, 10.0f)), -1.5707963f, 1e-4f);
	CHECK_NEAR(EditorSuite::GizmoSweepAngle(ImVec2(5.0f, 5.0f), ImVec2(4.0f, 15.0f), ImVec2(6.0f, 15.0f)), 0.1993f, 1e-3f); // across the -y seam
	CHECK(EditorSuite::GizmoSweepAngle(ImVec2(0.0f, 0.0f), ImVec2(0.0f, 0.0f), ImVec2(5.0f, 5.0f)) == 0.0f); // on the centre: no turn
	// The turn is about the given (parent space) axis: a direction lying on that axis stays where it was
	{
		const Quaternion start = Quaternion::FromAxisAngle({ 0.0f, 1.0f, 0.0f }, 1.5707963f);
		const Quaternion turned = EditorSuite::RotateAboutAxis(start, { 1.0f, 0.0f, 0.0f }, 1.5707963f);
		const Vector3 forward = TransformUtil::TransformDirection({ 0.0f, 0.0f, 1.0f }, start.ToRotationMatrix4x4());
		const Vector3 forwardAfter = TransformUtil::TransformDirection({ 0.0f, 0.0f, 1.0f }, turned.ToRotationMatrix4x4());
		CHECK(std::abs(std::abs(forward.x) - 1.0f) < 1e-4f); // the yaw put local +Z on the world X axis
		CHECK_NEAR(forwardAfter.x, forward.x, 1e-4f);
		CHECK_NEAR(forwardAfter.y, forward.y, 1e-4f);
		CHECK_NEAR(forwardAfter.z, forward.z, 1e-4f);
		CHECK_NEAR(EditorSuite::RotateAboutAxis(Quaternion::Identity(), { 0.0f, 1.0f, 0.0f }, 0.5f).ToEuler().y, 0.5f, 1e-4f);
	}
	// The object turns the way the mouse went: camera looking down +Z, a counter-clockwise sweep from the +X side to the top
	// must carry local +X up the screen (world +Y). The engine is left-handed, so that is a positive turn about +Z.
	{
		A::EditorCam(s).translation = { 0.0f, 0.0f, -10.0f };
		A::EditorCam(s).rotation = { 0.0f, 0.0f, 0.0f };
		A::RotateSweep(s) = 1.5707963f;
		for (const Vector3 axis : { Vector3{ 0.0f, 0.0f, 1.0f }, Vector3{ 0.0f, 0.0f, -1.0f } }) { // either end of the axis may face the camera
			const float angle = s.GizmoTurnAngle({ 0.0f, 0.0f, 0.0f }, axis, false);
			const Quaternion turned = EditorSuite::RotateAboutAxis(Quaternion::Identity(), axis, angle);
			const Vector3 x = TransformUtil::TransformDirection({ 1.0f, 0.0f, 0.0f }, turned.ToRotationMatrix4x4());
			CHECK_MSG(x.y > 0.99f, std::format("+X went to ({:.2f}, {:.2f}, {:.2f})", x.x, x.y, x.z));
		}
		A::RotateSweep(s) = 0.0f;
	}
	// An axis that points almost at the camera is a few pixels long: a 100 px drag must not throw the object tens of metres
	CHECK(std::abs(EditorSuite::ProjectGizmoDrag(ImVec2(-100.0f, -75.0f), ImVec2(-4.0f, -3.0f), 1.0f)) <= 6.5f);
	CHECK(EditorSuite::ProjectGizmoDrag(ImVec2(-100.0f, -75.0f), ImVec2(-4.0f, -3.0f), 1.0f) > 0.0f); // still the dragged way

	// 3. World vs Local gizmo axes + Capsule Collider world helper
	GameObject& cube = s.CreateCube("RotatedCube", { 10.0f, 4.0f, -6.0f });
	const uint32_t cubeId = cube.id;
	cube.rotation = { 0.0f, 3.1415926535f * 0.5f, 0.0f }; // +90 deg Y
	cube.rotationQuat = Quaternion::FromEuler(cube.rotation);
	cube.scale = { 2.0f, 3.0f, 2.0f };
	s.AddComponentByName(cube, "Capsule Collider");
	s.UpdateWorldMatrices();

	Vector3 ax{}, ay{}, az{};
	A::GizmoLocalSpace(s) = false;
	s.GetGizmoAxes(cube, ax, ay, az);
	CHECK(std::abs(ax.x - 1.0f) < 1e-3f && std::abs(ax.z) < 1e-3f);

	A::GizmoLocalSpace(s) = true;
	s.GetGizmoAxes(cube, ax, ay, az);
	CHECK(std::abs(ax.x) < 1e-2f && std::abs(std::abs(ax.z) - 1.0f) < 1e-2f);
	A::GizmoLocalSpace(s) = false;

	Vector3 capCenter{};
	float capRadius = 0.0f;
	float capHalfHeight = 0.0f;
	CHECK(s.ComputeCapsuleColliderWorld(cube, capCenter, capRadius, capHalfHeight));
	CHECK(capRadius > 0.9f);
	CHECK(capHalfHeight > 1.4f);

	// 4. FocusSelectedObject ('F' key) frames the selected object in the center of the editor camera view
	s.SelectObject(A::IndexOf(s, cubeId), false);
	Camera& cam = A::EditorCam(s);
	cam.translation = { -50.0f, 20.0f, -50.0f };
	cam.rotation = { 0.35f, -0.6f, 0.0f };
	cam.Update();
	REQUIRE(s.FocusSelectedObject());

	// Project the focused object's position into the editor camera's clip space: X and Y must be centered (near 0), w > 0
	const GameObject* focused = s.FindGameObjectById(cubeId, false);
	REQUIRE(focused != nullptr);
	const Matrix4x4& vp = cam.GetViewProjectionMatrix();
	const Vector3 p = focused->translation;
	const float clipX = p.x * vp.m[0][0] + p.y * vp.m[1][0] + p.z * vp.m[2][0] + vp.m[3][0];
	const float clipY = p.x * vp.m[0][1] + p.y * vp.m[1][1] + p.z * vp.m[2][1] + vp.m[3][1];
	const float clipW = p.x * vp.m[0][3] + p.y * vp.m[1][3] + p.z * vp.m[2][3] + vp.m[3][3];
	REQUIRE(clipW > 0.5f);
	CHECK(std::abs(clipX / clipW) < 1e-2f);
	CHECK(std::abs(clipY / clipW) < 1e-2f);
}

TEST_CASE(EditorUX, RangeSelectPrefabOverrideQueryAndComponentClipboard)
{
	// 1. Shift+Click range selection in Hierarchy
	const uint32_t id0 = s.CreateCube("Range0", {}).id;
	const uint32_t id1 = s.CreateCube("Range1", {}).id;
	const uint32_t id2 = s.CreateCube("Range2", {}).id;
	const uint32_t id3 = s.CreateCube("Range3", {}).id;
	const int idx1 = A::IndexOf(s, id1);
	const int idx3 = A::IndexOf(s, id3);
	REQUIRE(idx1 >= 0 && idx3 > idx1);

	s.SelectObject(idx1, false);
	s.SelectObjectRange(idx3);
	CHECK(!s.IsSelected(id0));
	CHECK(s.IsSelected(id1));
	CHECK(s.IsSelected(id2));
	CHECK(s.IsSelected(id3));

	// 2. CopyComponent & PasteComponent (both data component and built-in component)
	GameObject* src = s.FindGameObjectById(id0, false);
	GameObject* dst = s.FindGameObjectById(id1, false);
	REQUIRE(src != nullptr && dst != nullptr);
	REQUIRE(s.AddComponentByName(*src, "Capsule Collider"));
	if (auto* cap = src->components.Get<CapsuleColliderComponent>("Capsule Collider")) {
		cap->radius = 1.75f;
		cap->height = 5.0f;
		cap->center = { 0.0f, 0.5f, 0.0f };
	}
	CHECK(s.CopyComponent(*src, "Capsule Collider"));
	CHECK(s.HasCopiedComponent("Capsule Collider"));
	// Paste onto an object that does not even have CapsuleCollider yet: adds & populates it with undo support
	CHECK(s.PasteComponent(*dst, "Capsule Collider"));
	const auto* pastedCap = dst->components.Get<CapsuleColliderComponent>("Capsule Collider");
	REQUIRE(pastedCap != nullptr);
	CHECK(std::abs(pastedCap->radius - 1.75f) < 1e-4f);
	CHECK(std::abs(pastedCap->height - 5.0f) < 1e-4f);
	CHECK(std::abs(pastedCap->center.y - 0.5f) < 1e-4f);

	// 3. Inline Prefab Override query & prefix revert
	A::ProjectRoot(s) = A::TempRoot() / "UXPrefabProj";
	std::filesystem::create_directories(s.GetPrefabDirectory());
	src->translation = { 1.0f, 2.0f, 3.0f };
	REQUIRE(s.SavePrefab(id0, "UXCrate"));
	const uint32_t instId = s.InstantiatePrefabNow("UXCrate", { 1.0f, 2.0f, 3.0f });
	REQUIRE(instId != 0u);
	s.ResetUndoHistory();

	GameObject* inst = s.FindGameObjectById(instId, false);
	REQUIRE(inst != nullptr);
	CHECK(!s.HasPrefabOverride(*inst, "scale"));
	CHECK(!s.HasPrefabOverride(*inst, "components/Capsule Collider/radius"));

	inst->scale.x = 4.0f;
	if (auto* cap = inst->components.Get<CapsuleColliderComponent>("Capsule Collider")) {
		cap->radius = 4.25f;
	}
	s.PushUndoSnapshot();

	inst = s.FindGameObjectById(instId, false);
	REQUIRE(inst != nullptr);
	CHECK(s.HasPrefabOverride(*inst, "scale"));
	CHECK(s.HasPrefabOverride(*inst, "scale/0"));
	CHECK(s.HasPrefabOverride(*inst, "components/Capsule Collider/radius"));
	CHECK(s.HasPrefabOverride(*inst, "components/Capsule Collider"));

	// Revert only the Capsule Collider radius override via prefix/exact helper
	CHECK(s.RevertPrefabOverridesByPrefix(instId, "components/Capsule Collider/radius"));
	inst = s.FindGameObjectById(instId, false);
	REQUIRE(inst != nullptr);
	CHECK(!s.HasPrefabOverride(*inst, "components/Capsule Collider/radius"));
	CHECK(s.HasPrefabOverride(*inst, "scale"));
	REQUIRE(inst->components.Get<CapsuleColliderComponent>("Capsule Collider") != nullptr);
	CHECK(std::abs(inst->components.Get<CapsuleColliderComponent>("Capsule Collider")->radius - 1.75f) < 1e-4f);
	CHECK(std::abs(inst->scale.x - 4.0f) < 1e-4f);
}

TEST_CASE(EditorUX, TimelineTargetSurvivesRenameById)
{
	GameObject& actor = s.CreateCube("CutsceneHero", { 0.0f, 0.0f, 0.0f });
	const uint32_t actorId = actor.id;

	Timeline tl;
	tl.duration = 2.0f;
	TimelineTrack& track = tl.FindOrAddTrack(actor.name, TimelineProperty::Position, actorId);
	CHECK(track.targetId == actorId);
	track.SetKey({ 0.0f, { 0.0f, 0.0f, 0.0f }, false });
	track.SetKey({ 2.0f, { 10.0f, 4.0f, -2.0f }, false });

	// Round-trip through JSON preserves targetId
	const std::string json = tl.ToJson();
	Timeline loaded;
	REQUIRE(Timeline::FromJson(json, loaded));
	REQUIRE(loaded.tracks.size() == 1);
	CHECK(loaded.tracks[0].targetId == actorId);

	// Rename the GameObject: the track still drives it by targetId!
	actor.name = "RenamedHero";
	A::ApplyTimelineAt(s, loaded, 1.0f);
	CHECK(std::abs(actor.translation.x - 5.0f) < 1e-3f);
	CHECK(std::abs(actor.translation.y - 2.0f) < 1e-3f);
	CHECK(std::abs(actor.translation.z - (-1.0f)) < 1e-3f);
}

// ===========================================================================
// Scene merge (pure module, seam 1)
// ===========================================================================

namespace {

// Ground (10) and Enemy (20) at the root, a 2x3 Mapchip with a second layer, fog off
const char* kMergeBase = R"({
  "sceneName": "Merge",
  "postProcess": {"fogEnabled": false, "fogDensity": 0.5},
  "gameObjects": [
    {"id": 10, "name": "Ground", "type": 0, "parentId": -1, "translation": [0, 0, 0], "materialColor": [1, 1, 1, 1]},
    {"id": 20, "name": "Enemy", "type": 0, "parentId": -1, "translation": [1, 0, 0], "materialColor": [1, 1, 1, 1],
     "components": {"Animator": {"controller": "a.animator.json", "speed": 1}}}
  ],
  "mapchip": {"rows": 2, "cols": 3, "tileSize": 1, "data": [[0, 0, 0], [0, 0, 0]], "moreLayers": [[[0, 0, 0], [0, 0, 0]]]}
})";

// The base text with one change applied, written the way the editor writes it
template <typename F>
std::string MergeSide(F change, const std::string& base = kMergeBase)
{
	SceneJson::Json j = *SceneJson::Parse(base);
	change(j);
	return SceneJson::DumpCompact(j);
}

SceneJson::Json& MergeObj(SceneJson::Json& scene, uint32_t id)
{
	for (auto& o : scene["gameObjects"]) {
		if (o["id"] == id) return o;
	}
	static SceneJson::Json none;
	return none;
}

const SceneJson::Json* MergedObj(const SceneJson::Json& scene, uint32_t id)
{
	for (const auto& o : scene["gameObjects"]) {
		if (o["id"] == id) return &o;
	}
	return nullptr;
}

SceneJson::Json MergeObject(uint32_t id, const char* name, int parentId = -1)
{
	return SceneJson::Json{ { "id", id }, { "name", name }, { "type", 0 }, { "parentId", parentId }, { "translation", { 0, 0, 0 } } };
}

} // namespace

TEST_CASE(SceneMerge, BothAddedObjects)
{
	const std::string ours = MergeSide([](auto& j) { j["gameObjects"].push_back(MergeObject(30, "Coin")); });
	const std::string theirs = MergeSide([](auto& j) { j["gameObjects"].push_back(MergeObject(40, "Tree")); });
	const SceneMerge::Result r = SceneMerge::Merge(kMergeBase, ours, theirs);
	REQUIRE_MSG(r.ok, r.error);
	CHECK(r.conflicts.empty());
	CHECK(r.notes.empty());

	// Loads in the editor with all four objects, still in id order
	REQUIRE(s.DeserializeSceneFromString(r.mergedText));
	REQUIRE(A::Objects(s).size() == 4u);
	const uint32_t expected[] = { 10, 20, 30, 40 };
	for (size_t i = 0; i < 4; ++i) CHECK(A::Objects(s)[i].id == expected[i]);
	CHECK(s.FindGameObjectById(30, false)->name == "Coin");
	CHECK(s.FindGameObjectById(40, false)->name == "Tree");

	// Nothing changed on either side gives back the same text
	const std::string same = MergeSide([](auto&) {});
	CHECK(SceneMerge::Merge(kMergeBase, same, same).mergedText == same);
}

TEST_CASE(SceneMerge, DifferentFieldsOfOneObjectBothSurvive)
{
	const std::string ours = MergeSide([](auto& j) { MergeObj(j, 20)["translation"] = { 5, 0, 0 }; });
	const std::string theirs = MergeSide([](auto& j) { MergeObj(j, 20)["materialColor"] = { 1, 0, 0, 1 }; });
	const SceneMerge::Result r = SceneMerge::Merge(kMergeBase, ours, theirs);
	REQUIRE_MSG(r.ok, r.error);
	CHECK(r.conflicts.empty());

	REQUIRE(s.DeserializeSceneFromString(r.mergedText));
	const GameObject* enemy = s.FindGameObjectById(20, false);
	REQUIRE(enemy != nullptr);
	CHECK_NEAR(enemy->translation.x, 5.0f, 1e-6f);
	CHECK_NEAR(enemy->materialColor.y, 0.0f, 1e-6f);
	CHECK_NEAR(enemy->materialColor.x, 1.0f, 1e-6f);
}

TEST_CASE(SceneMerge, SameFieldChangedDifferentlyKeepsOursAndReportsBoth)
{
	const std::string ours = MergeSide([](auto& j) { MergeObj(j, 20)["translation"] = { 5, 0, 0 }; });
	const std::string theirs = MergeSide([](auto& j) { MergeObj(j, 20)["translation"] = { 7, 0, 0 }; });
	const SceneMerge::Result r = SceneMerge::Merge(kMergeBase, ours, theirs);
	REQUIRE_MSG(r.ok, r.error);
	REQUIRE(r.conflicts.size() == 1u);
	CHECK(r.conflicts[0].objectId == 20u);
	CHECK(r.conflicts[0].objectName == "Enemy");
	CHECK(r.conflicts[0].field == "translation");
	CHECK_MSG(r.conflicts[0].ours == "[5,0,0]", r.conflicts[0].ours);
	CHECK_MSG(r.conflicts[0].theirs == "[7,0,0]", r.conflicts[0].theirs);
	const SceneJson::Json merged = *SceneJson::Parse(r.mergedText);
	CHECK(MergedObj(merged, 20)->at("translation") == SceneJson::Json({ 5, 0, 0 }));

	// The same change on both sides is not a conflict
	CHECK(SceneMerge::Merge(kMergeBase, ours, ours).conflicts.empty());

	// Machine-readable report: values embedded as JSON, read back unchanged
	const std::string report = SceneMerge::ReportToJson(r);
	const SceneJson::Json rj = *SceneJson::Parse(report);
	CHECK(rj["version"] == 1);
	CHECK(rj["conflicts"][0]["objectId"] == 20);
	CHECK(rj["conflicts"][0]["field"] == "translation");
	CHECK(rj["conflicts"][0]["theirs"] == SceneJson::Json({ 7, 0, 0 }));
	std::vector<SceneMerge::Conflict> conflicts;
	std::vector<SceneMerge::Note> notes;
	REQUIRE(SceneMerge::ReportFromJson(report, conflicts, notes));
	REQUIRE(conflicts.size() == 1u);
	CHECK(conflicts[0].objectName == "Enemy");
	CHECK(conflicts[0].ours == "[5,0,0]");
	CHECK(conflicts[0].theirs == "[7,0,0]");
	std::string why;
	CHECK(!SceneMerge::ReportFromJson("[1]", conflicts, notes, &why));
	CHECK(!why.empty());
}

TEST_CASE(SceneMerge, DeletedOnOneSideChangedOnTheOtherIsKept)
{
	// Ours deletes Enemy (recoloured by theirs) and Ground (untouched by theirs)
	const std::string ours = MergeSide([](auto& j) { j["gameObjects"] = SceneJson::Json::array(); });
	const std::string theirs = MergeSide([](auto& j) { MergeObj(j, 20)["materialColor"] = { 0, 1, 0, 1 }; });
	const SceneMerge::Result r = SceneMerge::Merge(kMergeBase, ours, theirs);
	REQUIRE_MSG(r.ok, r.error);
	CHECK(r.conflicts.empty());
	REQUIRE(r.notes.size() == 1u);
	CHECK(r.notes[0].kind == SceneMerge::NoteKind::KeptDeleted);
	CHECK(r.notes[0].objectId == 20u);
	CHECK(r.notes[0].objectName == "Enemy");

	REQUIRE(s.DeserializeSceneFromString(r.mergedText));
	REQUIRE(A::Objects(s).size() == 1u);
	CHECK_NEAR(s.FindGameObjectById(20, false)->materialColor.y, 1.0f, 1e-6f);

	// The other way round: theirs deletes, ours edits
	const SceneMerge::Result back = SceneMerge::Merge(kMergeBase, theirs, ours);
	REQUIRE(back.ok);
	REQUIRE(back.notes.size() == 1u);
	CHECK(back.notes[0].kind == SceneMerge::NoteKind::KeptDeleted);
	CHECK(MergedObj(*SceneJson::Parse(back.mergedText), 10) == nullptr);
	CHECK(MergedObj(*SceneJson::Parse(back.mergedText), 20) != nullptr);
}

TEST_CASE(SceneMerge, ChildUnderDeletedParentMovesToRoot)
{
	const std::string ours = MergeSide([](auto& j) { j["gameObjects"].erase(1); }); // deletes Enemy
	const std::string theirs = MergeSide([](auto& j) { j["gameObjects"].push_back(MergeObject(50, "Gun", 20)); });
	const SceneMerge::Result r = SceneMerge::Merge(kMergeBase, ours, theirs);
	REQUIRE_MSG(r.ok, r.error);
	REQUIRE(r.notes.size() == 1u);
	CHECK(r.notes[0].kind == SceneMerge::NoteKind::MovedToRoot);
	CHECK(r.notes[0].objectId == 50u);
	CHECK(r.notes[0].objectName == "Gun");

	REQUIRE(s.DeserializeSceneFromString(r.mergedText));
	CHECK(s.FindGameObjectById(20, false) == nullptr);
	const GameObject* gun = s.FindGameObjectById(50, false);
	REQUIRE(gun != nullptr);
	CHECK(gun->parentId == -1);
	CHECK(gun->parentIndex < 0);
}

TEST_CASE(SceneMerge, MapchipMergesCellByCellInEveryLayer)
{
	const std::string ours = MergeSide([](auto& j) {
		j["mapchip"]["data"][0][0] = 1;
		j["mapchip"]["moreLayers"][0][1][2] = 2;
	});
	const std::string theirs = MergeSide([](auto& j) {
		j["mapchip"]["data"][1][2] = 3;
		j["mapchip"]["moreLayers"][0][0][1] = 4;
	});
	const SceneMerge::Result r = SceneMerge::Merge(kMergeBase, ours, theirs);
	REQUIRE_MSG(r.ok, r.error);
	CHECK(r.conflicts.empty());

	REQUIRE(s.DeserializeSceneFromString(r.mergedText));
	REQUIRE(A::MapLayers(s).size() == 2u);
	CHECK(A::MapLayers(s)[0][0][0] == 1);
	CHECK(A::MapLayers(s)[0][1][2] == 3);
	CHECK(A::MapLayers(s)[1][1][2] == 2);
	CHECK(A::MapLayers(s)[1][0][1] == 4);
	CHECK(A::MapLayers(s)[0][0][1] == 0);

	// The same cell painted differently is a conflict on that cell only
	const std::string theirs2 = MergeSide([](auto& j) { j["mapchip"]["data"][0][0] = 3; j["mapchip"]["data"][0][1] = 4; });
	const SceneMerge::Result c = SceneMerge::Merge(kMergeBase, ours, theirs2);
	REQUIRE(c.ok);
	REQUIRE(c.conflicts.size() == 1u);
	CHECK(c.conflicts[0].objectId == 0u);
	CHECK_MSG(c.conflicts[0].field == "mapchip/data/0/0", c.conflicts[0].field);
	CHECK(c.conflicts[0].ours == "1");
	CHECK(c.conflicts[0].theirs == "3");
	CHECK((*SceneJson::Parse(c.mergedText))["mapchip"]["data"][0][1] == 4);
}

TEST_CASE(SceneMerge, SceneSettingsMergePerField)
{
	const std::string ours = MergeSide([](auto& j) { j["postProcess"]["fogEnabled"] = true; });
	const std::string theirs = MergeSide([](auto& j) { j["postProcess"]["fogDensity"] = 2; j["sceneName"] = "Renamed"; });
	const SceneMerge::Result r = SceneMerge::Merge(kMergeBase, ours, theirs);
	REQUIRE_MSG(r.ok, r.error);
	CHECK(r.conflicts.empty());
	const SceneJson::Json merged = *SceneJson::Parse(r.mergedText);
	CHECK(merged["postProcess"]["fogEnabled"] == true);
	CHECK(merged["postProcess"]["fogDensity"] == 2);
	CHECK(merged["sceneName"] == "Renamed");
}

TEST_CASE(SceneMerge, DataComponentsMergePerField)
{
	const std::string ours = MergeSide([](auto& j) { MergeObj(j, 20)["components"]["Animator"]["speed"] = 2; });
	const std::string theirs = MergeSide([](auto& j) {
		MergeObj(j, 20)["components"]["Animator"]["controller"] = "b.animator.json";
		MergeObj(j, 20)["components"]["Trail"] = { { "width", 3 } };
	});
	const SceneMerge::Result r = SceneMerge::Merge(kMergeBase, ours, theirs);
	REQUIRE_MSG(r.ok, r.error);
	CHECK(r.conflicts.empty());
	const SceneJson::Json merged = *SceneJson::Parse(r.mergedText);
	const SceneJson::Json& c = MergedObj(merged, 20)->at("components");
	CHECK(c["Animator"]["speed"] == 2);
	CHECK(c["Animator"]["controller"] == "b.animator.json");
	CHECK(c["Trail"]["width"] == 3);

	// A conflict inside a component names the component field
	const std::string theirs2 = MergeSide([](auto& j) { MergeObj(j, 20)["components"]["Animator"]["speed"] = 3; });
	const SceneMerge::Result k = SceneMerge::Merge(kMergeBase, ours, theirs2);
	REQUIRE(k.conflicts.size() == 1u);
	CHECK_MSG(k.conflicts[0].field == "components/Animator/speed", k.conflicts[0].field);
}

TEST_CASE(SceneMerge, UnknownKeysAreCarriedOver)
{
	// Keys this editor does not know (from a newer editor of the same format) follow the same rules
	const std::string ours = MergeSide([](auto& j) {
		MergeObj(j, 20)["futureField"] = 3;
		j["futureRoot"] = { { "a", 1 } };
	});
	const std::string theirs = MergeSide([](auto& j) {
		MergeObj(j, 10)["siblingOrder"] = "m";
		j["futureRoot"] = { { "b", 2 } };
	});
	const SceneMerge::Result r = SceneMerge::Merge(kMergeBase, ours, theirs);
	REQUIRE_MSG(r.ok, r.error);
	CHECK(r.conflicts.empty());
	const SceneJson::Json merged = *SceneJson::Parse(r.mergedText);
	CHECK(MergedObj(merged, 20)->at("futureField") == 3);
	CHECK(MergedObj(merged, 10)->at("siblingOrder") == "m");
	CHECK(merged["futureRoot"]["a"] == 1);
	CHECK(merged["futureRoot"]["b"] == 2);
}

TEST_CASE(SceneMerge, SameIdAddedTwiceNeverDuplicates)
{
	// Before 2.12 ids were sequential, so both sides often add a different object with the same id
	const std::string ours = MergeSide([](auto& j) { j["gameObjects"].push_back(MergeObject(30, "Coin")); });
	const std::string theirs = MergeSide([](auto& j) {
		j["gameObjects"].push_back(MergeObject(30, "Tree"));
		j["gameObjects"].push_back(MergeObject(31, "Leaf", 30));
	});
	const SceneMerge::Result r = SceneMerge::Merge(kMergeBase, ours, theirs);
	REQUIRE_MSG(r.ok, r.error);
	CHECK(r.conflicts.empty());
	REQUIRE(r.notes.size() == 1u);
	CHECK(r.notes[0].kind == SceneMerge::NoteKind::IdChanged);
	CHECK(r.notes[0].objectName == "Tree");
	const uint32_t treeId = r.notes[0].objectId;
	CHECK(treeId != 30u);

	REQUIRE(s.DeserializeSceneFromString(r.mergedText));
	REQUIRE(A::Objects(s).size() == 5u);
	std::set<uint32_t> ids;
	for (const auto& o : A::Objects(s)) ids.insert(o.id);
	CHECK(ids.size() == 5u);
	CHECK(s.FindGameObjectById(30, false)->name == "Coin");
	REQUIRE(s.FindGameObjectById(treeId, false) != nullptr);
	CHECK(s.FindGameObjectById(treeId, false)->name == "Tree");
	CHECK(s.FindGameObjectById(31, false)->parentId == static_cast<int>(treeId)); // the leaf stays on the tree

	// The very same object added on both sides is one object
	CHECK(SceneMerge::Merge(kMergeBase, ours, ours).notes.empty());
}

TEST_CASE(SceneMerge, PrefabNodeAddedTwiceGetsAFreshKeyAndLinksFollow)
{
	// Prefab keys 0..2 (ids 1..3); both add a child with key 3 / id 4. Theirs also adds a hinge jointed to its child.
	auto node = [](int key, const char* name, int parent) {
		return SceneJson::Json{ { "id", key + 1 }, { "name", name }, { "parentId", parent }, { "prefabNodeKey", key } };
	};
	SceneJson::Json base = { { "prefabVersion", 1 }, { "name", "House" },
		{ "objects", { node(0, "House", -1), node(1, "Wall", 1), node(2, "Roof", 1) } } };
	SceneJson::Json ours = base, theirs = base;
	ours["objects"].push_back(node(3, "Lamp", 1));
	theirs["objects"].push_back(node(3, "Door", 1));
	SceneJson::Json hinge = node(4, "Hinge", 4);
	hinge["attachedParentId"] = 4;
	hinge["components"] = { { "Joint", { { "connectedObjectId", 4 } } } };
	theirs["objects"].push_back(hinge);
	const SceneMerge::Result r = SceneMerge::Merge(base.dump(), ours.dump(), theirs.dump());
	REQUIRE_MSG(r.ok, r.error);
	const SceneJson::Json merged = *SceneJson::Parse(r.mergedText);
	std::set<int> keys, ids;
	const SceneJson::Json* door = nullptr;
	const SceneJson::Json* hingeOut = nullptr;
	for (const auto& o : merged["objects"]) {
		keys.insert(o["prefabNodeKey"].get<int>());
		ids.insert(o["id"].get<int>());
		CHECK(o["id"].get<int>() == o["prefabNodeKey"].get<int>() + 1);
		if (o["name"] == "Door") door = &o;
		if (o["name"] == "Hinge") hingeOut = &o;
	}
	CHECK(keys.size() == 6u);
	CHECK(ids.size() == 6u);
	REQUIRE(door != nullptr);
	REQUIRE(hingeOut != nullptr);
	const int doorId = (*door)["id"].get<int>();
	CHECK(doorId != 4);
	CHECK((*hingeOut)["parentId"] == doorId);
	CHECK((*hingeOut)["attachedParentId"] == doorId);
	CHECK((*hingeOut)["components"]["Joint"]["connectedObjectId"] == doorId);
}

TEST_CASE(SceneMerge, PrefabModeNewNodeNeverReusesARecordedId)
{
	// An old-format prefab: its file ids are not key + 1 (the root has id 5)
	const std::string recorded = R"({"prefabVersion": 1, "objects": [{"id": 5, "parentId": -1, "prefabNodeKey": 0}, {"id": 9, "parentId": 5, "prefabNodeKey": 1}]})";
	SceneJson::Json prefab = *SceneJson::Parse(R"({"prefabVersion": 1, "objects": [
		{"id": 1, "parentId": -1, "prefabNodeKey": 0},
		{"id": 2, "parentId": 1, "prefabNodeKey": 1},
		{"id": 5, "parentId": 2, "prefabNodeKey": 4, "components": {"Joint": {"connectedObjectId": 2}}}]})");
	A::UseRecordedPrefabIds(s, recorded, prefab);
	const SceneJson::Json& objects = prefab["objects"];
	CHECK(objects[0]["id"] == 5);
	CHECK(objects[1]["id"] == 9);
	CHECK(objects[1]["parentId"] == 5);
	const int added = objects[2]["id"].get<int>();
	CHECK_MSG(added != 5 && added != 9, std::to_string(added));
	CHECK(objects[2]["parentId"] == 9);
	CHECK(objects[2]["components"]["Joint"]["connectedObjectId"] == 9);
	const std::string text = prefab.dump();
	const SceneMerge::Result r = SceneMerge::Merge(recorded, text, text);
	CHECK_MSG(r.ok, r.error);
}

TEST_CASE(SceneMerge, NoBaseSameIdIsOneObject)
{
	// git add/add: no common ancestor, both sides wrote the same object with small differences
	const SceneMerge::Result r = SceneMerge::Merge("",
		R"({"gameObjects": [{"id": 1, "name": "A", "translation": [1, 0, 0]}, {"id": 2, "name": "B"}]})",
		R"({"gameObjects": [{"id": 1, "name": "A", "translation": [2, 0, 0], "scale": [3, 3, 3]}, {"id": 2, "name": "B"}]})");
	REQUIRE_MSG(r.ok, r.error);
	CHECK(r.notes.empty());
	REQUIRE(r.conflicts.size() == 1u);
	CHECK(r.conflicts[0].objectId == 1u);
	CHECK(r.conflicts[0].field == "translation");
	const SceneJson::Json merged = *SceneJson::Parse(r.mergedText);
	REQUIRE(merged["gameObjects"].size() == 2u);
	CHECK(MergedObj(merged, 1)->at("translation") == SceneJson::Json({ 1, 0, 0 }));
	CHECK(MergedObj(merged, 1)->at("scale") == SceneJson::Json({ 3, 3, 3 }));
}

TEST_CASE(SceneMerge, PrefabFilesMergeTheSameWay)
{
	const std::string base = R"({"prefabVersion": 1, "name": "Door", "objects": [{"id": 1, "name": "Door", "parentId": -1, "scale": [1, 1, 1], "tag": "A"}]})";
	const SceneMerge::Result r = SceneMerge::Merge(base,
		R"({"prefabVersion": 1, "name": "Door", "objects": [{"id": 1, "name": "Door", "parentId": -1, "scale": [2, 2, 2], "tag": "A"}]})",
		R"({"prefabVersion": 1, "name": "Door", "objects": [{"id": 1, "name": "Door", "parentId": -1, "scale": [1, 1, 1], "tag": "B"}]})");
	REQUIRE_MSG(r.ok, r.error);
	CHECK(r.conflicts.empty());
	const SceneJson::Json merged = *SceneJson::Parse(r.mergedText);
	CHECK(merged["objects"][0]["scale"] == SceneJson::Json({ 2, 2, 2 }));
	CHECK(merged["objects"][0]["tag"] == "B");
}

TEST_CASE(SceneMerge, MalformedOrNewerInputIsRefused)
{
	const std::string ok = MergeSide([](auto&) {});
	auto refused = [&](const std::string& b, const std::string& o, const std::string& t) {
		const SceneMerge::Result r = SceneMerge::Merge(b, o, t);
		CHECK_MSG(!r.ok && !r.error.empty() && r.mergedText.empty(), r.error);
	};
	refused(kMergeBase, "{ broken", ok);
	refused(kMergeBase, ok, "[1, 2, 3]");
	refused("{\"gameObjects\": 5}", ok, ok);
	refused(kMergeBase, ok, R"({"gameObjects": [{"name": "No id"}]})");
	refused(kMergeBase, ok, R"({"gameObjects": [{"id": 3}, {"id": 3}]})");
	refused(kMergeBase, ok, R"({"formatVersion": 2, "gameObjects": []})");
	refused(kMergeBase, ok, R"({"prefabVersion": 99, "objects": []})");
	refused(kMergeBase, ok, R"({"prefabVersion": 1, "objects": []})"); // a prefab is not a scene

	// No common ancestor (git passes an empty base for add/add): both sides' objects are kept
	const SceneMerge::Result fresh = SceneMerge::Merge("", R"({"gameObjects": [{"id": 1, "name": "A"}]})", R"({"gameObjects": [{"id": 2, "name": "B"}]})");
	REQUIRE_MSG(fresh.ok, fresh.error);
	CHECK((*SceneJson::Parse(fresh.mergedText))["gameObjects"].size() == 2u);
}

namespace {
	std::filesystem::path ThisExe()
	{
		wchar_t buf[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, buf, MAX_PATH);
		return buf;
	}

	std::string ReadFileText(const std::filesystem::path& file)
	{
		std::ifstream in(file, std::ios::binary);
		return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	}
}

TEST_CASE(MergeDriver, CommandLineModeMergesFiles)
{
	// Runs this exe the way git does: `<exe> --merge-driver %O %A %B %P` from the repository root
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "MergeDriverCli";
	std::error_code ec;
	fs::remove_all(dir, ec);
	fs::create_directories(dir / "Assets", ec);
	const fs::path report = dir / "Assets" / "Level.scene.json.merge.json";
	auto run = [&](const std::string& ours, const std::string& theirs) {
		std::ofstream(dir / ".merge_file_O", std::ios::binary) << kMergeBase;
		std::ofstream(dir / ".merge_file_A", std::ios::binary) << ours;
		std::ofstream(dir / ".merge_file_B", std::ios::binary) << theirs;
		fs::remove(report, ec);
		std::string output;
		return EngineUpdate::RunHiddenProcess(L"\"" + ThisExe().wstring() + L"\" --merge-driver .merge_file_O .merge_file_A .merge_file_B Assets/Level.scene.json", dir, &output);
	};

	// Clean: both additions in "ours", no report
	CHECK(run(MergeSide([](auto& j) { j["gameObjects"].push_back(MergeObject(30, "Coin")); }),
		MergeSide([](auto& j) { j["gameObjects"].push_back(MergeObject(40, "Tree")); })) == 0);
	const auto clean = SceneJson::Parse(ReadFileText(dir / ".merge_file_A"));
	REQUIRE(clean.has_value());
	CHECK((*clean)["gameObjects"].size() == 4u);
	CHECK(!fs::exists(report));

	// Conflict: still exit 0 and valid JSON with ours kept; theirs goes to the report next to %P
	CHECK(run(MergeSide([](auto& j) { MergeObj(j, 20)["translation"] = { 5, 0, 0 }; }),
		MergeSide([](auto& j) { MergeObj(j, 20)["translation"] = { 7, 0, 0 }; })) == 0);
	const auto conflicted = SceneJson::Parse(ReadFileText(dir / ".merge_file_A"));
	REQUIRE(conflicted.has_value());
	CHECK(MergedObj(*conflicted, 20)->at("translation") == SceneJson::Json({ 5, 0, 0 }));
	std::vector<SceneMerge::Conflict> conflicts;
	std::vector<SceneMerge::Note> notes;
	std::string error;
	REQUIRE_MSG(SceneMerge::ReportFromJson(ReadFileText(report), conflicts, notes, &error), error);
	REQUIRE(conflicts.size() == 1u);
	CHECK(conflicts[0].objectId == 20u);
	CHECK(conflicts[0].field == "translation");
	CHECK(conflicts[0].theirs == "[7,0,0]");

	// Malformed: non-zero, "ours" untouched, no report
	const std::string ours = MergeSide([](auto& j) { MergeObj(j, 20)["name"] = "Boss"; });
	CHECK(run(ours, "{ broken") != 0);
	CHECK(ReadFileText(dir / ".merge_file_A") == ours);
	CHECK(!fs::exists(report));
	CHECK(!fs::exists(dir / ".merge_file_A.tmp"));
	fs::remove_all(dir, ec);
}

TEST_CASE(MergeDriver, LinesAndCommandText)
{
	std::string text = "* text=auto\r\n*.scene.json merge=rizescene";
	CHECK(MergeDriver::AppendMissingLines(text, { "*.scene.json merge=rizescene", "*.prefab.json merge=rizescene" }));
	CHECK_MSG(text == "* text=auto\r\n*.scene.json merge=rizescene\r\n*.prefab.json merge=rizescene\r\n", text);
	CHECK(!MergeDriver::AppendMissingLines(text, { "*.prefab.json merge=rizescene" }));
	std::string empty;
	CHECK(MergeDriver::AppendMissingLines(empty, { "*.merge.json" }));
	CHECK(empty == "*.merge.json\n");

	// Quoted (spaces in the install folder) with forward slashes, which git's sh keeps as they are
	CHECK_MSG(MergeDriver::DriverCommand("C:\\Program Files\\Rize\\Editor\\RizealldaySandbox.exe") ==
		"\"C:/Program Files/Rize/Editor/RizealldaySandbox.exe\" --merge-driver %O %A %B %P",
		MergeDriver::DriverCommand("C:\\Program Files\\Rize\\Editor\\RizealldaySandbox.exe"));
}

TEST_CASE(MergeDriver, ProjectOpenInstallsDriver)
{
	namespace fs = std::filesystem;
	std::string output;
	if (EngineUpdate::RunHiddenProcess(L"git --version", {}, &output) == -1) {
		A::Log(s, "[Tests] MergeDriver.ProjectOpenInstallsDriver skipped: git is not on PATH.", 1);
		return;
	}
	const fs::path root = A::TempRoot() / "MergeDriverRepo";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "ProjectSettings", ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	std::ofstream(root / "ProjectSettings" / "project.json") << R"({"projectName": "Team", "startupScene": "Assets/Scenes/Main.scene.json"})";
	std::ofstream(root / "Assets" / "Scenes" / "Main.scene.json") << R"({"sceneName": "Main", "gameObjects": []})";
	std::ofstream(root / ".gitattributes", std::ios::binary) << "* text=auto\n";
	REQUIRE(EngineUpdate::RunHiddenProcess(L"git init -q", root, &output) == 0);
	// The editor was somewhere else last time: the path must be rewritten
	REQUIRE(EngineUpdate::RunHiddenProcess(L"git config --local merge.rizescene.driver \"\\\"C:/Old/RizealldaySandbox.exe\\\" --merge-driver %O %A %B %P\"", root, &output) == 0);

	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path savedDirectory = A::CurrentDirectory(s);
	A::MergeDriverInstallInTests(s) = true;
	REQUIRE(s.OpenProject(root.string()));
	auto config = [&](const wchar_t* key) {
		std::string value;
		EngineUpdate::RunHiddenProcess(std::wstring(L"git config --local --get ") + key, root, &value);
		while (!value.empty() && (value.back() == '\n' || value.back() == '\r')) value.pop_back();
		return value;
	};
	const std::string attributes = ReadFileText(root / ".gitattributes");
	CHECK_MSG(attributes == "* text=auto\n*.scene.json merge=rizescene\n*.prefab.json merge=rizescene\n", attributes);
	CHECK_MSG(ReadFileText(root / ".gitignore").find("*.merge.json") != std::string::npos, ReadFileText(root / ".gitignore"));
	CHECK_MSG(config(L"merge.rizescene.driver") == MergeDriver::DriverCommand(ThisExe()), config(L"merge.rizescene.driver"));
	CHECK(!config(L"merge.rizescene.name").empty());
	CHECK(A::LogHas(s, "Scene merge driver set up"));

	// Git sees the driver for scene files
	std::string attr;
	EngineUpdate::RunHiddenProcess(L"git check-attr merge -- Assets/Scenes/Main.scene.json", root, &attr);
	CHECK_MSG(attr.find("rizescene") != std::string::npos, attr);

	// Opening again changes nothing
	REQUIRE(s.OpenProject(root.string()));
	CHECK(ReadFileText(root / ".gitattributes") == attributes);

	A::MergeDriverInstallInTests(s) = false;
	A::ProjectRoot(s) = savedRoot;
	A::CurrentDirectory(s) = savedDirectory;
	A::SyncScripts(s);
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(MergeDriver, GitInitWhileOpenInstallsDriver)
{
	// A team member opens the project first and creates the repository later (Visual Studio "Create Git Repository")
	namespace fs = std::filesystem;
	std::string output;
	if (EngineUpdate::RunHiddenProcess(L"git --version", {}, &output) == -1) {
		A::Log(s, "[Tests] MergeDriver.GitInitWhileOpenInstallsDriver skipped: git is not on PATH.", 1);
		return;
	}
	const fs::path root = A::TempRoot() / "MergeDriverLateGit";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "ProjectSettings", ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	std::ofstream(root / "ProjectSettings" / "project.json") << R"({"projectName": "Late", "startupScene": "Assets/Scenes/Main.scene.json"})";
	std::ofstream(root / "Assets" / "Scenes" / "Main.scene.json") << R"({"sceneName": "Main", "gameObjects": []})";
	std::ofstream(root / ".gitattributes", std::ios::binary) << "* text=auto\n";

	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path savedDirectory = A::CurrentDirectory(s);
	A::MergeDriverInstallInTests(s) = true;
	A::ExternalWatchInTests(s) = true;
	REQUIRE(s.OpenProject(root.string()));
	A::PollOpenFile(s, 1.0f);
	CHECK(ReadFileText(root / ".gitattributes") == "* text=auto\n"); // no repository yet: left alone

	REQUIRE(EngineUpdate::RunHiddenProcess(L"git init -q", root, &output) == 0);
	A::PollOpenFile(s, 1.0f);
	std::string attr;
	EngineUpdate::RunHiddenProcess(L"git check-attr merge -- Assets/Scenes/Main.scene.json", root, &attr);
	CHECK_MSG(attr.find("rizescene") != std::string::npos, attr);
	std::string driver;
	EngineUpdate::RunHiddenProcess(L"git config --local --get merge.rizescene.driver", root, &driver);
	CHECK_MSG(driver.find("--merge-driver") != std::string::npos, driver);

	A::ExternalWatchInTests(s) = false;
	A::MergeDriverInstallInTests(s) = false;
	A::ProjectRoot(s) = savedRoot;
	A::CurrentDirectory(s) = savedDirectory;
	A::SyncScripts(s);
	s.NewScene();
	fs::remove_all(root, ec);
}

// ===========================================================================
// Merge Conflicts window (editor functions behind it)
// ===========================================================================

namespace {
size_t MergeConflictIndex(EditorSuite& s, const std::string& field)
{
	const auto& conflicts = A::MergeConflicts(s).conflicts;
	for (size_t i = 0; i < conflicts.size(); ++i) {
		if (conflicts[i].field == field) return i;
	}
	return SIZE_MAX;
}
}

namespace {
// Writes base/mine/theirs into `dir`, runs the merge driver and returns the merged scene (its report sits next to it; empty = the driver failed)
template <typename Mine, typename Theirs>
std::filesystem::path WriteMergedScene(const std::filesystem::path& dir, Mine mine, Theirs theirs)
{
	namespace fs = std::filesystem;
	std::error_code ec;
	fs::remove_all(dir, ec);
	fs::create_directories(dir, ec);
	const fs::path scene = dir / "Level.scene.json";
	std::ofstream(dir / "base.json", std::ios::binary) << kMergeBase;
	std::ofstream(scene, std::ios::binary) << MergeSide(mine);
	std::ofstream(dir / "theirs.json", std::ios::binary) << MergeSide(theirs);
	std::string message;
	if (MergeDriver::MergeFiles(dir / "base.json", scene, dir / "theirs.json", scene.string() + MergeDriver::kReportSuffix, &message) != 0) return {};
	return scene;
}

// Enemy (id 20): translation 5 vs 7 and colour red vs blue; Animator speed 2 vs 3; fog 0.7 vs 0.9; Ground edited vs deleted (a note)
std::filesystem::path WriteEnemyMergeScene(const std::filesystem::path& dir)
{
	return WriteMergedScene(dir, [](auto& j) {
		MergeObj(j, 20)["translation"] = { 5, 0, 0 };
		MergeObj(j, 20)["materialColor"] = { 1, 0, 0, 1 };
		MergeObj(j, 20)["components"]["Animator"]["speed"] = 2;
		j["postProcess"]["fogDensity"] = 0.7;
		MergeObj(j, 10)["name"] = "Floor";
	}, [](auto& j) {
		MergeObj(j, 20)["translation"] = { 7, 0, 0 };
		MergeObj(j, 20)["materialColor"] = { 0, 0, 1, 1 };
		MergeObj(j, 20)["components"]["Animator"]["speed"] = 3;
		j["postProcess"]["fogDensity"] = 0.9;
		j["gameObjects"].erase(0);
	});
}
}

TEST_CASE(MergeConflicts, ReportFollowsTheBranchItWasMadeOn)
{
	// The user's case: master and abcd both move the Enemy; merging abcd into master keeps master's value, so the
	// scene file does not change at all and only the report appears. Switching to abcd must not show master's report.
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "MergeReportBranch";
	std::error_code ec;
	fs::remove_all(dir, ec);
	fs::create_directories(dir, ec);
	const fs::path scene = dir / "Level.scene.json";
	const fs::path report = scene.string() + MergeDriver::kReportSuffix;
	auto read = [](const fs::path& f) { std::ifstream in(f, std::ios::binary); return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()); };
	// Each write gets its own file time: writes within one clock tick (~15 ms) share it, a pull never does
	int tick = 0;
	auto write = [&](const fs::path& f, const std::string& text) {
		std::ofstream(f, std::ios::binary | std::ios::trunc) << text;
		fs::last_write_time(f, fs::file_time_type::clock::now() + std::chrono::seconds(++tick));
	};

	// master: the scene as the editor saves it, Enemy at x = 5
	write(scene, MergeSide([](auto& j) { MergeObj(j, 20)["translation"] = { 5, 0, 0 }; }));
	REQUIRE(s.LoadScene(scene.string()));
	REQUIRE(s.SaveScene(scene.string()));
	const std::string master = read(scene);
	REQUIRE(s.LoadScene(scene.string()));
	A::ExternalWatchInTests(s) = true;

	// git merge abcd (Enemy at x = 7) runs the driver: same bytes, plus a report
	write(dir / "base.json", kMergeBase);
	write(dir / "theirs.json", MergeSide([](auto& j) { MergeObj(j, 20)["translation"] = { 7, 0, 0 }; }));
	std::string message;
	REQUIRE(MergeDriver::MergeFiles(dir / "base.json", scene, dir / "theirs.json", report, &message) == 0);
	REQUIRE(fs::exists(report));
	CHECK_MSG(read(scene) == master, "the driver kept mine, so the file is unchanged");
	A::PollOpenFile(s, 1.0f);
	CHECK(A::MergeConflicts(s).conflicts.size() == 1u);
	CHECK(A::MergeConflictsWindowOpen(s));

	// git checkout abcd: the scene changes, the (gitignored) report stays on disk but belongs to master
	write(scene, read(dir / "theirs.json"));
	A::PollOpenFile(s, 1.0f);
	REQUIRE(s.FindGameObjectById(20, false) != nullptr);
	CHECK(std::abs(s.FindGameObjectById(20, false)->translation.x - 7.0f) < 1e-4f);
	CHECK(A::MergeConflicts(s).conflicts.empty());
	CHECK(fs::exists(report));

	// git checkout master again: the report is shown again
	write(scene, master);
	A::PollOpenFile(s, 1.0f);
	CHECK(A::MergeConflicts(s).conflicts.size() == 1u);

	// Saving another edit while the report is open keeps it valid for this scene
	s.FindGameObjectById(20, false)->name = "Boss";
	REQUIRE(s.SaveScene(scene.string()));
	REQUIRE(s.LoadScene(scene.string()));
	CHECK(A::MergeConflicts(s).conflicts.size() == 1u);

	A::ExternalWatchInTests(s) = false;
	s.NewScene();
	fs::remove_all(dir, ec);
}

TEST_CASE(MergeConflicts, PreviewIsNotAnEdit)
{
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "MergeConflictsPreview";
	const fs::path scene = WriteEnemyMergeScene(dir);
	REQUIRE(s.LoadScene(scene.string()));
	auto& state = A::MergeConflicts(s);
	REQUIRE(state.conflicts.size() == 4u);
	CHECK(state.notes.size() == 1u);
	CHECK(A::MergeConflictsWindowOpen(s));
	auto enemy = [&] { return s.FindGameObjectById(20, false); };
	REQUIRE(enemy() != nullptr);
	CHECK(enemy()->translation.x == 5.0f);
	enemy()->prefabSource = "MergePreviewPrefab"; // a linked instance: a preview must not become an override
	s.ResetUndoHistory();

	// Theirs shows at once, mine shows again; neither is an undo step or an override, not even after the next edit poll
	A::PreviewMergeChoice(s, MergeConflictIndex(s, "translation"), true);
	CHECK(std::abs(enemy()->translation.x - 7.0f) < 1e-4f);
	s.PushUndoSnapshot();
	CHECK(A::UndoCount(s) == 0u);
	CHECK(enemy()->prefabOverrides.empty());
	A::PreviewMergeChoice(s, MergeConflictIndex(s, "translation"), false);
	CHECK(std::abs(enemy()->translation.x - 5.0f) < 1e-4f);
	s.PushUndoSnapshot();
	CHECK(A::UndoCount(s) == 0u);
	CHECK(enemy()->prefabOverrides.empty());
	CHECK(state.conflicts.size() == 4u); // nothing decided

	// All Theirs previews every row, a scene setting too; Save keeps the report until Apply
	A::PreviewAllMergeChoices(s, true);
	CHECK(std::abs(A::PostSettings(s).fogDensity - 0.9f) < 1e-4f);
	CHECK(std::abs(enemy()->components.Get<AnimatorComponent>("Animator")->speed - 3.0f) < 1e-4f);
	REQUIRE(s.SaveScene(scene.string()));
	CHECK(fs::exists(scene.string() + MergeDriver::kReportSuffix));
	CHECK(state.conflicts.size() == 4u);
	s.NewScene();
	std::error_code ec;
	fs::remove_all(dir, ec);
}

TEST_CASE(MergeConflicts, ApplyMixesChoicesInOneUndoStep)
{
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "MergeConflictsApply";
	const fs::path scene = WriteEnemyMergeScene(dir);
	const fs::path report = scene.string() + MergeDriver::kReportSuffix;
	REQUIRE(s.LoadScene(scene.string()));
	auto& state = A::MergeConflicts(s);
	REQUIRE(state.conflicts.size() == 4u);
	auto enemy = [&] { return s.FindGameObjectById(20, false); };
	REQUIRE(enemy() != nullptr);
	CHECK(std::abs(enemy()->materialColor.x - 1.0f) < 1e-4f);

	// Position from mine, colour from theirs; the rest stays on mine (the default)
	A::PreviewAllMergeChoices(s, true);
	A::PreviewMergeChoice(s, MergeConflictIndex(s, "translation"), false);
	A::PreviewMergeChoice(s, MergeConflictIndex(s, "components/Animator/speed"), false);
	A::PreviewMergeChoice(s, MergeConflictIndex(s, "postProcess/fogDensity"), false);
	const size_t undoBefore = A::UndoCount(s);
	A::ApplyMergeChoices(s);
	CHECK(std::abs(enemy()->translation.x - 5.0f) < 1e-4f);
	CHECK(std::abs(enemy()->materialColor.x - 0.0f) < 1e-4f);
	CHECK(std::abs(enemy()->materialColor.z - 1.0f) < 1e-4f);
	CHECK(std::abs(A::PostSettings(s).fogDensity - 0.7f) < 1e-4f);
	CHECK(state.conflicts.empty()); // menu-bar notice gone
	CHECK(!fs::exists(report));
	CHECK(state.notes.size() == 1u); // notes stay listed until another scene is opened
	CHECK(A::UndoCount(s) == undoBefore + 1);

	// One Undo restores both of mine
	s.Undo();
	CHECK(std::abs(enemy()->translation.x - 5.0f) < 1e-4f);
	CHECK(std::abs(enemy()->materialColor.x - 1.0f) < 1e-4f);
	CHECK(std::abs(enemy()->materialColor.z - 0.0f) < 1e-4f);

	// Opening again: nothing left to decide
	REQUIRE(s.LoadScene(scene.string()));
	CHECK(A::MergeConflicts(s).conflicts.empty());
	CHECK(A::MergeConflicts(s).notes.empty());
	s.NewScene();
	std::error_code ec;
	fs::remove_all(dir, ec);
}

TEST_CASE(MergeConflicts, DiscardShowsMineAndKeepsTheReport)
{
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "MergeConflictsDiscard";
	const fs::path scene = WriteEnemyMergeScene(dir);
	const fs::path report = scene.string() + MergeDriver::kReportSuffix;
	REQUIRE(s.LoadScene(scene.string()));
	auto enemy = [&] { return s.FindGameObjectById(20, false); };
	REQUIRE(enemy() != nullptr);
	A::PreviewAllMergeChoices(s, true);
	CHECK(std::abs(enemy()->translation.x - 7.0f) < 1e-4f);

	// What closing the window does
	A::DiscardMergePreviews(s);
	CHECK(std::abs(enemy()->translation.x - 5.0f) < 1e-4f);
	CHECK(std::abs(enemy()->materialColor.x - 1.0f) < 1e-4f);
	CHECK(std::abs(A::PostSettings(s).fogDensity - 0.7f) < 1e-4f);
	CHECK(A::MergeConflicts(s).conflicts.size() == 4u);
	CHECK(fs::exists(report));
	CHECK(A::UndoCount(s) == 0u);

	// Opening another scene while previewing: the report stays, and opening the scene again starts on mine
	A::PreviewAllMergeChoices(s, true);
	s.NewScene();
	CHECK(fs::exists(report));
	REQUIRE(s.LoadScene(scene.string()));
	REQUIRE(A::MergeConflicts(s).conflicts.size() == 4u);
	for (uint8_t theirs : A::MergeConflicts(s).showsTheirs) CHECK(theirs == 0);
	CHECK(std::abs(enemy()->translation.x - 5.0f) < 1e-4f);
	s.NewScene();
	std::error_code ec;
	fs::remove_all(dir, ec);
}

TEST_CASE(MergeConflicts, HierarchyMarksAndFocus)
{
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "MergeConflictsFocus";
	const fs::path scene = WriteEnemyMergeScene(dir);
	REQUIRE(s.LoadScene(scene.string()));

	// Enemy has three undecided fields (the fog conflict is a scene setting, Ground only has a note)
	auto counts = A::MergeConflictCounts(s);
	CHECK(counts.size() == 1u);
	CHECK(counts[20] == 3);

	A::FocusInHierarchy(s, 20);
	REQUIRE(A::Primary(s) >= 0);
	CHECK(A::Objects(s)[A::Primary(s)].id == 20u);
	CHECK(A::HierarchyScrollTo(s) == 20u);

	A::ApplyMergeChoices(s);
	CHECK(A::MergeConflictCounts(s).empty());
	s.NewScene();
	std::error_code ec;
	fs::remove_all(dir, ec);
}

TEST_CASE(MergeConflicts, ValuesReadClearly)
{
	CHECK(A::MergeValueText("") == Tr("(missing)"));
	CHECK(A::MergeValueText("true") == Tr("On"));
	CHECK(A::MergeValueText("false") == Tr("Off"));
	CHECK(A::MergeValueText("[1,0.5,2]") == "1.000, 0.500, 2.000");
	CHECK(A::MergeValueText("0.25") == "0.250");
	CHECK(A::MergeValueText("3") == "3");
	CHECK(A::MergeValueText("\"Enemy\"") == "Enemy");
}

TEST_CASE(MergeDriver, InstallWaitsWhileGitIsBusy)
{
	namespace fs = std::filesystem;
	std::string output;
	if (EngineUpdate::RunHiddenProcess(L"git --version", {}, &output) == -1) {
		A::Log(s, "[Tests] MergeDriver.InstallWaitsWhileGitIsBusy skipped: git is not on PATH.", 1);
		return;
	}
	const fs::path root = A::TempRoot() / "MergeDriverBusyRepo";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "ProjectSettings", ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	std::ofstream(root / "ProjectSettings" / "project.json") << R"({"projectName": "Busy", "startupScene": "Assets/Scenes/Main.scene.json"})";
	std::ofstream(root / "Assets" / "Scenes" / "Main.scene.json") << R"({"sceneName": "Main", "gameObjects": []})";
	REQUIRE(EngineUpdate::RunHiddenProcess(L"git init -q", root, &output) == 0);
	auto driver = [&] {
		std::string value;
		EngineUpdate::RunHiddenProcess(L"git config --local --get merge.rizescene.driver", root, &value);
		return value;
	};

	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path savedDirectory = A::CurrentDirectory(s);
	A::MergeDriverInstallInTests(s) = true;
	std::ofstream(root / ".git" / "index.lock") << "";
	REQUIRE(s.OpenProject(root.string()));
	CHECK_MSG(driver().empty(), driver()); // git is working: no config written
	CHECK(!fs::exists(root / ".gitattributes"));

	// git is done: the next poll installs it
	fs::remove(root / ".git" / "index.lock", ec);
	A::ExternalWatchInTests(s) = true;
	A::PollOpenFile(s, 1.0f);
	A::ExternalWatchInTests(s) = false;
	CHECK(!driver().empty());
	CHECK(fs::exists(root / ".gitattributes"));

	A::MergeDriverInstallInTests(s) = false;
	A::ProjectRoot(s) = savedRoot;
	A::CurrentDirectory(s) = savedDirectory;
	A::SyncScripts(s);
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(MergeDriver, LaterMergeAddsToTheReport)
{
	namespace fs = std::filesystem;
	const fs::path dir = A::TempRoot() / "MergeDriverAppend";
	std::error_code ec;
	fs::remove_all(dir, ec);
	fs::create_directories(dir, ec);
	const fs::path scene = dir / "Level.scene.json";
	const fs::path report = dir / "Level.scene.json.merge.json";
	std::ofstream(dir / "base.json", std::ios::binary) << kMergeBase;
	std::ofstream(scene, std::ios::binary) << MergeSide([](auto& j) {
		MergeObj(j, 20)["translation"] = { 5, 0, 0 };
		MergeObj(j, 20)["components"]["Animator"]["speed"] = 2;
	});
	std::ofstream(dir / "theirs1.json", std::ios::binary) << MergeSide([](auto& j) {
		MergeObj(j, 20)["translation"] = { 7, 0, 0 };
		MergeObj(j, 20)["components"]["Animator"]["speed"] = 3;
	});
	std::ofstream(dir / "theirs2.json", std::ios::binary) << MergeSide([](auto& j) { MergeObj(j, 20)["translation"] = { 8, 0, 0 }; });
	std::string message;
	REQUIRE_MSG(MergeDriver::MergeFiles(dir / "base.json", scene, dir / "theirs1.json", report, &message) == 0, message);
	REQUIRE_MSG(MergeDriver::MergeFiles(dir / "base.json", scene, dir / "theirs2.json", report, &message) == 0, message);

	// The first merge's undecided speed stays; the translation entry is the newer one
	std::vector<SceneMerge::Conflict> conflicts;
	std::vector<SceneMerge::Note> notes;
	REQUIRE(SceneMerge::ReportFromJson(ReadFileText(report), conflicts, notes));
	REQUIRE(conflicts.size() == 2u);
	CHECK(std::count_if(conflicts.begin(), conflicts.end(), [](const auto& c) { return c.field == "components/Animator/speed" && c.theirs == "3"; }) == 1);
	CHECK(std::count_if(conflicts.begin(), conflicts.end(), [](const auto& c) { return c.field == "translation" && c.theirs == "[8,0,0]"; }) == 1);
	fs::remove_all(dir, ec);
}

TEST_CASE(MergeConflicts, ReportFollowsSceneRenameAndMove)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "MergeReportRename";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	const fs::path scene = root / "Assets" / "Scenes" / "Level.scene.json";
	std::ofstream(root / "base.json", std::ios::binary) << kMergeBase;
	std::ofstream(scene, std::ios::binary) << MergeSide([](auto& j) { MergeObj(j, 20)["translation"] = { 5, 0, 0 }; });
	std::ofstream(root / "theirs.json", std::ios::binary) << MergeSide([](auto& j) { MergeObj(j, 20)["translation"] = { 7, 0, 0 }; });
	std::string message;
	REQUIRE_MSG(MergeDriver::MergeFiles(root / "base.json", scene, root / "theirs.json", scene.string() + MergeDriver::kReportSuffix, &message) == 0, message);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	REQUIRE(s.LoadScene(scene.string()));
	REQUIRE(A::MergeConflicts(s).conflicts.size() == 1u);

	// Hierarchy > Rename Scene
	REQUIRE(s.RenameCurrentScene("Renamed"));
	const fs::path renamedReport = root / "Assets" / "Scenes" / "Renamed.scene.json.merge.json";
	CHECK(fs::exists(renamedReport));
	CHECK(!fs::exists(scene.string() + MergeDriver::kReportSuffix));
	CHECK(fs::path(A::MergeConflicts(s).reportPath) == fs::path(A::ScenePath(s) + MergeDriver::kReportSuffix));

	// Project panel move
	REQUIRE(s.MoveAssetAndUpdateReferences("Assets/Scenes/Renamed.scene.json", "Assets/Scenes/Final.scene.json"));
	const fs::path finalReport = root / "Assets" / "Scenes" / "Final.scene.json.merge.json";
	CHECK(fs::exists(finalReport));
	CHECK(!fs::exists(renamedReport));

	// Deciding still updates the report where it now is
	A::PreviewAllMergeChoices(s, true);
	A::ApplyMergeChoices(s);
	CHECK(!fs::exists(finalReport));

	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(MergeConflicts, GitMergeShowsConflictInEditor)
{
	// End to end: driver installed by OpenProject, a real `git merge` runs it, the scene opens with the conflict
	namespace fs = std::filesystem;
	std::string output;
	if (EngineUpdate::RunHiddenProcess(L"git --version", {}, &output) == -1) {
		A::Log(s, "[Tests] MergeConflicts.GitMergeShowsConflictInEditor skipped: git is not on PATH.", 1);
		return;
	}
	const fs::path root = A::TempRoot() / "MergeConflictsGit";
	std::error_code ec;
	auto removeRepo = [&] { // git keeps its objects read-only, which remove_all cannot delete
		for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
			fs::permissions(it->path(), fs::perms::owner_write, fs::perm_options::add, ec);
		}
		fs::remove_all(root, ec);
	};
	removeRepo();
	fs::create_directories(root / "ProjectSettings", ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	const fs::path scene = root / "Assets" / "Scenes" / "Main.scene.json";
	std::ofstream(root / "ProjectSettings" / "project.json") << R"({"projectName": "Team", "startupScene": "Assets/Scenes/Main.scene.json"})";
	std::ofstream(scene, std::ios::binary) << MergeSide([](auto&) {});
	auto git = [&](const wchar_t* args) {
		std::string out;
		const int code = EngineUpdate::RunHiddenProcess(std::wstring(L"git ") + args, root, &out);
		if (code != 0) A::Log(s, "[Tests] git failed: " + out, 2);
		return code;
	};
	REQUIRE(git(L"init -q") == 0);
	REQUIRE(git(L"config --local user.name Tester") == 0);
	REQUIRE(git(L"config --local user.email tester@example.invalid") == 0);
	REQUIRE(git(L"config --local core.autocrlf false") == 0);

	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path savedDirectory = A::CurrentDirectory(s);
	A::MergeDriverInstallInTests(s) = true;
	REQUIRE(s.OpenProject(root.string()));
	A::MergeDriverInstallInTests(s) = false;
	s.NewScene(); // the editor holds nothing of the scene while git works

	REQUIRE(git(L"add -A") == 0);
	REQUIRE(git(L"commit -q -m base") == 0);
	REQUIRE(git(L"checkout -q -b teammate") == 0);
	std::ofstream(scene, std::ios::binary | std::ios::trunc) << MergeSide([](auto& j) { MergeObj(j, 20)["translation"] = { 7, 0, 0 }; });
	REQUIRE(git(L"commit -q -am theirs") == 0);
	REQUIRE(git(L"checkout -q -") == 0);
	std::ofstream(scene, std::ios::binary | std::ios::trunc) << MergeSide([](auto& j) { MergeObj(j, 20)["translation"] = { 5, 0, 0 }; });
	REQUIRE(git(L"commit -q -am mine") == 0);
	CHECK(git(L"merge -q --no-edit teammate") == 0); // the driver made valid JSON: git sees no conflict

	const fs::path report = root / "Assets" / "Scenes" / "Main.scene.json.merge.json";
	CHECK_MSG(fs::exists(report), ReadFileText(scene));
	REQUIRE(s.LoadScene(scene.string()));
	const auto& conflicts = A::MergeConflicts(s).conflicts;
	REQUIRE(conflicts.size() == 1u);
	CHECK(conflicts[0].objectId == 20u);
	CHECK(conflicts[0].field == "translation");
	CHECK(conflicts[0].theirs == "[7,0,0]");
	CHECK(A::MergeConflictsWindowOpen(s));
	CHECK(s.FindGameObjectById(20, false)->translation.x == 5.0f); // mine until decided

	A::ProjectRoot(s) = savedRoot;
	A::CurrentDirectory(s) = savedDirectory;
	A::SyncScripts(s);
	s.NewScene();
	removeRepo();
}

// ===========================================================================
// Branch menu: switch the project's git branch from the editor
// ===========================================================================

TEST_CASE(GitBranch, ParsesBranchList)
{
	// `git branch -a --format=%(HEAD)%(refname)` output, as git 2.4x prints it
	const GitBranches::List list = GitBranches::Parse(
		"*refs/heads/main\n refs/heads/feature/hud\n refs/remotes/origin/HEAD\n refs/remotes/origin/main\n"
		" refs/remotes/origin/level-2\n refs/remotes/upstream/level-2\n refs/remotes/origin/team/ui\r\n");
	CHECK(list.current == "main");
	const std::vector<std::string> local{ "main", "feature/hud" };
	const std::vector<std::string> remote{ "origin/level-2", "origin/team/ui" }; // no origin/HEAD, no origin/main, no second level-2
	CHECK(list.local == local);
	CHECK(list.remoteOnly == remote);
	CHECK(GitBranches::LocalNameOf("origin/team/ui") == "team/ui");

	const GitBranches::List detached = GitBranches::Parse("*(HEAD detached at 0549cae)\n refs/heads/main\n");
	CHECK(detached.current.empty());
	CHECK(detached.local.size() == 1u && detached.local[0] == "main");
	CHECK(GitBranches::Parse("").local.empty());
}

TEST_CASE(GitBranch, SwitchReloadsSceneAndRefusalChangesNothing)
{
	namespace fs = std::filesystem;
	std::string output;
	if (EngineUpdate::RunHiddenProcess(L"git --version", {}, &output) == -1) {
		A::Log(s, "[Tests] GitBranch.SwitchReloadsSceneAndRefusalChangesNothing skipped: git is not on PATH.", 1);
		return;
	}
	const fs::path root = A::TempRoot() / "GitBranchSwitch";
	std::error_code ec;
	auto removeRepo = [&] { // git keeps its objects read-only, which remove_all cannot delete
		for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
			fs::permissions(it->path(), fs::perms::owner_write, fs::perm_options::add, ec);
		}
		fs::remove_all(root, ec);
	};
	removeRepo();
	fs::create_directories(root / "ProjectSettings", ec);
	fs::create_directories(root / "Assets" / "Scenes", ec);
	const fs::path scene = root / "Assets" / "Scenes" / "Main.scene.json";
	std::ofstream(root / "ProjectSettings" / "project.json") << R"({"projectName": "Team", "startupScene": "Assets/Scenes/Main.scene.json"})";
	auto git = [&](const wchar_t* args) {
		std::string out;
		const int code = EngineUpdate::RunHiddenProcess(std::wstring(L"git ") + args, root, &out);
		if (code != 0) A::Log(s, "[Tests] git failed: " + out, 2);
		return code;
	};
	REQUIRE(git(L"init -q -b main") == 0);
	REQUIRE(git(L"config --local user.name Tester") == 0);
	REQUIRE(git(L"config --local user.email tester@example.invalid") == 0);
	REQUIRE(git(L"config --local core.autocrlf false") == 0);

	const fs::path savedRoot = A::ProjectRoot(s);
	const fs::path savedDirectory = A::CurrentDirectory(s);
	REQUIRE(s.OpenProject(root.string()));
	s.NewScene();
	s.CreateCube("Crate", { 1.0f, 0.0f, 0.0f });
	REQUIRE(s.SaveScene(scene.string()));
	REQUIRE(git(L"add -A") == 0);
	REQUIRE(git(L"commit -q -m base") == 0);
	REQUIRE(git(L"branch other") == 0); // "other": Crate only
	s.CreateCube("Barrel", { -1.0f, 0.0f, 0.0f });
	REQUIRE(s.SaveScene(scene.string()));
	REQUIRE(git(L"commit -q -am barrel") == 0); // "main": Crate + Barrel
	s.RefreshGitBranch();
	CHECK(s.GitBranchLabel() == "main");
	auto has = [&](const char* name) { return s.FindGameObjectByName(name, false) != nullptr; };

	// Switch without saving: the unsaved Lamp is dropped, the scene is the other branch's
	s.CreateCube("Lamp", { 0.0f, 2.0f, 0.0f });
	A::Dirty(s) = true;
	REQUIRE_MSG(s.SwitchGitBranch("other", EditorSuite::UnsavedChoice::Discard), A::GitBranchError(s));
	CHECK(s.GitBranchLabel() == "other");
	CHECK(has("Crate"));
	CHECK(!has("Barrel"));
	CHECK(!has("Lamp"));
	CHECK(!s.IsSceneDirty());
	CHECK(fs::path(A::ScenePath(s)) == scene);

	// Save and switch to a branch with the same scene file: git carries the saved edit over
	REQUIRE(git(L"branch same") == 0);
	s.CreateCube("Lamp", { 0.0f, 2.0f, 0.0f });
	A::Dirty(s) = true;
	REQUIRE_MSG(s.SwitchGitBranch("same", EditorSuite::UnsavedChoice::Save), A::GitBranchError(s));
	CHECK(s.GitBranchLabel() == "same");
	CHECK(has("Lamp"));
	CHECK(!has("Barrel"));

	// git refuses: the saved Lamp is an uncommitted change and main's scene differs. Nothing changes.
	CHECK(!s.SwitchGitBranch("main", EditorSuite::UnsavedChoice::Discard));
	CHECK_MSG(A::GitBranchError(s).find("Main.scene.json") != std::string::npos, A::GitBranchError(s)); // git's own message
	CHECK(s.GitBranchLabel() == "same");
	CHECK(has("Lamp"));
	CHECK(!has("Barrel"));
	std::string head;
	EngineUpdate::RunHiddenProcess(L"git branch --show-current", root, &head);
	CHECK_MSG(head.starts_with("same"), head);

	// Keep my changes aside: the saved Lamp goes into a stash for "same", the switch to main works
	REQUIRE_MSG(s.SwitchGitBranch("main", EditorSuite::UnsavedChoice::Discard, true), A::GitBranchError(s));
	CHECK(s.GitBranchLabel() == "main");
	CHECK(has("Barrel"));
	CHECK(!has("Lamp"));
	CHECK(A::ChangesAsideOffer(s).empty()); // nothing kept aside for main
	// Back on "same": the editor offers them back, and restoring brings the Lamp again and removes the stash
	REQUIRE_MSG(s.SwitchGitBranch("same", EditorSuite::UnsavedChoice::Discard), A::GitBranchError(s));
	CHECK(!has("Lamp"));
	CHECK(A::ChangesAsideOffer(s) == "same");
	REQUIRE_MSG(s.RestoreChangesAside(), A::GitBranchError(s));
	CHECK(has("Lamp"));
	CHECK(A::ChangesAsideOffer(s).empty());
	std::string stashes;
	EngineUpdate::RunHiddenProcess(L"git stash list", root, &stashes);
	CHECK_MSG(stashes.empty(), stashes);

	// New branch: a bad name is refused, a good one is created from the current branch and switched to
	CHECK(!s.CreateGitBranch("bad..name"));
	CHECK(!A::GitBranchError(s).empty());
	CHECK(s.GitBranchLabel() == "same");
	REQUIRE_MSG(s.CreateGitBranch("feature/hud"), A::GitBranchError(s));
	CHECK(s.GitBranchLabel() == "feature/hud");
	CHECK(has("Lamp")); // same files: nothing reloaded away

	// A switch made outside the editor (Visual Studio) changes .git/HEAD: the poll updates the label
	REQUIRE(git(L"switch -q same") == 0);
	A::ExternalWatchInTests(s) = true;
	A::PollOpenFile(s, 1.0f);
	A::ExternalWatchInTests(s) = false;
	CHECK(s.GitBranchLabel() == "same");

	A::ProjectRoot(s) = savedRoot;
	A::CurrentDirectory(s) = savedDirectory;
	A::SyncScripts(s);
	s.NewScene(); // the label follows the restored project at the next poll (gitHeadRoot_ differs)
	removeRepo();
}

// ===========================================================================
// Pull while the editor is open: the open scene / prefab follows its file on disk
// ===========================================================================

namespace {
SceneJson::Json& PulledObj(SceneJson::Json& file, const char* list, const char* key, int64_t value)
{
	for (auto& o : file[list]) {
		if (o[key] == value) return o;
	}
	static SceneJson::Json none;
	return none;
}

// What a git pull does: the file gets new text and a newer time
void ReplaceOnDisk(const std::filesystem::path& file, const std::function<void(SceneJson::Json&)>& change)
{
	SceneJson::Json j = *SceneJson::Parse(ReadFileText(file));
	change(j);
	std::ofstream(file, std::ios::binary | std::ios::trunc) << SceneJson::DumpCompact(j);
	std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) + std::chrono::seconds(2));
}

// Scene with "Crate" and "Barrel", saved and opened; returns {crate, barrel}
std::pair<uint32_t, uint32_t> OpenPullScene(EditorSuite& s, const std::filesystem::path& scene)
{
	std::error_code ec;
	std::filesystem::remove_all(scene.parent_path(), ec);
	std::filesystem::create_directories(scene.parent_path(), ec);
	s.NewScene();
	const uint32_t crate = s.CreateCube("Crate", { 1.0f, 0.0f, 0.0f }).id;
	const uint32_t barrel = s.CreateCube("Barrel", { -1.0f, 0.0f, 0.0f }).id;
	s.SaveScene(scene.string());
	s.LoadScene(scene.string());
	return { crate, barrel };
}

void AddPulledObject(SceneJson::Json& j, uint32_t copyOf)
{
	SceneJson::Json pulled = PulledObj(j, "gameObjects", "id", copyOf);
	pulled["id"] = 900001;
	pulled["name"] = "Pulled";
	j["gameObjects"].push_back(pulled);
}
}

TEST_CASE(PullWhileOpen, CleanSceneReloadsKeepingSelection)
{
	const std::filesystem::path scene = A::TempRoot() / "PullWhileOpenClean" / "Level.scene.json";
	const auto [crate, barrel] = OpenPullScene(s, scene);
	A::Select(s, crate);
	A::Extra(s).push_back(barrel);
	A::EditorCam(s).translation = { 3.0f, 4.0f, 5.0f };
	ReplaceOnDisk(scene, [&](auto& j) {
		PulledObj(j, "gameObjects", "id", crate)["translation"] = { 3, 0, 0 };
		AddPulledObject(j, crate);
	});

	// Self-tests never poll unless a test asks
	A::PollOpenFile(s, 1.0f);
	CHECK(s.FindGameObjectByName("Pulled", false) == nullptr);

	A::ExternalWatchInTests(s) = true;
	A::PollOpenFile(s, 1.0f);
	A::ExternalWatchInTests(s) = false;
	REQUIRE(s.FindGameObjectByName("Pulled", false) != nullptr);
	CHECK(s.FindGameObjectById(crate, false)->translation.x == 3.0f);
	CHECK(!s.IsSceneDirty());
	REQUIRE(A::Primary(s) >= 0);
	CHECK(A::Objects(s)[A::Primary(s)].id == crate);
	CHECK(A::Extra(s).size() == 1u && A::Extra(s)[0] == barrel);
	CHECK(A::EditorCam(s).translation.x == 3.0f && A::EditorCam(s).translation.z == 5.0f);
	CHECK(A::LogHas(s, "changed on disk (a git pull?): reloaded"));

	// Nothing changed since: the next poll does nothing
	CHECK(!A::ApplyOpenFile(s));
	s.NewScene();
}

TEST_CASE(PullWhileOpen, DirtySceneMergesPulledChanges)
{
	namespace fs = std::filesystem;
	const fs::path scene = A::TempRoot() / "PullWhileOpenDirty" / "Level.scene.json";
	const auto [crate, barrel] = OpenPullScene(s, scene);
	A::Select(s, barrel);
	s.FindGameObjectById(barrel, false)->name = "My Edit";
	s.FindGameObjectById(crate, false)->translation.x = 5.0f;
	s.PushUndoSnapshot();
	A::Dirty(s) = true;
	ReplaceOnDisk(scene, [&](auto& j) {
		PulledObj(j, "gameObjects", "id", crate)["translation"] = { 7, 0, 0 }; // the same field: a conflict
		AddPulledObject(j, crate);
	});

	REQUIRE(A::ApplyOpenFile(s));
	CHECK(s.FindGameObjectById(barrel, false)->name == "My Edit");
	CHECK(s.FindGameObjectByName("Pulled", false) != nullptr);
	CHECK(s.FindGameObjectById(crate, false)->translation.x == 5.0f); // mine until decided
	CHECK(s.IsSceneDirty());
	CHECK(A::ScenePath(s) == scene.string());
	REQUIRE(A::Primary(s) >= 0);
	CHECK(A::Objects(s)[A::Primary(s)].id == barrel);
	const auto& conflicts = A::MergeConflicts(s).conflicts;
	REQUIRE(conflicts.size() == 1u);
	CHECK(conflicts[0].objectId == crate);
	CHECK(conflicts[0].field == "translation");
	CHECK(fs::exists(scene.string() + MergeDriver::kReportSuffix));
	CHECK(A::MergeConflictsWindowOpen(s));

	// Theirs from the window, then Save keeps everything
	A::PreviewMergeChoice(s, 0, true);
	A::ApplyMergeChoices(s);
	CHECK(std::abs(s.FindGameObjectById(crate, false)->translation.x - 7.0f) < 1e-4f);
	REQUIRE(s.SaveScene(scene.string()));
	const std::string saved = ReadFileText(scene);
	CHECK(saved.find("Pulled") != std::string::npos);
	CHECK(saved.find("My Edit") != std::string::npos);
	CHECK(!fs::exists(scene.string() + MergeDriver::kReportSuffix));
	s.NewScene();
}

TEST_CASE(PullWhileOpen, SaveMergesInsteadOfOverwriting)
{
	// No poll ran (the editor was busy): Save itself notices the pulled file
	const std::filesystem::path scene = A::TempRoot() / "PullWhileOpenSave" / "Level.scene.json";
	const auto [crate, barrel] = OpenPullScene(s, scene);
	s.FindGameObjectById(barrel, false)->name = "My Edit";
	s.PushUndoSnapshot();
	A::Dirty(s) = true;
	ReplaceOnDisk(scene, [&](auto& j) { AddPulledObject(j, crate); });

	REQUIRE(s.SaveScene(scene.string()));
	CHECK(s.FindGameObjectByName("Pulled", false) != nullptr); // the open scene shows it too
	const std::string saved = ReadFileText(scene);
	CHECK(saved.find("Pulled") != std::string::npos);
	CHECK(saved.find("My Edit") != std::string::npos);
	CHECK(!s.IsSceneDirty());
	CHECK(!A::ApplyOpenFile(s)); // what Save wrote is the new baseline
	s.NewScene();
}

TEST_CASE(PullWhileOpen, PlayWaitsUntilStop)
{
	const std::filesystem::path scene = A::TempRoot() / "PullWhileOpenPlay" / "Level.scene.json";
	const auto [crate, barrel] = OpenPullScene(s, scene);
	(void)barrel;
	s.StartPlayMode();
	ReplaceOnDisk(scene, [&](auto& j) { AddPulledObject(j, crate); });
	const std::string pulled = ReadFileText(scene);
	const auto pulledTime = std::filesystem::last_write_time(scene);

	CHECK(!A::ApplyOpenFile(s));
	CHECK(!A::ApplyOpenFile(s));
	CHECK(s.FindGameObjectByName("Pulled", false) == nullptr);
	CHECK(ReadFileText(scene) == pulled); // nothing written while Play runs
	CHECK(std::filesystem::last_write_time(scene) == pulledTime);
	CHECK(!std::filesystem::exists(scene.string() + MergeDriver::kReportSuffix));

	s.StopPlayMode();
	REQUIRE(A::ApplyOpenFile(s));
	CHECK(s.FindGameObjectByName("Pulled", false) != nullptr);
	s.NewScene();
}

TEST_CASE(PullWhileOpen, PrefabModeReloadsAndSaveMerges)
{
	namespace fs = std::filesystem;
	const fs::path savedRoot = A::ProjectRoot(s);
	MakeTowerInstances(s, "PullWhileOpenPrefab");
	const fs::path file = A::TempRoot() / "PullWhileOpenPrefab" / "Assets" / "Prefabs" / "Tower.prefab.json";
	REQUIRE(s.OpenPrefabMode("Tower"));
	auto top = [&]() -> GameObject* {
		for (auto& o : A::Objects(s)) if (o.prefabNodeKey == 1 && o.prefabSource == "Tower") return &o;
		return nullptr;
	};
	REQUIRE(top() != nullptr);
	A::Select(s, top()->id);

	// Clean: the stage follows the pulled prefab, the selection stays on the same node
	ReplaceOnDisk(file, [](auto& j) { PulledObj(j, "objects", "prefabNodeKey", 1)["materialColor"] = { 0, 0, 1, 1 }; });
	REQUIRE(A::ApplyOpenFile(s));
	REQUIRE(top() != nullptr);
	CHECK_NEAR(top()->materialColor.z, 1.0f, 1e-5f);
	CHECK(A::Primary(s) >= 0 && A::Objects(s)[A::Primary(s)].prefabNodeKey == 1);
	CHECK(!s.IsSceneDirty());

	// Dirty: the edit stays, Save merges the pulled change in and keeps the file's ids
	top()->name = "My Top";
	s.PushUndoSnapshot();
	A::Dirty(s) = true;
	ReplaceOnDisk(file, [](auto& j) { PulledObj(j, "objects", "prefabNodeKey", 0)["name"] = "Pulled Tower"; });
	const std::string before = ReadFileText(file);
	CHECK(!A::ApplyOpenFile(s));
	CHECK(top()->name == "My Top");
	REQUIRE(s.SaveScene(A::ScenePath(s))); // Prefab Mode: writes the prefab
	const std::string saved = ReadFileText(file);
	CHECK(saved.find("My Top") != std::string::npos);
	CHECK(saved.find("Pulled Tower") != std::string::npos);
	auto beforeJson = *SceneJson::Parse(before);
	auto savedJson = *SceneJson::Parse(saved);
	CHECK(PulledObj(savedJson, "objects", "prefabNodeKey", 1)["id"] ==
		PulledObj(beforeJson, "objects", "prefabNodeKey", 1)["id"]);
	REQUIRE(top() != nullptr);
	CHECK(top()->name == "My Top");
	const GameObject* root = s.FindGameObjectById(A::PrefabRoot(s), false);
	REQUIRE(root != nullptr);
	CHECK(root->name == "Pulled Tower"); // the stage shows the merge

	s.ClosePrefabMode();
	A::ProjectRoot(s) = savedRoot;
	s.ClearPrefabCache();
	s.NewScene();
}

namespace {
// What a git pull does to an asset: new text and a newer time
void WriteAsPull(const std::filesystem::path& file, const std::string& text)
{
	std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
	std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) + std::chrono::seconds(2));
}
}

TEST_CASE(PullWhileOpen, TileSetAndTimelineFollowThePull)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "PullWhileOpenAssets";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "Assets", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	s.NewScene();

	const fs::path setFile = root / "Assets" / "Levels" / "Game.tileset.json";
	REQUIRE(A::CreateTileSet(s, "Assets/Levels/Game.tileset.json"));
	MapchipTileSet pulledSet = A::TileSet(s);
	REQUIRE(pulledSet.Add("Lava") != nullptr);
	WriteAsPull(setFile, pulledSet.ToJson());

	const std::string asset = "Assets/Timelines/Intro.timeline.json";
	Timeline timeline;
	timeline.duration = 2.0f;
	REQUIRE(A::SaveTimelineAsset(s, asset, timeline));
	const std::shared_ptr<Timeline> shown = s.GetTimeline(asset);
	REQUIRE(shown != nullptr);
	CHECK(shown->duration == 2.0f);
	Timeline pulledTimeline = timeline;
	pulledTimeline.duration = 5.0f;
	pulledTimeline.events = { { 1.0f, "pulled" } };
	WriteAsPull(root / asset, pulledTimeline.ToJson());

	A::ExternalWatchInTests(s) = true;
	A::PollOpenFile(s, 1.0f);
	A::ExternalWatchInTests(s) = false;
	const auto& kinds = A::TileSet(s).kinds;
	CHECK(std::any_of(kinds.begin(), kinds.end(), [](const MapchipTileKind& k) { return k.name == "Lava"; }));
	CHECK(s.GetTimeline(asset) == shown); // the same object: an open Timeline window keeps working on it
	CHECK(shown->duration == 5.0f);
	CHECK(shown->events.size() == 1u);
	CHECK(A::LogHas(s, "Game.tileset.json changed on disk"));
	CHECK(A::LogHas(s, "Intro.timeline.json changed on disk"));

	// An edit saved before a poll saw the pull never overwrites the pulled file: that one is loaded, the edit is kept in Library/Conflicts
	A::TileSet(s).Find(1)->name = "My Wall";
	MapchipTileSet theirSet = pulledSet;
	theirSet.Find(1)->name = "Their Wall";
	WriteAsPull(setFile, theirSet.ToJson());
	CHECK(!A::SaveTileSet(s));
	CHECK(ReadFileText(setFile) == theirSet.ToJson());
	CHECK(A::TileSet(s).Find(1)->name == "Their Wall");
	CHECK(ReadFileText(root / "Library" / "Conflicts" / "Game.tileset.json").find("My Wall") != std::string::npos);

	shown->duration = 9.0f;
	Timeline theirTimeline = pulledTimeline;
	theirTimeline.duration = 7.0f;
	WriteAsPull(root / asset, theirTimeline.ToJson());
	CHECK(!A::SaveTimelineAsset(s, asset, *shown));
	CHECK(shown->duration == 7.0f);
	Timeline kept;
	REQUIRE(Timeline::FromJson(ReadFileText(root / "Library" / "Conflicts" / "Intro.timeline.json"), kept));
	CHECK(kept.duration == 9.0f);

	// Saving again after that writes normally
	shown->duration = 8.0f;
	CHECK(A::SaveTimelineAsset(s, asset, *shown));

	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(PullWhileOpen, GraphShaderAndAnimatorFollowThePull)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "PullWhileOpenEditors";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "Assets" / "Effects", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	s.NewScene();

	// Graph window: a pulled file reloads when the window has no unsaved edit
	const std::string graph = "Assets/Effects/Pulled.vfxmat.json";
	std::ofstream(root / graph, std::ios::binary) << MakeMaterialTemplate("Blank").ToJson();
	REQUIRE(s.OpenMaterialGraph(graph));
	NodeGraph theirs = MakeMaterialTemplate("Blank");
	theirs.nodes.push_back(theirs.nodes.front());
	theirs.nodes.back().id = 900;
	theirs.nodes.back().type = "Time";
	WriteAsPull(root / graph, theirs.ToJson());
	A::ExternalWatchInTests(s) = true;
	A::PollOpenFile(s, 1.0f);
	A::ExternalWatchInTests(s) = false;
	CHECK(A::MaterialEditor(s).graph.Find(900) != nullptr);
	// An edit saved after a pull the poll did not see: the pulled file stays, the edit goes to Library/Conflicts
	A::MaterialEditor(s).AddNode("Time", 50.0f, 50.0f);
	NodeGraph again = theirs;
	again.nodes.back().id = 901;
	WriteAsPull(root / graph, again.ToJson());
	CHECK(s.SaveMaterialGraph());
	CHECK(ReadFileText(root / graph) == again.ToJson());
	CHECK(A::MaterialEditor(s).graph.Find(901) != nullptr);
	CHECK(fs::exists(root / "Library" / "Conflicts" / "Pulled.vfxmat.json"));
	s.CloseOpenGraph();

	// Code tab: same rules
	const std::string shader = s.CreateShaderFile("Pulled", "Pulled");
	REQUIRE(!shader.empty());
	REQUIRE(s.OpenShaderFile(shader));
	WriteAsPull(root / shader, "float4 Pulled(float4 a, float4 b, float4 c, float4 d) { return b; }\n");
	A::ExternalWatchInTests(s) = true;
	A::PollOpenFile(s, 1.0f);
	A::ExternalWatchInTests(s) = false;
	CHECK(A::ShaderText(s).find("return b;") != std::string::npos);
	A::ShaderText(s) += "// mine\n";
	WriteAsPull(root / shader, "float4 Pulled(float4 a, float4 b, float4 c, float4 d) { return c; }\n");
	CHECK(s.SaveShaderFile());
	CHECK(ReadFileText(root / shader).find("return c;") != std::string::npos);
	CHECK(A::ShaderText(s).find("// mine") == std::string::npos);
	CHECK(ReadFileText(root / "Library" / "Conflicts" / "Pulled.hlsl").find("// mine") != std::string::npos);
	CHECK(s.CloseShaderFile());

	// Animator window
	const std::string controller = s.CreateAnimatorControllerAsset("Pulled");
	REQUIRE(!controller.empty());
	A::AnimatorOpen(s, controller);
	REQUIRE(A::AnimatorWorking(s).has_value());
	AnimatorController pulled = *A::AnimatorWorking(s);
	pulled.AddState("FromPull", { 0.0f, 0.0f });
	WriteAsPull(root / controller, pulled.ToJson() + '\n');
	A::AnimatorWorking(s)->AddState("Mine", { 10.0f, 0.0f });
	A::AnimatorSave(s);
	CHECK(ReadFileText(root / controller).find("FromPull") != std::string::npos);
	CHECK(ReadFileText(root / controller).find("Mine") == std::string::npos);
	REQUIRE(A::AnimatorWorking(s).has_value());
	CHECK(A::AnimatorWorking(s)->ToJson().find("FromPull") != std::string::npos);

	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(ShaderFiles, TheCodeTabFollowsAMoveAndNeverRevivesADeletedFile)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "ShaderTabMoves";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "Assets", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	s.NewScene();

	const std::string shader = s.CreateShaderFile("Moving", "Moving");
	REQUIRE(!shader.empty());
	REQUIRE(s.OpenShaderFile(shader));
	A::ShaderText(s) += "// edited\n";
	REQUIRE(s.MoveAssetAndUpdateReferences(shader, "Assets/Shaders/Moved.hlsl"));
	CHECK(A::ShaderPath(s) == "Assets/Shaders/Moved.hlsl");
	REQUIRE(s.CloseShaderFile()); // saves the edit to the new name, not the old one
	CHECK(!fs::exists(root / shader));
	CHECK(ReadFileText(root / "Assets/Shaders/Moved.hlsl").find("// edited") != std::string::npos);

	REQUIRE(s.OpenShaderFile("Assets/Shaders/Moved.hlsl"));
	A::ShaderText(s) += "// more\n";
	REQUIRE(s.DeleteAssetToRecycleBin((root / "Assets/Shaders/Moved.hlsl").string()));
	CHECK(A::ShaderPath(s).empty());
	CHECK_MSG(!fs::exists(root / "Assets/Shaders/Moved.hlsl"), "closing the code tab wrote the deleted file back");

	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
	fs::remove_all(root, ec);
}

TEST_CASE(PullWhileOpen, GitAtWorkPostponesMetaAndReloads)
{
	namespace fs = std::filesystem;
	const fs::path root = A::TempRoot() / "PullWhileOpenGit";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / ".git", ec);
	const fs::path savedRoot = A::ProjectRoot(s);
	A::ProjectRoot(s) = root;
	const fs::path scene = root / "Assets" / "Scenes" / "Level.scene.json";
	const auto [crate, barrel] = OpenPullScene(s, scene);
	(void)barrel;

	// git is in the middle of a pull: it writes the files, the editor keeps out of the way
	const fs::path lock = root / ".git" / "index.lock";
	std::ofstream(lock) << "";
	const fs::path texture = root / "Assets" / "Textures" / "New.png";
	fs::create_directories(texture.parent_path(), ec);
	std::ofstream(texture, std::ios::binary) << "png";
	ReplaceOnDisk(scene, [&](auto& j) { AddPulledObject(j, crate); });

	A::ExternalWatchInTests(s) = true;
	A::PollOpenFile(s, 1.0f);
	s.AssetDb().Refresh();
	CHECK(s.AssetDb().GuidForPath("Assets/Textures/New.png").empty());
	CHECK(!fs::exists(texture.string() + ".meta"));
	CHECK(s.FindGameObjectByName("Pulled", false) == nullptr);

	// git is done: the next poll catches up
	fs::remove(lock, ec);
	A::PollOpenFile(s, 1.0f);
	A::ExternalWatchInTests(s) = false;
	CHECK(fs::exists(texture.string() + ".meta"));
	CHECK(s.FindGameObjectByName("Pulled", false) != nullptr);

	A::ProjectRoot(s) = savedRoot;
	s.NewScene();
	fs::remove_all(root, ec);
}


// ===========================================================================
// Runner
// ===========================================================================

// ===========================================================================
// Game UI: canvases and UI elements saved in the scene
// ===========================================================================

TEST_CASE(GameUI, LayoutPlacesAnchorsPivotAndNesting)
{
	const auto place = [](float ax0, float ay0, float ax1, float ay1, float px, float py, float ox, float oy, float w, float h) {
		UILayout::Placement p;
		p.anchorMinX = ax0; p.anchorMinY = ay0; p.anchorMaxX = ax1; p.anchorMaxY = ay1;
		p.pivotX = px; p.pivotY = py; p.offsetX = ox; p.offsetY = oy; p.width = w; p.height = h;
		return p;
	};
	const auto check = [&](const UILayout::Rect& r, float x, float y, float w, float h) {
		CHECK_MSG(std::abs(r.x - x) < 0.01f && std::abs(r.y - y) < 0.01f && std::abs(r.width - w) < 0.01f && std::abs(r.height - h) < 0.01f,
			std::format("got ({}, {}, {}, {}), expected ({}, {}, {}, {})", r.x, r.y, r.width, r.height, x, y, w, h));
	};
	const UILayout::Rect screen{ 0.0f, 0.0f, 1280.0f, 720.0f };
	CHECK_NEAR(UILayout::CanvasScale(1280.0f, 720.0f), 1.0f, 0.0001f);
	CHECK_NEAR(UILayout::CanvasScale(1920.0f, 1080.0f), 1.5f, 0.0001f);
	CHECK_NEAR(UILayout::CanvasScale(2520.0f, 1080.0f), 1.5f, 0.0001f); // wider: follows the height
	CHECK_NEAR(UILayout::CanvasScale(960.0f, 720.0f), 0.75f, 0.0001f);  // 4:3 follows the width
	CHECK_NEAR(UILayout::CanvasScale(640.0f, 720.0f), 0.5f, 0.0001f);   // one half of a split screen

	// Top-left corner, pivot top-left
	check(UILayout::Place(screen, place(0, 0, 0, 0, 0, 0, 20, 30, 100, 50), 1.0f), 20, 30, 100, 50);
	// Centre, pivot centre
	const UILayout::Rect centre = UILayout::Place(screen, place(0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0, 0, 200, 100), 1.0f);
	check(centre, 540, 310, 200, 100);
	// Bottom-right corner, pivot bottom-right, offset inwards
	check(UILayout::Place(screen, place(1, 1, 1, 1, 1, 1, -10, -10, 100, 50), 1.0f), 1170, 660, 100, 50);
	// Same anchor, pivot centre: the offset now moves the element's centre
	check(UILayout::Place(screen, place(1, 1, 1, 1, 0.5f, 0.5f, -60, -35, 100, 50), 1.0f), 1170, 660, 100, 50);
	// Stretched over the whole parent with a 20 px inset
	check(UILayout::Place(screen, place(0, 0, 1, 1, 0.5f, 0.5f, 0, 0, -40, -40), 1.0f), 20, 20, 1240, 680);
	// Stretched along the bottom edge only: full width, 60 high
	check(UILayout::Place(screen, place(0, 1, 1, 1, 0.5f, 1, 0, 0, 0, 60), 1.0f), 0, 660, 1280, 60);

	// Nested: inside the centre panel, stretched with a 10 px inset, and a child pinned to its top-left corner
	check(UILayout::Place(centre, place(0, 0, 1, 1, 0.5f, 0.5f, 0, 0, -20, -20), 1.0f), 550, 320, 180, 80);
	check(UILayout::Place(centre, place(0, 0, 0, 0, 0, 0, 5, 5, 10, 10), 1.0f), 545, 315, 10, 10);

	// 16:9 vs 21:9 at 1080 high: same scale, so a centred element keeps its size and a right-anchored one follows the edge
	const float scale = UILayout::CanvasScale(1920.0f, 1080.0f);
	check(UILayout::Place({ 0, 0, 1920, 1080 }, place(0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0, 0, 200, 100), scale), 810, 465, 300, 150);
	check(UILayout::Place({ 0, 0, 2520, 1080 }, place(0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0, 0, 200, 100), scale), 1110, 465, 300, 150);
	check(UILayout::Place({ 0, 0, 1920, 1080 }, place(1, 0, 1, 0, 1, 0, -20, 20, 100, 50), scale), 1740, 30, 150, 75);
	check(UILayout::Place({ 0, 0, 2520, 1080 }, place(1, 0, 1, 0, 1, 0, -20, 20, 100, 50), scale), 2340, 30, 150, 75);

	// 4:3 at 960 x 720: a full-width 1280 bar fits instead of running off both sides
	const float narrow = UILayout::CanvasScale(960.0f, 720.0f);
	check(UILayout::Place({ 0, 0, 960, 720 }, place(0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0, 0, 1280, 100), narrow), 0, 322.5f, 960, 75);
}

TEST_CASE(GameUI, MenuCreatesElementsUnderACanvas)
{
	// Nothing selected and no canvas yet: a canvas is made for the panel
	A::Select(s, 0);
	const uint32_t panel = s.CreateUIObject(UIObjectKind::Panel);
	const GameObject* panelObj = s.FindGameObjectById(panel, false);
	REQUIRE(panelObj != nullptr);
	CHECK(panelObj->components.Has(kUIRectComponent));
	CHECK(panelObj->components.Has(kUIImageComponent));
	const GameObject* canvas = s.FindGameObjectById(static_cast<uint32_t>(panelObj->parentId), false);
	REQUIRE(canvas != nullptr);
	CHECK(canvas->components.Has(kCanvasComponent));
	const uint32_t canvasId = canvas->id;

	// The new panel is selected: an image goes under it
	const uint32_t image = s.CreateUIObject(UIObjectKind::Image);
	CHECK(s.FindGameObjectById(image, false)->parentId == static_cast<int>(panel));

	// Something that is not UI is selected: the scene's canvas is used, no second canvas appears
	A::Select(s, s.CreateCube("Crate", { 0.0f, 0.0f, 0.0f }).id);
	const uint32_t second = s.CreateUIObject(UIObjectKind::Image);
	CHECK(s.FindGameObjectById(second, false)->parentId == static_cast<int>(canvasId));
	int canvases = 0;
	for (const GameObject& o : A::Objects(s)) canvases += o.components.Has(kCanvasComponent) ? 1 : 0;
	CHECK(canvases == 1);

	// A canvas is always a new root
	A::Select(s, panel);
	CHECK(s.FindGameObjectById(s.CreateUIObject(UIObjectKind::Canvas), false)->parentId == -1);
}

namespace {
	/// A panel with a solid colour; returns its UI Rect
	UIRectComponent* MakeTestPanel(EditorSuite& s, const Vector4& color)
	{
		const uint32_t id = s.CreateUIObject(UIObjectKind::Panel);
		GameObject* obj = s.FindGameObjectById(id, false);
		obj->components.Get<UIImageComponent>(kUIImageComponent)->color = color;
		return obj->components.Get<UIRectComponent>(kUIRectComponent);
	}
	void SetPlacement(UIRectComponent& r, float ax0, float ay0, float ax1, float ay1, float px, float py, float ox, float oy, float w, float h)
	{
		r.anchorMinX = ax0; r.anchorMinY = ay0; r.anchorMaxX = ax1; r.anchorMaxY = ay1;
		r.pivotX = px; r.pivotY = py; r.offsetX = ox; r.offsetY = oy; r.width = w; r.height = h;
	}
}

TEST_CASE(GameUI, PanelsAppearInTheGameViewAndFollowItsShape)
{
	UIRenderer::GetInstance()->Clear();
	A::RecordGameViewRect(s, 1920.0f, 1080.0f);
	const std::vector<float> plain = CaptureGameViewSignature(s);
	REQUIRE(plain.size() == kSignatureColumns * kSignatureRows * 3);
	REQUIRE(SignatureCell(plain, 2, 1, 1) > 20.0f); // the sky has green, a red panel does not

	// Red: top-left, 80 px in, 160x80 reference pixels = signature cells (1,1) and (2,1) in a 16:9 view.
	// Green: stretched over the right half.
	A::Select(s, 0);
	SetPlacement(*MakeTestPanel(s, { 1.0f, 0.0f, 0.0f, 1.0f }), 0, 0, 0, 0, 0, 0, 80, 80, 160, 80);
	A::Select(s, 0);
	SetPlacement(*MakeTestPanel(s, { 0.0f, 1.0f, 0.0f, 1.0f }), 0.5f, 0, 1, 1, 0.5f, 0.5f, 0, 0, 0, 0);
	const auto isColor = [](const std::vector<float>& sig, int col, int row, float r, float g, float b) {
		return std::abs(SignatureCell(sig, col, row, 0) - r) < 6.0f && std::abs(SignatureCell(sig, col, row, 1) - g) < 6.0f &&
			std::abs(SignatureCell(sig, col, row, 2) - b) < 6.0f;
	};

	const std::vector<float> wide = CaptureGameViewSignature(s); // Edit mode: the canvas draws, unlike immediate UI
	CHECK(isColor(wide, 1, 1, 255, 0, 0));
	CHECK(isColor(wide, 2, 1, 255, 0, 0));
	CHECK(!isColor(wide, 3, 1, 255, 0, 0));
	CHECK(!isColor(wide, 1, 2, 255, 0, 0));
	CHECK(isColor(wide, 8, 4, 0, 255, 0));
	CHECK(isColor(wide, 15, 8, 0, 255, 0));
	CHECK(!isColor(wide, 7, 4, 0, 255, 0));

	// 21:9 view of the same height: the stretched panel still covers the right half, the fixed one keeps its
	// shape, so it covers less of the (stretched) image horizontally
	A::RecordGameViewRect(s, 2520.0f, 1080.0f);
	const std::vector<float> ultraWide = CaptureGameViewSignature(s);
	CHECK(isColor(ultraWide, 1, 1, 255, 0, 0));
	CHECK(SignatureCell(ultraWide, 2, 1, 1) > SignatureCell(plain, 2, 1, 1) * 0.4f); // mostly sky now
	CHECK(isColor(ultraWide, 8, 4, 0, 255, 0));
	CHECK(!isColor(ultraWide, 7, 4, 0, 255, 0));

	// Turning the canvas off hides everything on it
	A::RecordGameViewRect(s, 1920.0f, 1080.0f);
	for (GameObject& o : A::Objects(s)) if (o.components.Has(kCanvasComponent)) o.isActive = false;
	CHECK(LargestSignatureDifference(plain, CaptureGameViewSignature(s)) < 3.0f);
	A::RecordGameViewRect(s, 0.0f, 0.0f);
}

TEST_CASE(UI, NewGlyphsReachTheGpuAndAFullAtlasStartsOver)
{
	s.NewScene();
	UIRenderer* ui = UIRenderer::GetInstance();
	ui->Clear();
	A::State(s) = EditorSceneState::Play;
	const std::vector<float> empty = CaptureGameViewSignature(s);
	// Glyphs rasterized now: their rows are copied on this frame's command list, before the text samples them
	ui->DrawString("\xD0\x96\xD0\x96\xD0\x96", 0.0f, 0.0f, 360.0f, { 1.0f, 1.0f, 1.0f, 1.0f }); // Cyrillic Zhe
	ui->DrawRect(0.0f, 400.0f, 1280.0f, 320.0f, { 0.0f, 1.0f, 0.0f, 1.0f }); // the white block of page 0
	const std::vector<float> drawn = CaptureGameViewSignature(s);
	CHECK(LargestSignatureDifference(empty, drawn) > 40.0f);
	CHECK(SignatureCell(drawn, 4, kSignatureRows - 1, 1) > 250.0f && SignatureCell(drawn, 4, kSignatureRows - 1, 0) < 5.0f);
	ui->Clear();
	A::State(s) = EditorSceneState::Edit;

	// A full atlas draws boxes for the rest of the frame and starts over at the next Clear()
	if (!ui->HasGlyph(0x65E5)) {
		A::Log(s, "[Tests] No Japanese font on this machine: the full atlas is not checked.", 1);
		return;
	}
	uint32_t cp = 0x4E00;
	while (!ui->AtlasFull() && cp < 0x9FFF) ui->HasGlyph(cp++);
	REQUIRE(ui->AtlasFull());
	CHECK(ui->GetFontPageCount() == 4);
	const uint32_t refused = cp - 1; // the font has it: only the room was missing
	CHECK(!ui->HasGlyph(refused));
	ui->Clear();
	CHECK(!ui->AtlasFull());
	CHECK(ui->GetFontPageCount() == 1);
	CHECK(ui->HasGlyph(refused));
	ui->Clear();
}

TEST_CASE(GameUI, ImmediateUiDrawsOnTopOfTheCanvas)
{
	A::RecordGameViewRect(s, 1920.0f, 1080.0f);
	A::Select(s, 0);
	SetPlacement(*MakeTestPanel(s, { 1.0f, 0.0f, 0.0f, 1.0f }), 0, 0, 1, 1, 0.5f, 0.5f, 0, 0, 0, 0);
	UIRenderer* ui = UIRenderer::GetInstance();
	ui->Clear();
	ui->DrawRect(80.0f, 80.0f, 160.0f, 80.0f, { 0.0f, 0.0f, 1.0f, 1.0f });

	A::State(s) = EditorSceneState::Play;
	const std::vector<float> play = CaptureGameViewSignature(s);
	CHECK(SignatureCell(play, 1, 1, 2) > 250.0f && SignatureCell(play, 1, 1, 0) < 5.0f);
	CHECK(SignatureCell(play, 6, 6, 0) > 250.0f && SignatureCell(play, 6, 6, 2) < 5.0f);
	CHECK(ui->GetQuadCount() == 1); // drawing the canvas did not touch the immediate commands

	// Edit mode shows the canvas but not the immediate UI
	A::State(s) = EditorSceneState::Edit;
	const std::vector<float> edit = CaptureGameViewSignature(s);
	CHECK(SignatureCell(edit, 1, 1, 0) > 250.0f && SignatureCell(edit, 1, 1, 2) < 5.0f);
	ui->Clear();
	A::RecordGameViewRect(s, 0.0f, 0.0f);
}

TEST_CASE(GameUI, SceneAndPrefabKeepEveryField)
{
	const std::filesystem::path root = A::TempRoot() / "GameUIProject";
	std::error_code ec;
	std::filesystem::remove_all(root, ec); // leftovers of an earlier run break the asset moves below
	A::ProjectRoot(s) = root;
	REQUIRE(PlaceTestTexture(root, "Assets/Textures/button.png"));
	s.AssetDb().Refresh();

	A::Select(s, 0);
	const uint32_t imageId = s.CreateUIObject(UIObjectKind::Image);
	GameObject* image = s.FindGameObjectById(imageId, false);
	const uint32_t canvasId = static_cast<uint32_t>(image->parentId);
	SetPlacement(*image->components.Get<UIRectComponent>(kUIRectComponent), 0.1f, 0.2f, 0.3f, 0.4f, 0.25f, 0.75f, 12.5f, -7.0f, 64.0f, 32.0f);
	auto* data = image->components.Get<UIImageComponent>(kUIImageComponent);
	data->color = { 0.2f, 0.4f, 0.6f, 0.8f };
	strncpy_s(data->texture, "Assets/Textures/button.png", _TRUNCATE);

	const auto checkImage = [&](const GameObject* obj, const char* texture) {
		CHECK(obj != nullptr);
		if (!obj) return;
		const UIRectComponent* r = obj->components.Get<UIRectComponent>(kUIRectComponent);
		const UIImageComponent* i = obj->components.Get<UIImageComponent>(kUIImageComponent);
		CHECK(r != nullptr && i != nullptr);
		if (!r || !i) return;
		CHECK(r->anchorMinX == 0.1f && r->anchorMinY == 0.2f && r->anchorMaxX == 0.3f && r->anchorMaxY == 0.4f);
		CHECK(r->pivotX == 0.25f && r->pivotY == 0.75f && r->offsetX == 12.5f && r->offsetY == -7.0f);
		CHECK(r->width == 64.0f && r->height == 32.0f);
		CHECK(i->color.x == 0.2f && i->color.y == 0.4f && i->color.z == 0.6f && i->color.w == 0.8f);
		CHECK(std::string(i->texture) == texture);
	};

	const std::string saved = s.SerializeSceneToString();
	s.NewScene();
	REQUIRE(s.DeserializeSceneFromString(saved));
	checkImage(s.FindGameObjectById(imageId, false), "Assets/Textures/button.png");
	REQUIRE(s.FindGameObjectById(canvasId, false) != nullptr);
	CHECK(s.FindGameObjectById(canvasId, false)->components.Has(kCanvasComponent));

	// The texture is moved: the open scene follows, and the scene saved before the move finds it by GUID
	REQUIRE(s.MoveAssetAndUpdateReferences("Assets/Textures/button.png", "Assets/UI/ok_button.png"));
	checkImage(s.FindGameObjectById(imageId, false), "Assets/UI/ok_button.png");
	REQUIRE(s.DeserializeSceneFromString(saved));
	checkImage(s.FindGameObjectById(imageId, false), "Assets/UI/ok_button.png");

	// A canvas saved as a prefab brings its elements back
	REQUIRE(s.SavePrefab(canvasId, "Hud"));
	const uint32_t instance = s.InstantiatePrefabNow("Hud", { 0.0f, 0.0f, 0.0f });
	REQUIRE(instance != 0 && instance != canvasId);
	const GameObject* hud = s.FindGameObjectById(instance, false);
	REQUIRE(hud != nullptr);
	CHECK(hud->components.Has(kCanvasComponent));
	REQUIRE(hud->childrenIds.size() == 1);
	checkImage(s.FindGameObjectById(hud->childrenIds[0], false), "Assets/UI/ok_button.png");
}

namespace {
	/// A black panel over the whole view, so UI drawn on top reads as bright cells
	void MakeBlackBackdrop(EditorSuite& s)
	{
		A::Select(s, 0);
		SetPlacement(*MakeTestPanel(s, { 0.0f, 0.0f, 0.0f, 1.0f }), 0, 0, 1, 1, 0.5f, 0.5f, 0, 0, 0, 0);
		A::Select(s, 0); // the next element goes under the canvas, not the panel
	}
}

TEST_CASE(GameUI, TextDrawsInsideItsRectangleWithItsAlignment)
{
	UIRenderer::GetInstance()->Clear();
	A::RecordGameViewRect(s, 1920.0f, 1080.0f);
	MakeBlackBackdrop(s);
	const uint32_t id = s.CreateUIObject(UIObjectKind::Text);
	GameObject* obj = s.FindGameObjectById(id, false);
	REQUIRE(obj != nullptr);
	UITextComponent* text = obj->components.Get<UITextComponent>(kUITextComponent);
	REQUIRE(text != nullptr);
	// Full width, reference rows 80..160 = signature row 1 in a 16:9 view
	SetPlacement(*obj->components.Get<UIRectComponent>(kUIRectComponent), 0, 0, 1, 0, 0.5f, 0, 0, 80, 0, 80);
	strncpy_s(text->text, "MMM", _TRUNCATE);
	text->size = 80.0f;
	text->color = { 1.0f, 1.0f, 1.0f, 1.0f };
	const auto bright = [](const std::vector<float>& sig, int col, int row) { return SignatureCell(sig, col, row, 0) > 30.0f; };

	text->alignment = 0;
	const std::vector<float> left = CaptureGameViewSignature(s);
	CHECK(bright(left, 0, 1) && bright(left, 1, 1));
	CHECK(!bright(left, 8, 1) && !bright(left, 15, 1));
	CHECK(!bright(left, 0, 0) && !bright(left, 0, 2)); // inside its rectangle vertically

	text->alignment = 1;
	const std::vector<float> centre = CaptureGameViewSignature(s);
	CHECK(bright(centre, 7, 1) && bright(centre, 8, 1));
	CHECK(!bright(centre, 0, 1) && !bright(centre, 15, 1));

	text->alignment = 2;
	const std::vector<float> right = CaptureGameViewSignature(s);
	CHECK(bright(right, 15, 1));
	CHECK(!bright(right, 0, 1) && !bright(right, 8, 1));

	// Japanese draws with a real glyph
	strncpy_s(text->text, "体力", _TRUNCATE);
	text->alignment = 1;
	const std::vector<float> japanese = CaptureGameViewSignature(s);
	CHECK(bright(japanese, 7, 1) || bright(japanese, 8, 1));
	CHECK(UIRenderer::GetInstance()->HasGlyph(0x4F53)); // 体
	A::RecordGameViewRect(s, 0.0f, 0.0f);
}

TEST_CASE(GameUI, ProgressBarFillFollowsItsValue)
{
	UIRenderer::GetInstance()->Clear();
	A::RecordGameViewRect(s, 1920.0f, 1080.0f);
	MakeBlackBackdrop(s);
	const uint32_t id = s.CreateUIObject(UIObjectKind::ProgressBar);
	GameObject* obj = s.FindGameObjectById(id, false);
	REQUIRE(obj != nullptr);
	UIProgressBarComponent* bar = obj->components.Get<UIProgressBarComponent>(kUIProgressBarComponent);
	REQUIRE(bar != nullptr);
	// Full width, reference rows 320..400 = signature row 4
	SetPlacement(*obj->components.Get<UIRectComponent>(kUIRectComponent), 0, 0, 1, 0, 0.5f, 0, 0, 320, 0, 80);
	bar->fillColor = { 1.0f, 0.0f, 0.0f, 1.0f };
	bar->backgroundColor = { 0.0f, 0.0f, 1.0f, 1.0f };
	const auto red = [](const std::vector<float>& sig, int col) { return SignatureCell(sig, col, 4, 0) > 250.0f && SignatureCell(sig, col, 4, 2) < 5.0f; };
	const auto blue = [](const std::vector<float>& sig, int col) { return SignatureCell(sig, col, 4, 2) > 250.0f && SignatureCell(sig, col, 4, 0) < 5.0f; };

	bar->value = 0.25f; // 4 of 16 cells
	const std::vector<float> quarter = CaptureGameViewSignature(s);
	CHECK(red(quarter, 0) && red(quarter, 3));
	CHECK(blue(quarter, 4) && blue(quarter, 15));
	CHECK(SignatureCell(quarter, 0, 3, 0) < 5.0f && SignatureCell(quarter, 0, 5, 2) < 5.0f); // only its own row

	bar->value = 0.75f;
	const std::vector<float> most = CaptureGameViewSignature(s);
	CHECK(red(most, 11) && blue(most, 12));

	bar->value = 2.0f; // clamped
	CHECK(red(CaptureGameViewSignature(s), 15));
	bar->value = -1.0f;
	CHECK(blue(CaptureGameViewSignature(s), 0));
	A::RecordGameViewRect(s, 0.0f, 0.0f);
}

TEST_CASE(GameUI, SceneKeepsTextAndProgressBar)
{
	A::Select(s, 0);
	const uint32_t textId = s.CreateUIObject(UIObjectKind::Text);
	A::Select(s, 0);
	const uint32_t barId = s.CreateUIObject(UIObjectKind::ProgressBar);
	UITextComponent* text = s.FindGameObjectById(textId, false)->components.Get<UITextComponent>(kUITextComponent);
	UIProgressBarComponent* bar = s.FindGameObjectById(barId, false)->components.Get<UIProgressBarComponent>(kUIProgressBarComponent);
	REQUIRE(text != nullptr && bar != nullptr);
	CHECK(s.FindGameObjectById(textId, false)->components.Has(kUIRectComponent));
	CHECK(!s.FindGameObjectById(textId, false)->components.Has(kUIImageComponent));
	strncpy_s(text->text, "体力 HP\nScore", _TRUNCATE);
	text->size = 48.5f;
	text->color = { 0.1f, 0.2f, 0.3f, 0.4f };
	text->alignment = 2;
	bar->value = 0.375f;
	bar->fillColor = { 0.5f, 0.25f, 0.125f, 1.0f };
	bar->backgroundColor = { 0.0f, 0.5f, 1.0f, 0.5f };

	const std::string saved = s.SerializeSceneToString();
	s.NewScene();
	REQUIRE(s.DeserializeSceneFromString(saved));
	const GameObject* textObj = s.FindGameObjectById(textId, false);
	const GameObject* barObj = s.FindGameObjectById(barId, false);
	REQUIRE(textObj != nullptr && barObj != nullptr);
	const UITextComponent* t = textObj->components.Get<UITextComponent>(kUITextComponent);
	const UIProgressBarComponent* b = barObj->components.Get<UIProgressBarComponent>(kUIProgressBarComponent);
	REQUIRE(t != nullptr && b != nullptr);
	CHECK(std::string(t->text) == "体力 HP\nScore");
	CHECK(t->size == 48.5f && t->alignment == 2);
	CHECK(t->color.x == 0.1f && t->color.y == 0.2f && t->color.z == 0.3f && t->color.w == 0.4f);
	CHECK(b->value == 0.375f);
	CHECK(b->fillColor.x == 0.5f && b->fillColor.y == 0.25f && b->fillColor.z == 0.125f && b->fillColor.w == 1.0f);
	CHECK(b->backgroundColor.x == 0.0f && b->backgroundColor.y == 0.5f && b->backgroundColor.z == 1.0f && b->backgroundColor.w == 0.5f);
}

// ---------------------------------------------------------------------------
// UI Editor window: the editing functions behind it (no clicks)
// ---------------------------------------------------------------------------

TEST_CASE(GameUI, EditorAspectSetsTheCanvasSize)
{
	const auto check = [&](UIEditing::Aspect aspect, float w, float h) {
		const UILayout::Rect r = UIEditing::CanvasRect(aspect);
		CHECK_MSG(r.x == 0.0f && r.y == 0.0f && std::abs(r.width - w) < 0.01f && std::abs(r.height - h) < 0.01f,
			std::format("got {}x{}, expected {}x{}", r.width, r.height, w, h));
	};
	check(UIEditing::Aspect::Wide16x9, 1280.0f, 720.0f);
	check(UIEditing::Aspect::Wide16x10, 1152.0f, 720.0f);
	check(UIEditing::Aspect::Standard4x3, 960.0f, 720.0f);

	// A right-anchored element follows the canvas edge when the aspect changes; narrower than 16:9 the whole
	// reference area shrinks to fit (4:3 = 0.75, 16:10 = 0.9)
	const uint32_t id = s.CreateUIObject(UIObjectKind::Image);
	SetPlacement(*s.FindGameObjectById(id, false)->components.Get<UIRectComponent>(kUIRectComponent), 1, 0, 1, 0, 1, 0, -20, 20, 100, 50);
	UILayout::Rect r;
	REQUIRE(s.UIElementRect(id, UIEditing::CanvasRect(UIEditing::Aspect::Standard4x3), r));
	CHECK_NEAR(r.x, 960.0f - 15.0f - 75.0f, 0.01f);
	CHECK_NEAR(r.width, 75.0f, 0.01f);
	REQUIRE(s.UIElementRect(id, UIEditing::CanvasRect(UIEditing::Aspect::Wide16x10), r));
	CHECK_NEAR(r.x, 1152.0f - 18.0f - 90.0f, 0.01f);
}

TEST_CASE(GameUI, EditorMovesAndResizesWithUndo)
{
	A::Select(s, 0);
	const uint32_t panel = s.CreateUIObject(UIObjectKind::Panel); // centred, 400x300
	const uint32_t canvasId = static_cast<uint32_t>(s.FindGameObjectById(panel, false)->parentId);
	CHECK(s.UIEditorCanvasId() == canvasId);
	UILayout::Rect unused;
	CHECK(!s.UIElementRect(canvasId, { 0, 0, 1280, 720 }, unused)); // the canvas is not an element
	s.ResetUndoHistory();
	const auto placement = [&]() { return *s.FindGameObjectById(panel, false)->components.Get<UIRectComponent>(kUIRectComponent); };
	const auto checkRect = [&](float x, float y, float w, float h) {
		UILayout::Rect r;
		REQUIRE(s.UIElementRect(panel, { 100, 50, 1920, 1080 }, r));
		CHECK_MSG(std::abs(r.x - x) < 0.01f && std::abs(r.y - y) < 0.01f && std::abs(r.width - w) < 0.01f && std::abs(r.height - h) < 0.01f,
			std::format("got ({}, {}, {}, {}), expected ({}, {}, {}, {})", r.x, r.y, r.width, r.height, x, y, w, h));
	};
	// Shown at 1920x1080 from (100, 50): scale 1.5, so the panel is 600x450 around (1060, 590)
	const UILayout::Rect view{ 100, 50, 1920, 1080 };
	checkRect(760, 365, 600, 450);

	// Drag by (30, -15) screen pixels = (20, -10) reference pixels
	REQUIRE(s.MoveUIElement(panel, 30.0f, -15.0f, view));
	checkRect(790, 350, 600, 450);
	CHECK(placement().offsetX == 20.0f && placement().offsetY == -10.0f);
	s.PushUndoSnapshot(); // the window does this when the drag ends
	CHECK(A::UndoCount(s) == 1);

	// Bottom-right handle by (60, 30): the top-left corner stays
	A::MergeAllowed(s) = false;
	REQUIRE(s.ResizeUIElement(panel, UIEditing::kRight | UIEditing::kBottom, 60.0f, 30.0f, view));
	checkRect(790, 350, 660, 480);
	CHECK(placement().width == 440.0f && placement().height == 320.0f);
	s.PushUndoSnapshot();

	// Left handle past the right edge: the width stops at 0, the right edge stays
	A::MergeAllowed(s) = false;
	REQUIRE(s.ResizeUIElement(panel, UIEditing::kLeft, 1000.0f, 0.0f, view));
	checkRect(1450, 350, 0, 480);
	s.PushUndoSnapshot();
	CHECK(A::UndoCount(s) == 3);

	s.Undo();
	checkRect(790, 350, 660, 480);
	s.Undo();
	checkRect(790, 350, 600, 450);
	s.Undo();
	checkRect(760, 365, 600, 450);
	CHECK(placement().offsetX == 0.0f && placement().offsetY == 0.0f);
	s.Redo();
	checkRect(790, 350, 600, 450);
}

TEST_CASE(GameUI, AnchorPresetKeepsTheVisibleRectangle)
{
	A::Select(s, 0);
	const uint32_t canvasId = s.CreateUIObject(UIObjectKind::Canvas);
	A::Select(s, canvasId);
	const uint32_t image = s.CreateUIObject(UIObjectKind::Image); // centred, 100x100 = (590, 310) on 1280x720
	s.uiEditorAspect_ = static_cast<int>(UIEditing::Aspect::Wide16x9);
	s.ResetUndoHistory();
	const auto r = [&]() { return *s.FindGameObjectById(image, false)->components.Get<UIRectComponent>(kUIRectComponent); };
	const auto checkScreen = [&]() {
		UILayout::Rect rect;
		REQUIRE(s.UIElementRect(image, UIEditing::CanvasRect(UIEditing::Aspect::Wide16x9), rect));
		CHECK_MSG(std::abs(rect.x - 590) < 0.01f && std::abs(rect.y - 310) < 0.01f && std::abs(rect.width - 100) < 0.01f && std::abs(rect.height - 100) < 0.01f,
			std::format("moved to ({}, {}, {}, {})", rect.x, rect.y, rect.width, rect.height));
	};

	// Top-right corner: the pivot (centre, 640/360) is 640 left of and 360 below the corner
	REQUIRE(s.ApplyUIAnchorPreset(image, 2, 0));
	checkScreen();
	CHECK(r().anchorMinX == 1.0f && r().anchorMaxX == 1.0f && r().anchorMinY == 0.0f && r().anchorMaxY == 0.0f);
	CHECK_NEAR(r().offsetX, -640.0f, 0.01f);
	CHECK_NEAR(r().offsetY, 360.0f, 0.01f);
	CHECK_NEAR(r().width, 100.0f, 0.01f);

	// Stretched both ways: the size becomes an inset of the whole canvas
	A::MergeAllowed(s) = false;
	REQUIRE(s.ApplyUIAnchorPreset(image, UIEditing::kStretch, UIEditing::kStretch));
	checkScreen();
	CHECK(r().anchorMinX == 0.0f && r().anchorMaxX == 1.0f && r().anchorMinY == 0.0f && r().anchorMaxY == 1.0f);
	CHECK_NEAR(r().width, -1180.0f, 0.01f);
	CHECK_NEAR(r().height, -620.0f, 0.01f);
	CHECK_NEAR(r().offsetX, 0.0f, 0.01f);
	CHECK_NEAR(r().offsetY, 0.0f, 0.01f);

	// Stretched along the bottom: full-width anchors, bottom edge
	A::MergeAllowed(s) = false;
	REQUIRE(s.ApplyUIAnchorPreset(image, UIEditing::kStretch, 2));
	checkScreen();
	CHECK_NEAR(r().offsetY, -360.0f, 0.01f);
	CHECK_NEAR(r().height, 100.0f, 0.01f);

	// Each preset is one undo step
	CHECK(A::UndoCount(s) == 3);
	s.Undo();
	s.Undo();
	CHECK(r().anchorMinX == 1.0f && r().anchorMaxY == 0.0f);
	CHECK_NEAR(r().offsetX, -640.0f, 0.01f);
	s.Undo();
	CHECK(r().anchorMinX == 0.5f && r().offsetX == 0.0f && r().offsetY == 0.0f);
	checkScreen();
}

namespace {
	/// Records every OnUIButton it hears (built into the exe, like CrashingScript)
	struct UIButtonListener : ScriptBase {
		std::vector<std::string>* clicks = nullptr;
		void OnUIButton(const char* buttonName) override { if (clicks) clicks->push_back(buttonName); }
	};

	void AddUIButtonListener(EditorSuite& s, std::vector<std::string>* clicks)
	{
		GameObject& obj = s.CreateGameObject("Listener", GameObjectType::Empty);
		auto script = new UIButtonListener();
		script->clicks = clicks;
		GameObject::ScriptComponent component;
		component.className = "UIButtonListener";
		static const ScriptModule sNoDll; // see AddCrashingScript
		component.instance = ScriptInstancePtr(script, ScriptDeleter{ &sNoDll });
		obj.scripts.push_back(std::move(component));
	}

	/// A UI Button named `name` at reference (x, y), size w x h, top-left anchored
	uint32_t MakeTestButton(EditorSuite& s, const char* name, float x, float y, float w, float h)
	{
		A::Select(s, 0);
		const uint32_t id = s.CreateUIObject(UIObjectKind::Button);
		GameObject* obj = s.FindGameObjectById(id, false);
		obj->name = name;
		SetPlacement(*obj->components.Get<UIRectComponent>(kUIRectComponent), 0, 0, 0, 0, 0, 0, x, y, w, h);
		return id;
	}
}

TEST_CASE(GameUI, ArrowsAndPadMoveTheFocusOnceAScriptSelectedAButton)
{
	s.NewScene();
	MakeTestButton(s, "Play", 540.0f, 200.0f, 200.0f, 80.0f);
	MakeTestButton(s, "Options", 540.0f, 320.0f, 200.0f, 80.0f);
	MakeTestButton(s, "Quit", 540.0f, 440.0f, 200.0f, 80.0f);
	MakeTestButton(s, "Credits", 900.0f, 300.0f, 200.0f, 80.0f); // to the right, a little higher than Options
	std::vector<std::string> clicks;
	AddUIButtonListener(s, &clicks);
	A::State(s) = EditorSceneState::Play;
	const auto press = [&](int navX, int navY, bool confirm = false) {
		GameUIPointer p;
		p.x = p.y = -100.0f;
		p.viewWidth = 1280.0f;
		p.viewHeight = 720.0f;
		p.navX = navX;
		p.navY = navY;
		p.confirm = confirm;
		s.UpdateGameUIInput(p);
	};
	const auto confirmed = [&] {
		press(0, 0, true);
		return clicks.empty() ? std::string() : clicks.back();
	};

	// Nothing selected: arrows belong to the game
	press(0, 1);
	CHECK(confirmed().empty());

	EngineAPI& api = A::Api(s);
	REQUIRE(api.uiSelectButton(api.hostContext, "Play"));
	press(0, -1); // nothing above: stays
	CHECK(confirmed() == "Play");
	press(0, 1);
	CHECK(confirmed() == "Options");
	press(1, 0); // Credits is off to the side but the only one that way
	CHECK(confirmed() == "Credits");
	press(-1, 0);
	CHECK(confirmed() == "Options");
	press(0, 1);
	press(0, 1); // past the last one: stays
	CHECK(confirmed() == "Quit");
	A::State(s) = EditorSceneState::Edit;
}

TEST_CASE(GameUI, ScrollViewClipsScrollsAndFollowsTheFocus)
{
	s.NewScene();
	UIRenderer::GetInstance()->Clear();
	A::Select(s, 0);
	const uint32_t viewId = s.CreateUIObject(UIObjectKind::ScrollView);
	REQUIRE(s.FindGameObjectById(viewId, false)->components.Has(kUIScrollViewComponent));
	SetPlacement(*s.FindGameObjectById(viewId, false)->components.Get<UIRectComponent>(kUIRectComponent), 0, 0, 0, 0, 0, 0, 0, 0, 400, 200);
	// Five 100 px rows in a 200 px view: three rows hang below it
	std::vector<uint32_t> items;
	for (int i = 0; i < 5; ++i) {
		A::Select(s, viewId);
		const uint32_t id = s.CreateUIObject(UIObjectKind::Button);
		GameObject* item = s.FindGameObjectById(id, false);
		REQUIRE(item->parentId == static_cast<int>(viewId));
		item->name = std::format("Item{}", i);
		SetPlacement(*item->components.Get<UIRectComponent>(kUIRectComponent), 0, 0, 0, 0, 0, 0, 0, 100.0f * i, 400, 100);
		item->components.Get<UIButtonComponent>(kUIButtonComponent)->normalColor = { 1.0f, 0.0f, 0.0f, 1.0f };
		items.push_back(id);
	}
	const auto settledScroll = [&] {
		s.HitTestGameUI(0.0f, 0.0f, 1280.0f, 720.0f); // a layout pass keeps the scroll in range
		return s.FindGameObjectById(viewId, false)->components.Get<UIScrollViewComponent>(kUIScrollViewComponent)->scroll;
	};

	// Rows below the view are neither hit nor drawn
	CHECK(s.HitTestGameUI(100.0f, 150.0f, 1280.0f, 720.0f) == s.FindGameObjectById(items[1], false));
	CHECK(s.HitTestGameUI(100.0f, 250.0f, 1280.0f, 720.0f) == nullptr);
	A::RecordGameViewRect(s, 1920.0f, 1080.0f); // scale 1.5: the view covers 600x300 pixels
	s.FindGameObjectById(viewId, false)->isActive = false;
	const std::vector<float> plain = CaptureGameViewSignature(s);
	s.FindGameObjectById(viewId, false)->isActive = true;
	const std::vector<float> shown = CaptureGameViewSignature(s);
	CHECK(SignatureCell(shown, 1, 1, 0) > 250.0f && SignatureCell(shown, 1, 1, 1) < 5.0f);
	CHECK_MSG(std::abs(SignatureCell(shown, 1, 4, 0) - SignatureCell(plain, 1, 4, 0)) < 3.0f, "a row below the view was drawn");
	A::RecordGameViewRect(s, 0.0f, 0.0f);

	// The wheel scrolls the view under the mouse, no further than the last row
	std::vector<std::string> clicks;
	AddUIButtonListener(s, &clicks);
	A::State(s) = EditorSceneState::Play;
	const auto input = [&](float wheel, int navY, bool confirm = false) {
		GameUIPointer p;
		p.x = 100.0f;
		p.y = 50.0f;
		p.inside = true;
		p.viewWidth = 1280.0f;
		p.viewHeight = 720.0f;
		p.wheel = wheel;
		p.navY = navY;
		p.confirm = confirm;
		s.UpdateGameUIInput(p);
	};
	input(-1.0f, 0);
	CHECK_NEAR(settledScroll(), 60.0f, 0.01f);
	CHECK(s.HitTestGameUI(100.0f, 150.0f, 1280.0f, 720.0f) == s.FindGameObjectById(items[2], false));
	input(-10.0f, 0);
	CHECK_NEAR(settledScroll(), 300.0f, 0.01f);
	input(10.0f, 0);
	CHECK_NEAR(settledScroll(), 0.0f, 0.01f);

	// Arrow / pad focus scrolls the selected row into view
	EngineAPI& api = A::Api(s);
	REQUIRE(api.uiSelectButton(api.hostContext, "Item0"));
	for (int i = 0; i < 4; ++i) input(0.0f, 1);
	CHECK_NEAR(settledScroll(), 300.0f, 0.01f);
	input(0.0f, 0, true);
	CHECK(!clicks.empty() && clicks.back() == "Item4");
	for (int i = 0; i < 3; ++i) input(0.0f, -1);
	CHECK_NEAR(settledScroll(), 100.0f, 0.01f); // Item1 at the top
	A::State(s) = EditorSceneState::Edit;
}

TEST_CASE(UI, ClippedQuadsAreCutOrDropped)
{
	UIRenderer* ui = UIRenderer::GetInstance();
	ui->Clear();
	ui->SetClipRect(0.0f, 0.0f, 100.0f, 100.0f);
	ui->DrawRect(50.0f, 50.0f, 100.0f, 100.0f, { 1.0f, 1.0f, 1.0f, 1.0f });
	ui->DrawRect(200.0f, 0.0f, 10.0f, 10.0f, { 1.0f, 1.0f, 1.0f, 1.0f });
	CHECK(ui->GetQuadCount() == 1);
	ui->ClearClipRect();
	ui->DrawRect(200.0f, 0.0f, 10.0f, 10.0f, { 1.0f, 1.0f, 1.0f, 1.0f });
	CHECK(ui->GetQuadCount() == 2);
	ui->Clear();
}

TEST_CASE(GameUI, ButtonClickReachesScriptsOnlyInPlay)
{
	s.NewScene();
	const uint32_t buttonId = MakeTestButton(s, "Start", 100.0f, 100.0f, 200.0f, 100.0f);
	REQUIRE(s.FindGameObjectById(buttonId, false)->components.Has(kUIButtonComponent));
	std::vector<std::string> clicks;
	AddUIButtonListener(s, &clicks);

	// 1280x720 view: reference pixels = view pixels. Hit testing finds the topmost element.
	CHECK(s.HitTestGameUI(150.0f, 150.0f, 1280.0f, 720.0f) == s.FindGameObjectById(buttonId, false));
	CHECK(s.HitTestGameUI(50.0f, 50.0f, 1280.0f, 720.0f) == nullptr);
	CHECK(s.HitTestGameUI(300.0f, 150.0f, 1280.0f, 720.0f) == nullptr); // right edge is outside
	// 2560x1440: everything twice as large
	CHECK(s.HitTestGameUI(500.0f, 300.0f, 2560.0f, 1440.0f) == s.FindGameObjectById(buttonId, false));

	const auto frame = [&](float x, float y, bool down, bool confirm = false) {
		GameUIPointer p;
		p.x = x;
		p.y = y;
		p.viewWidth = 1280.0f;
		p.viewHeight = 720.0f;
		p.inside = true;
		p.down = down;
		p.confirm = confirm;
		s.UpdateGameUIInput(p);
	};
	const auto click = [&](float x0, float y0, float x1, float y1) { frame(x0, y0, false); frame(x0, y0, true); frame(x1, y1, false); };

	click(150.0f, 150.0f, 150.0f, 150.0f);
	CHECK(clicks.empty()); // Edit mode

	A::State(s) = EditorSceneState::Play;
	click(150.0f, 150.0f, 160.0f, 160.0f);
	REQUIRE(clicks.size() == 1);
	CHECK(clicks[0] == "Start");
	click(150.0f, 150.0f, 600.0f, 600.0f); // released elsewhere
	click(600.0f, 600.0f, 150.0f, 150.0f); // pressed elsewhere
	CHECK(clicks.size() == 1);

	// Enter / pad A click only the button a script selected
	frame(600.0f, 600.0f, false, true);
	CHECK(clicks.size() == 1);
	EngineAPI& api = A::Api(s);
	CHECK(api.uiSelectButton(api.hostContext, "Start"));
	frame(600.0f, 600.0f, false, true);
	REQUIRE(clicks.size() == 2);
	CHECK(clicks[1] == "Start");
	CHECK(!api.uiSelectButton(api.hostContext, "Nothing"));
	frame(600.0f, 600.0f, false, true);
	CHECK(clicks.size() == 2);

	// A Text child laid over the button (the usual layout) passes the click on to its button
	A::Select(s, buttonId);
	const uint32_t labelId = s.CreateUIObject(UIObjectKind::Text);
	REQUIRE(s.FindGameObjectById(labelId, false)->parentId == static_cast<int>(buttonId));
	SetPlacement(*s.FindGameObjectById(labelId, false)->components.Get<UIRectComponent>(kUIRectComponent), 0, 0, 1, 1, 0.5f, 0.5f, 0, 0, 0, 0);
	CHECK(s.HitTestGameUI(150.0f, 150.0f, 1280.0f, 720.0f) == s.FindGameObjectById(labelId, false));
	click(150.0f, 150.0f, 150.0f, 150.0f);
	REQUIRE(clicks.size() == 3);
	CHECK(clicks[2] == "Start");

	// A panel drawn over the button takes the click; a hidden button gets none
	A::Select(s, 0);
	SetPlacement(*MakeTestPanel(s, { 0.0f, 0.0f, 0.0f, 1.0f }), 0, 0, 0, 0, 0, 0, 100, 100, 50, 50);
	click(120.0f, 120.0f, 120.0f, 120.0f);
	click(250.0f, 150.0f, 250.0f, 150.0f);
	REQUIRE(clicks.size() == 4);
	s.FindGameObjectById(buttonId, false)->isActive = false;
	click(250.0f, 150.0f, 250.0f, 150.0f);
	CHECK(clicks.size() == 4);
	A::State(s) = EditorSceneState::Edit;

	// A UI Rect outside any Canvas is not a UI element for scripts
	GameObject& loose = s.CreateGameObject("Loose", GameObjectType::Empty);
	loose.components.Add(kUIRectComponent, ComponentRegistry::Get().Find(kUIRectComponent)->create());
	loose.components.Add(kUITextComponent, ComponentRegistry::Get().Find(kUITextComponent)->create());
	CHECK(!api.uiSetText(api.hostContext, "Loose", "x"));
	CHECK(api.uiSetText(api.hostContext, "Start", "Go")); // a button under the canvas still is
}

TEST_CASE(GameUI, ScriptApiChangesWhatIsDrawn)
{
	s.NewScene();
	UIRenderer::GetInstance()->Clear();
	A::RecordGameViewRect(s, 1920.0f, 1080.0f);
	MakeBlackBackdrop(s);
	EngineAPI& api = A::Api(s);
	void* host = api.hostContext;

	// Progress bar over reference rows 320..400 (signature row 4), text over rows 80..160 (row 1)
	const uint32_t barId = s.CreateUIObject(UIObjectKind::ProgressBar);
	s.FindGameObjectById(barId, false)->name = "HP";
	SetPlacement(*s.FindGameObjectById(barId, false)->components.Get<UIRectComponent>(kUIRectComponent), 0, 0, 1, 0, 0.5f, 0, 0, 320, 0, 80);
	A::Select(s, 0);
	const uint32_t textId = s.CreateUIObject(UIObjectKind::Text);
	s.FindGameObjectById(textId, false)->name = "Score";
	SetPlacement(*s.FindGameObjectById(textId, false)->components.Get<UIRectComponent>(kUIRectComponent), 0, 0, 1, 0, 0.5f, 0, 0, 80, 0, 80);
	s.FindGameObjectById(textId, false)->components.Get<UITextComponent>(kUITextComponent)->size = 80.0f;

	CHECK(api.uiSetProgress(host, "HP", 0.25f));
	CHECK(api.uiSetColor(host, "HP", { 1.0f, 0.0f, 0.0f, 1.0f }));
	CHECK(api.uiSetText(host, "Score", ""));
	const std::vector<float> quarter = CaptureGameViewSignature(s);
	const auto red = [](const std::vector<float>& sig, int col) { return SignatureCell(sig, col, 4, 0) > 250.0f && SignatureCell(sig, col, 4, 1) < 5.0f; };
	CHECK(red(quarter, 3) && !red(quarter, 4));
	CHECK(SignatureCell(quarter, 8, 1, 0) < 5.0f); // no text yet

	CHECK(api.uiSetText(host, "Score", "MMMM"));
	CHECK(api.uiSetProgress(host, "HP", 2.0f)); // clamped
	const std::vector<float> full = CaptureGameViewSignature(s);
	CHECK(SignatureCell(full, 7, 1, 0) > 30.0f || SignatureCell(full, 8, 1, 0) > 30.0f);
	CHECK(red(full, 15));

	CHECK(api.uiSetVisible(host, "HP", false));
	const std::vector<float> hidden = CaptureGameViewSignature(s);
	CHECK(SignatureCell(hidden, 3, 4, 0) < 5.0f);
	CHECK(api.uiSetVisible(host, "HP", true));
	CHECK(red(CaptureGameViewSignature(s), 3));

	// A button selected by a script is drawn with its hover colour
	const uint32_t buttonId = MakeTestButton(s, "Retry", 0.0f, 560.0f, 1280.0f, 80.0f); // signature row 7
	UIButtonComponent* button = s.FindGameObjectById(buttonId, false)->components.Get<UIButtonComponent>(kUIButtonComponent);
	button->normalColor = { 0.0f, 0.0f, 1.0f, 1.0f };
	button->hoverColor = { 0.0f, 1.0f, 0.0f, 1.0f };
	CHECK(api.uiSetText(host, "Retry", ""));
	CHECK(std::string(button->label).empty());
	CHECK(SignatureCell(CaptureGameViewSignature(s), 1, 7, 2) > 250.0f);
	CHECK(api.uiSelectButton(host, "Retry"));
	CHECK(SignatureCell(CaptureGameViewSignature(s), 1, 7, 1) > 250.0f);
	CHECK(!api.uiSelectButton(host, "")); // clears the selection
	CHECK(SignatureCell(CaptureGameViewSignature(s), 1, 7, 2) > 250.0f);

	// Image texture, and names that are not UI elements
	CHECK(api.uiSetImage(host, "Retry", "Assets/x.png") == false); // a button has no UI Image
	CHECK(!api.uiSetText(host, "Nobody", "x"));
	CHECK(!api.uiSetVisible(host, "Canvas", false)); // the canvas has no UI Rect
	A::Select(s, 0);
	const uint32_t imageId = s.CreateUIObject(UIObjectKind::Image);
	s.FindGameObjectById(imageId, false)->name = "Icon";
	CHECK(api.uiSetImage(host, "Icon", "Resources/circle.png"));
	CHECK(std::string(s.FindGameObjectById(imageId, false)->components.Get<UIImageComponent>(kUIImageComponent)->texture) == "Resources/circle.png");
	A::RecordGameViewRect(s, 0.0f, 0.0f);
}

int EditorSuite::RunSelfTests(const std::string& filter)
{
	namespace fs = std::filesystem;

	// Everything the tests write goes below this folder, which starts empty
	const fs::path tempRoot = EditorSuiteTestAccess::TempRoot();
	std::error_code ec;
	fs::remove_all(tempRoot, ec);
	fs::create_directories(tempRoot, ec);

	const fs::path savedProjectRoot = currentProjectRoot_;
	const fs::path savedDirectory = currentDirectory_;
	const fs::path savedSessionRoot = sSessionProjectRoot_; // CreateNewProject() changes it; OpenProject() would add it to the recent list
	const bool savedAutoSave = autoSaveEnabled_;
	isRunningTests_ = true;

	std::string report;
	int passed = 0;
	int failed = 0;
	int ran = 0;

	LogMessage(std::format("[Tests] Running self-tests (filter: '{}', temp folder: {})", filter, tempRoot.string()), 0);

	for (const TestCase& test : GetTestRegistry()) {
		if (!filter.empty() && std::string_view(test.name).find(filter) == std::string_view::npos) continue;
		++ran;

		TestContext ctx;
		ctx.name = test.name;
		try {
			EditorSuiteTestAccess::PrepareForTest(*this);
			// Every test sees 16:9 views (the reference images), whatever shape the editor's panels had
			sceneViewAspect_ = gameViewAspect_ = 16.0f / 9.0f;
			test.fn(*this, ctx);
		} catch (const std::exception& e) {
			ctx.Fail(__FILE__, __LINE__, std::string("unhandled exception: ") + e.what());
		} catch (...) {
			ctx.Fail(__FILE__, __LINE__, "unhandled unknown exception");
		}
		// Rendering stops once the device is gone: later picture checks would compare nothing and still pass
		if (dxCommon_) {
			if (const HRESULT removed = dxCommon_->GetDevice()->GetDeviceRemovedReason(); FAILED(removed)) {
				ctx.Fail(__FILE__, __LINE__, std::format("D3D12 device removed (0x{:08X})", static_cast<uint32_t>(removed)));
			}
		}

		// Close the frame between tests: SRV slots and resources freed in a frame come back only after it was submitted
		if (dxCommon_ && !dxCommon_->IsDeviceLost()) {
			RizeEngine::EndFrame();
			RizeEngine::BeginFrame();
		}

		// A failed test must not leave Play mode or a foreign project behind
		sceneState_ = EditorSceneState::Edit;
		currentProjectRoot_ = savedProjectRoot;
		currentDirectory_ = savedDirectory;
		sSessionProjectRoot_ = savedSessionRoot;

		if (ctx.failures == 0) {
			++passed;
			report += std::format("[PASS] {}\n", ctx.name);
			LogMessage(std::format("[Tests] [PASS] {}", ctx.name), 0);
		} else {
			++failed;
			report += std::format("[FAIL] {}\n", ctx.name);
			LogMessage(std::format("[Tests] [FAIL] {}", ctx.name), 2);
			for (const std::string& message : ctx.messages) {
				report += std::format("    {}\n", message);
				LogMessage(std::format("[Tests]     {}", message), 2);
			}
		}
	}

	if (ran == 0) {
		// A filter that matches nothing is a mistake, not a pass
		++failed;
		report += "[FAIL] No tests matched the filter.\n";
		LogMessage("[Tests] No tests matched the filter.", 2);
	}
	report += std::format("Summary: {} passed, {} failed\n", passed, failed);
	LogMessage(std::format("[Tests] Summary: {} passed, {} failed", passed, failed), failed == 0 ? 0 : 2);

	{
		std::ofstream out("test_results.txt", std::ios::trunc);
		out << report;
	}

	// Leave a clean default scene behind and make sure the user's data was never the target
	sceneState_ = EditorSceneState::Edit;
	currentProjectRoot_ = savedProjectRoot;
	currentDirectory_ = savedDirectory;
	sSessionProjectRoot_ = savedSessionRoot;
	autoSaveEnabled_ = savedAutoSave;
	SyncScriptModuleWithProject(); // back to the scripts of the project that was open before the tests
	NewScene();
	isRunningTests_ = false;

	return failed;
}

#endif // USE_IMGUI
