#pragma once
#include "NodeGraph.h"
#include <vector>

/// The one editor for keys over 0..1 (graph Curve / Gradient settings, Effect Curves): a picture whose points can be
/// dragged (curves) or a colour bar (gradients), one row per key and Add Key. True while something changed;
/// `finished` when a change is complete (one undo step). Editor builds only; Release draws nothing.
bool DrawCurveKeys(std::vector<GraphKey>& keys, bool gradient, bool& finished, const char* timeTooltip);
