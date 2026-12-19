// `.paint` project import (Paint 11.2508.361.0+, Windows Insider ~17 Sep 2025).
//
// Evidence (2026-12-13, DR-WADOOD-HP15): Paint 11.2609.441.0 is installed on
// this PC, so real samples were generated here with Save as project and read
// back. A `.paint` file is an ISOBMFF/HEIF file, NOT a ZIP bundle:
//   - `ftyp` major brand `mif1`, one `meta` box, then `mdat`.
//   - Each Paint layer is an `unci` item: uncompressed pixels, 4 components
//     x 8 bit (`pixi`), stream order BGRA (verified pixel-exact against the
//     PNG the sample was made from), usually raw-deflate compressed (`cmpC`
//     = `defl`). `ispe` carries the layer size, `colr` is nclx sRGB.
//   - The primary item (`pitm`) is an `iovl` overlay whose `dimg`
//     references (in `iref`) list the layer items bottom-to-top; its payload
//     carries the canvas size (u32le-free BE u16 pair at offset 10) and a
//     4-byte (x, y) record per layer after it. Paint writes every layer
//     full-canvas at (0, 0).
//   - An `Exif` item (resolution tags) rides along via `cdsc`; it is ignored.
// Paint's `iloc` writes one extra u16 per item (between the data-reference
// index and the extent count) that our spec reading does not predict; the
// parser accepts either layout and validates the result, so both this
// writer and spec-conforming ones load.
//
// Not decoded (no sample evidence for where they live): per-layer
// opacity/visibility/blend and layer names (Paint writes empty item names),
// so imported layers come in Normal / 100% / visible with generated names.
// The writer below therefore refuses a stack carrying any of those (or a
// mask/style/adjustment/group/text record, which likewise have no proven
// place in the format) instead of silently dropping them; what it writes
// is exactly the layout above, which our importer reads back pixel-exact.
// Whether Paint 11 itself opens our files is not yet verified on Windows.
// Unsupported variants (non-BGRA component order we cannot map, non-`defl`
// compression, more/fewer than 4x8-bit components, YCbCr colour) are
// rejected with nullptr instead of being mis-decoded, like the PSD reader.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "image.h"
#include "project.h"

namespace pr {

// What the first bytes of a file say about its container.
enum class PaintFileKind {
    Unknown,       // too short, or no recognised container magic
    ZipBundle,     // starts with PK\x03\x04 (kept for the old sniffing tests)
    HeifProject,   // ISOBMFF `ftyp` with a HEIF brand (what Paint 11 writes)
};

PaintFileKind DetectPaintFileKind(const std::uint8_t* data, std::size_t size);

// True when the bytes start with an ISOBMFF `ftyp` box naming a HEIF brand.
bool LooksLikePaintProject(const std::vector<std::uint8_t>& bytes);

// Decodes a `.paint` project into a layer stack (bottom layer first), or
// nullptr when the file is not a supported Paint project. Validation
// mirrors LoadProject: 100 Mpx / 1024-layer caps, truncated files rejected.
std::unique_ptr<LayerStack> DecodePaintProject(const std::vector<std::uint8_t>& bytes);

// Reads the file and decodes it; nullptr when it cannot be opened as one.
std::unique_ptr<LayerStack> LoadPaintProject(const std::filesystem::path& path);

// Encodes a layer stack as a `.paint` project in the layout above (empty
// vector when the stack cannot be represented without loss: no layers, a
// layer that is not full-canvas, hidden / blended / non-100%-opacity
// layers, masks, styles, adjustments, groups, text records, guides, or a
// canvas over the importer's 100 Mpx / 65535-px / 1024-layer caps).
// Layer names are not stored (Paint writes empty item names).
std::vector<std::uint8_t> EncodePaintProject(const LayerStack& stack);
bool SavePaintProject(const LayerStack& stack, const std::filesystem::path& path);

// Inflates one raw deflate stream (no zlib wrapper) to exactly `expected`
// bytes. Shared with the PSD reader's ZIP compression modes.
bool InflateRawDeflate(const std::uint8_t* src, std::size_t srcLen, std::size_t expected,
                       std::vector<std::uint8_t>& out);

}  // namespace pr
