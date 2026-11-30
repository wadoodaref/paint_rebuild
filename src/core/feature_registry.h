// Feature registry: the scalability seam for the editor.
//
// Every pixel feature is a self-describing module (id, name, category, mode,
// apply). The shell builds its menus from the registry and filters by the
// active mode, so an Advanced editor can later register hundreds of features
// (layers, curves, selections, filters, ...) without touching the shell.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "image.h"

namespace pr {

enum class EditorMode { Standard = 0, Advanced = 1 };

struct Feature {
    int id = 0;                          // command id
    std::wstring name;                   // menu text (with & mnemonic)
    std::wstring tooltip;
    std::wstring category;               // submenu group
    EditorMode minMode = EditorMode::Standard;   // visible from this mode up
    std::function<void(Image&)> apply;   // whole-image pixel operation
};

class FeatureRegistry {
public:
    void Register(Feature feature);
    const Feature* Find(int id) const;
    bool IsAvailable(int id, EditorMode mode) const;
    // Features of a category visible in `mode`, in registration order.
    std::vector<const Feature*> Visible(const std::wstring& category, EditorMode mode) const;
    std::size_t size() const { return features_.size(); }

private:
    std::vector<Feature> features_;
};

}  // namespace pr
