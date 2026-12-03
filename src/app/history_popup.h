// History panel (Paint 3D style): a list of every edit of the document, newest at the bottom.
// Picking an entry jumps the document to the state right after that edit.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>
#include <vector>

namespace pr {

// `entries[0]` is the untouched document, entries[1..] the edits in order; `current` is the index
// of the entry the document is at now (entries after it are undone and shown dimmed).
// Shows the popup at `screenPt` and returns the chosen entry index, or -1 when dismissed.
int ShowHistoryPopup(HWND owner, POINT screenPt, const std::vector<std::wstring>& entries, int current);

}  // namespace pr
