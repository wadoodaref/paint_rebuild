// `.paint` project import (Paint 11.2508.361.0+, Windows Insider ~17 Sep 2025) —
// BLOCKED, awaiting a real sample file. Do not guess a parser.
//
// What is known (checked 2026-12-04):
// - Microsoft has published NO public technical specification for `.paint`: no
//   statement whether it is a ZIP-style bundle or a proprietary binary, and no
//   documented internal layout. The repo's reference/ holds only Paint 11
//   11.2609.441.0 + MSPaint 6.2410, and no `.paint` sample file exists anywhere
//   in ~/workspace (searched 2026-12-04). A faithful importer cannot be written
//   from documentation alone.
// - The repo's own project format is `.prproj` (see project.h); it is
//   functionally equivalent for layered work, so nothing is lost day-to-day —
//   only files saved by real Paint 11 cannot be opened yet.
//
// Sample needed (exact instructions): on a Windows 11 machine with Paint
// 11.2508.361.0 or later, open a small picture, add one layer, and save via
// File -> Save as project. Send the resulting `.paint` file (ideally a second
// one with 2 layers + transparency). Then:
//   1. Check the first bytes with DetectPaintFileKind below (`PK\x03\x04` =
//      ZIP bundle -> list entries, look for a manifest / layer images;
//      otherwise proprietary -> hexdump + structure REA against the saved layers).
//   2. Only then write the parser (`src/core/paint_import.cpp`, mapping to the
//      existing LayerStack and reusing LoadProject's validation limits:
//      100 Mpx / 1024-layer caps, truncated-file rejection).
// Planned ~10 self-test checks once the sample exists.
#pragma once

#include <cstddef>
#include <cstdint>

namespace pr {

// What the first bytes of a file say about its container. `Unknown` means
// "not recognisably a ZIP bundle" — it does NOT mean "not a .paint file": a
// proprietary .paint container would also report Unknown, and only the REA
// step above can tell the two apart.
enum class PaintFileKind {
    Unknown,    // too short, or no recognised container magic
    ZipBundle,  // starts with PK\x03\x04 (local file header)
};

inline PaintFileKind DetectPaintFileKind(const std::uint8_t* data, std::size_t size) {
    if (data == nullptr || size < 4) return PaintFileKind::Unknown;
    if (data[0] == 'P' && data[1] == 'K' && data[2] == 0x03 && data[3] == 0x04)
        return PaintFileKind::ZipBundle;
    return PaintFileKind::Unknown;
}

}  // namespace pr
