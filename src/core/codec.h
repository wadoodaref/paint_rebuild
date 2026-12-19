// Codec layer (ImageProcessing.dll analog). The headless core implements the
// native BMP path with no external libraries; WIC/GDI+ PNG/JPEG support is
// added in the Win32 app stage via windowscodecs.dll / gdiplus.dll.
#pragma once

#include <memory>
#include <string>

#include "image.h"

namespace pr {

// Psd/Psb/Paint are read by the core readers (psd.h, paint_import.h);
// WebP/Heif are recognised so callers can route them to WIC by name.
enum class ImageFormat { Unknown, Bmp, Png, Jpeg, Gif, Tiff, Psd, Psb, Paint, WebP, Heif };

ImageFormat DetectFormat(const std::wstring& path);

// 32-bit uncompressed BMP (BI_RGB), written bottom-up like GDI DIBs.
bool SaveBmp(const Image& image, const std::wstring& path);
std::unique_ptr<Image> LoadBmp(const std::wstring& path);

const wchar_t* FormatName(ImageFormat format);

// WIC backend implemented in src/app/codec_wic.cpp (windowscodecs.dll).
std::unique_ptr<Image> LoadImageWic(const std::wstring& path);
bool SaveImageWic(const Image& image, const std::wstring& path);
// Same, with the JPEG quality (1..100) chosen instead of always the maximum.
bool SaveImageWicQuality(const Image& image, const std::wstring& path, int jpegQuality);

}  // namespace pr
