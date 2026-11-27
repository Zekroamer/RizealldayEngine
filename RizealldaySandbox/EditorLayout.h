#pragma once
#include "StudioLayout.h"

// Main editor layout (pure): Hierarchy | Viewport | Inspector on top, Project / Console below, status bar at the bottom.
// The same StudioLayout rules as the Effect Studio (side widths, folding, minimum sizes, divider drags), saved under
// the "editor" keys of the editor settings.

inline constexpr float kEditorStatusBarHeight = 24.0f;

struct EditorLayoutPreset {
	const char* name;
	StudioLayout layout; // left, right, bottom, leftFolded, rightFolded, bottomFolded
};

inline constexpr EditorLayoutPreset kEditorLayoutPresets[] = {
	{ "Default",        { 300.0f, 380.0f, 300.0f, false, false, false } },
	{ "Wide Viewport",  { 240.0f, 320.0f, 200.0f, false, false, false } },
	{ "Tall Inspector", { 260.0f, 480.0f, 220.0f, false, false, false } },
	{ "VFX Focus",      { 260.0f, 440.0f, 240.0f, true,  false, false } }, // no Hierarchy: viewport + parameters
};
inline constexpr StudioLayout kEditorLayoutDefault = kEditorLayoutPresets[0].layout;

/// Where every panel is this frame (screen pixels)
struct EditorAreas {
	float top = 0.0f;       // under the menu and play bars
	float left = 0.0f;      // Hierarchy width (the folded strip when folded)
	float right = 0.0f;     // Inspector width
	float center = 0.0f;    // Viewport width
	float middle = 0.0f;    // height of the top row
	float bottom = 0.0f;    // Project / Console height (the folded strip when folded)
	float statusTop = 0.0f; // y of the status bar
	bool leftShown = false;
	bool rightShown = false;
	bool bottomShown = false;
};

/// The user's layout on a screen of screenW x screenH with the bars above ending at `top`. Sides and the bottom
/// panel fold by themselves when the viewport would get too small (the user's choice is kept, so they come back).
inline EditorAreas SolveEditorLayout(const StudioLayout& user, float screenW, float screenH, float top)
{
	EditorAreas a;
	a.top = top;
	a.statusTop = screenH - kEditorStatusBarHeight;
	const float rows = a.statusTop - top;
	const StudioAreas sides = SolveStudioLayout(screenW, user);
	const StudioBottom bottom = SolveStudioBottom(rows, user);
	a.left = sides.left;
	a.right = sides.right;
	a.center = sides.center;
	a.leftShown = sides.leftShown;
	a.rightShown = sides.rightShown;
	a.bottom = bottom.height;
	a.bottomShown = bottom.shown;
	a.middle = rows - a.bottom > 0.0f ? rows - a.bottom : 0.0f;
	return a;
}
