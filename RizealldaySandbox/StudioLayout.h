#pragma once

// Effect Studio layout (pure): layers + timeline | graph | details + preview.

inline constexpr float kStudioMinGraph = 300.0f;    // the graph area is never narrower (else a side folds)
inline constexpr float kStudioFoldedStrip = 24.0f;  // what a folded side keeps: its unfold button

/// The user's choice: side widths and fold state (remembered in the editor settings)
struct StudioLayout {
	float left = 320.0f;
	float right = 300.0f;
	float bottom = 220.0f; // the timeline under the three areas (effects only)
	bool leftFolded = false;
	bool rightFolded = false;
	bool bottomFolded = false;
};

/// What is drawn now
struct StudioAreas {
	float left = 0.0f;
	float center = 0.0f;
	float right = 0.0f;
	bool leftShown = false;
	bool rightShown = false;
};

inline constexpr float kStudioMinSide = 180.0f;     // a shown side is never narrower

/// The user's layout at `windowWidth`. A side folds by itself only when the graph would get narrower than
/// kStudioMinGraph (the layer area first, then details + preview); `user` is not changed, so it comes back.
inline StudioAreas SolveStudioLayout(float windowWidth, const StudioLayout& user)
{
	const auto side = [](float w) { return w > kStudioMinSide ? w : kStudioMinSide; };
	StudioAreas a;
	a.leftShown = !user.leftFolded;
	a.rightShown = !user.rightFolded;
	a.left = a.leftShown ? side(user.left) : kStudioFoldedStrip;
	a.right = a.rightShown ? side(user.right) : kStudioFoldedStrip;
	if (a.leftShown && windowWidth - a.left - a.right < kStudioMinGraph) {
		a.leftShown = false;
		a.left = kStudioFoldedStrip;
	}
	if (a.rightShown && windowWidth - a.left - a.right < kStudioMinGraph) {
		a.rightShown = false;
		a.right = kStudioFoldedStrip;
	}
	const float rest = windowWidth - a.left - a.right;
	a.center = rest > 0.0f ? rest : 0.0f;
	return a;
}

inline constexpr float kStudioMinViewer = 240.0f; // the areas above the timeline are never shorter (else it folds)
inline constexpr float kStudioMinBottom = 120.0f; // a shown timeline is never shorter

/// The timeline's height now
struct StudioBottom {
	float height = 0.0f;
	bool shown = false;
};

/// The user's timeline height at `windowHeight`: folded by the user, or by itself while the areas above would get
/// shorter than kStudioMinViewer (`user` is not changed, so it comes back)
inline StudioBottom SolveStudioBottom(float windowHeight, const StudioLayout& user)
{
	const float height = user.bottom > kStudioMinBottom ? user.bottom : kStudioMinBottom;
	if (user.bottomFolded || windowHeight - height < kStudioMinViewer) return { kStudioFoldedStrip, false };
	return { height, true };
}

/// The timeline divider moved by `deltaPx` (down = positive = a shorter timeline), from the layout at mouse-down.
/// Never below kStudioMinBottom, never leaving less than kStudioMinViewer above. Folded: nothing to drag.
inline StudioLayout DragBottomDivider(StudioLayout user, float deltaPx, float windowHeight)
{
	if (user.bottomFolded || !(deltaPx == deltaPx)) return user;
	float most = windowHeight - kStudioMinViewer;
	if (most < kStudioMinBottom) most = kStudioMinBottom;
	const float value = user.bottom - deltaPx;
	user.bottom = value < kStudioMinBottom ? kStudioMinBottom : (value > most ? most : value);
	return user;
}

/// The layout in the editor settings (<prefix>Left / Right / Bottom / LeftFolded / ...; "studio" = Effect Studio,
/// "editor" = the main window); keys that are missing or not usable keep `defaults`. Defined in Localization.cpp.
StudioLayout LoadStudioLayout(const char* prefix = "studio", const StudioLayout& defaults = {});
void SaveStudioLayout(const StudioLayout& layout, const char* prefix = "studio");

enum class StudioDivider { Left, Right }; // Left: layers | graph, Right: graph | details + preview

/// A divider moved by `deltaPx` (call it with the total drag from the layout at mouse-down). The side gets wider or
/// narrower but never below kStudioMinSide, and the drag stops where the graph would get narrower than
/// kStudioMinGraph: dragging never folds a side. A folded side has no divider to drag.
inline StudioLayout DragDivider(StudioLayout user, StudioDivider divider, float deltaPx, float windowWidth)
{
	if (!(deltaPx == deltaPx)) return user; // NaN
	const auto fit = [](float value, float most) {
		if (most < kStudioMinSide) most = kStudioMinSide;
		return value < kStudioMinSide ? kStudioMinSide : (value > most ? most : value);
	};
	const StudioAreas now = SolveStudioLayout(windowWidth, user);
	if (divider == StudioDivider::Left && !user.leftFolded) {
		user.left = fit(user.left + deltaPx, windowWidth - now.right - kStudioMinGraph);
	} else if (divider == StudioDivider::Right && !user.rightFolded) {
		user.right = fit(user.right - deltaPx, windowWidth - now.left - kStudioMinGraph);
	}
	return user;
}
