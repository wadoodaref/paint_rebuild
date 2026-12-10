#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "video_export.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

template <typename T>
void Release(T*& p) {
    if (p) { p->Release(); p = nullptr; }
}

// One video pixel, see-through flattened on white, in RGB32 memory order.
std::uint32_t FlattenOnWhite(std::uint32_t argb) {
    const int a = static_cast<int>(argb >> 24);
    const int r = static_cast<int>((argb >> 16) & 0xFF);
    const int g = static_cast<int>((argb >> 8) & 0xFF);
    const int b = static_cast<int>(argb & 0xFF);
    const int rr = (r * a + 255 * (255 - a)) / 255;
    const int gg = (g * a + 255 * (255 - a)) / 255;
    const int bb = (b * a + 255 * (255 - a)) / 255;
    return 0xFF000000u | (static_cast<std::uint32_t>(rr) << 16) |
           (static_cast<std::uint32_t>(gg) << 8) | static_cast<std::uint32_t>(bb);
}

// Fills one RGB32 frame (bottom-up rows, stride = width * 4) from the picture,
// scaled to fit and centred on white.
void FillFrame(std::uint8_t* bits, int width, int height, const pr::Image& image) {
    const int sw = image.width(), sh = image.height();
    const double scale = std::min(static_cast<double>(width) / std::max(1, sw),
                                  static_cast<double>(height) / std::max(1, sh));
    const int dw = std::max(1, static_cast<int>(std::lround(sw * scale)));
    const int dh = std::max(1, static_cast<int>(std::lround(sh * scale)));
    const int ox = (width - dw) / 2, oy = (height - dh) / 2;
    const std::uint32_t* src = image.Bitmap();
    for (int y = 0; y < height; ++y) {
        // RGB32 is a bottom-up DIB.
        auto* row = reinterpret_cast<std::uint32_t*>(bits + static_cast<size_t>(height - 1 - y) * width * 4);
        for (int x = 0; x < width; ++x) {
            std::uint32_t c = 0xFFFFFFFFu;
            if (x >= ox && x < ox + dw && y >= oy && y < oy + dh && sw > 0 && sh > 0) {
                const double fx = std::max(0.0, std::min(sw - 1.0, (x - ox) * static_cast<double>(sw) / dw));
                const double fy = std::max(0.0, std::min(sh - 1.0, (y - oy) * static_cast<double>(sh) / dh));
                const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
                const int x1 = std::min(sw - 1, x0 + 1), y1 = std::min(sh - 1, y0 + 1);
                const double tx = fx - x0, ty = fy - y0;
                const std::uint32_t p00 = FlattenOnWhite(src[static_cast<size_t>(y0) * sw + x0]);
                const std::uint32_t p10 = FlattenOnWhite(src[static_cast<size_t>(y0) * sw + x1]);
                const std::uint32_t p01 = FlattenOnWhite(src[static_cast<size_t>(y1) * sw + x0]);
                const std::uint32_t p11 = FlattenOnWhite(src[static_cast<size_t>(y1) * sw + x1]);
                int channel[3] = {0, 0, 0};
                const int shift[3] = {16, 8, 0};
                for (int k = 0; k < 3; ++k) {
                    const double v = ((p00 >> shift[k]) & 0xFF) * (1 - tx) * (1 - ty) +
                                     ((p10 >> shift[k]) & 0xFF) * tx * (1 - ty) +
                                     ((p01 >> shift[k]) & 0xFF) * (1 - tx) * ty +
                                     ((p11 >> shift[k]) & 0xFF) * tx * ty;
                    channel[k] = std::max(0, std::min(255, static_cast<int>(std::lround(v))));
                }
                c = 0xFF000000u | (static_cast<std::uint32_t>(channel[0]) << 16) |
                    (static_cast<std::uint32_t>(channel[1]) << 8) | static_cast<std::uint32_t>(channel[2]);
            }
            row[x] = c;
        }
    }
}

}  // namespace

pr::Size VideoFrameSize(int imageWidth, int imageHeight) {
    const double scale = std::min(1.0, std::min(1280.0 / std::max(1, imageWidth),
                                              720.0 / std::max(1, imageHeight)));
    int w = std::max(2, static_cast<int>(std::lround(imageWidth * scale)));
    int h = std::max(2, static_cast<int>(std::lround(imageHeight * scale)));
    w &= ~1;
    h &= ~1;
    return pr::Size{w, h};
}

bool EncodeMp4(const std::wstring& path, const std::vector<const pr::Image*>& frames,
               int width, int height, int fps, std::wstring& error) {
    if (frames.empty() || width < 2 || height < 2) {
        error = L"There is nothing to export.";
        return false;
    }
    width &= ~1;
    height &= ~1;
    fps = std::max(1, std::min(30, fps));
    if (FAILED(MFStartup(MF_VERSION))) {
        error = L"The video encoder could not be started.";
        return false;
    }
    bool ok = false;
    IMFSinkWriter* writer = nullptr;
    IMFMediaType* outType = nullptr;
    IMFMediaType* inType = nullptr;
    do {
        HRESULT hr = MFCreateSinkWriterFromURL(path.c_str(), nullptr, nullptr, &writer);
        if (FAILED(hr)) { error = L"The MP4 file could not be created."; break; }
        if (FAILED(MFCreateMediaType(&outType))) break;
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outType->SetUINT32(MF_MT_AVG_BITRATE, 8000000);
        outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(outType, MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio(outType, MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio(outType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        DWORD stream = 0;
        hr = writer->AddStream(outType, &stream);
        if (FAILED(hr)) { error = L"The H.264 encoder is not available on this PC."; break; }
        if (FAILED(MFCreateMediaType(&inType))) break;
        inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        inType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(inType, MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio(inType, MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio(inType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        hr = writer->SetInputMediaType(stream, inType, nullptr);
        if (FAILED(hr)) { error = L"The video encoder rejected the frame format."; break; }
        hr = writer->BeginWriting();
        if (FAILED(hr)) { error = L"The video could not be started."; break; }
        bool wroteAll = true;
        const DWORD stride = static_cast<DWORD>(width) * 4;
        const DWORD length = stride * static_cast<DWORD>(height);
        for (std::size_t i = 0; i < frames.size() && wroteAll; ++i) {
            IMFMediaBuffer* buffer = nullptr;
            IMFSample* sample = nullptr;
            if (FAILED(MFCreateMemoryBuffer(length, &buffer))) { wroteAll = false; break; }
            BYTE* bits = nullptr;
            if (FAILED(buffer->Lock(&bits, nullptr, nullptr))) { Release(buffer); wroteAll = false; break; }
            FillFrame(bits, width, height, *frames[i]);
            buffer->Unlock();
            buffer->SetCurrentLength(length);
            if (FAILED(MFCreateSample(&sample))) { Release(buffer); wroteAll = false; break; }
            sample->AddBuffer(buffer);
            Release(buffer);
            const LONGLONG time = static_cast<LONGLONG>(i) * 10000000LL / fps;
            sample->SetSampleTime(time);
            sample->SetSampleDuration(10000000LL / fps);
            if (FAILED(writer->WriteSample(stream, sample))) wroteAll = false;
            Release(sample);
        }
        if (!wroteAll) { error = L"Writing the video frames failed."; break; }
        hr = writer->Finalize();
        if (FAILED(hr)) { error = L"The video could not be finished."; break; }
        ok = true;
    } while (false);
    Release(inType);
    Release(outType);
    Release(writer);
    MFShutdown();
    return ok;
}

