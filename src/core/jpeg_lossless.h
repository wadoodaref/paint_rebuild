#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "geometry.h"

namespace pr {

// Lossless JPEG operations on baseline/progressive DCT JPEG files.
// These work on DCT coefficient blocks (MCU-aligned) and avoid re-encoding
// pixel data. They return false when the file is unsupported or the operation
// cannot be performed losslessly; callers should fall back to decode/edit/encode.

struct JpegLosslessInfo {
    int width = 0;
    int height = 0;
    int mcuWidth = 8;   // in pixels (8 * max H sampling factor)
    int mcuHeight = 8;  // in pixels (8 * max V sampling factor)
    bool supported = false;
};

// Inspect a JPEG file and report whether lossless block operations are supported.
JpegLosslessInfo InspectJpeg(const std::wstring& path);

// Lossless crop. The requested rectangle is expanded outward to MCU boundaries
// so no DCT coefficients are re-encoded; actualCrop receives the applied rect.
// Returns false if unsupported or the crop is invalid.
bool JpegLosslessCrop(const std::wstring& srcPath, const std::wstring& dstPath,
                      const Rect& requested, Rect* actualCrop = nullptr);

// Lossless rotation/flip. angleDeg must be 90, 180, or 270. flipH/flipV apply
// after rotation (jpegtran convention: flip is in output space).
bool JpegLosslessTransform(const std::wstring& srcPath, const std::wstring& dstPath,
                           int angleDeg, bool flipH, bool flipV);

// Returns true if the file appears to be a JPEG we can copy losslessly as-is
// (same bytes) when no pixel edits were made.
bool IsJpegFile(const std::wstring& path);

// EXIF orientation (1..8, 1 = upright) of a JPEG file; 1 when absent/unreadable
// or not a JPEG. Reads only the header segments.
int JpegExifOrientation(const std::wstring& path);

// Rewrites the EXIF orientation value of a JPEG file in place (2 bytes).
// Returns false when the file has no orientation tag.
bool SetJpegExifOrientation(const std::wstring& path, int value);

// Metadata that should survive a re-encode: the EXIF / XMP APP1 and ICC APP2 segments
// of `path` as raw marker segments (EXIF orientation already reset to 1 because the
// re-encoded pixels are upright). Empty when there is nothing to keep.
std::vector<std::uint8_t> ReadJpegMetadata(const std::wstring& path);

// Inserts those segments right after SOI / JFIF in `path`. Does nothing (returns
// true) when `segments` is empty or the file already carries an EXIF segment.
bool InjectJpegMetadata(const std::wstring& path, const std::vector<std::uint8_t>& segments);

}  // namespace pr
