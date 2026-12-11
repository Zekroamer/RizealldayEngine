#pragma once

// Game UI layout (pure): where a UI element sits on the screen. Shared by the renderer, the UI Editor and hit testing.
// Screen pixels, origin top-left, y down. Anchors and pivot are fractions of the parent (0,0 = top-left, 1,1 = bottom-right).
#include <vector>

namespace UILayout {

inline constexpr float kReferenceWidth = 1280.0f;
inline constexpr float kReferenceHeight = 720.0f;

struct Rect {
	float x = 0.0f;
	float y = 0.0f;
	float width = 0.0f;
	float height = 0.0f;
};

/// What a UI element saves (the "UI Rect" component). Offsets and size are in reference pixels.
struct Placement {
	float anchorMinX = 0.5f;
	float anchorMinY = 0.5f;
	float anchorMaxX = 0.5f;
	float anchorMaxY = 0.5f;
	float pivotX = 0.5f;
	float pivotY = 0.5f;
	float offsetX = 0.0f;   // the pivot's distance from its anchor point
	float offsetY = 0.0f;
	float width = 100.0f;   // added to the anchors' span: with stretched anchors a negative value is an inset
	float height = 100.0f;
};

/// Reference pixels -> screen pixels: the 1280x720 reference area fits inside the view. Wider views follow the
/// height (the UI is not stretched); narrower ones (4:3, a split screen) follow the width, so nothing is cut off.
inline float CanvasScale(float viewWidth, float viewHeight)
{
	const float byHeight = viewHeight / kReferenceHeight;
	const float byWidth = viewWidth / kReferenceWidth;
	return byWidth < byHeight ? byWidth : byHeight;
}

/// The overlap of two rectangles (zero size when they do not touch)
inline Rect Intersect(const Rect& a, const Rect& b)
{
	const float x0 = a.x > b.x ? a.x : b.x, y0 = a.y > b.y ? a.y : b.y;
	const float x1 = (a.x + a.width < b.x + b.width) ? a.x + a.width : b.x + b.width;
	const float y1 = (a.y + a.height < b.y + b.height) ? a.y + a.height : b.y + b.height;
	return { x0, y0, x1 > x0 ? x1 - x0 : 0.0f, y1 > y0 ? y1 - y0 : 0.0f };
}

inline bool Contains(const Rect& r, float x, float y) { return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height; }

/// The element's screen rectangle inside its parent's rectangle
Rect Place(const Rect& parent, const Placement& placement, float scale);

/// Keyboard / pad focus: the rectangle nearest to `current` in direction (dirX, dirY) (screen axes, y down),
/// favouring ones in line with it. -1 when nothing lies that way.
int NextFocus(const std::vector<Rect>& rects, int current, int dirX, int dirY);

} // namespace UILayout
