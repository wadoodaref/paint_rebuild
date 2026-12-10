// History video export: the undo history as an H.264 MP4, encoded with the
// Windows Media Foundation encoder (no bundled codec).
#pragma once

#include <string>
#include <vector>

#include "../core/image.h"

// The frame size to use for a picture of that size: same aspect, at most 1280
// wide / 720 high, both sides even (H.264 needs even numbers).
pr::Size VideoFrameSize(int imageWidth, int imageHeight);

// Encodes `frames` in order as an H.264 MP4 at `fps`, every frame letterboxed
// on white into width x height. `error` is filled in on failure.
bool EncodeMp4(const std::wstring& path, const std::vector<const pr::Image*>& frames,
               int width, int height, int fps, std::wstring& error);
