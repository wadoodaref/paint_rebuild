// Sample PaintRebuild plugin: turns the picture grey (keeps see-through pixels).
// Build: see build.ps1 (the "plugin" target) or docs/PLUGINS.md.
#include "pr_plugin.h"

static const PrPluginInfo kInfo = {PR_PLUGIN_ABI, L"Sample: &grey", L"Sample plugin: grey picture"};

extern "C" __declspec(dllexport) const PrPluginInfo* pr_plugin_info(void) {
    return &kInfo;
}

extern "C" __declspec(dllexport) int pr_plugin_apply(uint32_t* pixels, int width, int height) {
    if (!pixels || width <= 0 || height <= 0) return 0;
    const int n = width * height;
    for (int i = 0; i < n; ++i) {
        const uint32_t p = pixels[i];
        const int a = static_cast<int>(p >> 24);
        const int r = static_cast<int>((p >> 16) & 0xFF);
        const int g = static_cast<int>((p >> 8) & 0xFF);
        const int b = static_cast<int>(p & 0xFF);
        const int y = (r * 299 + g * 587 + b * 114) / 1000;
        pixels[i] = (static_cast<uint32_t>(a) << 24) | (static_cast<uint32_t>(y) << 16) |
                    (static_cast<uint32_t>(y) << 8) | static_cast<uint32_t>(y);
    }
    return 1;
}
