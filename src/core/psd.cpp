#include "psd.h"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace pr {
namespace {

// Bounds-checked big-endian reader over the file bytes.
struct Reader {
    const std::uint8_t* p = nullptr;
    const std::uint8_t* end = nullptr;

    bool U8(unsigned& v) {
        if (p + 1 > end) return false;
        v = *p++;
        return true;
    }
    bool U16(unsigned& v) {
        if (p + 2 > end) return false;
        v = (static_cast<unsigned>(p[0]) << 8) | p[1];
        p += 2;
        return true;
    }
    bool U32(unsigned& v) {
        if (p + 4 > end) return false;
        v = (static_cast<unsigned>(p[0]) << 24) | (static_cast<unsigned>(p[1]) << 16) |
            (static_cast<unsigned>(p[2]) << 8) | p[3];
        p += 4;
        return true;
    }
    bool Skip(std::size_t n) {
        if (static_cast<std::size_t>(end - p) < n) return false;
        p += n;
        return true;
    }
};

// PackBits (the RLE Photoshop uses) for one row: expands exactly `n` bytes.
bool UnpackBits(const std::uint8_t*& src, const std::uint8_t* end, std::uint8_t* dst, int n) {
    int written = 0;
    while (written < n) {
        if (src >= end) return false;
        const int ctrl = static_cast<signed char>(*src++);
        if (ctrl >= 0) {
            const int count = ctrl + 1;
            if (src + count > end || written + count > n) return false;
            std::memcpy(dst + written, src, static_cast<std::size_t>(count));
            src += count;
            written += count;
        } else if (ctrl != -128) {   // -128 is a no-op
            const int count = 1 - ctrl;
            if (src >= end || written + count > n) return false;
            std::memset(dst + written, *src++, static_cast<std::size_t>(count));
            written += count;
        }
    }
    return true;
}

}  // namespace

bool LooksLikePsd(const std::vector<std::uint8_t>& bytes) {
    return bytes.size() >= 4 && std::memcmp(bytes.data(), "8BPS", 4) == 0;
}

std::unique_ptr<Image> DecodePsd(const std::vector<std::uint8_t>& bytes) {
    Reader r{bytes.data(), bytes.data() + bytes.size()};
    if (!r.Skip(4)) return nullptr;   // "8BPS" (LooksLikePsd already checked it)
    unsigned version = 0, channels = 0, height = 0, width = 0, depth = 0, mode = 0;
    if (!r.U16(version) || version != 1) return nullptr;   // 2 = PSB, not supported
    if (!r.Skip(6)) return nullptr;                        // reserved
    if (!r.U16(channels) || !r.U32(height) || !r.U32(width) || !r.U16(depth) || !r.U16(mode))
        return nullptr;
    if (width == 0 || height == 0 || channels < 1 || channels > 56) return nullptr;
    if (static_cast<long long>(width) * height > 120000000LL) return nullptr;
    if (depth != 8) return nullptr;
    if (mode != 1 && mode != 3 && mode != 4) return nullptr;   // grey, RGB, CMYK
    const unsigned colorChannels = mode == 3 ? 3u : mode == 4 ? 4u : 1u;
    // Colour mode data, image resources, layer and mask information.
    for (int section = 0; section < 3; ++section) {
        unsigned length = 0;
        if (!r.U32(length) || !r.Skip(length)) return nullptr;
    }
    unsigned compression = 0;
    if (!r.U16(compression) || compression > 1) return nullptr;

    const std::size_t rows = static_cast<std::size_t>(height) * channels;
    std::vector<unsigned> rowCounts;
    if (compression == 1) {
        // Each row count is 2 bytes in the file: a header claiming more rows than
        // the file can hold counts for is corrupt. Check before allocating, or a
        // 1x120M header with 56 channels asks for billions of counts.
        if (rows > static_cast<std::size_t>(r.end - r.p) / 2) return nullptr;
        rowCounts.resize(rows);
        for (std::size_t i = 0; i < rows; ++i) {
            unsigned n = 0;
            if (!r.U16(n)) return nullptr;
            rowCounts[i] = n;
        }
    }

    // Only the colour planes and the first alpha channel are needed; the rest
    // are skipped (they are extra saved channels or spot colours).
    // The pixel data must actually be in the file before planes are allocated:
    // raw needs channels*width*height bytes, RLE needs the sum of its row counts.
    {
        const std::size_t remaining = static_cast<std::size_t>(r.end - r.p);
        if (compression == 0) {
            const std::uint64_t need = static_cast<std::uint64_t>(channels) * width * height;
            if (need > remaining) return nullptr;
        } else {
            std::uint64_t need = 0;
            for (unsigned n : rowCounts) need += n;
            if (need > remaining) return nullptr;
        }
    }
    const unsigned wanted = std::min<unsigned>(channels, colorChannels + 1);
    std::vector<std::vector<std::uint8_t>> planes(wanted);
    for (unsigned c = 0; c < wanted; ++c) planes[c].resize(static_cast<std::size_t>(width) * height);
    std::vector<std::uint8_t> row(static_cast<std::size_t>(width));
    for (unsigned c = 0; c < channels; ++c) {
        for (unsigned y = 0; y < height; ++y) {
            const std::size_t index = static_cast<std::size_t>(y) * channels + c;
            const std::uint8_t* rowData = nullptr;
            if (compression == 0) {
                if (!r.Skip(width)) return nullptr;
                rowData = r.p - width;
            } else {
                const std::uint8_t* start = r.p;
                if (!r.Skip(rowCounts[index])) return nullptr;
                if (c < wanted) {
                    if (!UnpackBits(start, r.p, row.data(), static_cast<int>(width))) return nullptr;
                    rowData = row.data();
                }
            }
            if (c < wanted && rowData)
                std::memcpy(planes[c].data() + static_cast<std::size_t>(y) * width, rowData, width);
        }
    }

    auto out = Image::Create(Size{static_cast<int>(width), static_cast<int>(height)});
    if (!out) return nullptr;
    std::uint32_t* px = out->Bitmap();
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * width + x;
            const int c0 = planes[0][i], c1 = wanted > 1 ? planes[1][i] : c0,
                      c2 = wanted > 2 ? planes[2][i] : c0;
            const int a = wanted > colorChannels ? planes[colorChannels][i] : 255;
            if (mode == 1) {
                px[i] = (static_cast<std::uint32_t>(a) << 24) | (static_cast<std::uint32_t>(c0) << 16) |
                        (static_cast<std::uint32_t>(c0) << 8) | static_cast<std::uint32_t>(c0);
            } else if (mode == 3) {
                px[i] = (static_cast<std::uint32_t>(a) << 24) | (static_cast<std::uint32_t>(c0) << 16) |
                        (static_cast<std::uint32_t>(c1) << 8) | static_cast<std::uint32_t>(c2);
            } else {   // CMYK -> RGB
                const int k = wanted > 3 ? planes[3][i] : 0;
                const int rr = (255 - c0) * (255 - k) / 255;
                const int gg = (255 - c1) * (255 - k) / 255;
                const int bb = (255 - c2) * (255 - k) / 255;
                px[i] = (static_cast<std::uint32_t>(a) << 24) | (static_cast<std::uint32_t>(rr) << 16) |
                        (static_cast<std::uint32_t>(gg) << 8) | static_cast<std::uint32_t>(bb);
            }
        }
    }
    out->RefreshTransparency();
    return out;
}

std::unique_ptr<Image> LoadPsd(const std::wstring& path) {
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file) return nullptr;
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)),
                                   std::istreambuf_iterator<char>());
    if (!LooksLikePsd(bytes)) return nullptr;
    return DecodePsd(bytes);
}

}  // namespace pr
