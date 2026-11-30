#include "feature_registry.h"

namespace pr {

void FeatureRegistry::Register(Feature feature) {
    for (auto& f : features_) {
        if (f.id == feature.id) { f = std::move(feature); return; }
    }
    features_.push_back(std::move(feature));
}

const Feature* FeatureRegistry::Find(int id) const {
    for (const auto& f : features_)
        if (f.id == id) return &f;
    return nullptr;
}

bool FeatureRegistry::IsAvailable(int id, EditorMode mode) const {
    const Feature* f = Find(id);
    return f && static_cast<int>(f->minMode) <= static_cast<int>(mode);
}

std::vector<const Feature*> FeatureRegistry::Visible(const std::wstring& category,
                                                     EditorMode mode) const {
    std::vector<const Feature*> out;
    for (const auto& f : features_)
        if (f.category == category && static_cast<int>(f.minMode) <= static_cast<int>(mode))
            out.push_back(&f);
    return out;
}

}  // namespace pr
