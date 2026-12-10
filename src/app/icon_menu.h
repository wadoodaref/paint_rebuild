#pragma once
// Fluent-style popup that replaces the thin Win32 drop-down menus: each entry is a
// large button row with an icon, label, optional shortcut and check highlight.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace pr {

// Resolves an entry's icon from its command id (nullptr = no icon) and, for
// owner-drawn entries, decodes the item data into a label and icon.
struct IconMenuResolver {
    const char* (*iconForId)(UINT id) = nullptr;
    bool (*decodeOwnerDraw)(ULONG_PTR data, const wchar_t** label, const char** icon) = nullptr;
    // Optional picture for entries that have no icon file (texture swatches): an opaque
    // square bitmap of `px` pixels owned by the resolver, or nullptr.
    HBITMAP (*thumbForId)(UINT id, int px) = nullptr;
};

// Shows `menu` (an HMENU tree: strings, separators, checks, disabled, owner-draw,
// sub-menus) as a button panel at `screenPt`. Returns the chosen command id, or 0.
// Sub-menus open as a second panel beside the row that was clicked.
int ShowIconMenu(HWND owner, POINT screenPt, HMENU menu, const IconMenuResolver& resolver);

}  // namespace pr
