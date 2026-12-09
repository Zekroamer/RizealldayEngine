#pragma once
#include "EditorSuite.h"
#include <vector>

// The layers of an effect, shared by the runtime (EditorSuite_Effects.cpp) and the Studio panes
// (EditorSuite_EffectTree.cpp, EditorSuite_EffectTimeline.cpp, EditorSuite_EffectParams.cpp).

struct EffectLayer {
	uint32_t id = 0;
	EffectLayerWindow window;
	const EffectTimingComponent* timing = nullptr; // the layer's own, or the root's
	GpuParticlesComponent* particles = nullptr;
	TrailComponent* trail = nullptr;
	MeshMaterialComponent* mesh = nullptr;
	EffectCurvesComponent* curves = nullptr;
	ScreenEffectComponent* screen = nullptr;
	bool shown = false; // a mesh or decal the layer's window shows and hides
};

/// The layers of an effect: the root and its descendants that emit something or carry their own timing.
/// The one place that decides what a layer is and how long it lasts (runtime and the Studio lanes).
std::vector<EffectLayer> CollectEffectLayers(EditorSuite& suite, uint32_t rootId);
