// Modal Paint dialogs: Stretch/Skew, Flip/Rotate and Attributes.
#pragma once

#include <windows.h>

#include <functional>

#include "../core/image.h"

struct StretchSkewOptions {
    int horizontalPercent = 100;
    int verticalPercent = 100;
    int skewHorizontal = 0;
    int skewVertical = 0;
};

enum class FlipRotateChoice { FlipHorizontal, FlipVertical, Rotate90, Rotate180, Rotate270 };

struct FlipRotateOptions {
    FlipRotateChoice choice = FlipRotateChoice::Rotate90;
};

// REA: PaintUI.RotateCustomDialogViewModel exposes RotationAngle/Orientation.
struct RotateCustomOptions {
    double angleDegrees = 0.0;   // degrees, signed; + = clockwise
    bool flipHorizontal = false;
    bool flipVertical = false;
};

struct BrightnessContrastOptions {
    int brightness = 0;  // [-100, 100]
    int contrast = 0;    // [-100, 100]
};

bool ShowStretchSkewDialog(HWND owner, StretchSkewOptions& options);
bool ShowFlipRotateDialog(HWND owner, FlipRotateOptions& options);
// REA: ImagePropertiesDialogViewModel exposes Units, Resolution,
// SelectedUnitIndex and width/height in the current unit.
bool ShowAttributesDialog(HWND owner, int& width, int& height,
                          int& dpiX, int& dpiY, int& unitIndex);
bool ShowRotateCustomDialog(HWND owner, RotateCustomOptions& options);
bool ShowBrightnessContrastDialog(HWND owner, BrightnessContrastOptions& options);

// Live-preview adjustment sliders (Brightness, Contrast, Saturation, Temperature, Tint,
// Vignette). `preview` runs on every slider move; the caller restores/commits on return.
bool ShowAdjustDialog(HWND owner, pr::ImageAdjust& adjust,
                      const std::function<void(const pr::ImageAdjust&)>& preview);
