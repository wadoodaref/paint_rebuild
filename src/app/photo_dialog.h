// Slider window with live preview for the photo fixes (Levels, Hue, Straighten).
#pragma once

#include <windows.h>

#include <array>
#include <functional>
#include <vector>

struct PhotoSlider {
    const wchar_t* name;
    int low, high, initial;
    int divisor;   // shown value = position / divisor (1, 10 or 100)
};

// `preview` runs on every change; `showOriginal` is true while "Show original" is ticked.
// `histogram` (may be null) is drawn above the sliders. The caller restores / commits.
bool ShowPhotoDialog(HWND owner, const wchar_t* title, const std::vector<PhotoSlider>& sliders,
                     std::vector<int>& values,
                     const std::function<void(const std::vector<int>&, bool showOriginal)>& preview,
                     const std::array<int, 256>* histogram = nullptr);
