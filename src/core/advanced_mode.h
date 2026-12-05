// Advanced mode layout model (Paint.NET / Photoshop-style docked layout).
//
// Pure data/logic, no Win32: the shell (src/app/main.cpp) reads these values
// to lay out its owner-drawn docks, and the headless self-test exercises them
// here. The Fluent tabbed ribbon is NOT part of this model — it is unchanged
// in both modes; only the Home tab's Tools group is hidden in Advanced mode
// (see RibbonToolsGroupVisible), because the docked tools palette on the left
// becomes the single source for tools.
//
// Layout (Advanced only; Easy keeps the Paint 11 shape, no docks at all):
//   left dock  : tools palette, 2 columns of icon buttons.
//   right dock : Layers (top) / History (middle) / Effects+Adjustments (bottom).
//   canvas     : the workspace between the docks; the existing scroll/pan and
//                selection code works on ViewportRect(), which is derived from
//                the workspace, so shrinking the viewport never changes how
//                select / move / cut / paste / pan behave — only where the
//                canvas sits on screen.
#pragma once

#include <array>
#include <cstddef>

#include "feature_registry.h"

namespace pr {

// Dock widths in (unscaled) pixels; the shell scales them with ui_theme::Px().
constexpr int kAdvancedLeftDockWidth = 64;
constexpr int kAdvancedRightDockWidth = 264;

inline int AdvancedLeftDockWidth(EditorMode mode) {
    return mode == EditorMode::Advanced ? kAdvancedLeftDockWidth : 0;
}
inline int AdvancedRightDockWidth(EditorMode mode) {
    return mode == EditorMode::Advanced ? kAdvancedRightDockWidth : 0;
}
inline bool DockedPanelsVisible(EditorMode mode) { return mode == EditorMode::Advanced; }

// The Home tab's Tools group is the only ribbon group Advanced mode hides:
// its six buttons duplicate the docked palette. Every other ribbon group
// (Clipboard, Selection, Image, Brushes, Stickers, Layers, Shapes, Colours,
// and all other tabs) is identical in both modes.
inline bool RibbonToolsGroupVisible(EditorMode mode) { return mode == EditorMode::Easy; }

// Tools palette: one entry per tool the shell can select, in the same order
// as the ribbon's tool command ids (800..817) plus Magic Select (818), which
// the ribbon only offers from the Select dropdown. Command ids are the
// existing DoCommand ids — picking a palette cell posts exactly the same
// command as the ribbon button / menu item for that tool, so no tool
// behaviour is reimplemented here.
constexpr std::size_t kAdvancedPaletteCount = 18;
inline std::array<int, kAdvancedPaletteCount> AdvancedPaletteCommandIds() {
    return {800, 801, 818, 802, 803, 804, 805, 806,
            807, 808, 809, 810, 811, 812, 813, 814, 815, 816};
}
inline bool IsAdvancedPaletteCommand(int commandId) {
    for (int id : AdvancedPaletteCommandIds())
        if (id == commandId) return true;
    return false;
}
// Palette cell index for a command id, or -1 when it is not a palette tool.
inline int AdvancedPaletteIndexForCommand(int commandId) {
    const auto ids = AdvancedPaletteCommandIds();
    for (std::size_t i = 0; i < ids.size(); ++i)
        if (ids[i] == commandId) return static_cast<int>(i);
    return -1;
}
// Command id at a palette cell, or -1 for an out-of-range cell.
inline int AdvancedPaletteCommandAt(int index) {
    const auto ids = AdvancedPaletteCommandIds();
    if (index < 0 || index >= static_cast<int>(ids.size())) return -1;
    return ids[static_cast<std::size_t>(index)];
}

// Scroll/pan clamp shared by the shell's ClampScroll and the tests: the
// editor pans by moving scroll offsets, and an offset is always kept inside
// [0, maxOffset]. The pan path itself (scrollbars, mouse wheel, View-mode
// drag) is untouched by Advanced mode — this helper only states its bounds.
inline int ClampScrollOffset(int value, int maxOffset) {
    if (value < 0) return 0;
    if (value > maxOffset) return maxOffset;
    return value;
}

}  // namespace pr
