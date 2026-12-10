// WIC codec backend (windowscodecs.dll). The Word rebuild used the same DLL
// approach for imaging; only public Win32/WIC APIs are used here. No cloud or
// AI modules, no Microsoft assets.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <objbase.h>
#include <wincodec.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "../core/codec.h"
#include "../core/edit_recipe.h"
#include "../core/jpeg_lossless.h"

namespace pr {
namespace {

bool EncoderClsid(const std::wstring& path, CLSID& clsid) {
    const auto ext = DetectFormat(path);
    switch (ext) {
        case ImageFormat::Png:  clsid = GUID_ContainerFormatPng;  return true;
        case ImageFormat::Jpeg: clsid = GUID_ContainerFormatJpeg; return true;
        case ImageFormat::Gif:  clsid = GUID_ContainerFormatGif;  return true;
        case ImageFormat::Tiff: clsid = GUID_ContainerFormatTiff; return true;
        case ImageFormat::Bmp:  clsid = GUID_ContainerFormatBmp;  return true;
        default: return false;
    }
}

}  // namespace

namespace {
std::unique_ptr<Image> LoadImageWicRaw(const std::wstring& path);
}

// Decodes and, for JPEGs carrying an EXIF orientation, returns the upright picture
// (like every modern viewer). The lossless engine keeps the raw pixels separately.
std::unique_ptr<Image> LoadImageWic(const std::wstring& path) {
    auto img = LoadImageWicRaw(path);
    if (!img) return img;
    const int o = JpegExifOrientation(path);
    if (o > 1) {
        if (auto up = RecipeForExifOrientation(img->size(), o).Apply(*img)) return up;
    }
    return img;
}

namespace {
std::unique_ptr<Image> LoadImageWicRaw(const std::wstring& path) {
    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    std::unique_ptr<Image> result;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))))
        return nullptr;
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnLoad, &decoder)))
        goto cleanup;
    if (FAILED(decoder->GetFrame(0, &frame))) goto cleanup;
    if (FAILED(factory->CreateFormatConverter(&converter))) goto cleanup;
    if (FAILED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom)))
        goto cleanup;

    {
        UINT width = 0;
        UINT height = 0;
        if (FAILED(converter->GetSize(&width, &height)) || width == 0 || height == 0)
            goto cleanup;
        std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * height);
        const UINT stride = width * 4;
        if (FAILED(converter->CopyPixels(nullptr, stride, stride * height,
                                         reinterpret_cast<BYTE*>(pixels.data()))))
            goto cleanup;
        result = Image::Create(Size{static_cast<int>(width), static_cast<int>(height)});
        // WIC 32bppBGRA little-endian pixels are exactly our ARGB uint32 layout;
        // one bulk copy replaces the previous per-pixel SetPixel loop.
        std::memcpy(result->Bitmap(), pixels.data(), pixels.size() * sizeof(std::uint32_t));
        result->RefreshTransparency();
    }

cleanup:
    if (converter) converter->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (factory) factory->Release();
    return result;
}
}  // namespace

bool SaveImageWic(const Image& image, const std::wstring& path) { return SaveImageWicQuality(image, path, 100); }

static bool EncodeWic(const Image& image, const std::wstring& path, const std::wstring& target, int jpegQuality);

// Encodes next to the target and swaps the new file in only when it is complete, so a failed
// save never leaves an existing picture empty or half written.
bool SaveImageWicQuality(const Image& image, const std::wstring& path, int jpegQuality) {
    const std::wstring temp = path + L".prsave";
    if (EncodeWic(image, path, temp, jpegQuality) &&
        MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED))
        return true;
    DeleteFileW(temp.c_str());
    return false;
}

// `path` names the wanted format; the bytes go to `target`.
static bool EncodeWic(const Image& image, const std::wstring& path, const std::wstring& target, int jpegQuality) {
    CLSID encoderClsid;
    if (!EncoderClsid(path, encoderClsid)) return false;
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2* properties = nullptr;
    bool ok = false;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))))
        return false;
    if (FAILED(factory->CreateStream(&stream))) goto cleanup;
    if (FAILED(stream->InitializeFromFilename(target.c_str(), GENERIC_WRITE))) goto cleanup;
    if (FAILED(factory->CreateEncoder(encoderClsid, nullptr, &encoder))) goto cleanup;
    if (FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache))) goto cleanup;
    if (FAILED(encoder->CreateNewFrame(&frame, &properties))) goto cleanup;
    // Encode JPEG at maximum quality so conversion stays visually near-exact.
    // Property must be written before frame->Initialize.
    if (DetectFormat(path) == ImageFormat::Jpeg && properties) {
        PROPBAG2 prop{};
        static wchar_t qualityName[] = L"ImageQuality";
        prop.pstrName = qualityName;
        VARIANT value{};
        value.vt = VT_R4;
        value.fltVal = static_cast<float>(std::max(1, std::min(100, jpegQuality))) / 100.0f;
        properties->Write(1, &prop, &value);
    }
    if (FAILED(frame->Initialize(properties))) goto cleanup;
    if (FAILED(frame->SetSize(static_cast<UINT>(image.width()), static_cast<UINT>(image.height()))))
        goto cleanup;
    {
        // The encoder picks the closest pixel format it supports (JPEG: 24bpp BGR). Never write
        // raw BGRA into a frame that settled on another format - convert through WIC instead.
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        if (FAILED(frame->SetPixelFormat(&format))) goto cleanup;
        const UINT stride = static_cast<UINT>(image.width()) * 4;
        if (IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA)) {
            if (FAILED(frame->WritePixels(static_cast<UINT>(image.height()), stride,
                                          stride * static_cast<UINT>(image.height()),
                                          reinterpret_cast<BYTE*>(const_cast<std::uint32_t*>(image.Bitmap())))))
                goto cleanup;
        } else {
            IWICBitmap* bitmap = nullptr;
            IWICFormatConverter* conv = nullptr;
            IWICPalette* palette = nullptr;
            bool wrote = false;
            // GIF stores at most 256 colours, so it needs a palette picked from this picture
            // (with one slot for see-through pixels when there are any).
            const bool indexed = IsEqualGUID(format, GUID_WICPixelFormat8bppIndexed) != FALSE;
            bool seeThrough = false;
            if (indexed) {
                const std::uint32_t* px = image.Bitmap();
                const std::size_t count = static_cast<std::size_t>(image.width()) * image.height();
                for (std::size_t i = 0; i < count && !seeThrough; ++i) seeThrough = (px[i] >> 24) < 128;
            }
            if (SUCCEEDED(factory->CreateBitmapFromMemory(
                    static_cast<UINT>(image.width()), static_cast<UINT>(image.height()),
                    GUID_WICPixelFormat32bppBGRA, stride, stride * static_cast<UINT>(image.height()),
                    reinterpret_cast<BYTE*>(const_cast<std::uint32_t*>(image.Bitmap())), &bitmap)) &&
                SUCCEEDED(factory->CreateFormatConverter(&conv)) &&
                (!indexed || (SUCCEEDED(factory->CreatePalette(&palette)) &&
                              SUCCEEDED(palette->InitializeFromBitmap(bitmap, 256, seeThrough ? TRUE : FALSE)) &&
                              SUCCEEDED(frame->SetPalette(palette)))) &&
                SUCCEEDED(conv->Initialize(bitmap, format,
                                           indexed ? WICBitmapDitherTypeErrorDiffusion : WICBitmapDitherTypeNone,
                                           palette, indexed ? 50.0 : 0.0, WICBitmapPaletteTypeCustom)) &&
                SUCCEEDED(frame->WriteSource(conv, nullptr)))
                wrote = true;
            if (palette) palette->Release();
            if (conv) conv->Release();
            if (bitmap) bitmap->Release();
            if (!wrote) goto cleanup;
        }
    }
    if (FAILED(frame->Commit())) goto cleanup;
    if (FAILED(encoder->Commit())) goto cleanup;
    ok = true;

cleanup:
    if (properties) properties->Release();
    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    if (factory) factory->Release();
    return ok;
}

}  // namespace pr
