#include "UILayout.h"
#include <cmath>

namespace UILayout {

Rect Place(const Rect& parent, const Placement& p, float scale)
{
	const float left = parent.x + p.anchorMinX * parent.width;
	const float right = parent.x + p.anchorMaxX * parent.width;
	const float top = parent.y + p.anchorMinY * parent.height;
	const float bottom = parent.y + p.anchorMaxY * parent.height;
	Rect r;
	r.width = (right - left) + p.width * scale;
	r.height = (bottom - top) + p.height * scale;
	// The pivot sits at its anchor point (between the min and max anchors) plus the offset
	r.x = left + (right - left) * p.pivotX + p.offsetX * scale - p.pivotX * r.width;
	r.y = top + (bottom - top) * p.pivotY + p.offsetY * scale - p.pivotY * r.height;
	return r;
}

int NextFocus(const std::vector<Rect>& rects, int current, int dirX, int dirY)
{
	if (current < 0 || current >= static_cast<int>(rects.size()) || (dirX == 0 && dirY == 0)) return -1;
	const auto centreX = [](const Rect& r) { return r.x + r.width * 0.5f; };
	const auto centreY = [](const Rect& r) { return r.y + r.height * 0.5f; };
	const Rect& from = rects[static_cast<size_t>(current)];
	int best = -1;
	float bestScore = 0.0f;
	for (int i = 0; i < static_cast<int>(rects.size()); ++i) {
		if (i == current) continue;
		const float dx = centreX(rects[static_cast<size_t>(i)]) - centreX(from);
		const float dy = centreY(rects[static_cast<size_t>(i)]) - centreY(from);
		const float along = dx * static_cast<float>(dirX) + dy * static_cast<float>(dirY);
		if (along <= 1.0f) continue; // not that way
		const float across = std::abs(dx * static_cast<float>(dirY) - dy * static_cast<float>(dirX));
		const float score = along + across * 2.0f; // a button in line wins over a closer one off to the side
		if (best < 0 || score < bestScore) {
			best = i;
			bestScore = score;
		}
	}
	return best;
}

} // namespace UILayout
