// Curves window with live preview (Advanced mode): drag the line to bend the tones.
#pragma once

#include <windows.h>

#include <array>
#include <functional>

#include "../core/curves.h"

// `preview` runs on every change; `showOriginal` is true while "Show original" is ticked.
// `histogram` (may be null) is drawn behind the line. The caller restores / commits.
// Returns true on OK; `result` holds the curves either way.
bool ShowCurvesDialog(HWND owner, pr::CurveSet& result,
                      const std::function<void(const pr::CurveSet&, bool showOriginal)>& preview,
                      const std::array<int, 256>* histogram);
