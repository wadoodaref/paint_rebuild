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

enum class EditorMode { Easy = 0, Advanced = 1 };

// mode.txt persistence: mode is one char, 'A' advanced / 'S' easy. Any other
// char loads as Easy, so old files and unknown values stay in Easy mode.
inline char EncodeModeChar(EditorMode mode) { return mode == EditorMode::Advanced ? 'A' : 'S'; }
inline EditorMode DecodeModeChar(char c) { return c == 'A' ? EditorMode::Advanced : EditorMode::Easy; }
// Legacy string form: "Standard" was the old name for Easy; accept it on load.
inline EditorMode DecodeModeName(const std::string& name) {
    if (name == "Advanced") return EditorMode::Advanced;
    return EditorMode::Easy;  // "Easy", legacy "Standard", or anything else
}

struct Feature {
    int id = 0;                          // command id
    std::wstring name;                   // menu text (with & mnemonic)
    std::wstring tooltip;
    std::wstring category;               // submenu group
    EditorMode minMode = EditorMode::Easy;   // visible from this mode up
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
