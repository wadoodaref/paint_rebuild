// Guide lines and snapping for Advanced mode. Plain maths, no Win32.
#pragma once

#include <vector>

#include "image.h"

namespace pr {

struct Guides {
    std::vector<int> vertical;     // x positions in picture pixels
    std::vector<int> horizontal;   // y positions in picture pixels
    bool Empty() const { return vertical.empty() && horizontal.empty(); }
    void Clear() { vertical.clear(); horizontal.clear(); }
};

// Puts a guide at `position`, or moves guide `index` there when index >= 0. A position outside
// [0, size) removes it instead (dragging a guide off the picture deletes it). Returns the new
// index of the guide, or -1 when it was removed or not created.
int PlaceGuide(std::vector<int>& list, int index, int position, int size);

// Snaps one coordinate to the nearest guide or grid line within `range`; unchanged when none is
// close. `gridStep` 0 means no grid.
int SnapCoordinate(int value, const std::vector<int>& guides, int gridStep, int range);

// Snaps a point, each coordinate on its own: x to vertical guides, y to horizontal ones.
Point SnapPoint(const Point& p, const Guides& guides, bool useGuides, int gridStep, int range);

}  // namespace pr
