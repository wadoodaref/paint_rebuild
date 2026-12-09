#include "guides.h"

#include <algorithm>
#include <cstdlib>

namespace pr {

int PlaceGuide(std::vector<int>& list, int index, int position, int size) {
    const bool inside = position >= 0 && position < size;
    if (index >= 0 && index < static_cast<int>(list.size())) {
        if (!inside) {
            list.erase(list.begin() + index);
            return -1;
        }
        list[static_cast<std::size_t>(index)] = position;
        return index;
    }
    if (!inside) return -1;
    list.push_back(position);
    return static_cast<int>(list.size()) - 1;
}

int SnapCoordinate(int value, const std::vector<int>& guides, int gridStep, int range) {
    int best = value, bestDistance = range + 1;
    for (int g : guides) {
        const int d = std::abs(g - value);
        if (d < bestDistance) { bestDistance = d; best = g; }
    }
    if (gridStep > 0) {
        const int nearest = static_cast<int>((static_cast<long long>(value) + gridStep / 2) / gridStep) * gridStep;
        const int d = std::abs(nearest - value);
        if (d < bestDistance) { bestDistance = d; best = nearest; }
    }
    return bestDistance <= range ? best : value;
}

Point SnapPoint(const Point& p, const Guides& guides, bool useGuides, int gridStep, int range) {
    static const std::vector<int> none;
    return Point{SnapCoordinate(p.x, useGuides ? guides.vertical : none, gridStep, range),
                 SnapCoordinate(p.y, useGuides ? guides.horizontal : none, gridStep, range)};
}

}  // namespace pr
