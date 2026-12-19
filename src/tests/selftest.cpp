// Headless self-test harness. No UI, no Paint dependency, no external libs.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>
#include <memory>
#include <string>

#include "../core/retouch.h"
#include "../core/curves.h"
#include "../core/detail.h"
#include "../core/stylize.h"
#include "../core/frame_mask.h"
#include "../core/lens.h"
#include "../core/bump_map.h"
#include "../core/psd.h"
#include "../core/border.h"
#include "../core/steps.h"
#include "../core/gradient.h"
#include "../core/guides.h"
#include "../core/align.h"
#include "../core/text_layer.h"
#include "../core/export_options.h"
#include "../core/view_scale.h"
#include "../core/selection_mask.h"
#include "../app/ui_theme.h"
#include "../core/advanced_mode.h"
#include "../core/attributes.h"
#include "../core/codec.h"
#include "../core/jpeg_lossless.h"
#include "../core/edit_recipe.h"
#include "../core/feature_registry.h"
#include "../core/clipboard.h"
#include "../core/project.h"
#include "../core/layer_doc.h"
#include "../core/paint_import.h"
#include "../core/textures.h"
#include "../core/shapes.h"
#include "../core/color.h"
#include "../core/event.h"
#include "../core/geometry.h"
#include "../core/image.h"
#include "../core/photo.h"
#include "../core/zoom.h"
#include "../core/batch.h"
#include "../core/steps.h"
#include "../core/operation.h"
#include "../tools/tool.h"

static int g_checks = 0;
static int g_fails = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(expr)) {                                                         \
            ++g_fails;                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
        }                                                                      \
    } while (0)

using namespace pr;

static void TestGeometry() {
    const Rect r = NormalizeRect(Rect{10, 10, -4, -3});
    CHECK(r.x == 6 && r.y == 7 && r.w == 4 && r.h == 3);
    CHECK(Contains(r, Point{6, 7}));
    CHECK(!Contains(r, Point{10, 10}));
    CHECK(Intersects(r, Rect{7, 8, 2, 2}));
    const Rect i = Intersect(r, Rect{7, 8, 2, 2});
    CHECK(i.x == 7 && i.y == 8 && i.w == 2 && i.h == 2);
    CHECK(Empty(Rect{0, 0, 0, 5}));
}

static void TestColor() {
    const Color red = MakeColor(200, 100, 50, 255);
    CHECK(Red(red) == 200 && Green(red) == 100 && Blue(red) == 50);
    const Color inv = Invert(red);
    CHECK(Red(inv) == 55 && Green(inv) == 155 && Blue(inv) == 205 && Alpha(inv) == 255);
    CHECK(Alpha(WithAlpha(red, 32)) == 32);
    CHECK(palette::BasicColors[0].argb == MakeColor(0, 0, 0).argb);
    CHECK(palette::BasicColors[17].argb == MakeColor(255, 255, 0).argb);
    CHECK(palette::BasicColors[27].argb == MakeColor(255, 128, 64).argb);
}

static void TestAttributes() {
    CAttributeStore store;
    store.Add(1, 12);                 // thickness (REA: GetThickness/SetThickness)
    store.Add(2, 45.0);               // tolerance
    store.Add(3, std::string("brush"));
    int thickness = 0;
    double tolerance = 0.0;
    std::string tool;
    CHECK(store.GetValue(1, thickness) && thickness == 12);
    CHECK(store.GetValue(2, tolerance) && tolerance == 45.0);
    CHECK(store.GetValue(3, tool) && tool == "brush");
    CHECK(store.SetValue(1, 7) && store.GetValue(1, thickness) && thickness == 7);
    CHECK(!store.GetValue(2, thickness));  // wrong type must be rejected
}

static void TestImage() {
    auto image = Image::Create(Size{4, 3});
    CHECK(image->width() == 4 && image->height() == 3);
    CHECK(image->GetPixel(Point{0, 0}).argb == MakeColor(255, 255, 255).argb);

    image->SetPixel(Point{1, 1}, palette::Red());
    CHECK(image->GetPixel(Point{1, 1}).argb == palette::Red().argb);
    image->InvertColors();
    CHECK(image->GetPixel(Point{1, 1}).argb == MakeColor(0, 255, 255).argb);

    image->Clear(MakeColor(0, 0, 0));
    image->SetPixel(Point{0, 0}, palette::Red());
    image->HorizontalFlip();
    CHECK(image->GetPixel(Point{3, 0}).argb == palette::Red().argb);

    image->VerticalFlip();
    CHECK(image->GetPixel(Point{3, 2}).argb == palette::Red().argb);

    CHECK(!image->HasTransparentPixels());
    image->SetPixel(Point{0, 0}, Color{0});
    CHECK(image->HasTransparentPixels());

    auto tile = Image::Create(Size{2, 2}, palette::Blue());
    image->Blit(*tile, Point{1, 1});
    CHECK(image->GetPixel(Point{1, 1}).argb == palette::Blue().argb);

    CHECK(image->Crop(Rect{1, 1, 2, 2}));
    CHECK(image->size().w == 2 && image->size().h == 2);

    CHECK(image->Resize(Size{4, 4}, ResizeMode::Nearest, ResizeDirection::Both));
    CHECK(image->size().w == 4 && image->size().h == 4);

    const auto geometry = ComputeRotatedDestinationSizeAndPoints(Size{4, 3}, ToRadian(90.0));
    CHECK(geometry.first.w == 3 && geometry.first.h == 4);
    CHECK(geometry.second.size() == 4);

    auto square = Image::Create(Size{4, 4});
    square->SetPixel(Point{0, 0}, palette::Red());
    CHECK(square->Rotate(ToRadian(90.0)));
    CHECK(square->size().w == 4 && square->size().h == 4);

    CHECK(IsValidSkewValue(10) && !IsValidSkewValue(90));
    auto skew = Image::Create(Size{4, 4});
    CHECK(skew->HorizontalSkew(10) && skew->VerticalSkew(-10));

    CHECK(NormalizeAngle(-ToRadian(90.0)) > 4.7 && NormalizeAngle(-ToRadian(90.0)) < 4.8);
}

static void TestOperations() {
    auto image = Image::Create(Size{3, 3});
    COperationStock stock;

    stock.Commit(MakeFillRectOperation(*image, Rect{1, 1, 1, 1}, palette::Red()));
    CHECK(image->GetPixel(Point{1, 1}).argb == palette::Red().argb);
    CHECK(stock.CanUndo() && !stock.CanRedo() && stock.IsDirty());

    stock.MarkSaved();
    CHECK(!stock.IsDirty());
    stock.Commit(MakeSetPixelOperation(*image, Point{2, 2}, palette::Blue()));
    CHECK(stock.IsDirty());

    CHECK(stock.Undo(*image));
    CHECK(image->GetPixel(Point{2, 2}).argb != palette::Blue().argb);
    CHECK(stock.CanRedo());
    CHECK(stock.Undo(*image));
    CHECK(image->GetPixel(Point{1, 1}).argb != palette::Red().argb);
    CHECK(!stock.CanUndo());

    CHECK(stock.Redo(*image));
    CHECK(image->GetPixel(Point{1, 1}).argb == palette::Red().argb);
    CHECK(stock.Redo(*image));
    CHECK(image->GetPixel(Point{2, 2}).argb == palette::Blue().argb);
    CHECK(!stock.CanRedo());

    stock.Commit(MakeClearOperation(*image, palette::White()));
    CHECK(image->GetPixel(Point{1, 1}).argb == palette::White().argb);

    auto before = std::make_unique<Image>(*image);
    image->Crop(Rect{0, 0, 2, 2});
    auto after = std::make_unique<Image>(*image);
    SnapshotOperation crop(OperationKind::Crop, std::move(before), std::move(after));
    crop.Revert(*image);
    CHECK(image->size().w == 3);
    crop.Apply(*image);
    CHECK(image->size().w == 2);
}

static void TestTools() {
    auto image = Image::Create(Size{8, 8});
    COperationStock stock;
    CAttributeStore attributes;
    ToolContext context{*image, stock, attributes, palette::Red(), palette::White()};

    auto pencil = CreatePaintTool(context, PaintToolKind::Pencil);
    CHECK(pencil != nullptr);
    CHECK(pencil->Kind() == PaintToolKind::Pencil);
    pencil->SetThickness(3);
    CHECK(pencil->GetThickness() == 3);
    pencil->OnStylusDown(Point{2, 2});
    CHECK(pencil->IsDrawing());
    pencil->OnStylusMove(Point{5, 2});
    pencil->OnStylusUp(Point{5, 2});
    CHECK(!pencil->IsDrawing() && pencil->HasBeenModified());
    CHECK(image->GetPixel(Point{3, 2}).argb == palette::Red().argb);
    CHECK(stock.CanUndo());
    CHECK(stock.Undo(*image));
    CHECK(image->GetPixel(Point{3, 2}).argb == palette::White().argb);

    context.foreground = palette::Blue();
    auto fill = CreatePaintTool(context, PaintToolKind::FloodFill);
    fill->OnStylusDown(Point{0, 0});
    CHECK(image->GetPixel(Point{7, 7}).argb == palette::Blue().argb);
    CHECK(stock.Undo(*image));
    CHECK(image->GetPixel(Point{7, 7}).argb == palette::White().argb);

    context.foreground = palette::Green();
    context.background = palette::Yellow();
    image->Clear(palette::White());
    auto picker = CreatePaintTool(context, PaintToolKind::PickColor);
    image->SetPixel(Point{1, 1}, palette::Green());
    picker->OnStylusDown(Point{1, 1});
    CHECK(context.foreground.argb == palette::Green().argb);

    auto eraser = CreatePaintTool(context, PaintToolKind::Eraser);
    image->SetPixel(Point{4, 4}, palette::Red());
    eraser->OnStylusDown(Point{4, 4});
    eraser->OnStylusUp(Point{4, 4});
    CHECK(image->GetPixel(Point{4, 4}).argb == palette::Yellow().argb);

    auto rect = CreatePaintTool(context, PaintToolKind::Rectangle);
    image->Clear(palette::White());
    rect->OnStylusDown(Point{1, 1});
    rect->OnStylusMove(Point{6, 5});
    rect->OnStylusUp(Point{6, 5});
    CHECK(image->GetPixel(Point{1, 1}).argb == palette::Green().argb);
    CHECK(image->GetPixel(Point{3, 3}).argb == palette::White().argb);

    auto select = CreatePaintTool(context, PaintToolKind::Selection);
    select->OnStylusDown(Point{6, 6});
    select->OnStylusMove(Point{2, 2});
    select->OnStylusUp(Point{2, 2});
    const Rect r = select->SelectionRect();
    CHECK(r.x == 2 && r.y == 2 && r.w == 4 && r.h == 4);

    auto zoom = CreatePaintTool(context, PaintToolKind::Zoom);
    zoom->OnStylusDown(Point{0, 0});
    zoom->OnStylusDown(Point{0, 0});
    CHECK(dynamic_cast<ZoomTool*>(zoom.get())->ZoomFactor() == 4);

    CHECK(std::string(ToolName(PaintToolKind::FloodFill)) == "Fill with color");
}

static void TestCodec() {
    const std::wstring path = (std::filesystem::temp_directory_path() / L"pr_selftest.bmp").wstring();
    auto image = Image::Create(Size{5, 4});
    image->SetPixel(Point{0, 0}, palette::Red());
    image->SetPixel(Point{4, 3}, palette::Blue());
    image->SetPixel(Point{2, 1}, MakeColor(12, 34, 56, 255));
    CHECK(SaveBmp(*image, path));
    CHECK(DetectFormat(path) == ImageFormat::Bmp);
    auto loaded = LoadBmp(path);
    CHECK(loaded != nullptr);
    if (loaded) {
        CHECK(loaded->size().w == 5 && loaded->size().h == 4);
        CHECK(loaded->GetPixel(Point{0, 0}).argb == palette::Red().argb);
        CHECK(loaded->GetPixel(Point{4, 3}).argb == palette::Blue().argb);
        CHECK(loaded->GetPixel(Point{2, 1}).argb == MakeColor(12, 34, 56, 255).argb);
    }
    std::error_code ec;
    std::filesystem::remove(path, ec);
}

static void TestProjectAndClipboard() {
    LayerStack stack(Size{4, 4});
    stack.GetBackground().color = palette::Red();
    auto base = Image::Create(Size{4, 4}, palette::Blue());
    stack.InsertLayer(std::move(base), "Layer 1");
    auto detail = Image::Create(Size{4, 4}, Color{0});
    detail->SetPixel(Point{2, 2}, palette::Green());
    stack.InsertLayer(std::move(detail), "Layer 2");
    stack.SetDpi(120.0, 96.0);
    stack.GetGuides().vertical = {1, 3};
    stack.GetGuides().horizontal = {2};
    stack.GetGuides().vertical.push_back(4);   // outside the 4x4 picture: dropped on save

    auto flat = stack.Flatten();
    CHECK(flat->GetPixel(Point{0, 0}).argb == palette::Blue().argb);
    CHECK(flat->GetPixel(Point{2, 2}).argb == palette::Green().argb);
    CHECK(stack.Layers().size() == 2);

    const std::string path = (std::filesystem::temp_directory_path() / "pr_selftest.prproj").string();
    CHECK(SaveProject(stack, path));
    auto loaded = LoadProject(path);
    CHECK(loaded != nullptr);
    if (loaded) {
        CHECK(loaded->Layers().size() == 2);
        CHECK(loaded->Layers()[0].Metadata().name == "Layer 1");
        CHECK(loaded->DpiX() == 120.0);
        CHECK((loaded->GetGuides().vertical == std::vector<int>{1, 3}));
        CHECK((loaded->GetGuides().horizontal == std::vector<int>{2}));
        auto second = loaded->Flatten();
        CHECK(second->GetPixel(Point{2, 2}).argb == palette::Green().argb);
    }
    std::error_code ec;
    std::filesystem::remove(path, ec);

    auto canvas = Image::Create(Size{5, 5});
    canvas->FillRect(Rect{1, 1, 2, 2}, palette::Red());
    SelectionClipboard clipboard;
    clipboard.Copy(*canvas, Rect{1, 1, 2, 2});
    CHECK(clipboard.HasContent());
    CHECK(clipboard.Content().width() == 2 && clipboard.Content().height() == 2);
    clipboard.Cut(*canvas, Rect{1, 1, 2, 2}, palette::White());
    CHECK(canvas->GetPixel(Point{1, 1}).argb == palette::White().argb);
    CHECK(clipboard.Paste(*canvas, Point{3, 3}));
    CHECK(canvas->GetPixel(Point{3, 3}).argb == palette::Red().argb);
}

static void TestProjectMalformed() {
    // The .prproj loader takes untrusted bytes: every malformed file must be rejected
    // cleanly (nullptr), never crash or allocate unboundedly.
    const std::filesystem::path dir = std::filesystem::temp_directory_path();
    auto writeBytes = [&](const char* name, const std::vector<std::uint8_t>& bytes) {
        const std::filesystem::path path = dir / name;
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        return path;
    };
    auto put32 = [](std::vector<std::uint8_t>& b, std::uint32_t v) {
        for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFFu));
    };
    auto validHeader = [&]() {
        std::vector<std::uint8_t> b{'P', 'R', 'P', 'R', 'O', 'J', '1', 0};
        put32(b, 4); put32(b, 4);       // w, h
        put32(b, 0xFFFFFFFFu);          // background colour
        b.push_back(1);                 // background visible
        put32(b, 9600); put32(b, 9600); // dpi
        put32(b, 0);                    // layer count
        return b;
    };
    std::error_code ec;
    {   // Bad magic.
        auto p = writeBytes("pr_bad_magic.prproj", {'X', 'X', 'X', 'X', 'X', 'X', 'X', 'X'});
        CHECK(LoadProject(p) == nullptr);
        std::filesystem::remove(p, ec);
    }
    {   // Truncated header (magic only).
        auto p = writeBytes("pr_trunc.prproj", {'P', 'R', 'P', 'R', 'O', 'J', '1', 0});
        CHECK(LoadProject(p) == nullptr);
        std::filesystem::remove(p, ec);
    }
    {   // Absurd dimensions: 65536x65536 passes the old per-side checks but is 4 Gpx.
        auto b = validHeader();
        b[8] = 0; b[9] = 0; b[10] = 1; b[11] = 0;   // w = 65536
        b[12] = 0; b[13] = 0; b[14] = 1; b[15] = 0; // h = 65536
        auto p = writeBytes("pr_huge.prproj", b);
        CHECK(LoadProject(p) == nullptr);
        std::filesystem::remove(p, ec);
    }
    {   // Layer count above the cap.
        auto b = validHeader();
        b[29] = 0xFF; b[30] = 0xFF; b[31] = 0xFF; b[32] = 0xFF;  // layer count = 0xFFFFFFFF
        auto p = writeBytes("pr_layers.prproj", b);
        CHECK(LoadProject(p) == nullptr);
        std::filesystem::remove(p, ec);
    }
    {   // Truncated layer: header claims 1 layer, file ends mid-name.
        auto b = validHeader();
        b[29] = 1;  // layer count = 1 (bytes 29..32 little-endian: 01 00 00 00)
        put32(b, 100);  // name length 100, but no name bytes follow
        auto p = writeBytes("pr_trunc_layer.prproj", b);
        CHECK(LoadProject(p) == nullptr);
        std::filesystem::remove(p, ec);
    }
    {   // Zero DPI loads as 96 instead of creating a 0-DPI document.
        auto b = validHeader();
        b[21] = 0; b[22] = 0; b[23] = 0; b[24] = 0;  // dpiX = 0
        b[25] = 0; b[26] = 0; b[27] = 0; b[28] = 0;  // dpiY = 0
        auto p = writeBytes("pr_zero_dpi.prproj", b);
        auto loaded = LoadProject(p);
        CHECK(loaded != nullptr);
        if (loaded) {
            CHECK(loaded->DpiX() == 96.0);
            CHECK(loaded->DpiY() == 96.0);
        }
        std::filesystem::remove(p, ec);
    }
    {   // Nonexistent file.
        CHECK(LoadProject(dir / "pr_does_not_exist.prproj") == nullptr);
    }
    {   // v5 guides: valid ones load, a position outside the picture and an absurd count are rejected.
        auto v5Header = [&]() {
            std::vector<std::uint8_t> b = validHeader();
            b[6] = '5';
            put32(b, 0);   // group count (v3 part)
            return b;
        };
        auto bad = v5Header();
        put32(bad, 1); put32(bad, 4);   // one vertical guide at x=4 in a 4-wide picture
        put32(bad, 0);
        auto p = writeBytes("pr_guide_out.prproj", bad);
        CHECK(LoadProject(p) == nullptr);
        std::filesystem::remove(p, ec);
        auto many = v5Header();
        put32(many, 100001);
        p = writeBytes("pr_guide_many.prproj", many);
        CHECK(LoadProject(p) == nullptr);
        std::filesystem::remove(p, ec);
        auto good = v5Header();
        put32(good, 2); put32(good, 0); put32(good, 3);
        put32(good, 1); put32(good, 2);
        p = writeBytes("pr_guide_ok.prproj", good);
        auto loaded = LoadProject(p);
        CHECK(loaded != nullptr);
        if (loaded) {
            CHECK(loaded->GetGuides().vertical.size() == 2 && loaded->GetGuides().vertical[1] == 3);
            CHECK(loaded->GetGuides().horizontal.size() == 1 && loaded->GetGuides().horizontal[0] == 2);
        }
        std::filesystem::remove(p, ec);
    }
    {   // Save refuses a layer whose size does not match the stack.
        LayerStack stack(Size{4, 4});
        auto odd = Image::Create(Size{2, 2}, palette::Blue());
        stack.InsertLayer(std::move(odd), "Odd size");
        const std::string path = (dir / "pr_odd.prproj").string();
        CHECK(!SaveProject(stack, path));
        CHECK(!std::filesystem::exists(path));
        std::filesystem::remove(path, ec);
    }
}

static void TestPaintImportDetect() {
    // Container sniffing (see paint_import.h for the format evidence).
    const std::uint8_t zipMagic[] = {'P', 'K', 0x03, 0x04, 0x14, 0x00};
    CHECK(DetectPaintFileKind(zipMagic, sizeof(zipMagic)) == PaintFileKind::ZipBundle);
    const std::uint8_t heifMagic[] = {0, 0, 0, 24, 'f', 't', 'y', 'p', 'm', 'i', 'f', '1', 0, 0, 0, 0};
    CHECK(DetectPaintFileKind(heifMagic, sizeof(heifMagic)) == PaintFileKind::HeifProject);
    const std::uint8_t random[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A};
    CHECK(DetectPaintFileKind(random, sizeof(random)) == PaintFileKind::Unknown);
    const std::uint8_t shortPk[] = {'P', 'K'};
    CHECK(DetectPaintFileKind(shortPk, sizeof(shortPk)) == PaintFileKind::Unknown);
    CHECK(DetectPaintFileKind(nullptr, 0) == PaintFileKind::Unknown);
    CHECK(DetectPaintFileKind(nullptr, 4) == PaintFileKind::Unknown);
}

// ---- .paint builder for TestPaintProject (mirrors Paint 11's layout) -------
namespace {
struct PB {
    std::vector<std::uint8_t> b;
    void U8(std::uint32_t v) { b.push_back(static_cast<std::uint8_t>(v)); }
    void U16(std::uint32_t v) { U8(v >> 8); U8(v); }
    void U32(std::uint32_t v) { U16(v >> 16); U16(v & 0xFFFF); }
    void FourCC(const char* s) { for (int i = 0; i < 4; ++i) U8(static_cast<std::uint8_t>(s[i])); }
    void Bytes(const std::uint8_t* p, std::size_t n) { b.insert(b.end(), p, p + n); }
    void Zeros(std::size_t n) { b.insert(b.end(), n, 0); }
};
void PatchU32(std::vector<std::uint8_t>& b, std::size_t off, std::uint32_t v) {
    b[off] = static_cast<std::uint8_t>(v >> 24);
    b[off + 1] = static_cast<std::uint8_t>(v >> 16);
    b[off + 2] = static_cast<std::uint8_t>(v >> 8);
    b[off + 3] = static_cast<std::uint8_t>(v);
}
std::size_t BoxBegin(PB& pb, const char* type) {
    const std::size_t at = pb.b.size();
    pb.U32(0);
    pb.FourCC(type);
    return at;
}
void BoxEnd(PB& pb, std::size_t at) { PatchU32(pb.b, at, static_cast<std::uint32_t>(pb.b.size() - at)); }

struct BitWriter {
    std::vector<std::uint8_t> bytes;
    std::uint32_t hold = 0;
    int bits = 0;
    void Put(std::uint32_t v, int n) {
        hold |= v << bits;
        bits += n;
        while (bits >= 8) {
            bytes.push_back(static_cast<std::uint8_t>(hold));
            hold >>= 8;
            bits -= 8;
        }
    }
    void Code(std::uint32_t code, int n) {
        for (int i = n - 1; i >= 0; --i) Put((code >> i) & 1, 1);
    }
    void Align() {
        if (bits > 0) Put(0, 8 - bits);
    }
};
std::vector<std::uint8_t> DeflateStored(const std::vector<std::uint8_t>& data) {
    BitWriter w;
    w.Put(1, 1);
    w.Put(0, 2);
    w.Align();
    const std::uint16_t len = static_cast<std::uint16_t>(data.size());
    const std::uint16_t nlen = static_cast<std::uint16_t>(~len);
    w.bytes.push_back(static_cast<std::uint8_t>(len));
    w.bytes.push_back(static_cast<std::uint8_t>(len >> 8));
    w.bytes.push_back(static_cast<std::uint8_t>(nlen));
    w.bytes.push_back(static_cast<std::uint8_t>(nlen >> 8));
    w.bytes.insert(w.bytes.end(), data.begin(), data.end());
    return w.bytes;
}
std::vector<std::uint8_t> DeflateFixedLiterals(const std::vector<std::uint8_t>& data) {
    BitWriter w;
    w.Put(1, 1);
    w.Put(1, 2);
    for (std::uint8_t byte : data) {
        const int sym = byte;
        if (sym < 144) w.Code(0x30 + sym, 8);
        else w.Code(0x190 + (sym - 144), 9);
    }
    w.Code(0, 7);   // end of block (256)
    w.Align();
    return w.bytes;
}
// zlib raw stream for the 24x24 formula data in TestPaintProject (dynamic
// Huffman + matches), generated with Python zlib from that same formula.
const std::uint8_t kDynStream[] = {
    237,83,203,14,0,32,8,66,253,113,255,188,214,195,99,91,
    173,46,21,71,25,50,116,0,136,38,192,60,65,28,80,171,
    67,3,203,80,192,206,128,4,67,130,97,54,177,54,102,104,
    8,107,8,187,95,236,231,155,67,143,251,97,194,182,253,48,
    97,172,54,171,253,192,227,153,176,109,63,11,194,25};

struct PaintLayerSpec {
    int w = 0, h = 0;
    std::vector<std::uint8_t> bgra;   // stream-order pixels (ignored for mode 3)
    int mode = 0;                    // 0 stored deflate, 1 fixed literals, 2 raw, 3 embedded dynamic
    int channels = 4;
};

std::vector<std::uint8_t> BuildPaintFile(int canvasW, int canvasH,
                                         const std::vector<PaintLayerSpec>& layers,
                                         const std::vector<std::pair<int, int>>& offsets,
                                         bool useIovl, bool paintIlocLayout, bool corrupt,
                                         const char* brand = "mif1") {
    const int n = static_cast<int>(layers.size());
    const int iovlId = n + 1;
    std::vector<std::vector<std::uint8_t>> streams;
    bool anyCompressed = false;
    for (const PaintLayerSpec& layer : layers) {
        if (layer.mode == 0) { streams.push_back(DeflateStored(layer.bgra)); anyCompressed = true; }
        else if (layer.mode == 1) { streams.push_back(DeflateFixedLiterals(layer.bgra)); anyCompressed = true; }
        else if (layer.mode == 3) { streams.emplace_back(kDynStream, kDynStream + sizeof(kDynStream)); anyCompressed = true; }
        else streams.push_back(layer.bgra);
    }
    if (corrupt && !streams.empty() && streams[0].size() > 3) streams[0][3] ^= 0xFF;   // stored NLEN

    // Properties (1-based indices into ipco, in emission order).
    struct PropBody { const char* type; std::vector<std::uint8_t> body; };
    std::vector<PropBody> props;
    int cmpCIndex = 0;
    if (anyCompressed) {
        PB p; p.U32(0); p.FourCC("defl"); p.U8(0);
        props.push_back({"cmpC", p.b});
        cmpCIndex = 1;
    }
    std::vector<int> ispeIndex, pixiIndex;
    for (const PaintLayerSpec& layer : layers) {
        PB p; p.U32(0); p.U32(static_cast<std::uint32_t>(layer.w)); p.U32(static_cast<std::uint32_t>(layer.h));
        props.push_back({"ispe", p.b});
        ispeIndex.push_back(static_cast<int>(props.size()));
        PB q; q.U32(0); q.U8(static_cast<std::uint32_t>(layer.channels));
        for (int i = 0; i < layer.channels; ++i) q.U8(8);
        props.push_back({"pixi", q.b});
        pixiIndex.push_back(static_cast<int>(props.size()));
    }
    int colrIndex = 0, cmpdIndex = 0, uncCIndex = 0;
    {
        PB p; p.FourCC("nclx"); p.U16(1); p.U16(13); p.U16(0); p.U8(0x80);
        props.push_back({"colr", p.b});
        colrIndex = static_cast<int>(props.size());
        PB d; d.U16(0); d.U16(4); d.U16(4); d.U16(5); d.U16(6); d.U16(7);   // Paint layout
        props.push_back({"cmpd", d.b});
        cmpdIndex = static_cast<int>(props.size());
        PB u; u.U32(0); u.FourCC("gene"); u.Zeros(16);
        props.push_back({"uncC", u.b});
        uncCIndex = static_cast<int>(props.size());
    }

    // iovl payload: version u16, background+fields (8 bytes), canvas u16
    // pair, then one (x, y) i16 pair per layer.
    std::vector<std::uint8_t> iovlPayload;
    if (useIovl) {
        PB p; p.U16(0);
        for (int i = 0; i < 8; ++i) p.U8(0xFF);
        p.U16(static_cast<std::uint32_t>(canvasW));
        p.U16(static_cast<std::uint32_t>(canvasH));
        for (const auto& off : offsets) {
            p.U16(static_cast<std::uint32_t>(off.first) & 0xFFFF);
            p.U16(static_cast<std::uint32_t>(off.second) & 0xFFFF);
        }
        iovlPayload = p.b;
    }

    const int itemCount = useIovl ? n + 1 : n;
    PB meta;
    meta.U32(0);   // meta FullBox version/flags
    {
        const std::size_t at = BoxBegin(meta, "hdlr");
        meta.U32(0); meta.U32(0); meta.FourCC("pict"); meta.Zeros(12); meta.U8(0);
        BoxEnd(meta, at);
    }
    {
        const std::size_t at = BoxBegin(meta, "pitm");
        meta.U32(0);
        meta.U16(static_cast<std::uint32_t>(useIovl ? iovlId : 1));
        BoxEnd(meta, at);
    }
    {
        const std::size_t at = BoxBegin(meta, "iinf");
        meta.U32(0);
        meta.U16(static_cast<std::uint32_t>(itemCount));
        for (int i = 0; i < itemCount; ++i) {
            const std::size_t iat = BoxBegin(meta, "infe");
            meta.U32(0x02000000);
            meta.U16(static_cast<std::uint32_t>(i + 1));
            meta.U16(0);
            meta.FourCC(i + 1 == iovlId && useIovl ? "iovl" : "unci");
            meta.U8(0);
            BoxEnd(meta, iat);
        }
        BoxEnd(meta, at);
    }
    // iloc with placeholder extents; patch positions recorded for the
    // mdat-relative lengths/offsets once the meta size is known.
    std::vector<std::size_t> ilocPatch;
    {
        const std::size_t at = BoxBegin(meta, "iloc");
        meta.U32(0x01000000);
        meta.U8(0x44);
        meta.U8(0);
        meta.U16(static_cast<std::uint32_t>(itemCount));
        for (int i = 0; i < itemCount; ++i) {
            const bool isIovl = useIovl && (i + 1 == iovlId);
            meta.U16(static_cast<std::uint32_t>(i + 1));
            meta.U16(isIovl ? 1 : 0);          // data_reference_index (1 = idat)
            if (paintIlocLayout) meta.U16(0);  // Paint's extra u16
            meta.U16(1);                       // extent_count
            ilocPatch.push_back(meta.b.size());
            meta.U32(0);                       // offset (patched below / 0 for idat)
            meta.U32(isIovl ? static_cast<std::uint32_t>(iovlPayload.size())
                            : static_cast<std::uint32_t>(streams[static_cast<std::size_t>(i)].size()));
        }
        BoxEnd(meta, at);
    }
    {
        const std::size_t at = BoxBegin(meta, "iprp");
        const std::size_t cat = BoxBegin(meta, "ipco");
        for (const PropBody& prop : props) {
            const std::size_t pat = BoxBegin(meta, prop.type);
            meta.Bytes(prop.body.data(), prop.body.size());
            BoxEnd(meta, pat);
        }
        BoxEnd(meta, cat);
        const std::size_t iat = BoxBegin(meta, "ipma");
        meta.U32(0);
        meta.U32(static_cast<std::uint32_t>(n));
        for (int i = 0; i < n; ++i) {
            meta.U16(static_cast<std::uint32_t>(i + 1));
            const bool compressed = layers[static_cast<std::size_t>(i)].mode != 2;
            const int assocCount = (compressed ? 1 : 0) + 5;
            meta.U8(static_cast<std::uint32_t>(assocCount));
            if (compressed) meta.U8(static_cast<std::uint32_t>(cmpCIndex | 0x80));
            meta.U8(static_cast<std::uint32_t>(ispeIndex[static_cast<std::size_t>(i)]));
            meta.U8(static_cast<std::uint32_t>(colrIndex));
            meta.U8(static_cast<std::uint32_t>(cmpdIndex | 0x80));
            meta.U8(static_cast<std::uint32_t>(uncCIndex | 0x80));
            meta.U8(static_cast<std::uint32_t>(pixiIndex[static_cast<std::size_t>(i)]));
        }
        BoxEnd(meta, iat);
        BoxEnd(meta, at);
    }
    if (useIovl) {
        const std::size_t rat = BoxBegin(meta, "iref");
        meta.U32(0);
        const std::size_t dat = BoxBegin(meta, "dimg");
        meta.U16(static_cast<std::uint32_t>(iovlId));
        meta.U16(static_cast<std::uint32_t>(n));
        for (int i = 0; i < n; ++i) meta.U16(static_cast<std::uint32_t>(i + 1));
        BoxEnd(meta, dat);
        BoxEnd(meta, rat);
        const std::size_t idat = BoxBegin(meta, "idat");
        meta.Bytes(iovlPayload.data(), iovlPayload.size());
        BoxEnd(meta, idat);
    }

    PB ftyp;
    {
        const std::size_t at = BoxBegin(ftyp, "ftyp");
        ftyp.FourCC(brand);
        ftyp.U32(0);
        ftyp.FourCC("mif1");
        ftyp.FourCC("miaf");
        BoxEnd(ftyp, at);
    }
    // Patch iloc offsets (absolute file offsets of the mdat payloads).
    const std::size_t filePrefix = ftyp.b.size() + 8 + 8 + meta.b.size();   // + mdat box header
    std::uint32_t running = static_cast<std::uint32_t>(filePrefix);
    for (int i = 0; i < n; ++i) {
        if (!paintIlocLayout || true) {
            // ilocPatch holds one entry per item in order; skip the iovl one.
            const std::size_t patchAt = ilocPatch[static_cast<std::size_t>(i)];
            PatchU32(meta.b, patchAt, running);
        }
        running += static_cast<std::uint32_t>(streams[static_cast<std::size_t>(i)].size());
    }

    std::vector<std::uint8_t> file = ftyp.b;
    // meta box wrapper
    {
        PB wrapped;
        const std::size_t at = BoxBegin(wrapped, "meta");
        wrapped.Bytes(meta.b.data(), meta.b.size());
        BoxEnd(wrapped, at);
        file.insert(file.end(), wrapped.b.begin(), wrapped.b.end());
    }
    {
        PB mdat;
        const std::size_t at = BoxBegin(mdat, "mdat");
        for (const auto& stream : streams) mdat.Bytes(stream.data(), stream.size());
        BoxEnd(mdat, at);
        file.insert(file.end(), mdat.b.begin(), mdat.b.end());
    }
    return file;
}
}  // namespace

// Opt-in (PR_BIG_TEST=1): two 5000x4000 raw layers, the size class of a big camera photo project.
static void TestPaintLarge() {
    if (!std::getenv("PR_BIG_TEST")) return;
    const int W = 5000, H = 4000;
    auto t0 = std::chrono::steady_clock::now();
    std::vector<PaintLayerSpec> layers(2);
    for (int i = 0; i < 2; ++i) {
        layers[i].w = W;
        layers[i].h = H;
        layers[i].mode = 2;   // raw, no compression: the loader's allocation and copy path
        layers[i].bgra.resize(static_cast<std::size_t>(W) * H * 4);
        for (std::size_t p = 0; p < layers[i].bgra.size(); p += 4) {
            layers[i].bgra[p] = static_cast<std::uint8_t>(p >> 10);
            layers[i].bgra[p + 1] = static_cast<std::uint8_t>(i * 100);
            layers[i].bgra[p + 2] = 200;
            layers[i].bgra[p + 3] = 255;
        }
    }
    const auto bytes = BuildPaintFile(W, H, layers, {{0, 0}, {0, 0}}, true, true, false);
    auto t1 = std::chrono::steady_clock::now();
    auto stack = DecodePaintProject(bytes);
    auto t2 = std::chrono::steady_clock::now();
    CHECK(stack != nullptr && stack->Layers().size() == 2);
    if (stack && stack->Layers().size() == 2) {
        CHECK(stack->Layers()[0].Bitmap().width() == W && stack->Layers()[0].Bitmap().height() == H);
        const Color c = stack->Layers()[1].Bitmap().GetPixel(Point{W - 1, H - 1});
        CHECK(c.argb == MakeColor(200, 100, static_cast<std::uint8_t>(((static_cast<std::size_t>(H - 1) * W + (W - 1)) * 4) >> 10), 255).argb);
    }
    const auto ms = [](auto a, auto b) { return static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count()); };
    std::printf("      large .paint: %zu MB file, build %lld ms, decode %lld ms\n", bytes.size() >> 20, ms(t0, t1), ms(t1, t2));
}
static void TestPaintProject() {
    auto solidLayer = [](int w, int h, std::uint8_t B, std::uint8_t G, std::uint8_t R, std::uint8_t A, int mode) {
        PaintLayerSpec layer;
        layer.w = w;
        layer.h = h;
        layer.mode = mode;
        for (int i = 0; i < w * h; ++i) {
            layer.bgra.push_back(B);
            layer.bgra.push_back(G);
            layer.bgra.push_back(R);
            layer.bgra.push_back(A);
        }
        return layer;
    };

    // Two layers: 4x4 stored-deflate bottom, 2x2 fixed-literal top at (1,1).
    {
        const std::vector<PaintLayerSpec> layers = {
            solidLayer(4, 4, 10, 20, 30, 255, 0),
            solidLayer(2, 2, 200, 100, 50, 255, 1),
        };
        const std::vector<std::pair<int, int>> offsets = {{0, 0}, {1, 1}};
        for (bool paintLayout : {true, false}) {
            const auto bytes = BuildPaintFile(4, 4, layers, offsets, true, paintLayout, false);
            auto stack = DecodePaintProject(bytes);
            CHECK(stack != nullptr);
            if (!stack) return;
            CHECK(stack->size().w == 4 && stack->size().h == 4);
            CHECK(stack->Layers().size() == 2);
            CHECK(stack->Layers()[0].Metadata().name == "Layer 1");
            CHECK(stack->Layers()[1].Metadata().name == "Layer 2");
            CHECK(stack->Layers()[0].Bitmap().GetPixel(Point{3, 3}).argb == MakeColor(30, 20, 10).argb);
            CHECK(stack->Layers()[1].Bitmap().GetPixel(Point{0, 0}).argb == 0);
            CHECK(stack->Layers()[1].Bitmap().GetPixel(Point{1, 1}).argb == MakeColor(50, 100, 200).argb);
            auto flat = stack->Flatten();
            CHECK(flat->GetPixel(Point{1, 1}).argb == MakeColor(50, 100, 200).argb);
            CHECK(flat->GetPixel(Point{0, 0}).argb == MakeColor(30, 20, 10).argb);
        }
        // Truncated, corrupted and wrong-brand files are rejected whole.
        auto bytes = BuildPaintFile(4, 4, layers, offsets, true, true, false);
        std::vector<std::uint8_t> truncated = bytes;
        truncated.resize(bytes.size() / 2);
        CHECK(DecodePaintProject(truncated) == nullptr);
        // Robustness sweep (2026-12-17): every truncation length and a
        // single-byte corruption at every offset must be handled without a
        // crash; a result is either rejected whole or a sane 4x4 stack.
        {
            int rejected = 0;
            for (std::size_t n = 0; n < bytes.size(); ++n) {
                std::vector<std::uint8_t> cut(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(n));
                if (DecodePaintProject(cut) == nullptr) ++rejected;
            }
            CHECK(rejected == static_cast<int>(bytes.size()));
            int sane = 0;
            for (std::size_t i = 0; i < bytes.size(); ++i) {
                std::vector<std::uint8_t> mutated = bytes;
                mutated[i] ^= 0xFF;
                auto decoded = DecodePaintProject(mutated);
                // A flip inside the canvas-size field legitimately yields a
                // different canvas; sane means bounded and non-empty.
                if (!decoded || (decoded->size().w > 0 && decoded->size().h > 0 &&
                                  decoded->size().w <= 65536 && decoded->size().h <= 65536 &&
                                  !decoded->Layers().empty() && decoded->Layers().size() <= 1024))
                    ++sane;
            }
            CHECK(sane == static_cast<int>(bytes.size()));
        }
        CHECK(DecodePaintProject(BuildPaintFile(4, 4, layers, offsets, true, true, true)) == nullptr);
        CHECK(DecodePaintProject(BuildPaintFile(4, 4, layers, offsets, true, true, false, "xxxx")) == nullptr);
        std::vector<PaintLayerSpec> threeChannel = layers;
        threeChannel[0].channels = 3;
        threeChannel[0].bgra.resize(3 * 4 * 4);
        CHECK(DecodePaintProject(BuildPaintFile(4, 4, threeChannel, offsets, true, true, false)) == nullptr);
        // File round trip through LoadPaintProject.
        const std::filesystem::path path = std::filesystem::temp_directory_path() / "pr_paint_test.paint";
        {
            std::ofstream out(path, std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        }
        auto loaded = LoadPaintProject(path);
        CHECK(loaded != nullptr && loaded->Layers().size() == 2);
        std::error_code ec;
        std::filesystem::remove(path, ec);
        CHECK(LoadPaintProject(path) == nullptr);
    }

    // Dynamic-Huffman stream (embedded zlib vector), single layer, no iovl.
    {
        PaintLayerSpec layer;
        layer.w = 24;
        layer.h = 24;
        layer.mode = 3;
        const auto bytes = BuildPaintFile(24, 24, {layer}, {{0, 0}}, false, true, false);
        auto stack = DecodePaintProject(bytes);
        CHECK(stack != nullptr && stack->Layers().size() == 1);
        if (stack && !stack->Layers().empty()) {
            const std::uint8_t alpha[9] = {0, 0, 0, 1, 2, 3, 128, 255, 255};
            auto streamByte = [&alpha](int i) {
                const std::uint32_t h = static_cast<std::uint32_t>(i) * 2654435761u;
                return alpha[(h >> 28) % 9];
            };
            const int probes[][2] = {{0, 0}, {5, 7}, {23, 23}, {11, 3}};
            for (const auto& probe : probes) {
                const int x = probe[0], y = probe[1];
                const int i = (y * 24 + x) * 4;
                const Color want = MakeColor(streamByte(i + 2), streamByte(i + 1), streamByte(i), streamByte(i + 3));
                CHECK(stack->Layers()[0].Bitmap().GetPixel(Point{x, y}).argb == want.argb);
            }
        }
    }

    // Raw (uncompressed) single layer with no cmpC property.
    {
        PaintLayerSpec layer = solidLayer(2, 1, 1, 2, 3, 255, 2);
        layer.bgra = {9, 8, 7, 255, 6, 5, 4, 128};
        const auto bytes = BuildPaintFile(2, 1, {layer}, {{0, 0}}, false, true, false);
        auto stack = DecodePaintProject(bytes);
        CHECK(stack != nullptr && stack->Layers().size() == 1);
        if (stack && !stack->Layers().empty()) {
            CHECK(stack->Layers()[0].Bitmap().GetPixel(Point{0, 0}).argb == MakeColor(7, 8, 9, 255).argb);
            CHECK(stack->Layers()[0].Bitmap().GetPixel(Point{1, 0}).argb == MakeColor(4, 5, 6, 128).argb);
        }
    }
}


static void TestPaintWriter() {
    // Round trip: two full-canvas layers + background through the writer
    // and back through the importer, pixel-exact.
    LayerStack stack(Size{3, 2});
    stack.GetBackground().color = MakeColor(9, 8, 7, 255);
    stack.GetBackground().visible = true;
    auto bottom = Image::Create(Size{3, 2}, MakeColor(30, 20, 10, 255));
    bottom->SetPixel(Point{2, 1}, MakeColor(1, 2, 3, 128));
    stack.InsertLayer(std::move(bottom), "Base");
    auto top = Image::Create(Size{3, 2}, Color{0});
    top->SetPixel(Point{0, 0}, MakeColor(200, 100, 50, 255));
    stack.InsertLayer(std::move(top), "Top");
    const auto bytes = EncodePaintProject(stack);
    CHECK(!bytes.empty());
    CHECK(LooksLikePaintProject(bytes));
    auto back = DecodePaintProject(bytes);
    CHECK(back != nullptr && back->Layers().size() == 2);
    if (back && back->Layers().size() == 2) {
        CHECK(back->size().w == 3 && back->size().h == 2);
        CHECK(back->Layers()[0].Bitmap().GetPixel(Point{0, 0}).argb == MakeColor(30, 20, 10, 255).argb);
        CHECK(back->Layers()[0].Bitmap().GetPixel(Point{2, 1}).argb == MakeColor(1, 2, 3, 128).argb);
        CHECK(back->Layers()[1].Bitmap().GetPixel(Point{0, 0}).argb == MakeColor(200, 100, 50, 255).argb);
        CHECK(back->Layers()[1].Bitmap().GetPixel(Point{1, 1}).argb == 0);
        CHECK(back->GetBackground().visible &&
              back->GetBackground().color.argb == MakeColor(9, 8, 7, 255).argb);
        // Names are not stored (Paint writes empty item names).
        CHECK(back->Layers()[0].Metadata().name == "Layer 1");
    }
    // A layer bigger than one stored deflate block (65535 bytes) round-trips.
    {
        LayerStack big(Size{200, 100});
        auto img = Image::Create(Size{200, 100}, MakeColor(5, 6, 7, 255));
        img->SetPixel(Point{199, 99}, MakeColor(250, 251, 252, 255));
        big.InsertLayer(std::move(img), "Big");
        auto decoded = DecodePaintProject(EncodePaintProject(big));
        CHECK(decoded != nullptr && decoded->Layers().size() == 1);
        if (decoded && !decoded->Layers().empty())
            CHECK(decoded->Layers()[0].Bitmap().GetPixel(Point{199, 99}).argb ==
                  MakeColor(250, 251, 252, 255).argb);
    }
    // File round trip through SavePaintProject / LoadPaintProject.
    {
        const std::filesystem::path path =
            std::filesystem::temp_directory_path() / "pr_paint_writer_test.paint";
        CHECK(SavePaintProject(stack, path));
        auto loaded = LoadPaintProject(path);
        CHECK(loaded != nullptr && loaded->Layers().size() == 2);
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    // Stacks the format cannot represent without loss are refused whole.
    {
        LayerStack empty(Size{2, 2});
        CHECK(EncodePaintProject(empty).empty());
        LayerStack hidden(Size{2, 2});
        hidden.InsertLayer(Image::Create(Size{2, 2}), "H");
        hidden.Layers()[0].Metadata().visible = false;
        CHECK(EncodePaintProject(hidden).empty());
        LayerStack faded(Size{2, 2});
        faded.InsertLayer(Image::Create(Size{2, 2}), "F");
        faded.Layers()[0].Metadata().opacity = 50;
        CHECK(EncodePaintProject(faded).empty());
        LayerStack blended(Size{2, 2});
        blended.InsertLayer(Image::Create(Size{2, 2}), "B");
        blended.Layers()[0].Metadata().blend = 1;
        CHECK(EncodePaintProject(blended).empty());
        LayerStack guided(Size{2, 2});
        guided.InsertLayer(Image::Create(Size{2, 2}), "G");
        guided.GetGuides().vertical.push_back(1);
        CHECK(EncodePaintProject(guided).empty());
        LayerStack mismatched(Size{4, 4});
        mismatched.InsertLayer(Image::Create(Size{2, 2}), "M");
        CHECK(EncodePaintProject(mismatched).empty());
    }
}

static void TestShapes() {
    const auto diamond = ShapePoints(ShapeKind::Diamond, Rect{0, 0, 10, 10});
    CHECK(diamond.size() == 4);
    CHECK(diamond[0].x == 5 && diamond[0].y == 0);
    CHECK(std::string(ShapeName(ShapeKind::Heart)) == "Heart");
    CHECK(ShapePoints(ShapeKind::CloudCallout, Rect{0, 0, 10, 10}).size() > 30);

    auto image = Image::Create(Size{24, 24});
    DrawShape(*image, Rect{2, 2, 16, 16}, ShapeKind::Diamond, palette::Red(), true);
    CHECK(image->GetPixel(Point{10, 10}).argb == palette::Red().argb);
    CHECK(image->GetPixel(Point{0, 0}).argb == palette::White().argb);

    auto filled = Image::Create(Size{24, 24});
    DrawShape(*filled, Rect{2, 2, 16, 16}, ShapeKind::Ellipse, palette::Blue(), true);
    CHECK(filled->GetPixel(Point{10, 10}).argb == palette::Blue().argb);

    const auto rtri = ShapePoints(ShapeKind::RightTriangle, Rect{0, 0, 10, 10});
    CHECK(rtri.size() == 3);
    CHECK(rtri[0].x == 0 && rtri[0].y == 0);
}

static void TestFidelityTools() {
    auto img = Image::Create(Size{32, 32});
    COperationStock stock;
    CAttributeStore attrs;
    ToolContext ctx(*img, stock, attrs, palette::Red(), palette::White());

    // Curve (3-step Bezier)
    auto curve = CreatePaintTool(ctx, PaintToolKind::Curve);
    curve->OnStylusDown(Point{2, 16});
    curve->OnStylusMove(Point{28, 16});
    curve->OnStylusUp(Point{28, 16});
    CHECK(curve->IsDrawing());
    curve->OnStylusDown(Point{10, 4});
    curve->OnStylusUp(Point{10, 4});
    CHECK(curve->IsDrawing());
    curve->OnStylusDown(Point{20, 28});
    curve->OnStylusUp(Point{20, 28});
    CHECK(!curve->IsDrawing());
    CHECK(stock.CanUndo());
    CHECK(stock.Undo(*img));

    // Polygon (multi-vertex + close on first vertex)
    auto poly = CreatePaintTool(ctx, PaintToolKind::Polygon);
    poly->OnStylusDown(Point{4, 4});
    poly->OnStylusUp(Point{20, 4});
    poly->OnStylusDown(Point{20, 20});
    poly->OnStylusUp(Point{20, 20});
    poly->OnStylusDown(Point{4, 4});
    CHECK(!poly->IsDrawing());
    CHECK(img->GetPixel(Point{4, 4}).argb == palette::Red().argb);

    // Opacity blending on an untouched white pixel
    auto brush = CreatePaintTool(ctx, PaintToolKind::Brush);
    brush->SetOpacity(0.5);
    brush->OnStylusDown(Point{10, 22});
    brush->OnStylusUp(Point{10, 22});
    const Color blended = img->GetPixel(Point{10, 22});
    CHECK(Red(blended) > 120 && Green(blended) > 100);
}

static void TestShapeBrushStyles() {
    const Rect r{4, 4, 24, 24};
    auto solid = Image::Create(Size{32, 32});
    auto wash = Image::Create(Size{32, 32});
    DrawShape(*solid, r, ShapeKind::Rectangle, palette::Red(), false, 3, palette::White(),
              ShapeBrushStyle::Color);
    DrawShape(*wash, r, ShapeKind::Rectangle, palette::Red(), false, 3, palette::White(),
              ShapeBrushStyle::Watercolor);
    CHECK(solid->GetPixel(Point{10, 4}).argb != wash->GetPixel(Point{10, 4}).argb);

    auto none = Image::Create(Size{32, 32});
    DrawShape(*none, r, ShapeKind::Rectangle, palette::Red(), false, 3, palette::White(),
              ShapeBrushStyle::None);
    CHECK(none->GetPixel(Point{10, 4}).argb == palette::White().argb);

    // Coordinate noise is deterministic: two draws must give identical pixels.
    auto a = Image::Create(Size{32, 32});
    auto b = Image::Create(Size{32, 32});
    for (auto* img : {a.get(), b.get()})
        DrawShape(*img, r, ShapeKind::Ellipse, palette::Blue(), true, 3, palette::Green(),
                  ShapeBrushStyle::Crayon, ShapeBrushStyle::Marker);
    bool identical = true;
    for (int y = 0; y < 32 && identical; ++y)
        for (int x = 0; x < 32; ++x)
            if (a->GetPixel(Point{x, y}).argb != b->GetPixel(Point{x, y}).argb) {
                identical = false;
                break;
            }
    CHECK(identical);

    auto fillSolid = Image::Create(Size{32, 32});
    auto fillMarker = Image::Create(Size{32, 32});
    DrawShape(*fillSolid, r, ShapeKind::Rectangle, palette::Red(), true, 0, palette::Green(),
              ShapeBrushStyle::None, ShapeBrushStyle::Color);
    DrawShape(*fillMarker, r, ShapeKind::Rectangle, palette::Red(), true, 0, palette::Green(),
              ShapeBrushStyle::None, ShapeBrushStyle::Marker);
    CHECK(fillSolid->GetPixel(Point{16, 16}).argb != fillMarker->GetPixel(Point{16, 16}).argb);
}

static void TestDirtyTracking() {
    auto img = Image::Create(Size{6, 4});
    COperationStock stock;
    for (int x = 0; x < 3; ++x)
        stock.Commit(MakeSetPixelOperation(*img, Point{x, 0}, palette::Red()));
    stock.MarkSaved();
    CHECK(!stock.IsDirty());

    CHECK(stock.Undo(*img));              // back to 2 ops
    CHECK(stock.IsDirty());
    CHECK(stock.Redo(*img));              // exactly the saved state again
    CHECK(!stock.IsDirty());

    CHECK(stock.Undo(*img));
    CHECK(stock.Undo(*img));              // back to 1 op
    CHECK(stock.IsDirty());
    stock.Commit(MakeSetPixelOperation(*img, Point{3, 0}, palette::Blue()));
    CHECK(stock.IsDirty());               // stack depth matches saved depth
    CHECK(stock.Undo(*img));              // saved op was discarded by Commit
    CHECK(stock.IsDirty());
    CHECK(stock.Undo(*img));
    CHECK(stock.IsDirty());               // empty stack is not the saved state

    stock.Clear();
    CHECK(!stock.IsDirty());              // a fresh document is clean
}

static void TestInvertSelection() {
    auto img = Image::Create(Size{20, 20});
    COperationStock stock;
    CAttributeStore attrs;
    ToolContext ctx(*img, stock, attrs, palette::Red(), palette::White());
    auto tool = CreatePaintTool(ctx, PaintToolKind::Selection);
    tool->OnStylusDown(Point{5, 5});
    tool->OnStylusMove(Point{15, 15});
    tool->OnStylusUp(Point{15, 15});
    CHECK(tool->SelectionRects().size() == 1);

    tool->InvertSelection();
    CHECK(tool->SelectionInverted());
    const auto regions = tool->SelectionRects();
    CHECK(regions.size() == 4);
    int covered = 0;
    for (int y = 0; y < 20; ++y) {
        for (int x = 0; x < 20; ++x) {
            for (const Rect& r : regions) {
                if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
                    ++covered;
                    break;
                }
            }
        }
    }
    CHECK(covered == 400 - 100);  // everything except the 10x10 hole

    tool->InvertSelection();
    CHECK(!tool->SelectionInverted());
    CHECK(tool->SelectionRects().size() == 1);
}

static void TestCropLossless() {
    auto img = Image::Create(Size{32, 24});
    for (int y = 0; y < 24; ++y)
        for (int x = 0; x < 32; ++x)
            img->SetPixel(Point{x, y}, MakeColor((x * 7) & 255, (y * 11) & 255,
                                                 ((x + y) * 13) & 255, 255));
    const Rect crop{7, 5, 13, 9};
    std::vector<Color> expected;
    for (int y = crop.y; y < crop.y + crop.h; ++y)
        for (int x = crop.x; x < crop.x + crop.w; ++x)
            expected.push_back(img->GetPixel(Point{x, y}));
    CHECK(img->Crop(crop));
    CHECK(img->width() == crop.w && img->height() == crop.h);
    bool exact = true;
    for (int y = 0; y < crop.h && exact; ++y)
        for (int x = 0; x < crop.w; ++x)
            if (img->GetPixel(Point{x, y}).argb !=
                expected[static_cast<std::size_t>(y) * crop.w + x].argb) {
                exact = false;
                break;
            }
    CHECK(exact);  // crop must be a lossless pixel copy, not a re-encode
}

static void TestResizeBilinear() {
    // Up-scaling a 2x2 block by 4 uses a proper 4-tap bilinear. For pixel
    // (3,3): sx=sy=(3.5)*2/8-0.5 = 0.375, so fx=fy=0.375.
    // R = 0*0.625+255*0.375 = 95.625 (top), 0 (bottom) -> 59.77 -> 60
    // G = 0 (top), 255*0.625 = 159.375 (bottom) -> 59.77 -> 60
    // B = 0 (top), 255*0.375 = 95.625 (bottom) -> 35.86 -> 36
    auto img = Image::Create(Size{2, 2});
    img->SetPixel(Point{0, 0}, MakeColor(0, 0, 0, 255));
    img->SetPixel(Point{1, 0}, MakeColor(255, 0, 0, 255));
    img->SetPixel(Point{0, 1}, MakeColor(0, 255, 0, 255));
    img->SetPixel(Point{1, 1}, MakeColor(0, 0, 255, 255));
    CHECK(img->Resize(Size{8, 8}, ResizeMode::Bilinear, ResizeDirection::Both));
    const Color mid = img->GetPixel(Point{3, 3});
    CHECK(std::abs(static_cast<int>(Red(mid)) - 60) <= 2);
    CHECK(std::abs(static_cast<int>(Green(mid)) - 60) <= 2);
    CHECK(std::abs(static_cast<int>(Blue(mid)) - 36) <= 2);
}

static void TestJpegLossless() {
    // Basic API smoke: non-JPEG is rejected, inspect is safe on missing/invalid files.
    CHECK(!IsJpegFile(L"does_not_exist.jpg"));
    const auto info = InspectJpeg(L"does_not_exist.jpg");
    CHECK(!info.supported);
    CHECK(info.width == 0);
    // A real JPEG DCT-lossless round-trip is exercised by the WIC smoke test;
    // selftest stays WIC-free (core+tools only).
}

static void TestPointInPolygon() {
    const std::vector<Point> diamond = {
        Point{10, 0}, Point{20, 10}, Point{10, 20}, Point{0, 10}};
    CHECK(PointInPolygon(Point{10, 10}, diamond));
    CHECK(PointInPolygon(Point{5, 10}, diamond));
    CHECK(!PointInPolygon(Point{0, 0}, diamond));
    CHECK(!PointInPolygon(Point{20, 20}, diamond));
    CHECK(!PointInPolygon(Point{10, 10}, std::vector<Point>{}));
}

static void TestColorEffects() {
    auto img = Image::Create(Size{4, 4});
    img->SetPixel(Point{0, 0}, MakeColor(200, 100, 50, 200));
    img->ToGrayscale();
    const Color gray = img->GetPixel(Point{0, 0});
    CHECK(Red(gray) == Green(gray) && Green(gray) == Blue(gray));
    CHECK(Alpha(gray) == 200);

    auto sep = Image::Create(Size{2, 2});
    sep->SetPixel(Point{0, 0}, MakeColor(100, 150, 200, 255));
    sep->ToSepia();
    const Color s = sep->GetPixel(Point{0, 0});
    CHECK(Red(s) >= Green(s) && Green(s) >= Blue(s));

    auto bc = Image::Create(Size{2, 2});
    bc->SetPixel(Point{0, 0}, MakeColor(100, 100, 100, 255));
    bc->AdjustBrightnessContrast(20, 0);
    CHECK(Red(bc->GetPixel(Point{0, 0})) > 100);
    bc->AdjustBrightnessContrast(-40, 0);
    CHECK(Red(bc->GetPixel(Point{0, 0})) < 120);
}

static void TestImageFilters() {
    auto img = Image::Create(Size{4, 4}, palette::Black());
    img->SetPixel(Point{1, 1}, MakeColor(255, 0, 0, 255));
    img->BoxBlur(1);
    CHECK(Red(img->GetPixel(Point{1, 1})) < 255 && Red(img->GetPixel(Point{2, 2})) > 0);

    auto sharp = Image::Create(Size{3, 3});
    sharp->SetPixel(Point{1, 1}, MakeColor(200, 200, 200, 255));
    sharp->Sharpen();
    CHECK(Red(sharp->GetPixel(Point{1, 1})) == 200 || Red(sharp->GetPixel(Point{1, 1})) < 200);

    auto pix = Image::Create(Size{4, 4});
    pix->SetPixel(Point{0, 0}, MakeColor(0, 0, 0, 255));
    pix->Pixelate(4);
    CHECK(pix->GetPixel(Point{0, 0}).argb == pix->GetPixel(Point{3, 3}).argb);
}

static void TestMoreImageEffects() {
    auto ac = Image::Create(Size{2, 1}, MakeColor(50, 50, 50, 255));
    ac->SetPixel(Point{1, 0}, MakeColor(150, 150, 150, 255));
    ac->AutoContrast();
    CHECK(Red(ac->GetPixel(Point{0, 0})) == 0 && Red(ac->GetPixel(Point{1, 0})) == 255);

    auto post = Image::Create(Size{2, 1}, MakeColor(100, 100, 100, 255));
    post->Posterize(2);
    CHECK(Red(post->GetPixel(Point{0, 0})) == 0);

    auto edge = Image::Create(Size{3, 3}, palette::Black());
    edge->SetPixel(Point{1, 1}, palette::White());
    edge->EdgeDetect();
    CHECK(Red(edge->GetPixel(Point{1, 1})) == 255);

    auto emb = Image::Create(Size{3, 3}, MakeColor(90, 90, 90, 255));
    emb->Emboss();
    CHECK(Red(emb->GetPixel(Point{1, 1})) == 128);

    auto thr = Image::Create(Size{2, 1}, MakeColor(200, 200, 200, 255));
    thr->SetPixel(Point{1, 0}, MakeColor(50, 50, 50, 255));
    thr->Threshold(128);
    CHECK(Red(thr->GetPixel(Point{0, 0})) == 255 && Red(thr->GetPixel(Point{1, 0})) == 0);
    CHECK(Alpha(thr->GetPixel(Point{1, 0})) == 255);
}

// --- Lossless engine: composed recipe must equal naive step-by-step edits ---
struct Grid { int w, h; std::vector<std::uint32_t> p; };
static Grid GridRotCw(const Grid& g) {
    Grid o{g.h, g.w, std::vector<std::uint32_t>(g.p.size())};
    for (int y = 0; y < g.h; ++y)
        for (int x = 0; x < g.w; ++x) o.p[static_cast<size_t>(x) * o.w + (g.h - 1 - y)] = g.p[static_cast<size_t>(y) * g.w + x];
    return o;
}
static Grid GridFlipH(const Grid& g) {
    Grid o = g;
    for (int y = 0; y < g.h; ++y)
        for (int x = 0; x < g.w; ++x) o.p[static_cast<size_t>(y) * g.w + (g.w - 1 - x)] = g.p[static_cast<size_t>(y) * g.w + x];
    return o;
}
static Grid GridFlipV(const Grid& g) {
    Grid o = g;
    for (int y = 0; y < g.h; ++y)
        for (int x = 0; x < g.w; ++x) o.p[static_cast<size_t>(g.h - 1 - y) * g.w + x] = g.p[static_cast<size_t>(y) * g.w + x];
    return o;
}
static Grid GridCrop(const Grid& g, Rect r) {
    Grid o{r.w, r.h, std::vector<std::uint32_t>(static_cast<size_t>(r.w) * r.h)};
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x) o.p[static_cast<size_t>(y) * r.w + x] = g.p[static_cast<size_t>(r.y + y) * g.w + (r.x + x)];
    return o;
}

static void TestEditRecipe() {
    auto src = Image::Create(Size{13, 9});
    for (int i = 0; i < 13 * 9; ++i) src->Bitmap()[i] = 0xFF000000u | static_cast<std::uint32_t>(i + 1);
    Grid ref{13, 9, std::vector<std::uint32_t>(src->Bitmap(), src->Bitmap() + 13 * 9)};
    EditRecipe rec = EditRecipe::ForSource(src->size());
    CHECK(rec.IsIdentity());

    std::uint32_t seed = 12345;
    auto rnd = [&seed](int n) { seed = seed * 1664525u + 1013904223u; return static_cast<int>((seed >> 16) % static_cast<unsigned>(n)); };
    bool allEqual = true;
    for (int step = 0; step < 200; ++step) {
        const int op = rnd(5);
        if (op == 0) { rec.AddRotate(1); ref = GridRotCw(ref); }
        else if (op == 1) { rec.AddRotate(-1); ref = GridRotCw(GridRotCw(GridRotCw(ref))); }
        else if (op == 2) { rec.AddFlipH(); ref = GridFlipH(ref); }
        else if (op == 3) { rec.AddFlipV(); ref = GridFlipV(ref); }
        else if (ref.w > 1 && ref.h > 1) {
            Rect r{rnd(ref.w / 2), rnd(ref.h / 2), 1 + rnd(ref.w / 2), 1 + rnd(ref.h / 2)};
            if (r.x + r.w > ref.w) r.w = ref.w - r.x;
            if (r.y + r.h > ref.h) r.h = ref.h - r.y;
            if (!rec.AddCrop(r)) { allEqual = false; break; }
            ref = GridCrop(ref, r);
        }
        auto out = rec.Apply(*src);
        if (!out || out->width() != ref.w || out->height() != ref.h ||
            std::memcmp(out->Bitmap(), ref.p.data(), ref.p.size() * 4) != 0) { allEqual = false; break; }
        if (ref.w < 3 || ref.h < 3) {  // restart so crops stay meaningful
            rec = EditRecipe::ForSource(src->size());
            ref = Grid{13, 9, std::vector<std::uint32_t>(src->Bitmap(), src->Bitmap() + 13 * 9)};
        }
    }
    CHECK(allEqual);

    // Four clockwise quarter-turns return to identity.
    EditRecipe r4 = EditRecipe::ForSource(Size{7, 4});
    for (int i = 0; i < 4; ++i) r4.AddRotate(1);
    CHECK(r4.IsIdentity());
    EditRecipe rf = EditRecipe::ForSource(Size{7, 4});
    rf.AddFlipH(); rf.AddFlipH();
    CHECK(rf.IsIdentity());
    CHECK(!rf.AddCrop(Rect{100, 100, 5, 5}));
}

static void TestFeatureRegistry() {
    FeatureRegistry reg;
    Feature a; a.id = 1; a.name = L"A"; a.category = L"Effects"; a.minMode = EditorMode::Easy;
    a.apply = [](Image& i) { i.InvertColors(); };
    Feature b; b.id = 2; b.name = L"B"; b.category = L"Effects"; b.minMode = EditorMode::Advanced;
    b.apply = [](Image& i) { i.ToGrayscale(); };
    reg.Register(a); reg.Register(b);
    CHECK(reg.Visible(L"Effects", EditorMode::Easy).size() == 1);
    CHECK(reg.Visible(L"Effects", EditorMode::Advanced).size() == 2);
    CHECK(reg.IsAvailable(2, EditorMode::Advanced) && !reg.IsAvailable(2, EditorMode::Easy));
    CHECK(reg.Find(99) == nullptr);
    auto img = Image::Create(Size{1, 1}, MakeColor(10, 20, 30, 255));
    reg.Find(1)->apply(*img);
    CHECK(Red(img->GetPixel(Point{0, 0})) == 245);
    // Item 6: Easy is the renamed Standard, still value 0, same visibility.
    CHECK(static_cast<int>(EditorMode::Easy) == 0);
    CHECK(EncodeModeChar(EditorMode::Easy) == 'S' && EncodeModeChar(EditorMode::Advanced) == 'A');
    CHECK(DecodeModeChar('S') == EditorMode::Easy && DecodeModeChar('A') == EditorMode::Advanced &&
          DecodeModeChar('X') == EditorMode::Easy);
    CHECK(DecodeModeName("Standard") == EditorMode::Easy && DecodeModeName("Easy") == EditorMode::Easy &&
          DecodeModeName("Advanced") == EditorMode::Advanced);
}

static double TestLuminance(COLORREF c) {
    return 0.2126 * GetRValue(c) + 0.7152 * GetGValue(c) + 0.0722 * GetBValue(c);
}

static void TestTheme() {
    const ui_theme::ThemeTokens& light = ui_theme::kLightTokens;
    const ui_theme::ThemeTokens& dark = ui_theme::kDarkTokens;
    // Every dark token differs from its light twin (all 26 fields).
    CHECK(light.kSurface != dark.kSurface && light.kSurfaceTop != dark.kSurfaceTop &&
          light.kDivider != dark.kDivider && light.kCardBorder != dark.kCardBorder &&
          light.kGroupText != dark.kGroupText && light.kTextPrimary != dark.kTextPrimary &&
          light.kBtnHover != dark.kBtnHover && light.kBtnActive != dark.kBtnActive &&
          light.kBtnChecked != dark.kBtnChecked && light.kBtnCheckedBorder != dark.kBtnCheckedBorder &&
          light.kDisabledText != dark.kDisabledText && light.kTitleBg != dark.kTitleBg &&
          light.kTitleText != dark.kTitleText && light.kSwatchOutline != dark.kSwatchOutline &&
          light.kSliderTrack != dark.kSliderTrack && light.kSliderFill != dark.kSliderFill &&
          light.kWorkspaceBg != dark.kWorkspaceBg && light.kStatusBg != dark.kStatusBg &&
          light.kStatusTop != dark.kStatusTop && light.kStatusText != dark.kStatusText &&
          light.kStatusHover != dark.kStatusHover && light.kRulerFace != dark.kRulerFace &&
          light.kRulerTick != dark.kRulerTick && light.kRulerText != dark.kRulerText &&
          light.kShadowDark != dark.kShadowDark && light.kShadowLight != dark.kShadowLight);
    // Light set matches the legacy k* constants.
    CHECK(light.kSurface == ui_theme::kSurface && light.kTextPrimary == ui_theme::kTextPrimary &&
          light.kWorkspaceBg == ui_theme::kWorkspaceBg &&
          light.kBtnCheckedBorder == ui_theme::kBtnCheckedBorder);
    // Dark surface is darker than the light surface.
    CHECK(TestLuminance(dark.kSurface) < TestLuminance(light.kSurface));
    // Dark text is readable on the dark surface.
    CHECK(TestLuminance(dark.kTextPrimary) > TestLuminance(dark.kSurface));
    // Light text is darker than the light surface (sanity).
    CHECK(TestLuminance(light.kTextPrimary) < TestLuminance(light.kSurface));
    // Dark accent border/fill use the Fluent dark accent #4CC2FF.
    CHECK(dark.kBtnCheckedBorder == RGB(76, 194, 255) && dark.kSliderFill == RGB(76, 194, 255));
    // Theme char round-trip; unknown/missing char loads as Light (old 2-byte files).
    CHECK(ui_theme::EncodeThemeChar(ui_theme::Theme::Dark) == 'D' &&
          ui_theme::EncodeThemeChar(ui_theme::Theme::Light) == 'L' &&
          ui_theme::DecodeThemeChar('D') == ui_theme::Theme::Dark &&
          ui_theme::DecodeThemeChar('L') == ui_theme::Theme::Light &&
          ui_theme::DecodeThemeChar('X') == ui_theme::Theme::Light &&
          ui_theme::DecodeThemeChar(0) == ui_theme::Theme::Light);
    // SetTheme/CurrentTheme/ActiveTokens switch the active set and back.
    ui_theme::SetTheme(ui_theme::Theme::Dark);
    CHECK(ui_theme::CurrentTheme() == ui_theme::Theme::Dark &&
          ui_theme::ActiveTokens().kSurface == dark.kSurface);
    ui_theme::SetTheme(ui_theme::Theme::Light);
    CHECK(ui_theme::CurrentTheme() == ui_theme::Theme::Light &&
          ui_theme::ActiveTokens().kSurface == light.kSurface);
}

static void TestExifOrientation() {
    // raw 3x2 image with unique pixels
    auto raw = Image::Create(Size{3, 2});
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 3; ++x) raw->SetPixel(Point{x, y}, MakeColor(static_cast<std::uint8_t>(10 * x + y + 1), 0, 0, 255));
    const int W = 3, H = 2;
    for (int o = 1; o <= 8; ++o) {
        auto up = RecipeForExifOrientation(raw->size(), o).Apply(*raw);
        CHECK(up != nullptr);
        const bool swap = o >= 5;
        CHECK(up->width() == (swap ? H : W) && up->height() == (swap ? W : H));
        bool ok = true;
        for (int y = 0; y < H && ok; ++y)
            for (int x = 0; x < W; ++x) {
                int ux = x, uy = y;                         // where raw (x,y) lands in the upright image
                switch (o) {
                    case 2: ux = W - 1 - x; break;
                    case 3: ux = W - 1 - x; uy = H - 1 - y; break;
                    case 4: uy = H - 1 - y; break;
                    case 5: ux = y; uy = x; break;
                    case 6: ux = H - 1 - y; uy = x; break;
                    case 7: ux = H - 1 - y; uy = W - 1 - x; break;
                    case 8: ux = y; uy = W - 1 - x; break;
                    default: break;
                }
                if (up->GetPixel(Point{ux, uy}).argb != raw->GetPixel(Point{x, y}).argb) { ok = false; break; }
            }
        CHECK(ok);
        // inverse really undoes it
        auto back = RecipeForExifOrientation(up->size(), InverseExifOrientation(o)).Apply(*up);
        CHECK(back && back->width() == W && back->height() == H &&
              std::memcmp(back->Bitmap(), raw->Bitmap(), sizeof(std::uint32_t) * W * H) == 0);
    }
    // EXIF parse + patch on a minimal synthetic JPEG header (little- and big-endian)
    for (int be = 0; be < 2; ++be) {
        std::vector<std::uint8_t> b = {0xFF, 0xD8, 0xFF, 0xE1, 0x00, 0x22, 'E', 'x', 'i', 'f', 0, 0};
        if (be) { b.insert(b.end(), {'M', 'M', 0, 0x2A, 0, 0, 0, 8, 0, 1, 0x01, 0x12, 0, 3, 0, 0, 0, 1, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0}); }
        else    { b.insert(b.end(), {'I', 'I', 0x2A, 0, 8, 0, 0, 0, 1, 0, 0x12, 0x01, 3, 0, 1, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0}); }
        b.insert(b.end(), {0xFF, 0xDA, 0, 2, 0xFF, 0xD9});
        const std::wstring path = L"exif_test.jpg";
        {
            FILE* f = nullptr; _wfopen_s(&f, path.c_str(), L"wb");
            if (f) { std::fwrite(b.data(), 1, b.size(), f); std::fclose(f); }
        }
        CHECK(JpegExifOrientation(path) == 6);
        CHECK(SetJpegExifOrientation(path, 1) && JpegExifOrientation(path) == 1);
        std::filesystem::remove(path);
    }
    CHECK(JpegExifOrientation(L"does_not_exist.jpg") == 1);
}

static void TestRemoveBackgroundEdgeAware() {
    // Modal border key: a subject pixel in the top-left corner must not hijack the key.
    {
        auto bg = Image::Create(Size{40, 40}, MakeColor(250, 250, 250));
        for (int y = 10; y < 30; ++y) for (int x = 10; x < 30; ++x) bg->SetPixel(Point{x, y}, MakeColor(200, 20, 20));
        bg->SetPixel(Point{0, 0}, MakeColor(200, 20, 20));  // subject touches the corner
        const int cleared = bg->RemoveBackground(30);
        CHECK(cleared == 40 * 40 - 400 - 1);  // white cleared; red square + corner speck kept
        CHECK((bg->GetPixel(Point{0, 0}).argb >> 24) == 255);  // 1 px speck reads as subject, stays
        CHECK((bg->GetPixel(Point{15, 15}).argb >> 24) == 255);
        CHECK((bg->GetPixel(Point{10, 10}).argb >> 24) == 255);
    }
    // Soft edge: white background, red subject, 4 px linear ramp x=8..11 between them.
    // Ramp pixels: x=8 (240,204,204) dist 102, x=9 (230,158,158) dist 204,
    // x=10 (220,112,112) dist 306, x=11 (210,66,66) dist 408 from the (250,250,250) key.
    // Tolerance 30 floods only the pure white (x<=7); the trim then clears x=8 (closer to
    // the key than to the subject 2 px inward) and stops at x=9 (tie with the inward sample),
    // so the cut settles at the colour midpoint of the ramp instead of at the tolerance crossing.
    {
        auto img = Image::Create(Size{20, 10}, MakeColor(250, 250, 250));
        for (int y = 0; y < 10; ++y) {
            img->SetPixel(Point{8, y}, MakeColor(240, 204, 204));
            img->SetPixel(Point{9, y}, MakeColor(230, 158, 158));
            img->SetPixel(Point{10, y}, MakeColor(220, 112, 112));
            img->SetPixel(Point{11, y}, MakeColor(210, 66, 66));
            for (int x = 12; x < 20; ++x) img->SetPixel(Point{x, y}, MakeColor(200, 20, 20));
        }
        const int cleared = img->RemoveBackground(30);
        CHECK(cleared == 9 * 10);  // columns 0..8
        CHECK((img->GetPixel(Point{8, 5}).argb >> 24) == 0);
        CHECK((img->GetPixel(Point{9, 5}).argb >> 24) == 255);
        CHECK((img->GetPixel(Point{12, 5}).argb >> 24) == 255);
    }
    // A sharp edge is untouched by the trim: the boundary pixel is far closer to the
    // subject than to the key, so the cleared count is exactly the flood count.
    {
        auto img = Image::Create(Size{20, 10}, MakeColor(250, 250, 250));
        for (int y = 0; y < 10; ++y)
            for (int x = 10; x < 20; ++x) img->SetPixel(Point{x, y}, MakeColor(200, 20, 20));
        const int cleared = img->RemoveBackground(30);
        CHECK(cleared == 10 * 10);
        CHECK((img->GetPixel(Point{10, 5}).argb >> 24) == 255);
    }
    // Degenerate inputs do not crash and clear nothing.
    {
        auto one = Image::Create(Size{1, 1}, MakeColor(250, 250, 250));
        CHECK(one->RemoveBackground(30) == 1);
        auto empty = Image::Create(Size{0, 0}, MakeColor(0, 0, 0, 0));
        CHECK(empty->RemoveBackground(30) == 0);
    }
}

static void TestStampsAndTextures() {
    for (int i = 0; i < kTextureCount; ++i) {
        auto t = MakeTexture(i);
        CHECK(t && t->width() == 64 && t->height() == 64);
    }
    CHECK(MakeTexture(kTextureCount) == nullptr);
    // New textures (8..13): every tile is seamless and distinct from every old tile.
    // Seamless means the pattern continues across the edge: the biggest jump between
    // the two edge columns/rows must be no bigger than the biggest jump between two
    // adjacent pixels inside the tile (a plain "edge pixels look alike" check would
    // wrongly fail Bricks and Checker, which flip exactly where the pattern continues).
    {
        double mean[kTextureCount][3] = {}; // mean RGB per tile
        bool seamless = true;
        for (int i = 0; i < kTextureCount; ++i) {
            auto t = MakeTexture(i);
            double sr = 0, sg = 0, sb = 0;
            for (int y = 0; y < 64; ++y)
                for (int x = 0; x < 64; ++x) {
                    const Color c = t->GetPixel(Point{x, y});
                    sr += Red(c); sg += Green(c); sb += Blue(c);
                }
            mean[i][0] = sr / 4096; mean[i][1] = sg / 4096; mean[i][2] = sb / 4096;
            auto jump = [&t](Point a, Point b) {
                const Color ca = t->GetPixel(a), cb = t->GetPixel(b);
                const int d[3] = {Red(ca) - Red(cb), Green(ca) - Green(cb), Blue(ca) - Blue(cb)};
                int s = 0;
                for (int k = 0; k < 3; ++k) s += d[k] < 0 ? -d[k] : d[k];
                return s;
            };
            int maxSeam = 0, maxInner = 0;
            for (int e = 0; e < 64; ++e) {
                if (jump(Point{63, e}, Point{0, e}) > maxSeam) maxSeam = jump(Point{63, e}, Point{0, e});
                if (jump(Point{e, 63}, Point{e, 0}) > maxSeam) maxSeam = jump(Point{e, 63}, Point{e, 0});
                for (int x = 0; x < 63; ++x)
                    if (jump(Point{x, e}, Point{x + 1, e}) > maxInner) maxInner = jump(Point{x, e}, Point{x + 1, e});
                for (int y = 0; y < 63; ++y)
                    if (jump(Point{e, y}, Point{e, y + 1}) > maxInner) maxInner = jump(Point{e, y}, Point{e, y + 1});
            }
            if (maxSeam > maxInner + 30) seamless = false;   // +30: 128 seam samples vs ~8000 inner ones
        }
        CHECK(seamless);
        double minDistSq = 1e18;   // closest mean-colour distance, new texture vs old texture
        for (int i = 8; i < kTextureCount; ++i)
            for (int j = 0; j < 8; ++j) {
                const double dr = mean[i][0] - mean[j][0], dg = mean[i][1] - mean[j][1], db = mean[i][2] - mean[j][2];
                const double d2 = dr * dr + dg * dg + db * db;
                if (d2 < minDistSq) minDistSq = d2;
            }
        CHECK(minDistSq > 144);   // > 12 mean-colour distance
        bool namesOk = true;
        for (int i = 0; i < kTextureCount; ++i)
            namesOk = namesOk && TextureName(i) && TextureName(i)[0] != L'\0';
        CHECK(namesOk && TextureName(kTextureCount)[0] == L'\0');
    }
    // Texture brush paints tile pixels anchored to the canvas.
    auto img = Image::Create(Size{200, 200}, MakeColor(255, 255, 255));
    COperationStock stock;
    CAttributeStore attrs;
    ToolContext ctx(*img, stock, attrs);
    ctx.stamp = MakeTexture(0);
    auto brush = CreatePaintTool(ctx, PaintToolKind::TextureBrush, false);
    CHECK(brush != nullptr);
    brush->OnStylusDown(Point{50, 50});
    brush->OnStylusMove(Point{120, 50});
    brush->OnStylusUp(Point{120, 50});
    CHECK(stock.CanUndo());
    const Color painted = img->GetPixel(Point{80, 50});
    const Color tile = ctx.stamp->GetPixel(Point{80 % 64, 50 % 64});
    CHECK(Red(painted) == Red(tile) && Green(painted) == Green(tile));
    CHECK(Red(img->GetPixel(Point{80, 150})) == 255);   // untouched far away
    stock.Undo(*img);
    CHECK(Red(img->GetPixel(Point{80, 50})) == 255);
    // History: labels survive and JumpTo walks undo/redo to any position.
    {
        auto himg = Image::Create(Size{20, 20}, MakeColor(255, 255, 255));
        COperationStock hstock;
        CAttributeStore hattrs;
        ToolContext hctx(*himg, hstock, hattrs, MakeColor(255, 0, 0));
        auto pen = CreatePaintTool(hctx, PaintToolKind::Pencil, false);
        for (int i = 0; i < 3; ++i) {
            pen->OnStylusDown(Point{2 + i * 5, 2});
            pen->OnStylusMove(Point{4 + i * 5, 2});
            pen->OnStylusUp(Point{4 + i * 5, 2});
        }
        CHECK(hstock.UndoCount() == 3 && hstock.RedoCount() == 0);
        CHECK(hstock.UndoAt(0).Label() == L"Pencil");
        CHECK(hstock.JumpTo(*himg, 1));
        CHECK(hstock.UndoCount() == 1 && hstock.RedoCount() == 2);
        CHECK(Red(himg->GetPixel(Point{3, 2})) == 255 && Green(himg->GetPixel(Point{3, 2})) == 0);   // first stroke kept
        CHECK(Green(himg->GetPixel(Point{13, 2})) == 255);                                           // third stroke undone
        CHECK(hstock.JumpTo(*himg, 0) && Green(himg->GetPixel(Point{3, 2})) == 255);
        CHECK(hstock.JumpTo(*himg, 3) && Green(himg->GetPixel(Point{13, 2})) == 0);
        CHECK(!hstock.JumpTo(*himg, 9));
    }
    // Editable shapes: stay live after the drag, move / resize by handles, Commit() records one undo step.
    {
        auto eimg = Image::Create(Size{60, 60}, MakeColor(255, 255, 255));
        COperationStock estock;
        CAttributeStore eattrs;
        ToolContext ectx(*eimg, estock, eattrs, MakeColor(255, 0, 0));
        auto shape = CreatePaintTool(ectx, PaintToolKind::Rectangle, false);
        shape->OnStylusDown(Point{10, 10});
        shape->OnStylusMove(Point{30, 25});
        shape->OnStylusUp(Point{30, 25});
        CHECK(estock.UndoCount() == 0);                                   // still live
        CHECK(shape->EditRect().x == 10 && shape->EditRect().w == 20 && shape->EditRect().h == 15);
        CHECK(Red(eimg->GetPixel(Point{10, 10})) == 255 && Green(eimg->GetPixel(Point{10, 10})) == 0);
        shape->OnStylusDown(Point{20, 17});                               // inside: move by (+10,+5)
        shape->OnStylusMove(Point{30, 22});
        shape->OnStylusUp(Point{30, 22});
        CHECK(shape->EditRect().x == 20 && shape->EditRect().y == 15);
        CHECK(Green(eimg->GetPixel(Point{10, 10})) == 255);                // old spot restored
        CHECK(Green(eimg->GetPixel(Point{20, 15})) == 0);                  // new corner drawn
        CHECK(shape->EditRect().x + shape->EditRect().w == 40);
        shape->OnStylusDown(Point{40, 30});                               // bottom-right handle: grow by (+5,+5)
        shape->OnStylusMove(Point{45, 35});
        shape->OnStylusUp(Point{45, 35});
        CHECK(shape->EditRect().w == 25 && shape->EditRect().h == 20);
        shape->OnKeyDown(13);                                             // Enter commits
        CHECK(estock.UndoCount() == 1 && shape->EditRect().w == 0);
        CHECK(estock.Undo(*eimg) && Green(eimg->GetPixel(Point{20, 15})) == 255);
        // a click outside settles the shape and starts the next one
        estock.Clear();
        shape->OnStylusDown(Point{2, 2});
        shape->OnStylusMove(Point{12, 12});
        shape->OnStylusUp(Point{12, 12});
        shape->OnStylusDown(Point{50, 50});
        CHECK(estock.UndoCount() == 1);
        shape->OnCancel();
    }
    // Fill tool with a texture repeats the tile across the filled region.
    {
        auto fimg = Image::Create(Size{150, 150}, MakeColor(255, 255, 255));
        COperationStock fstock;
        CAttributeStore fattrs;
        ToolContext fctx(*fimg, fstock, fattrs);
        fctx.fillTexture = MakeTexture(1);
        auto fill = CreatePaintTool(fctx, PaintToolKind::FloodFill, false);
        fill->OnStylusDown(Point{10, 10});
        fill->OnStylusUp(Point{10, 10});
        const Color a = fimg->GetPixel(Point{100, 70}), b = fctx.fillTexture->GetPixel(Point{100 % 64, 70 % 64});
        CHECK(a.argb == b.argb);
        const Color c = fimg->GetPixel(Point{149, 149}), d = fctx.fillTexture->GetPixel(Point{149 % 64, 149 % 64});
        CHECK(c.argb == d.argb);
        fstock.Undo(*fimg);
        CHECK(Red(fimg->GetPixel(Point{100, 70})) == 255 && Green(fimg->GetPixel(Point{100, 70})) == 255);
    }
    // Remove background clears the border-connected corner colour only.
    {
        auto bg = Image::Create(Size{40, 40}, MakeColor(250, 250, 250));
        for (int y = 10; y < 30; ++y) for (int x = 10; x < 30; ++x) bg->SetPixel(Point{x, y}, MakeColor(200, 20, 20));
        bg->SetPixel(Point{20, 20}, MakeColor(250, 250, 250));   // enclosed same-colour hole stays
        const int cleared = bg->RemoveBackground(30);
        CHECK(cleared == 40 * 40 - 400);
        CHECK((bg->GetPixel(Point{0, 0}).argb >> 24) == 0);
        CHECK((bg->GetPixel(Point{15, 15}).argb >> 24) == 255);
        CHECK((bg->GetPixel(Point{20, 20}).argb >> 24) == 255);
        auto sk = Image::Create(Size{20, 20}, MakeColor(90, 90, 90));
        sk->Sketch();
        CHECK(Red(sk->GetPixel(Point{10, 10})) == 255);   // flat area becomes white paper
        auto oil = Image::Create(Size{20, 20}, MakeColor(30, 60, 90));
        oil->OilPaint(2);
        CHECK(Red(oil->GetPixel(Point{10, 10})) == 30 && Blue(oil->GetPixel(Point{10, 10})) == 90);
    }
    TestRemoveBackgroundEdgeAware();
    // Picture stamp places spaced copies of a solid picture.
    auto pic = std::make_shared<Image>(Size{8, 8}, MakeColor(10, 20, 30, 255));
    ctx.stamp = pic;
    auto stamp = CreatePaintTool(ctx, PaintToolKind::PictureStamp, false);
    stamp->OnStylusDown(Point{40, 100});
    stamp->OnStylusMove(Point{160, 100});
    stamp->OnStylusUp(Point{160, 100});
    CHECK(Red(img->GetPixel(Point{40, 100})) == 10);
    CHECK(Red(img->GetPixel(Point{100, 100})) == 10 || Red(img->GetPixel(Point{95, 100})) == 10 || Red(img->GetPixel(Point{105, 100})) == 10);
}

static void TestLayerDoc() {
    using pr::LayerDoc;
    auto live = pr::Image::Create(pr::Size{4, 3}, pr::MakeColor(255, 0, 0, 255));   // base: red
    LayerDoc doc;
    CHECK(doc.Count() == 1 && !doc.Multi() && doc.Active() == 0);
    CHECK(!doc.Delete(live));                       // last layer cannot be deleted
    doc.Add(live);                                  // transparent layer 2 above, active
    CHECK(doc.Count() == 2 && doc.Active() == 1 && doc.Multi());
    CHECK(live->GetPixel(pr::Point{0, 0}).argb == 0u);
    live->SetPixel(pr::Point{1, 1}, pr::MakeColor(0, 0, 255, 255));   // blue dot on layer 2
    auto flat = doc.Composite(*live);
    CHECK(flat->GetPixel(pr::Point{1, 1}).argb == pr::MakeColor(0, 0, 255, 255).argb);
    CHECK(flat->GetPixel(pr::Point{0, 0}).argb == pr::MakeColor(255, 0, 0, 255).argb);
    const auto sigVisible = doc.Signature(*live);
    doc.SetVisible(1, false);                       // hide the dot layer
    CHECK(doc.Signature(*live) != sigVisible);
    flat = doc.Composite(*live);
    CHECK(flat->GetPixel(pr::Point{1, 1}).argb == pr::MakeColor(255, 0, 0, 255).argb);
    doc.SetVisible(1, true);
    doc.Select(0, live);                            // swap: live is now the red base
    CHECK(doc.Active() == 0 && live->GetPixel(pr::Point{1, 1}).argb == pr::MakeColor(255, 0, 0, 255).argb);
    CHECK(doc.MoveActive(1) && doc.Active() == 1);  // red base moved above the dot layer
    flat = doc.Composite(*live);
    CHECK(flat->GetPixel(pr::Point{1, 1}).argb == pr::MakeColor(255, 0, 0, 255).argb);   // red covers blue
    CHECK(doc.MoveActive(-1) && doc.Active() == 0);
    doc.Duplicate(live);                            // red copy above, active
    CHECK(doc.Count() == 3 && doc.Active() == 1);
    int n = 0; doc.ForEachInactive([&](pr::Image&) { ++n; });
    CHECK(n == 2);
    CHECK(doc.MergeDown(live) && doc.Count() == 2 && doc.Active() == 0);
    CHECK(doc.Delete(live) && doc.Count() == 1 && !doc.Multi());
    CHECK(live->GetPixel(pr::Point{1, 1}).argb == pr::MakeColor(0, 0, 255, 255).argb);   // surviving dot layer
}

static void TestJpegMetadataKeep() {
    auto write = [](const std::wstring& path, const std::vector<std::uint8_t>& b) {
        FILE* f = nullptr; _wfopen_s(&f, path.c_str(), L"wb");
        if (f) { std::fwrite(b.data(), 1, b.size(), f); std::fclose(f); }
    };
    // source: SOI + APP1(Exif, LE, orientation 6) + APP2(ICC) + junk APP4 + SOS/EOI
    std::vector<std::uint8_t> src = {0xFF, 0xD8, 0xFF, 0xE1, 0x00, 0x24, 'E', 'x', 'i', 'f', 0, 0,
        'I', 'I', 0x2A, 0, 8, 0, 0, 0, 1, 0, 0x12, 0x01, 3, 0, 1, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    src.insert(src.end(), {0xFF, 0xE2, 0x00, 0x10, 'I', 'C', 'C', '_', 'P', 'R', 'O', 'F', 'I', 'L', 'E', 0, 1, 1});
    src.insert(src.end(), {0xFF, 0xE4, 0x00, 0x04, 9, 9, 0xFF, 0xDA, 0, 2, 0xFF, 0xD9});
    // destination: SOI + JFIF APP0 + SOS/EOI (what a plain re-encode produces)
    std::vector<std::uint8_t> dst = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 'J', 'F', 0xFF, 0xDA, 0, 2, 0xFF, 0xD9};
    write(L"meta_src.jpg", src); write(L"meta_dst.jpg", dst);
    const auto meta = ReadJpegMetadata(L"meta_src.jpg");
    CHECK(!meta.empty() && meta[0] == 0xFF && meta[1] == 0xE1);          // Exif kept first
    CHECK(InjectJpegMetadata(L"meta_dst.jpg", meta));
    CHECK(JpegExifOrientation(L"meta_dst.jpg") == 1);                    // tag present and reset to upright
    std::vector<std::uint8_t> out;
    { FILE* f = nullptr; _wfopen_s(&f, L"meta_dst.jpg", L"rb"); if (f) { int ch; while ((ch = std::fgetc(f)) != EOF) out.push_back(static_cast<std::uint8_t>(ch)); std::fclose(f); } }
    auto has = [&](const char* needle, size_t n) {
        for (size_t i = 0; i + n <= out.size(); ++i) if (std::memcmp(&out[i], needle, n) == 0) return true;
        return false;
    };
    CHECK(has("Exif", 4) && has("ICC_PROFILE", 11));                    // EXIF + ICC survived
    CHECK(!has("		", 2));                                          // unrelated APP4 not copied
    CHECK(out[2] == 0xFF && out[3] == 0xE0);                             // JFIF stays first
    CHECK(InjectJpegMetadata(L"meta_dst.jpg", meta));                    // second call is a no-op
    CHECK(JpegExifOrientation(L"meta_src.jpg") == 6);                    // source untouched
    std::filesystem::remove(L"meta_src.jpg"); std::filesystem::remove(L"meta_dst.jpg");
}

static void TestSprayAndPixelPen() {
    COperationStock stock;
    CAttributeStore attrs;
    Color fg = palette::Red(), bg = palette::White();
    auto img = Image::Create(Size{40, 40}, palette::White());
    ToolContext ctx(*img, stock, attrs, fg, bg);
    auto spray = CreatePaintTool(ctx, PaintToolKind::SprayCan);
    spray->SetThickness(21);
    spray->OnStylusDown(Point{20, 20});
    spray->OnStylusUp(Point{20, 20});
    int painted = 0;
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 40; ++x)
            if (img->GetPixel(Point{x, y}).argb != palette::White().argb) ++painted;
    CHECK(painted > 20 && painted < 300);                 // speckle, not a solid disc
    CHECK(img->GetPixel(Point{0, 0}).argb == palette::White().argb);
    CHECK(stock.Undo(*img));
    CHECK(img->GetPixel(Point{20, 20}).argb == palette::White().argb);

    auto pen = CreatePaintTool(ctx, PaintToolKind::PixelPen);
    pen->SetThickness(3);
    pen->SetOpacity(0.4);
    pen->OnStylusDown(Point{10, 10});
    pen->OnStylusUp(Point{10, 10});
    CHECK(img->GetPixel(Point{10, 10}).argb == palette::Red().argb);   // hard, opaque
    CHECK(img->GetPixel(Point{11, 11}).argb == palette::Red().argb);   // square footprint
    CHECK(img->GetPixel(Point{12, 10}).argb == palette::White().argb);
    CHECK(std::string(ToolName(PaintToolKind::PixelPen)) == "Pixel pen");
}

static void TestMagicSelect() {
    // 10x6: left half red, right half blue; a green dot on the left.
    auto img = Image::Create(Size{10, 6}, MakeColor(200, 0, 0, 255));
    img->FillRect(Rect{5, 0, 5, 6}, MakeColor(0, 0, 200, 255));
    img->SetPixel(Point{1, 1}, MakeColor(0, 200, 0, 255));
    COperationStock stock;
    CAttributeStore attrs;
    Color fg = palette::Black(), bg = palette::White();
    ToolContext ctx(*img, stock, attrs, fg, bg);
    MagicSelectTool tool(ctx);
    tool.SetTolerance(30);

    tool.OnStylusDown(Point{8, 3});   // click the blue half
    CHECK(tool.HasMask());
    CHECK(tool.SelectedPixels() == 30);
    CHECK(tool.InSelection(Point{9, 5}) && !tool.InSelection(Point{4, 5}));
    CHECK(tool.SelectionRect().x == 5 && tool.SelectionRect().w == 5 && tool.SelectionRect().h == 6);

    tool.SetMode(MagicSelectTool::Mode::Add);
    tool.OnStylusDown(Point{1, 1});   // add the green dot
    CHECK(tool.SelectedPixels() == 31 && tool.InSelection(Point{1, 1}));
    CHECK(tool.SelectionRect().x == 1);

    tool.SetMode(MagicSelectTool::Mode::Subtract);
    tool.OnStylusDown(Point{8, 3});   // remove the blue half again
    CHECK(tool.SelectedPixels() == 1 && !tool.InSelection(Point{8, 3}));

    tool.SetMode(MagicSelectTool::Mode::Replace);
    tool.OnStylusDown(Point{3, 4});   // red region has the green dot as a hole
    CHECK(tool.SelectedPixels() == 29);
    CHECK(!tool.InSelection(Point{1, 1}));
    tool.InvertSelection();           // select everything else
    CHECK(tool.SelectedPixels() == 31);
    CHECK(tool.InSelection(Point{1, 1}) && tool.InSelection(Point{9, 0}));
    CHECK(!tool.Outline().empty());

    // Higher tolerance swallows the green dot (distance 400 vs limit 500).
    tool.SetTolerance(500);
    tool.OnStylusDown(Point{3, 4});
    CHECK(tool.InSelection(Point{1, 1}));
    tool.OnCancel();
    CHECK(!tool.HasMask());

    // A mask built elsewhere (an inverted free-form shape) is taken over as is.
    std::vector<std::uint8_t> mask(10 * 6, 1);
    mask[0] = 0;
    tool.SetMask(10, 6, mask);
    CHECK(tool.HasMask() && tool.SelectedPixels() == 59);
    CHECK(!tool.InSelection(Point{0, 0}) && tool.InSelection(Point{9, 5}));
    tool.SetMask(10, 6, std::vector<std::uint8_t>(5, 1));   // wrong size is ignored
    CHECK(tool.SelectedPixels() == 59);
}

static void TestMagicSelectRect() {
    // 20x10 white; a red bar: left square (1..3,1..3), bridge y=2 x=4..14,
    // right square (15..17,1..3). All one connected red region.
    auto img = Image::Create(Size{20, 10}, MakeColor(255, 255, 255, 255));
    img->FillRect(Rect{1, 1, 3, 3}, MakeColor(200, 0, 0, 255));
    img->FillRect(Rect{4, 2, 11, 1}, MakeColor(200, 0, 0, 255));
    img->FillRect(Rect{15, 1, 3, 3}, MakeColor(200, 0, 0, 255));
    COperationStock stock;
    CAttributeStore attrs;
    Color fg = palette::Black(), bg = palette::White();
    ToolContext ctx(*img, stock, attrs, fg, bg);
    MagicSelectTool tool(ctx);
    tool.SetTolerance(30);

    // Whole-image flood from the left square takes the whole red bar.
    tool.OnStylusDown(Point{2, 2});
    CHECK(tool.SelectedPixels() == 29);
    CHECK(tool.InSelection(Point{16, 2}));

    // Rectangle drag around the left square only: seeded at the rectangle
    // centre, constrained to the rectangle (+ margin). The mask is a subset
    // of the whole flood and excludes the right square.
    tool.SetMode(MagicSelectTool::Mode::Replace);
    tool.OnStylusDown(Point{0, 0});
    tool.OnStylusMove(Point{6, 5});
    tool.OnStylusUp(Point{6, 5});
    CHECK(tool.DragRect().x == 0 && tool.DragRect().y == 0 &&
          tool.DragRect().w == 6 && tool.DragRect().h == 5);
    CHECK(tool.SelectedPixels() == 15);   // left square (9) + bridge x=4..9 (6)
    CHECK(tool.InSelection(Point{2, 2}) && tool.InSelection(Point{9, 2}));
    CHECK(!tool.InSelection(Point{10, 2}) && !tool.InSelection(Point{16, 2}));

    // Dragging the other way (bottom-right to top-left) gives the same mask.
    tool.OnStylusDown(Point{6, 5});
    tool.OnStylusMove(Point{0, 0});
    tool.OnStylusUp(Point{0, 0});
    CHECK(tool.SelectedPixels() == 15 && !tool.InSelection(Point{16, 2}));

    // A plain click (down + up, no drag) keeps the quick flood from the
    // clicked pixel: the whole connected red bar again.
    tool.OnStylusDown(Point{16, 2});
    tool.OnStylusUp(Point{16, 2});
    CHECK(tool.SelectedPixels() == 29);
}

static void TestMagicSelectRefine() {
    // 12x12 white, red square (4..7, 4..7) = 16 px.
    auto img = Image::Create(Size{12, 12}, MakeColor(255, 255, 255, 255));
    img->FillRect(Rect{4, 4, 4, 4}, MakeColor(200, 0, 0, 255));
    COperationStock stock;
    CAttributeStore attrs;
    Color fg = palette::Black(), bg = palette::White();
    ToolContext ctx(*img, stock, attrs, fg, bg);
    MagicSelectTool tool(ctx);
    tool.SetTolerance(30);
    tool.OnStylusDown(Point{5, 5});
    CHECK(tool.SelectedPixels() == 16);

    // Add brush grows the mask: disc radius 2 at (5,8) is 13 px, 4 of them
    // already in the square, so it adds 9 new pixels.
    tool.RefineAdd(Point{5, 8}, 2);
    CHECK(tool.SelectedPixels() == 25 && tool.InSelection(Point{5, 8}));
    // Remove brush shrinks it: disc radius 1 at (5,5) removes 5 pixels.
    tool.RefineRemove(Point{5, 5}, 1);
    CHECK(tool.SelectedPixels() == 20 && !tool.InSelection(Point{5, 5}));

    // The brush radius follows the tool thickness.
    CHECK(tool.RefineRadius() == 1);
    tool.SetThickness(6);
    CHECK(tool.RefineRadius() == 3);
    tool.SetThickness(1);
    CHECK(tool.RefineRadius() == 1);

    // An armed refine mode paints along the drag (radius 1 stroke from
    // (0,0) to (0,3) adds 9 pixels, none of them in the old mask).
    tool.SetRefineMode(MagicSelectTool::RefineMode::Add);
    tool.OnStylusDown(Point{0, 0});
    tool.OnStylusMove(Point{0, 3});
    tool.OnStylusUp(Point{0, 3});
    CHECK(tool.SelectedPixels() == 29);
    CHECK(tool.InSelection(Point{0, 3}) && tool.InSelection(Point{0, 4}));
    tool.SetRefineMode(MagicSelectTool::RefineMode::Off);
}

static void TestMagicSelectEdge() {
    // 20x10: white left, black right, hard edge between x=9 and x=10.
    auto img = Image::Create(Size{20, 10}, MakeColor(255, 255, 255, 255));
    img->FillRect(Rect{10, 0, 10, 10}, MakeColor(0, 0, 0, 255));

    // A mask deliberately 2 px past the edge is trimmed back to it.
    std::vector<std::uint8_t> mask(20 * 10, 0);
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 12; ++x) mask[static_cast<std::size_t>(y) * 20 + x] = 1;
    RefineMaskEdges(*img, mask, 20, 10);
    CHECK(mask[5 * 20 + 11] == 0);   // the column past the edge is trimmed
    CHECK(mask[5 * 20 + 10] == 1);   // the edge column itself stays
    CHECK(mask[5 * 20 + 9] == 1);
    // A mask already on the edge is untouched.
    std::vector<std::uint8_t> onEdge(20 * 10, 0);
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 10; ++x) onEdge[static_cast<std::size_t>(y) * 20 + x] = 1;
    RefineMaskEdges(*img, onEdge, 20, 10);
    CHECK(onEdge[5 * 20 + 9] == 1 && onEdge[5 * 20 + 10] == 0);

    // Flood + refine on a noisy image: near-white columns (240) in rows 2..7
    // sit past the white/black edge but inside tolerance, so the flood leaks
    // into them jaggedly; the refined boundary still sits on hard edges.
    auto noisy = Image::Create(Size{20, 10}, MakeColor(255, 255, 255, 255));
    noisy->FillRect(Rect{10, 0, 10, 10}, MakeColor(0, 0, 0, 255));
    for (int y = 2; y <= 7; ++y)
        for (int x = 10; x <= 11; ++x)
            noisy->SetPixel(Point{x, y}, MakeColor(240, 240, 240, 255));
    COperationStock stock;
    CAttributeStore attrs;
    Color fg = palette::Black(), bg = palette::White();
    ToolContext ctx(*noisy, stock, attrs, fg, bg);
    MagicSelectTool tool(ctx);
    tool.SetTolerance(50);
    tool.OnStylusDown(Point{2, 5});
    CHECK(tool.SelectedPixels() == 112);   // white (100) + noisy columns (12)
    CHECK(tool.InSelection(Point{11, 5}) && !tool.InSelection(Point{12, 5}));
    CHECK(tool.InSelection(Point{9, 0}) && !tool.InSelection(Point{10, 0}));
    bool allStrong = true;
    for (int y = 1; y < 9; ++y)
        for (int x = 1; x < 19; ++x) {
            if (!tool.InSelection(Point{x, y})) continue;
            const bool boundary = !tool.InSelection(Point{x - 1, y}) ||
                                  !tool.InSelection(Point{x + 1, y}) ||
                                  !tool.InSelection(Point{x, y - 1}) ||
                                  !tool.InSelection(Point{x, y + 1});
            if (boundary && LuminanceGradient(*noisy, x, y) < 64.0) allStrong = false;
        }
    CHECK(allStrong);   // every boundary pixel sits on a strong edge
}

static void TestSelectionMask() {
    const int w = 20, h = 20;
    Mask8 box(w * h, 0);
    for (int y = 5; y < 15; ++y)
        for (int x = 5; x < 15; ++x) box[y * w + x] = 255;
    const auto count = [](const Mask8& m) {
        int n = 0;
        for (auto v : m) n += v ? 1 : 0;
        return n;
    };
    Mask8 other(w * h, 0);
    for (int y = 5; y < 15; ++y)
        for (int x = 10; x < 20; ++x) other[y * w + x] = 255;
    Mask8 m = box;
    CombineMask(m, other, SelectOp::Add);
    CHECK(count(m) == 150);
    m = box;
    CombineMask(m, other, SelectOp::Subtract);
    CHECK(count(m) == 50 && m[7 * w + 7] == 255 && m[7 * w + 12] == 0);
    m = box;
    CombineMask(m, other, SelectOp::Intersect);
    CHECK(count(m) == 50 && m[7 * w + 12] == 255);

    CHECK(count(GrowMask(box, w, h, 2)) == 14 * 14);
    CHECK(count(ShrinkMask(box, w, h, 2)) == 6 * 6);
    const Mask8 full(w * h, 255);
    CHECK(count(ShrinkMask(full, w, h, 5)) == w * h);   // the canvas edge does not pull in

    const Mask8 soft = FeatherMask(box, w, h, 3);
    CHECK(soft[10 * w + 10] == 255 && soft[0] == 0);
    CHECK(soft[10 * w + 5] > 128 && soft[10 * w + 5] < 255);
    CHECK(soft[10 * w + 4] > 0 && soft[10 * w + 4] < 128);

    Mask8 notched = box;
    notched[10 * w + 10] = 0;
    const Mask8 smooth = SmoothMask(notched, w, h, 2);
    CHECK(smooth[10 * w + 10] == 255 && smooth[5 * w + 5] == 0);   // hole closed, corner rounded

    const Color half = MixByCoverage(MakeColor(200, 0, 0, 255), MakeColor(0, 0, 0, 0), 128);
    CHECK(Red(half) == 200 && Alpha(half) == 127);   // fading out must not darken
    const Color mixed = MixByCoverage(MakeColor(0, 0, 0, 255), MakeColor(255, 255, 255, 255), 128);
    CHECK(Red(mixed) == 128 && Alpha(mixed) == 255);

    auto img = Image::Create(Size{w, h}, MakeColor(200, 0, 0, 255));
    COperationStock stock;
    CAttributeStore attrs;
    Color fg = palette::Black(), bg = palette::White();
    ToolContext ctx(*img, stock, attrs, fg, bg);
    MagicSelectTool tool(ctx);
    tool.SetSoftMask(w, h, soft, true);
    CHECK(tool.IsSoft() && tool.IsExternal());
    CHECK(tool.Coverage(Point{10, 10}) == 255 && tool.Coverage(Point{0, 0}) == 0);
    CHECK(tool.Coverage(Point{4, 10}) == soft[10 * w + 4]);
    CHECK(tool.SoftMask() == soft);
    tool.InvertSelection();
    CHECK(tool.Coverage(Point{4, 10}) == 255 - soft[10 * w + 4] && tool.Coverage(Point{10, 10}) == 0);
    tool.SetSoftMask(w, h, box, false);
    CHECK(!tool.IsSoft() && !tool.IsExternal() && tool.SelectedPixels() == 100);
}

static void TestRetouch() {
    CHECK(Red(LightenPixel(MakeColor(100, 100, 100, 255))) > 100);
    CHECK(Red(DarkenPixel(MakeColor(100, 100, 100, 255))) < 100);
    const Color eye = FixRedEyePixel(MakeColor(200, 40, 50, 255));
    CHECK(Red(eye) == 45 && Green(eye) == 40 && Blue(eye) == 50);
    CHECK(Red(FixRedEyePixel(MakeColor(224, 172, 140, 255))) == 224);   // skin is left alone

    // Spot heal on vertical stripes: the dark blemish goes and the stripes carry through.
    auto stripes = Image::Create(Size{80, 80}, MakeColor(200, 200, 200, 255));
    for (int x = 0; x < 80; x += 8) stripes->FillRect(Rect{x, 0, 4, 80}, MakeColor(120, 120, 120, 255));
    const Image clean = *stripes;
    stripes->FillRect(Rect{36, 36, 9, 9}, MakeColor(0, 0, 0, 255));
    Mask8 spot(80 * 80, 0);
    for (int y = 34; y < 47; ++y)
        for (int x = 34; x < 47; ++x) spot[y * 80 + x] = 255;
    CHECK(HealSpot(*stripes, spot));
    int worst = 0;
    for (int y = 34; y < 47; ++y)
        for (int x = 34; x < 47; ++x)
            worst = std::max(worst, std::abs(Red(stripes->GetPixel(Point{x, y})) - Red(clean.GetPixel(Point{x, y}))));
    CHECK(worst <= 8);
    CHECK(!HealSpot(*stripes, Mask8(80 * 80, 0)));

    auto img = Image::Create(Size{100, 60}, MakeColor(255, 255, 255, 255));
    img->FillRect(Rect{10, 20, 20, 20}, MakeColor(200, 0, 0, 255));
    COperationStock stock;
    CAttributeStore attrs;
    Color fg = palette::Black(), bg = palette::White();
    ToolContext ctx(*img, stock, attrs, fg, bg);
    CloneState clone;
    ctx.clone = &clone;
    auto stamp = CreatePaintTool(ctx, PaintToolKind::CloneStamp, false);
    stamp->SetThickness(4);
    stamp->OnStylusDown(Point{70, 30});
    stamp->OnStylusUp(Point{70, 30});
    CHECK(Green(img->GetPixel(Point{70, 30})) == 255);   // no source yet: nothing happens
    clone.SetSource(Point{20, 30});
    stamp->OnStylusDown(Point{70, 30});
    stamp->OnStylusUp(Point{70, 30});
    CHECK(Red(img->GetPixel(Point{70, 30})) == 200 && Green(img->GetPixel(Point{70, 30})) == 0);
    CHECK(clone.hasOffset && clone.offset.x == -50 && clone.offset.y == 0);
    stock.Undo(*img);
    CHECK(Green(img->GetPixel(Point{70, 30})) == 255);

    auto dodge = CreatePaintTool(ctx, PaintToolKind::LightenBrush, false);
    dodge->SetThickness(4);
    dodge->OnStylusDown(Point{20, 30});
    const int once = Green(img->GetPixel(Point{20, 30}));
    dodge->OnStylusMove(Point{24, 30});
    dodge->OnStylusMove(Point{20, 30});
    dodge->OnStylusUp(Point{20, 30});
    CHECK(once > 0 && Green(img->GetPixel(Point{20, 30})) == once);   // one stroke does not stack
    stock.Undo(*img);

    auto blur = CreatePaintTool(ctx, PaintToolKind::BlurBrush, false);
    blur->SetThickness(6);
    blur->OnStylusDown(Point{30, 30});
    blur->OnStylusUp(Point{30, 30});
    const int edge = Green(img->GetPixel(Point{29, 30}));
    CHECK(edge > 0 && edge < 255);
}

static void TestEraserToClear() {
    auto img = Image::Create(Size{20, 20}, MakeColor(200, 0, 0, 255));
    COperationStock stock;
    CAttributeStore attrs;
    Color fg = palette::Black(), bg = palette::White();
    ToolContext ctx(*img, stock, attrs, fg, bg);
    auto eraser = CreatePaintTool(ctx, PaintToolKind::Eraser, false);
    eraser->SetThickness(5);
    eraser->OnStylusDown(Point{5, 5});
    eraser->OnStylusUp(Point{5, 5});
    CHECK(Green(img->GetPixel(Point{5, 5})) == 255);          // bottom layer: Color 2
    ctx.eraseToClear = true;
    eraser->OnStylusDown(Point{14, 14});
    eraser->OnStylusUp(Point{14, 14});
    CHECK(Alpha(img->GetPixel(Point{14, 14})) == 0);          // upper layer: see-through
    CHECK(Alpha(img->GetPixel(Point{10, 10})) == 255);
    stock.Undo(*img);
    CHECK(Alpha(img->GetPixel(Point{14, 14})) == 255 && Red(img->GetPixel(Point{14, 14})) == 200);
}

static void TestMagicSelectAutofill() {
    // 30x30: red left half, blue right half. A 4x4 hole straddles the edge (the fill grows it by 3 px).
    auto img = Image::Create(Size{30, 30}, MakeColor(200, 0, 0, 255));
    img->FillRect(Rect{15, 0, 15, 30}, MakeColor(0, 0, 200, 255));
    COperationStock stock;
    CAttributeStore attrs;
    Color fg = palette::Black(), bg = palette::White();
    ToolContext ctx(*img, stock, attrs, fg, bg);
    MagicSelectTool tool(ctx);
    std::vector<std::uint8_t> hole(30 * 30, 0);
    for (int y = 13; y <= 16; ++y)
        for (int x = 13; x <= 16; ++x) hole[static_cast<std::size_t>(y) * 30 + x] = 1;
    tool.SetMask(30, 30, hole);
    CHECK(tool.SelectedPixels() == 16);

    tool.AutofillBackground(*img);
    bool noTransparentHole = true;
    for (int y = 13; y <= 16; ++y)
        for (int x = 13; x <= 16; ++x)
            if (Alpha(img->GetPixel(Point{x, y})) != 255) noTransparentHole = false;
    CHECK(noTransparentHole);   // no transparent hole left
    // Hole pixels next to each side come out that side's colour (diffusion).
    const Color nearRed = img->GetPixel(Point{10, 15});
    const Color nearBlue = img->GetPixel(Point{19, 15});
    CHECK(std::abs(Red(nearRed) - 200) + std::abs(Green(nearRed)) +
              std::abs(Blue(nearRed)) <=
          30);
    CHECK(std::abs(Red(nearBlue)) + std::abs(Green(nearBlue)) +
              std::abs(Blue(nearBlue) - 200) <=
          30);
    // The middle of the hole blends both sides instead of a hard step.
    const Color middle = img->GetPixel(Point{15, 15});
    CHECK(Red(middle) > 50 && Blue(middle) > 50);

    // Feather: a 4x4 opaque red cutout over the same mask gets a soft edge
    // (outer ring alpha 128, next ring 204, centre untouched).
    Image content(Size{4, 4}, MakeColor(200, 0, 0, 255));
    tool.FeatherCutout(content, 13, 13);
    CHECK(Alpha(content.GetPixel(Point{0, 0})) == 128);
    CHECK(Alpha(content.GetPixel(Point{1, 1})) == 204);

    // A hole covering the whole image has no surrounding pixels: unchanged.
    Image solid(Size{3, 3}, MakeColor(0, 200, 0, 255));
    FillHoleDiffusion(solid, std::vector<std::uint8_t>(9, 1), 3, 3);
    CHECK(solid.GetPixel(Point{1, 1}).argb == MakeColor(0, 200, 0, 255).argb);
}

static void TestLockedAspectStaysOnCanvas() {
    auto img = Image::Create(Size{60, 40});
    COperationStock stock;
    CAttributeStore attrs;
    Color fg = palette::Black(), bg = palette::White();
    ToolContext ctx(*img, stock, attrs, fg, bg);
    SelectionTool tool(ctx);
    tool.SetAspectRatio(1, 1);
    tool.OnStylusDown(Point{10, 10});
    tool.OnStylusMove(Point{50, 15});   // a 40 x 40 square would pass the bottom edge
    CHECK(tool.SelectionRect().w == 30 && tool.SelectionRect().h == 30);
    tool.OnStylusDown(Point{10, 10});
    tool.OnStylusMove(Point{-20, 5});   // up and to the left: limited by the 10 px of room
    CHECK(tool.SelectionRect().x == 0 && tool.SelectionRect().y == 0);
    CHECK(tool.SelectionRect().w == 10 && tool.SelectionRect().h == 10);
}

static void TestFloatingRotationAndRevision() {
    Image dot(Size{5, 3}, MakeColor(10, 20, 30));
    const Image quarter = RotatedSmooth(dot, 1.57079632679489661923);
    CHECK(quarter.width() == 3 && quarter.height() == 5);
    CHECK(quarter.GetPixel(Point{1, 2}).argb == MakeColor(10, 20, 30).argb);
    Image square(Size{40, 40}, MakeColor(200, 0, 0));
    const Image turned = RotatedSmooth(square, 0.78539816339744830962);
    CHECK(turned.width() == 57 && turned.height() == 57);
    CHECK((turned.GetPixel(Point{0, 0}).argb >> 24) == 0);                    // corner is transparent
    CHECK(turned.GetPixel(Point{28, 28}).argb == MakeColor(200, 0, 0).argb);  // centre keeps its colour
    CHECK(turned.HasTransparentPixels());
    Image live(Size{4, 4}, MakeColor(1, 1, 1));
    const Image base(live);
    live = base;
    const auto first = live.revision();
    live = base;
    CHECK(live.revision() > first);   // re-assigning the same source still invalidates caches
    const auto second = live.revision();
    live = Image(Size{2, 2}, MakeColor(2, 2, 2));
    CHECK(live.revision() > second);
}

static void TestLayersA4() {
    const Size size{40, 40};
    const std::uint32_t white = MakeColor(255, 255, 255, 255).argb;
    const std::uint32_t black = MakeColor(0, 0, 0, 255).argb;
    const std::uint32_t red = MakeColor(255, 0, 0, 255).argb;
    auto at = [](const Image& im, int x, int y) { return im.GetPixel(Point{x, y}).argb; };

    // New blend modes, on one channel pair.
    const std::uint32_t d = MakeColor(100, 100, 100, 255).argb, s = MakeColor(200, 200, 200, 255).argb;
    auto blue = [&](LayerBlend b) { return BlendLayerPixel(d, s, b, 100) & 0xFF; };
    CHECK(blue(LayerBlend::Add) == 255);
    CHECK(blue(LayerBlend::Subtract) == 0);
    CHECK(blue(LayerBlend::Difference) == 100);
    CHECK(blue(LayerBlend::HardLight) == 189);
    CHECK(blue(LayerBlend::ColorDodge) == 255);
    CHECK(blue(LayerBlend::ColorBurn) == 0 + 255 - (155 * 255 / 200));
    CHECK(blue(LayerBlend::SoftLight) > 100 && blue(LayerBlend::SoftLight) < 200);

    // Mask: from coverage, painted, inverted, applied.
    LayerDoc doc;
    std::unique_ptr<Image> live = Image::Create(size, Color{white});
    doc.Add(live);
    *live = *Image::Create(size, Color{red});
    CHECK(doc.NeedsComposite());
    Mask8 half(40 * 40, 0);
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 20; ++x) half[static_cast<size_t>(y) * 40 + x] = 255;
    doc.AddMask(&half, live);
    CHECK(doc.HasMask(1) && !doc.EditingMask());
    CHECK(at(*doc.Composite(*live), 5, 5) == red);
    CHECK(at(*doc.Composite(*live), 30, 5) == white);
    CHECK(doc.BeginMaskEdit(live));
    live->Bitmap()[5 * 40 + 5] = black;   // paint on the mask
    CHECK(at(*doc.Composite(*live), 5, 5) == white);
    CHECK(at(doc.LayerImage(1, *live), 5, 5) == red);   // the pixels are untouched
    live->Bitmap()[5 * 40 + 6] = 0;       // erased to see-through shows the layer
    CHECK(at(*doc.Composite(*live), 6, 5) == red);
    CHECK(doc.EndMaskEdit(live));
    CHECK(at(*live, 5, 5) == red);
    CHECK(doc.InvertMask(live));
    CHECK(at(*doc.Composite(*live), 30, 5) == red);
    CHECK(at(*doc.Composite(*live), 10, 10) == white);
    CHECK(doc.ApplyMask(live));
    CHECK(!doc.HasMask(1) && (at(*live, 10, 10) >> 24) == 0 && at(*live, 30, 5) == red);

    // Adjustment layer: changes what is below, only where its mask allows.
    LayerDoc adj;
    std::unique_ptr<Image> img = Image::Create(size, Color{red});
    adj.AddAdjustment(LayerAdjust::Invert, img);
    CHECK(adj.Count() == 2 && adj.EditingMask() && adj.HasMask(1));
    CHECK(at(*adj.Composite(*img), 3, 3) == MakeColor(0, 255, 255, 255).argb);
    img->Bitmap()[3 * 40 + 3] = black;
    CHECK(at(*adj.Composite(*img), 3, 3) == red);
    CHECK(!adj.DeleteMask(img) && !adj.EndMaskEdit(img));
    adj.SetOpacity(1, 0);
    CHECK(at(*adj.Composite(*img), 9, 9) == red);
    adj.SetOpacity(1, 100);
    adj.Select(0, img);
    CHECK(!adj.EditingMask() && at(*img, 9, 9) == red);
    adj.Select(1, img);
    CHECK(adj.EditingMask() && at(*img, 3, 3) == black);
    CHECK(adj.MergeDown(img));
    CHECK(adj.Count() == 1 && at(*img, 3, 3) == red && at(*img, 9, 9) == MakeColor(0, 255, 255, 255).argb);

    // Layer effects follow the shape of the pixels.
    LayerDoc fx;
    std::unique_ptr<Image> top = Image::Create(size, Color{white});
    fx.Add(top);
    for (int y = 10; y < 20; ++y)
        for (int x = 10; x < 20; ++x) top->Bitmap()[y * 40 + x] = red;
    LayerStyle style;
    style.outline = true;
    style.size = 8;
    fx.SetStyle(1, style);
    CHECK(at(*fx.Composite(*top), 8, 15) == black);      // 4 px outline
    CHECK(at(*fx.Composite(*top), 15, 15) == red);
    CHECK(at(*fx.Composite(*top), 2, 2) == white);
    style.outline = false;
    style.shadow = true;
    fx.SetStyle(1, style);
    CHECK((at(*fx.Composite(*top), 24, 24) & 0xFF) < 200);  // down and right
    CHECK(at(*fx.Composite(*top), 5, 5) == white);          // not up and left
    style.shadow = false;
    style.glow = true;
    fx.SetStyle(1, style);
    CHECK(at(*fx.Composite(*top), 6, 15) != white);

    // Groups hide and fade together and stay in one piece.
    LayerDoc grp;
    std::unique_ptr<Image> g = Image::Create(size, Color{white});
    grp.Add(g);
    *g = *Image::Create(size, Color{red});
    grp.Add(g);
    CHECK(grp.GroupWithBelow());
    const int id = grp.Group(2);
    CHECK(id != 0 && grp.Group(1) == id && grp.Group(0) == 0);
    grp.SetGroupVisible(id, false);
    CHECK(at(*grp.Composite(*g), 1, 1) == white);
    grp.SetGroupVisible(id, true);
    grp.SetGroupOpacity(id, 50);
    const std::uint32_t faded = at(*grp.Composite(*g), 1, 1);
    CHECK(((faded >> 16) & 0xFF) == 255 && (faded & 0xFF) > 120 && (faded & 0xFF) < 135);
    grp.Select(1, g);
    CHECK(grp.MoveActive(-1));            // first step only leaves the group
    CHECK(grp.Active() == 1 && grp.Group(1) == 0 && grp.Group(2) == id);

    // Geometry reaches masks too.
    LayerDoc geo;
    std::unique_ptr<Image> gi = Image::Create(size, Color{red});
    geo.AddMask(&half, gi);
    geo.ForEachLayer(*gi, [](Image& im, bool) { im.ResizeCanvas(Size{50, 40}, Color{0}); });
    CHECK(geo.MaskImage(0, *gi)->width() == 50);

    // Project round trip (v3) and plain documents stay v2.
    const auto dir = std::filesystem::temp_directory_path();
    LayerStack stack(size);
    stack.InsertLayer(Image::Create(size, Color{red}), "a");
    CHECK(SaveProject(stack, dir / "pr_a4_plain.prproj"));
    {
        std::ifstream in(dir / "pr_a4_plain.prproj", std::ios::binary);
        char magic[8] = {};
        in.read(magic, 8);
        CHECK(magic[6] == '2');
    }
    stack.InsertLayer(Image::Create(size, Color{0}), "b");
    ImageLayer& layer = stack.Layers().back();
    layer.mask = Image::Create(size, Color{black});
    layer.Metadata().blend = static_cast<int>(LayerBlend::Subtract);
    layer.Metadata().adjust = static_cast<int>(LayerAdjust::Sepia);
    layer.Metadata().style.glow = true;
    layer.Metadata().style.size = 13;
    layer.Metadata().group = 4;
    stack.Groups().push_back(LayerGroup{4, "Group 4", false, 70});
    CHECK(SaveProject(stack, dir / "pr_a4.prproj"));
    auto back = LoadProject(dir / "pr_a4.prproj");
    CHECK(back != nullptr);
    if (back) {
        const ImageLayer& b = back->Layers()[1];
        CHECK(b.mask && at(*b.mask, 1, 1) == black);
        CHECK(b.Metadata().blend == 13 && b.Metadata().adjust == static_cast<int>(LayerAdjust::Sepia));
        CHECK(b.Metadata().style.glow && !b.Metadata().style.shadow && b.Metadata().style.size == 13);
        CHECK(b.Metadata().group == 4 && back->Groups().size() == 1);
        CHECK(!back->Groups()[0].visible && back->Groups()[0].opacity == 70 &&
              back->Groups()[0].name == "Group 4");
        CHECK(!back->Layers()[0].mask);
    }
    std::filesystem::resize_file(dir / "pr_a4.prproj", std::filesystem::file_size(dir / "pr_a4.prproj") - 5);
    CHECK(LoadProject(dir / "pr_a4.prproj") == nullptr);
    std::filesystem::remove(dir / "pr_a4.prproj");
    std::filesystem::remove(dir / "pr_a4_plain.prproj");
}

static void TestViewScale() {
    const int sw = 101, sh = 67, dw = 23, dh = 15;
    std::vector<std::uint32_t> src(sw * sh, 0xFF204060u), full(dw * dh), part(dw * dh);
    AverageDown(src.data(), sw, sh, full.data(), dw, dh, Rect{0, 0, dw, dh});
    CHECK(std::all_of(full.begin(), full.end(), [](std::uint32_t p) { return p == 0xFF204060u; }));
    part = full;
    for (int y = 30; y < 41; ++y)
        for (int x = 50; x < 58; ++x) src[y * sw + x] = 0xFFFFFFFFu;
    // Redoing only the touched part gives the same view as redoing all of it.
    AverageDown(src.data(), sw, sh, part.data(), dw, dh, ViewAreaFor(Rect{50, 30, 8, 11}, sw, sh, dw, dh));
    AverageDown(src.data(), sw, sh, full.data(), dw, dh, Rect{0, 0, dw, dh});
    CHECK(part == full);
    CHECK(std::any_of(full.begin(), full.end(), [](std::uint32_t p) { return p != 0xFF204060u; }));
}

static void TestCompositeCache() {
    // After painting, the cached composite must equal a fresh one, pixel for pixel.
    const Size size{160, 120};
    auto same = [](const Image& a, const Image& b) {
        return a.width() == b.width() && a.height() == b.height() &&
               std::equal(a.Bitmap(), a.Bitmap() + a.width() * a.height(), b.Bitmap());
    };
    LayerDoc doc;
    std::unique_ptr<Image> live = Image::Create(size, MakeColor(180, 160, 130, 255));
    doc.AddAdjustment(LayerAdjust::Warmer, live);
    doc.Add(live);
    LayerStyle style;
    style.shadow = style.outline = style.glow = true;
    style.size = 9;
    doc.SetStyle(doc.Active(), style);
    doc.Add(live);
    doc.SetBlend(doc.Active(), LayerBlend::Multiply);
    CHECK(doc.GroupWithBelow());
    doc.SetGroupOpacity(doc.Group(doc.Active()), 60);
    doc.Select(2, live);   // the layer with effects
    CompositeCache cache;
    CHECK(same(cache.Update(doc, *live), *doc.Composite(*live)));
    CHECK(cache.TakeChanged().w == size.w);
    auto dab = [&](int cx, int cy, Color c) {
        for (int y = cy - 4; y <= cy + 4; ++y)
            for (int x = cx - 4; x <= cx + 4; ++x) live->SetPixel(Point{x, y}, c);
    };
    bool all = true;
    const int spots[][2] = {{30, 30}, {34, 33}, {120, 90}, {2, 2}, {158, 118}, {60, 40}};
    for (const auto& p : spots) {
        dab(p[0], p[1], MakeColor(200, 20, 40, 255));
        all = all && same(cache.Update(doc, *live), *doc.Composite(*live));
    }
    CHECK(all);
    const Rect area = cache.TakeChanged();
    CHECK(area.w > 0 && area.h > 0);
    dab(60, 40, MakeColor(0, 0, 0, 0));   // erasing shrinks the effects again
    CHECK(same(cache.Update(doc, *live), *doc.Composite(*live)));
    const Rect patch = cache.TakeChanged();
    CHECK(patch.w < size.w / 2 && patch.h < size.h / 2);
    cache.Update(doc, *live);
    CHECK(cache.TakeChanged().w == 0);
    doc.SetOpacity(doc.Active(), 40);     // a setting change redraws everything
    CHECK(same(cache.Update(doc, *live), *doc.Composite(*live)));
    CHECK(cache.TakeChanged().w == size.w);
    // Setting changes reuse the layers below the active one; the result must stay exact.
    bool reuse = true;
    for (int op : {10, 55, 100}) {
        doc.SetOpacity(doc.Active(), op);
        reuse = reuse && same(cache.Update(doc, *live), *doc.Composite(*live));
    }
    doc.SetBlend(doc.Active(), LayerBlend::Screen);
    reuse = reuse && same(cache.Update(doc, *live), *doc.Composite(*live));
    doc.SetVisible(1, false);             // a layer below: the kept part must be rebuilt
    reuse = reuse && same(cache.Update(doc, *live), *doc.Composite(*live));
    doc.SetVisible(1, true);
    doc.Select(1, live);                  // another active layer
    reuse = reuse && same(cache.Update(doc, *live), *doc.Composite(*live));
    doc.SetOpacity(doc.Active(), 30);
    reuse = reuse && same(cache.Update(doc, *live), *doc.Composite(*live));
    CHECK(reuse);

    // A large picture is composited in bands; the seams must not show.
    LayerDoc big;
    std::unique_ptr<Image> wide = Image::Create(Size{1200, 1000}, MakeColor(255, 255, 255, 255));
    big.Add(wide);
    for (int y = 100; y < 900; ++y)
        for (int x = 500; x < 520; ++x) wide->SetPixel(Point{x, y}, MakeColor(10, 90, 200, 255));
    big.SetStyle(1, style);
    auto whole = Image::Create(wide->size(), MakeColor(0, 0, 0, 0));
    big.CompositeInto(*whole, Point{0, 0}, *wide);
    CHECK(same(*whole, *big.Composite(*wide)));

    // The kept effect shapes must never be stale: whatever was drawn before, the result equals
    // that of a document that has never drawn anything.
    const auto fresh = [&](int opacity, const LayerStyle& st) {
        LayerDoc clean;
        std::unique_ptr<Image> pic = Image::Create(wide->size(), MakeColor(255, 255, 255, 255));
        clean.Add(pic);
        *pic = *wide;
        clean.SetStyle(1, st);
        clean.SetOpacity(1, opacity);
        return clean.Composite(*pic);
    };
    bool current = true;
    for (int opacity : {80, 35, 100}) {            // same shapes, new strength
        big.SetOpacity(1, opacity);
        current = current && same(*big.Composite(*wide), *fresh(opacity, style));
    }
    wide->Bitmap()[200 * 1200 + 800] = 0xFF000000u;   // written directly: no revision change
    for (int k = 0; k < 40; ++k) wide->Bitmap()[(300 + k) * 1200 + 900] = 0xFF000000u;
    current = current && same(*big.Composite(*wide), *fresh(100, style));
    LayerStyle wider = style;
    wider.size = style.size + 4;
    big.SetStyle(1, wider);
    current = current && same(*big.Composite(*wide), *fresh(100, wider));
    for (int k = 0; k < 5; ++k) current = current && same(*big.Composite(*wide), *fresh(100, wider));
    CHECK(current);
}

static void TestCurves() {
    CurveSet c;
    CHECK(c.IsIdentity());
    std::uint8_t lut[256];
    BuildCurveLut(c.channel[0], lut);
    bool same = true;
    for (int v = 0; v < 256; ++v) same = same && lut[v] == v;
    CHECK(same);
    // A bend through (128, 180) lifts the middle, keeps the ends and never goes down.
    BuildCurveLut({{0, 0}, {128, 180}, {255, 255}}, lut);
    CHECK(lut[0] == 0 && lut[255] == 255 && lut[128] == 180);
    bool rising = true;
    for (int v = 1; v < 256; ++v) rising = rising && lut[v] >= lut[v - 1];
    CHECK(rising);
    // Steep points do not overshoot.
    BuildCurveLut({{0, 0}, {100, 250}, {110, 255}, {255, 255}}, lut);
    bool inside = true;
    for (int v = 0; v < 256; ++v) inside = inside && lut[v] <= 255;
    CHECK(inside && lut[100] == 250);
    // Invert curve.
    BuildCurveLut({{0, 255}, {255, 0}}, lut);
    CHECK(lut[0] == 255 && lut[255] == 0 && lut[100] == 155);
    // Bad curves fall back to straight.
    BuildCurveLut({{0, 0}, {0, 5}, {255, 255}}, lut);
    CHECK(lut[77] == 77);
    CHECK(!CurveIsValid({{1, 0}, {255, 255}}) && !CurveIsValid({{0, 0}, {255, 300}}));
    CHECK(CurveIsValid({{0, 40}, {255, 200}}));
    CHECK(!CurveIsValid({{0, 0}, {1, 1}, {2, 2}, {3, 3}, {4, 4}, {5, 5}, {6, 6}, {255, 255}}));

    // Applying: master lifts every colour, a colour curve only that colour, alpha kept.
    Image img(Size{2, 1}, MakeColor(100, 100, 100, 200));
    CurveSet m;
    m.channel[0] = {{0, 0}, {100, 150}, {255, 255}};
    ApplyCurves(img, m);
    const Color p = img.GetPixel(Point{0, 0});
    CHECK(Red(p) == 150 && Green(p) == 150 && Blue(p) == 150 && Alpha(p) == 200);
    CurveSet r;
    r.channel[1] = {{0, 0}, {100, 30}, {255, 255}};
    Image img2(Size{1, 1}, MakeColor(100, 100, 100, 255));
    ApplyCurves(img2, r);
    const Color q = img2.GetPixel(Point{0, 0});
    CHECK(Red(q) == 30 && Green(q) == 100 && Blue(q) == 100);
    Image keep(Size{1, 1}, MakeColor(9, 9, 9, 255));
    const auto rev = keep.revision();
    ApplyCurves(keep, CurveSet());
    CHECK(keep.revision() == rev);   // identity does nothing

    // Presets are valid; the integer form round-trips; bad numbers are refused.
    bool good = !CurvePresets().empty();
    for (const CurvePreset& pr : CurvePresets()) {
        good = good && CurveIsValid(pr.curves.channel[0]);
        CurveSet back;
        good = good && CurveFromInts(CurveToInts(pr.curves).data(), back);
        for (int k = 0; k < kCurveChannels; ++k)
            good = good && back.channel[k].size() == pr.curves.channel[k].size();
    }
    CHECK(good);
    CurveSet odd;
    odd.channel[2] = {{0, 5}, {30, 60}, {90, 70}, {255, 250}};
    auto ints = CurveToInts(odd);
    CurveSet round;
    CHECK(CurveFromInts(ints.data(), round));
    CHECK(round.channel[2].size() == 4 && round.channel[2][2].x == 90 && round.channel[2][2].y == 70 &&
          round.channel[2][0].y == 5 && round.channel[2][3].y == 250);
    ints[0] = 9;
    CHECK(!CurveFromInts(ints.data(), round));

    // As a recorded step: text round trip and replay equal a direct apply.
    Step st;
    st.kind = StepKind::Curves;
    const auto vals = CurveToInts(CurvePresets()[3].curves);
    for (int k = 0; k < kCurveInts; ++k) st.p[k] = vals[k];
    std::vector<Step> back;
    CHECK(StepsFromText(StepsToText({st}), back) && back.size() == 1 && back[0].kind == StepKind::Curves);
    Image a(Size{8, 8}, MakeColor(60, 120, 200, 255)), b(a);
    CHECK(ApplySteps(a, back, nullptr));
    ApplyCurves(b, CurvePresets()[3].curves);
    CHECK(std::equal(a.Bitmap(), a.Bitmap() + 64, b.Bitmap()));
}

static void TestDetail() {
    // A flat picture stays flat under both tools.
    Image flat(Size{40, 30}, MakeColor(90, 120, 150, 255));
    Image a(flat);
    SharpenPhoto(a, 200, 15, 0);
    CHECK(std::equal(a.Bitmap(), a.Bitmap() + 1200, flat.Bitmap()));
    ReduceNoise(a, 80, 20);
    CHECK(std::equal(a.Bitmap(), a.Bitmap() + 1200, flat.Bitmap()));
    // Sharpening steepens an edge: the dark side gets darker, the light side lighter, alpha kept.
    Image edge(Size{40, 10}, MakeColor(100, 100, 100, 200));
    for (int y = 0; y < 10; ++y)
        for (int x = 20; x < 40; ++x) edge.SetPixel(Point{x, y}, MakeColor(160, 160, 160, 200));
    Image sharp(edge);
    SharpenPhoto(sharp, 150, 15, 0);
    CHECK(Red(sharp.GetPixel(Point{19, 5})) < 100 && Red(sharp.GetPixel(Point{20, 5})) > 160);
    CHECK(Red(sharp.GetPixel(Point{2, 5})) == 100 && Alpha(sharp.GetPixel(Point{19, 5})) == 200);
    // A threshold above the edge's height leaves it alone; amount 0 does nothing.
    Image held(edge);
    SharpenPhoto(held, 150, 15, 50);
    SharpenPhoto(held, 0, 15, 0);
    CHECK(Red(held.GetPixel(Point{19, 5})) >= 100);
    // Noise: random grain on grey loses most of its spread; a strong black/white edge survives.
    Image grain(Size{64, 64}, MakeColor(128, 128, 128, 255));
    unsigned seed = 12345;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            seed = seed * 1664525u + 1013904223u;
            const int g = 128 + static_cast<int>((seed >> 24) % 21) - 10;
            grain.SetPixel(Point{x, y}, MakeColor(g, g, g, 255));
        }
    auto spread = [](const Image& im) {
        int lo = 255, hi = 0;
        for (int y = 8; y < 56; ++y)
            for (int x = 8; x < 56; ++x) { const int r = Red(im.GetPixel(Point{x, y})); lo = std::min(lo, r); hi = std::max(hi, r); }
        return hi - lo;
    };
    Image clean(grain);
    ReduceNoise(clean, 60, 30);
    CHECK(spread(clean) < spread(grain) / 2);
    Image bw(Size{40, 10}, MakeColor(0, 0, 0, 255));
    for (int y = 0; y < 10; ++y)
        for (int x = 20; x < 40; ++x) bw.SetPixel(Point{x, y}, MakeColor(255, 255, 255, 255));
    ReduceNoise(bw, 100, 100);
    CHECK(Red(bw.GetPixel(Point{19, 5})) < 40 && Red(bw.GetPixel(Point{20, 5})) > 215);
    // Recorded steps replay the same maths.
    Step st;
    st.kind = StepKind::Sharpen;
    st.p[0] = 120; st.p[1] = 20; st.p[2] = 2;
    std::vector<Step> back;
    CHECK(StepsFromText(StepsToText({st}), back) && back.size() == 1 && back[0].kind == StepKind::Sharpen);
    Image r1(edge), r2(edge);
    CHECK(ApplySteps(r1, back, nullptr));
    SharpenPhoto(r2, 120, 20, 2);
    CHECK(std::equal(r1.Bitmap(), r1.Bitmap() + 400, r2.Bitmap()));
}

static void TestStylize() {
    // Motion blur runs along its angle only, keeps alpha, and a flat picture stays flat.
    Image m(Size{21, 9}, MakeColor(0, 0, 0, 255));
    m.SetPixel(Point{10, 4}, MakeColor(255, 255, 255, 255));
    MotionBlur(m, 0, 5);
    CHECK(Red(m.GetPixel(Point{12, 4})) > 0);
    CHECK(Red(m.GetPixel(Point{10, 2})) == 0);
    CHECK(Alpha(m.GetPixel(Point{12, 4})) == 255);
    Image flat(Size{8, 8}, MakeColor(50, 60, 70, 200));
    MotionBlur(flat, 37, 7);
    CHECK(Red(flat.GetPixel(Point{3, 3})) == 50 && Alpha(flat.GetPixel(Point{3, 3})) == 200);
    // Zoom blur spreads a centre blob outward but leaves the centre and the edge clamp intact.
    Image z(Size{21, 21}, MakeColor(0, 0, 0, 255));
    for (int yy = 9; yy <= 11; ++yy)
        for (int xx = 9; xx <= 11; ++xx) z.SetPixel(Point{xx, yy}, MakeColor(255, 255, 255, 255));
    ZoomBlur(z, 50);
    CHECK(Red(z.GetPixel(Point{10, 10})) == 255);
    CHECK(Red(z.GetPixel(Point{12, 10})) > 0 && Red(z.GetPixel(Point{10, 12})) > 0);
    Image zflat(Size{9, 9}, MakeColor(80, 90, 100, 128));
    ZoomBlur(zflat, 60);
    CHECK(Red(zflat.GetPixel(Point{4, 4})) == 80 && Alpha(zflat.GetPixel(Point{1, 1})) == 128);
    ZoomBlur(zflat, 0);
    CHECK(Red(zflat.GetPixel(Point{4, 4})) == 80);
    // Add noise: repeatable by seed, bounded by the amount, alpha kept; amount 0 is a no-op.
    Image n1(Size{16, 16}, MakeColor(100, 100, 100, 128));
    Image n2(n1), n3(n1);
    AddNoise(n1, 20, 7);
    AddNoise(n2, 20, 7);
    AddNoise(n3, 20, 8);
    bool same = true, differs = false, bounded = true, alphaKept = true;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            const Color a = n1.GetPixel(Point{x, y});
            same = same && a.argb == n2.GetPixel(Point{x, y}).argb;
            differs = differs || a.argb != n3.GetPixel(Point{x, y}).argb;
            bounded = bounded && std::abs(Red(a) - 100) <= 20;
            alphaKept = alphaKept && Alpha(a) == 128;
        }
    CHECK(same && differs && bounded && alphaKept);
    Image n0(n1);
    AddNoise(n0, 0, 7);
    CHECK(n0.GetPixel(Point{3, 3}).argb == n1.GetPixel(Point{3, 3}).argb);
    // Lighting brightens the lit side and darkens the other; strength 0 changes nothing.
    Image lit(Size{41, 21}, MakeColor(100, 100, 100, 255));
    ApplyLighting(lit, 0, 50);   // light from the left
    CHECK(Red(lit.GetPixel(Point{2, 10})) > 100 && Red(lit.GetPixel(Point{38, 10})) < 100);
    Image unlit(Size{8, 8}, MakeColor(90, 80, 70, 255));
    ApplyLighting(unlit, 135, 0);
    CHECK(unlit.GetPixel(Point{1, 1}).argb == MakeColor(90, 80, 70, 255).argb);
}

static void TestFrameMask() {
    // Oval mask: the corners go transparent, the centre stays opaque.
    Image img(Size{100, 80}, MakeColor(120, 60, 30, 255));
    ApplyFrameMask(img, static_cast<int>(FrameShape::Oval), 0, 0);
    CHECK(Alpha(img.GetPixel(Point{0, 0})) == 0);
    CHECK(Alpha(img.GetPixel(Point{50, 40})) == 255);
    CHECK(Red(img.GetPixel(Point{50, 40})) == 120);   // colours untouched

    // A feathered edge gives partial alpha somewhere on the rim.
    Image soft(Size{100, 80}, MakeColor(120, 60, 30, 255));
    ApplyFrameMask(soft, static_cast<int>(FrameShape::Oval), 0, 20);
    bool partial = false;
    for (int x = 0; x < 100 && !partial; ++x) {
        const int a = Alpha(soft.GetPixel(Point{x, 40}));
        partial = a > 0 && a < 255;
    }
    CHECK(partial);

    // Rounded rectangle with radius 0 keeps every pixel.
    Image full(Size{40, 30}, MakeColor(1, 2, 3, 255));
    ApplyFrameMask(full, static_cast<int>(FrameShape::RoundedRect), 0, 0);
    CHECK(Alpha(full.GetPixel(Point{0, 0})) == 255 && Alpha(full.GetPixel(Point{39, 29})) == 255);

    // Recordable round trip.
    Step st = Step{};
    st.kind = StepKind::FrameMask;
    st.p[0] = 1; st.p[1] = 0; st.p[2] = 10;
    std::vector<Step> back;
    CHECK(StepsFromText(StepsToText({st}), back) && back.size() == 1);
    if (back.size() == 1) {
        Image r(Size{60, 50}, MakeColor(9, 9, 9, 255));
        CHECK(ApplyStep(r, back[0], nullptr));
        CHECK(Alpha(r.GetPixel(Point{0, 0})) == 0);
    }
}

static void TestLens() {
    // A vertical ramp: the bulge moves the middle rows outwards.
    Image img(Size{101, 101});
    for (int y = 0; y < 101; ++y)
        for (int x = 0; x < 101; ++x)
            img.SetPixel(Point{x, y}, MakeColor(0, y * 255 / 100, 0, 255));
    Image same(img);
    ApplyLens(same, 0, 50);
    CHECK(Green(same.GetPixel(Point{50, 75})) == Green(img.GetPixel(Point{50, 75})));  // strength 0: unchanged

    Image bulged(img);
    ApplyLens(bulged, 100, 50);
    CHECK(Green(bulged.GetPixel(Point{50, 50})) == Green(img.GetPixel(Point{50, 50})));  // centre fixed
    CHECK(Green(bulged.GetPixel(Point{50, 70})) != Green(img.GetPixel(Point{50, 70})));
    CHECK(Green(bulged.GetPixel(Point{50, 2})) == Green(img.GetPixel(Point{50, 2})));   // outside the lens

    // Recordable round trip.
    Step st = Step{};
    st.kind = StepKind::Lens;
    st.p[0] = 80; st.p[1] = 60;
    std::vector<Step> back;
    CHECK(StepsFromText(StepsToText({st}), back) && back.size() == 1);
}

static void TestBumpMap() {
    // Flat brightness has no slope: nothing changes.
    Image flat(Size{30, 30}, MakeColor(90, 120, 150, 255));
    Image same(flat);
    ApplyBumpMap(same, 45, 100, 50);
    CHECK(Red(same.GetPixel(Point{15, 15})) == 90 && Blue(same.GetPixel(Point{10, 10})) == 150);

    // A step edge is lit on one side and darkened on the other.
    Image edge(Size{30, 30});
    for (int y = 0; y < 30; ++y)
        for (int x = 0; x < 30; ++x)
            edge.SetPixel(Point{x, y}, MakeColor(x < 15 ? 40 : 200, x < 15 ? 40 : 200, x < 15 ? 40 : 200, 255));
    Image lit(edge);
    ApplyBumpMap(lit, 0, 100, 50);   // light from the right
    const int before = Red(edge.GetPixel(Point{15, 15}));
    CHECK(Red(lit.GetPixel(Point{15, 15})) != before || Red(lit.GetPixel(Point{14, 15})) != Red(edge.GetPixel(Point{14, 15})));

    // Depth 0 and strength 0 leave the picture alone.
    Image zero(edge);
    ApplyBumpMap(zero, 90, 100, 0);
    CHECK(Red(zero.GetPixel(Point{15, 15})) == Red(edge.GetPixel(Point{15, 15})));
    CHECK(Alpha(lit.GetPixel(Point{0, 0})) == 255);

    // Recordable round trip.
    Step st = Step{};
    st.kind = StepKind::BumpMap;
    st.p[0] = 120; st.p[1] = 90; st.p[2] = 40;
    std::vector<Step> back;
    CHECK(StepsFromText(StepsToText({st}), back) && back.size() == 1);
}

static void TestBorder() {
    Image img(Size{4, 3}, MakeColor(10, 20, 30, 255));
    img.SetPixel(Point{0, 0}, MakeColor(200, 0, 0, 255));
    AddBorder(img, 2, MakeColor(1, 2, 3, 255));
    CHECK(img.width() == 8 && img.height() == 7);
    CHECK(Red(img.GetPixel(Point{2, 2})) == 200 && Green(img.GetPixel(Point{5, 4})) == 20);
    CHECK(Red(img.GetPixel(Point{0, 0})) == 1 && Blue(img.GetPixel(Point{7, 6})) == 3 && Green(img.GetPixel(Point{3, 1})) == 2);
    Image same(Size{3, 3}, MakeColor(5, 5, 5, 255));
    AddBorder(same, 0, MakeColor(0, 0, 0, 255));
    CHECK(same.width() == 3);
    Step st;
    st.kind = StepKind::Border;
    st.p[0] = 3; st.p[1] = 0x33; st.p[2] = 0x66; st.p[3] = 0x99;
    std::vector<Step> back;
    CHECK(StepsFromText(StepsToText({st}), back) && back.size() == 1);
    if (back.size() != 1) return;
    Image r(Size{4, 4}, MakeColor(9, 9, 9, 255));
    CHECK(ApplySteps(r, back, nullptr) && r.width() == 10 && Red(r.GetPixel(Point{0, 0})) == 0x33 && Blue(r.GetPixel(Point{9, 9})) == 0x99);
    back[0].p[0] = 900;
    Image bad(Size{4, 4}, MakeColor(9, 9, 9, 255));
    CHECK(!ApplySteps(bad, back, nullptr));
}

static void TestGradient() {
    const Color black = MakeColor(0, 0, 0, 255), white = MakeColor(255, 255, 255, 255);
    auto grey = [](const Image& im, int x, int y) { return static_cast<int>(Red(im.GetPixel(Point{x, y}))); };
    // Linear: start colour at the start, end colour at the end, middle between.
    Image a(Size{101, 11}, MakeColor(255, 0, 0, 255));
    FillGradient(a, Point{0, 5}, Point{100, 5}, black, white, GradientShape::Linear, 1.0, nullptr);
    CHECK(grey(a, 0, 5) <= 1 && grey(a, 100, 5) >= 254);
    CHECK(std::abs(grey(a, 50, 5) - 128) <= 2);
    CHECK(grey(a, 50, 0) == grey(a, 50, 10) || std::abs(grey(a, 50, 0) - grey(a, 50, 10)) <= 1);   // constant across the drag
    bool rises = true;
    for (int x = 1; x < 101; ++x) rises = rises && grey(a, x, 5) + 2 >= grey(a, x - 1, 5);
    CHECK(rises);
    // Radial: same value at the same distance from the centre.
    Image r(Size{41, 41}, black);
    FillGradient(r, Point{20, 20}, Point{40, 20}, black, white, GradientShape::Radial, 1.0, nullptr);
    CHECK(std::abs(grey(r, 30, 20) - grey(r, 20, 30)) <= 2 && std::abs(grey(r, 30, 20) - 128) <= 3);
    CHECK(grey(r, 20, 20) <= 1);
    // Reflected: both sides of the start look alike.
    Image f(Size{101, 3}, black);
    FillGradient(f, Point{50, 1}, Point{100, 1}, black, white, GradientShape::Reflected, 1.0, nullptr);
    CHECK(std::abs(grey(f, 25, 1) - grey(f, 75, 1)) <= 2);
    // Opacity and limit.
    Image o(Size{20, 4}, black);
    FillGradient(o, Point{0, 0}, Point{19, 0}, white, white, GradientShape::Linear, 0.5, nullptr);
    CHECK(std::abs(grey(o, 10, 2) - 128) <= 2);
    Image l(Size{20, 4}, black);
    Mask8 half(20 * 4, 0);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 10; ++x) half[y * 20 + x] = 255;
    FillGradient(l, Point{0, 0}, Point{19, 0}, white, white, GradientShape::Linear, 1.0, &half);
    CHECK(grey(l, 5, 2) == 255 && grey(l, 15, 2) == 0);
    Mask8 wrong(5, 255);
    Image w(Size{20, 4}, black);
    FillGradient(w, Point{0, 0}, Point{19, 0}, white, white, GradientShape::Linear, 1.0, &wrong);   // bad size: ignored
    CHECK(grey(w, 15, 2) == 255);
    Image none(Size{8, 8}, black);
    FillGradient(none, Point{3, 3}, Point{3, 3}, white, white, GradientShape::Linear, 1.0, nullptr);
    CHECK(grey(none, 3, 3) == 0);

    // The tool: live while dragging, one undo step, and a selection limit.
    Image doc(Size{60, 20}, MakeColor(255, 0, 0, 255));
    COperationStock stock;
    CAttributeStore attributes;
    ToolContext context(doc, stock, attributes, black, white);
    auto tool = CreatePaintTool(context, PaintToolKind::GradientLinear);
    tool->OnStylusDown(Point{0, 10});
    tool->OnStylusMove(Point{30, 10});
    const int midway = grey(doc, 30, 10);
    tool->OnStylusMove(Point{59, 10});
    CHECK(grey(doc, 30, 10) < midway && grey(doc, 59, 10) >= 254);   // follows the drag, not stacked
    tool->OnStylusUp(Point{59, 10});
    CHECK(stock.CanUndo());
    stock.Undo(doc);
    CHECK(Red(doc.GetPixel(Point{30, 10})) == 255 && Green(doc.GetPixel(Point{30, 10})) == 0);
    Mask8 left(60 * 20, 0);
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 30; ++x) left[y * 60 + x] = 255;
    context.limit = &left;
    tool->OnStylusDown(Point{0, 10});
    tool->OnStylusUp(Point{59, 10});
    CHECK(Green(doc.GetPixel(Point{10, 10})) < 255 && Green(doc.GetPixel(Point{50, 10})) == 0 &&
          Red(doc.GetPixel(Point{50, 10})) == 255);
}

static void TestGuides() {
    std::vector<int> list;
    int a = PlaceGuide(list, -1, 40, 100);
    int b = PlaceGuide(list, -1, 70, 100);
    CHECK(a == 0 && b == 1 && list.size() == 2);
    CHECK(PlaceGuide(list, 0, 45, 100) == 0 && list[0] == 45);
    CHECK(PlaceGuide(list, -1, 100, 100) == -1 && list.size() == 2);   // off the picture: not made
    CHECK(PlaceGuide(list, 0, -3, 100) == -1 && list.size() == 1 && list[0] == 70);   // dragged off: removed
    CHECK(SnapCoordinate(73, list, 0, 6) == 70);
    CHECK(SnapCoordinate(80, list, 0, 6) == 80);
    CHECK(SnapCoordinate(77, list, 0, 6) == 77 - 7 + 0 + 0 + 7 - 0 || SnapCoordinate(77, list, 0, 6) == 77);   // 7 away: kept
    CHECK(SnapCoordinate(21, {}, 8, 3) == 24 && SnapCoordinate(20, {}, 8, 3) == 20);   // grid every 8
    CHECK(SnapCoordinate(68, list, 8, 3) == 70);                                        // the nearer of guide and grid
    Guides g;
    g.vertical = {10};
    g.horizontal = {50};
    const Point s = SnapPoint(Point{13, 47}, g, true, 0, 4);
    CHECK(s.x == 10 && s.y == 50);
    const Point off = SnapPoint(Point{13, 47}, g, false, 0, 4);
    CHECK(off.x == 13 && off.y == 47);
    const Point split = SnapPoint(Point{13, 60}, g, true, 0, 4);   // only x is close
    CHECK(split.x == 10 && split.y == 60);
}

static void TestAlign() {
    const Color clear = MakeColor(0, 0, 0, 0), red = MakeColor(255, 0, 0, 255);
    Image im(Size{20, 10}, clear);
    CHECK(ContentBounds(im).w == 0);
    CHECK(!AlignContent(im, AlignMode::Left));
    for (int y = 2; y < 5; ++y)
        for (int x = 4; x < 8; ++x) im.SetPixel(Point{x, y}, red);   // 4 wide, 3 tall at (4,2)
    Rect b = ContentBounds(im);
    CHECK(b.x == 4 && b.y == 2 && b.w == 4 && b.h == 3);
    Image a(im);
    CHECK(AlignContent(a, AlignMode::Right));
    b = ContentBounds(a);
    CHECK(b.x == 16 && b.w == 4 && b.y == 2);                     // other direction untouched
    CHECK(Red(a.GetPixel(Point{19, 3})) == 255 && Alpha(a.GetPixel(Point{5, 3})) == 0);
    Image c(im);
    CHECK(AlignContent(c, AlignMode::CenterH) && ContentBounds(c).x == 8);
    CHECK(AlignContent(c, AlignMode::CenterV) && ContentBounds(c).y == 3 && ContentBounds(c).x == 8);
    Image d(im);
    CHECK(AlignContent(d, AlignMode::Bottom) && ContentBounds(d).y == 7);
    CHECK(AlignContent(d, AlignMode::Top) && ContentBounds(d).y == 0);
    CHECK(AlignContent(d, AlignMode::Left) && ContentBounds(d).x == 0);
    CHECK(!AlignContent(d, AlignMode::Left));                     // already there
}

static void TestTextLayer() {
    TextLayerData d;
    d.text = L"Hello\r\nWorld \u0627\u0644\u0639\u0631\u0628";
    d.x = 12; d.y = 30; d.color = 0xFF112233u; d.font = L"Segoe UI Semibold"; d.heightPx = 24; d.align = 2;
    d.bold = true; d.underline = true; d.effect = 3; d.effectColor = 0xFFAABBCCu; d.opaqueBackground = true;
    const std::string s = EncodeTextLayer(d);
    CHECK(!s.empty());
    for (char c : s) CHECK(static_cast<unsigned char>(c) >= 32 && static_cast<unsigned char>(c) < 127);
    TextLayerData r;
    CHECK(DecodeTextLayer(s, r));
    CHECK(r.text == d.text && r.x == 12 && r.y == 30 && r.color == 0xFF112233u && r.font == d.font);
    CHECK(r.heightPx == 24 && r.align == 2 && r.bold && !r.italic && r.underline && !r.strikeOut);
    CHECK(r.effect == 3 && r.effectColor == 0xFFAABBCCu && r.opaqueBackground);
    TextLayerData untouched;
    untouched.x = 77;
    CHECK(!DecodeTextLayer("", untouched) && !DecodeTextLayer("T2 1 2", untouched) &&
          !DecodeTextLayer("T1 1 2 3 0 0 0 0 0 0 zz zz", untouched) && untouched.x == 77);
    d.text.clear();
    TextLayerData empty;
    CHECK(DecodeTextLayer(EncodeTextLayer(d), empty) && empty.text.empty());

    // The record follows the layer: copy, project round trip, and merge.
    LayerDoc doc;
    std::unique_ptr<Image> live = Image::Create(Size{6, 4}, MakeColor(255, 255, 255, 255));
    doc.Reset();
    doc.Add(live);
    doc.SetTextData(doc.Active(), s);
    doc.Duplicate(live);
    CHECK(doc.TextData(doc.Active()) == s && doc.TextData(doc.Active() - 1) == s);
    LayerDoc other;
    std::unique_ptr<Image> live2 = Image::Create(Size{6, 4}, MakeColor(255, 255, 255, 255));
    other.Add(live2);
    other.SetTextData(other.Active(), s);
    LayerStack stack(Size{6, 4});
    for (int i = 0; i < other.Count(); ++i) {
        stack.InsertLayer(std::make_unique<Image>(other.LayerImage(i, *live2)), other.Name(i));
        stack.Layers().back().Metadata().text = other.TextData(i);
    }
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "pr_text_layer_test.prproj";
    CHECK(SaveProject(stack, path));
    auto loaded = LoadProject(path);
    CHECK(loaded && loaded->Layers().size() == 2 && loaded->Layers()[0].Metadata().text.empty() &&
          loaded->Layers()[1].Metadata().text == s);
    std::filesystem::remove(path);
    LayerStack plain(Size{3, 3});
    plain.InsertLayer(Image::Create(Size{3, 3}), "A");
    CHECK(SaveProject(plain, path));
    std::ifstream magic(path, std::ios::binary);
    char head[8] = {};
    magic.read(head, 8);
    CHECK(head[6] == '2');   // no text, still the older format
    magic.close();
    std::filesystem::remove(path);
    CHECK(doc.MergeDown(live) && doc.TextData(doc.Active()).empty());
}

static void TestExportOptions() {
    CHECK(ExportSize(Size{1000, 500}, 50).w == 500 && ExportSize(Size{1000, 500}, 50).h == 250);
    CHECK(ExportSize(Size{3, 3}, 10).w == 1 && ExportSize(Size{100, 100}, 500).w == 100 && ExportSize(Size{100, 100}, -4).w == 1);
    Image src(Size{40, 20}, MakeColor(200, 100, 50, 255));
    auto same = ScaleForExport(src, 100);
    CHECK(same->width() == 40 && same->GetPixel(Point{5, 5}).argb == src.GetPixel(Point{5, 5}).argb);
    auto half = ScaleForExport(src, 50);
    CHECK(half->width() == 20 && half->height() == 10 && Red(half->GetPixel(Point{3, 3})) == 200);
    CHECK(ExportNeedsOpaque(ImageFormat::Jpeg) && ExportNeedsOpaque(ImageFormat::Bmp) && !ExportNeedsOpaque(ImageFormat::Png));
    Image t(Size{2, 1}, MakeColor(0, 0, 0, 0));
    t.SetPixel(Point{1, 0}, MakeColor(255, 0, 0, 128));
    FlattenOnWhite(t);
    CHECK(t.GetPixel(Point{0, 0}).argb == 0xFFFFFFFFu);
    CHECK(Alpha(t.GetPixel(Point{1, 0})) == 255 && Red(t.GetPixel(Point{1, 0})) == 255 &&
          std::abs(static_cast<int>(Green(t.GetPixel(Point{1, 0}))) - 127) <= 1);
    CHECK(std::wstring(ExportExtension(ImageFormat::Jpeg)) == L".jpg" && std::wstring(ExportExtension(ImageFormat::Tiff)) == L".tif");
}

static void TestLayerGeometryFill() {
    Image upper(Size{10, 10}, MakeColor(0, 0, 0, 0));
    upper.FillRect(Rect{3, 3, 4, 4}, MakeColor(0, 255, 0));
    {
        const UncoveredFillScope clear(MakeColor(0, 0, 0, 0));
        upper.ResizeCanvas(Size{20, 10}, MakeColor(255, 255, 255));
        CHECK((upper.GetPixel(Point{15, 5}).argb >> 24) == 0);
        upper.HorizontalSkew(20);
        CHECK((upper.GetPixel(Point{19, 0}).argb >> 24) == 0 || (upper.GetPixel(Point{0, 0}).argb >> 24) == 0);
        upper.Rotate(0.5);
        CHECK((upper.GetPixel(Point{0, 0}).argb >> 24) == 0);
    }
    Image plain(Size{4, 4}, MakeColor(1, 2, 3));
    plain.ResizeCanvas(Size{8, 4}, MakeColor(255, 255, 255));
    CHECK(plain.GetPixel(Point{6, 1}).argb == MakeColor(255, 255, 255).argb);   // scope has ended
    Image dot(Size{4, 4}, MakeColor(0, 0, 0, 0));
    dot.FillRect(Rect{1, 1, 2, 2}, MakeColor(0, 255, 0));
    dot.Resize(Size{16, 16}, ResizeMode::Bilinear, ResizeDirection::Both);
    bool darkened = false;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            const Color p = dot.GetPixel(Point{x, y});
            if ((p.argb >> 24) != 0 && ((p.argb >> 8) & 0xFF) != 255) darkened = true;
        }
    CHECK(!darkened);
}

static void TestAdvancedMode() {
    // Docks exist only in Advanced mode; Easy keeps the Paint 11 shape.
    CHECK(AdvancedLeftDockWidth(EditorMode::Easy) == 0);
    CHECK(AdvancedRightDockWidth(EditorMode::Easy) == 0);
    CHECK(!DockedPanelsVisible(EditorMode::Easy));
    CHECK(AdvancedLeftDockWidth(EditorMode::Advanced) == kAdvancedLeftDockWidth);
    CHECK(AdvancedRightDockWidth(EditorMode::Advanced) == kAdvancedRightDockWidth);
    CHECK(AdvancedLeftDockWidth(EditorMode::Advanced) > 0);
    CHECK(AdvancedRightDockWidth(EditorMode::Advanced) > 0);
    CHECK(DockedPanelsVisible(EditorMode::Advanced));
    // Only the Home tab's Tools group is hidden in Advanced mode — the
    // ribbon itself (tabs, all other groups) is identical in both modes.
    CHECK(RibbonToolsGroupVisible(EditorMode::Easy));
    CHECK(!RibbonToolsGroupVisible(EditorMode::Advanced));
    // Palette: 18 tools, each exactly once, all existing tool command ids.
    const auto ids = AdvancedPaletteCommandIds();
    CHECK(ids.size() == kAdvancedPaletteCount);
    for (int id : ids) {
        CHECK(id >= 800 && id <= 818);
        CHECK(IsAdvancedPaletteCommand(id));
        CHECK(AdvancedPaletteCommandAt(AdvancedPaletteIndexForCommand(id)) == id);
    }
    CHECK(AdvancedPaletteIndexForCommand(800) == 0);    // Select is first
    CHECK(AdvancedPaletteIndexForCommand(818) >= 0);    // Magic Select included
    CHECK(AdvancedPaletteIndexForCommand(999) == -1);
    CHECK(AdvancedPaletteIndexForCommand(700) == -1);   // brush ids are not palette ids
    CHECK(AdvancedPaletteCommandAt(-1) == -1);
    CHECK(AdvancedPaletteCommandAt(static_cast<int>(kAdvancedPaletteCount)) == -1);
    // Pan/scroll clamp used by the shell's ClampScroll (pan path itself is
    // untouched: scrollbars, wheel and View-mode drag keep working).
    CHECK(ClampScrollOffset(-5, 100) == 0);
    CHECK(ClampScrollOffset(0, 100) == 0);
    CHECK(ClampScrollOffset(40, 100) == 40);
    CHECK(ClampScrollOffset(100, 100) == 100);
    CHECK(ClampScrollOffset(250, 100) == 100);
    CHECK(ClampScrollOffset(10, 0) == 0);
}

static void TestLayerBlendOpacity() {
    using pr::LayerBlend;
    // Blend names cover all six modes, in cycle order.
    CHECK(std::string(LayerBlendName(LayerBlend::Normal)) == "Normal");
    CHECK(std::string(LayerBlendName(LayerBlend::Multiply)) == "Multiply");
    CHECK(std::string(LayerBlendName(LayerBlend::Screen)) == "Screen");
    CHECK(std::string(LayerBlendName(LayerBlend::Overlay)) == "Overlay");
    CHECK(std::string(LayerBlendName(LayerBlend::Darken)) == "Darken");
    CHECK(std::string(LayerBlendName(LayerBlend::Lighten)) == "Lighten");
    // Pure pixel blend: opacity 0 shows the destination, 100 the blend.
    const std::uint32_t white = MakeColor(255, 255, 255, 255).argb;
    const std::uint32_t red = MakeColor(255, 0, 0, 255).argb;
    CHECK(BlendLayerPixel(white, red, LayerBlend::Normal, 0) == white);
    CHECK(BlendLayerPixel(white, red, LayerBlend::Normal, 100) == red);
    // 50% opaque red over white is pink (255, ~128, ~128).
    const Color half = Color{BlendLayerPixel(white, red, LayerBlend::Normal, 50)};
    CHECK(Red(half) == 255 && std::abs(Green(half) - 128) <= 2 && std::abs(Blue(half) - 128) <= 2);
    // Multiply green over red is black; Screen red over green is yellow.
    CHECK(BlendLayerPixel(red, MakeColor(0, 255, 0, 255).argb, LayerBlend::Multiply, 100) ==
          MakeColor(0, 0, 0, 255).argb);
    CHECK(BlendLayerPixel(red, MakeColor(0, 255, 0, 255).argb, LayerBlend::Screen, 100) ==
          MakeColor(255, 255, 0, 255).argb);
    CHECK(BlendLayerPixel(red, MakeColor(0, 255, 0, 255).argb, LayerBlend::Darken, 100) ==
          MakeColor(0, 0, 0, 255).argb);
    CHECK(BlendLayerPixel(red, MakeColor(0, 255, 0, 255).argb, LayerBlend::Lighten, 100) ==
          MakeColor(255, 255, 0, 255).argb);
    // Blending against transparency is just the (opacity-scaled) source.
    CHECK(BlendLayerPixel(0u, red, LayerBlend::Multiply, 100) == red);
    CHECK(BlendLayerPixel(0u, red, LayerBlend::Multiply, 50) ==
          MakeColor(255, 0, 0, 127).argb);

    // Document-level: two layers, blend + opacity flow into the composite.
    auto live = pr::Image::Create(pr::Size{2, 2}, pr::MakeColor(255, 255, 255, 255));
    LayerDoc doc;
    CHECK(doc.Blend(0) == LayerBlend::Normal && doc.Opacity(0) == 100);
    doc.Add(live);  // transparent layer 2 above, active
    live->FillRect(Rect{0, 0, 2, 2}, pr::MakeColor(255, 0, 0, 255));
    doc.SetOpacity(1, 50);
    auto flat = doc.Composite(*live);
    const Color c = flat->GetPixel(pr::Point{0, 0});
    CHECK(Red(c) == 255 && std::abs(Green(c) - 128) <= 2 && std::abs(Blue(c) - 128) <= 2);
    doc.SetOpacity(1, 0);
    flat = doc.Composite(*live);
    CHECK(flat->GetPixel(pr::Point{0, 0}).argb == white);  // fully transparent layer
    doc.SetOpacity(1, 100);
    doc.SetBlend(1, LayerBlend::Multiply);
    // Multiply red over white is red; over a blue base it is black.
    doc.Select(0, live);
    live->FillRect(Rect{0, 0, 2, 2}, pr::MakeColor(0, 0, 255, 255));
    doc.Select(1, live);
    flat = doc.Composite(*live);
    CHECK(flat->GetPixel(pr::Point{0, 0}).argb == MakeColor(0, 0, 0, 255).argb);
    // Opacity clamps; blend/opacity changes invalidate the composite cache.
    const auto sigBefore = doc.Signature(*live);
    doc.SetOpacity(1, 150);
    CHECK(doc.Opacity(1) == 100);
    doc.SetOpacity(1, -20);
    CHECK(doc.Opacity(1) == 0);
    CHECK(doc.Signature(*live) != sigBefore);
    doc.SetOpacity(1, 100);
    doc.SetBlend(1, LayerBlend::Screen);
    CHECK(doc.Blend(1) == LayerBlend::Screen && doc.Signature(*live) != sigBefore);
    // Duplicate copies blend/opacity; MergeDown honours them.
    doc.Duplicate(live);
    CHECK(doc.Count() == 3 && doc.Blend(2) == LayerBlend::Screen && doc.Opacity(2) == 100);
    CHECK(doc.MergeDown(live) && doc.Count() == 2);
    flat = doc.Composite(*live);
    // Screen red over blue is magenta (255, 0, 255).
    CHECK(flat->GetPixel(pr::Point{0, 0}).argb == MakeColor(255, 0, 255, 255).argb);
    // SetAll round-trips blend/opacity; short lists default to Normal/100.
    std::vector<std::unique_ptr<pr::Image>> images;
    images.push_back(pr::Image::Create(pr::Size{1, 1}, pr::MakeColor(10, 20, 30, 255)));
    images.push_back(pr::Image::Create(pr::Size{1, 1}, pr::MakeColor(40, 50, 60, 255)));
    LayerDoc doc2;
    doc2.SetAll(std::move(images), {"A", "B"}, {true, true}, 1, live,
                {LayerBlend::Overlay}, {25});
    CHECK(doc2.Blend(0) == LayerBlend::Overlay && doc2.Opacity(0) == 25);
    CHECK(doc2.Blend(1) == LayerBlend::Normal && doc2.Opacity(1) == 100);
}

static void TestBorderLayers() {
    // Single picture: the ring is the frame colour, content is unchanged at the offset.
    Image one(Size{4, 3}, MakeColor(10, 20, 30, 255));
    AddBorder(one, 2, MakeColor(200, 0, 0, 255));
    CHECK(one.width() == 8 && one.height() == 7);
    CHECK(one.GetPixel(Point{0, 0}).argb == MakeColor(200, 0, 0, 255).argb);
    CHECK(one.GetPixel(Point{2, 2}).argb == MakeColor(10, 20, 30, 255).argb);
    // Layered: every layer grows, only the bottom layer paints the ring,
    // upper layers stay see-through, and a mask grows too.
    auto live = Image::Create(Size{4, 3}, MakeColor(0, 128, 0, 255));
    LayerDoc doc;
    doc.Add(live);   // layer 2 (active), transparent
    live->FillRect(Rect{0, 0, 4, 3}, MakeColor(0, 0, 255, 255));
    doc.AddMask(nullptr, live);   // white mask on layer 2
    CHECK(doc.BeginMaskEdit(live));
    live->FillRect(Rect{0, 0, 4, 3}, MakeColor(0, 0, 0, 255));
    CHECK(doc.EndMaskEdit(live));
    const Size before = live->size();
    AddBorderToLayers(doc, *live, 2, MakeColor(200, 0, 0, 255));
    CHECK(live->width() == 8 && live->height() == 7);
    // Bottom layer: red ring, green content moved inwards.
    doc.Select(0, live);
    CHECK(live->GetPixel(Point{0, 0}).argb == MakeColor(200, 0, 0, 255).argb);
    CHECK(live->GetPixel(Point{2, 2}).argb == MakeColor(0, 128, 0, 255).argb);
    doc.Select(1, live);
    // Upper layer: see-through ring, blue content moved inwards.
    CHECK(Alpha(live->GetPixel(Point{0, 0})) == 0);
    CHECK(live->GetPixel(Point{2, 2}).argb == MakeColor(0, 0, 255, 255).argb);
    // The mask grew too (still fully black over the old area, see-through ring).
    CHECK(doc.BeginMaskEdit(live));
    CHECK(live->width() == 8 && live->height() == 7);
    CHECK(live->GetPixel(Point{2, 2}).argb == MakeColor(0, 0, 0, 255).argb);
    CHECK(Alpha(live->GetPixel(Point{0, 0})) == 0);
    CHECK(doc.EndMaskEdit(live));
    // The preview undo crops every image back to the exact original pixels.
    RemoveBorderFromLayers(doc, *live, 2, before);
    CHECK(live->width() == 4 && live->height() == 3);
    CHECK(live->GetPixel(Point{0, 0}).argb == MakeColor(0, 0, 255, 255).argb);
}

static void TestLayerProjectBlendRoundTrip() {
    // .prproj v2 persists blend/opacity; a hand-built v1 file still loads
    // as Normal / 100% (backwards compatibility for old projects).
    const std::filesystem::path dir = std::filesystem::temp_directory_path();
    std::error_code ec;
    LayerStack stack(Size{2, 2});
    auto base = Image::Create(Size{2, 2}, palette::Blue());
    stack.InsertLayer(std::move(base), "Base");
    auto top = Image::Create(Size{2, 2}, palette::Red());
    stack.InsertLayer(std::move(top), "Top");
    stack.Layers()[1].Metadata().blend = static_cast<int>(LayerBlend::Multiply);
    stack.Layers()[1].Metadata().opacity = 50;
    const std::string path = (dir / "pr_adv_blend.prproj").string();
    CHECK(SaveProject(stack, path));
    auto loaded = LoadProject(path);
    CHECK(loaded != nullptr);
    if (loaded) {
        CHECK(loaded->Layers().size() == 2);
        CHECK(loaded->Layers()[0].Metadata().blend == 0);
        CHECK(loaded->Layers()[0].Metadata().opacity == 100);
        CHECK(loaded->Layers()[1].Metadata().blend == static_cast<int>(LayerBlend::Multiply));
        CHECK(loaded->Layers()[1].Metadata().opacity == 50);
    }
    std::filesystem::remove(path, ec);
    // v1 file: same layout as TestProjectMalformed's validHeader, one layer.
    std::vector<std::uint8_t> b{'P', 'R', 'P', 'R', 'O', 'J', '1', 0};
    auto put32 = [](std::vector<std::uint8_t>& v, std::uint32_t x) {
        for (int i = 0; i < 4; ++i) v.push_back(static_cast<std::uint8_t>((x >> (8 * i)) & 0xFFu));
    };
    put32(b, 1); put32(b, 1); put32(b, 0xFFFFFFFFu); b.push_back(1);
    put32(b, 9600); put32(b, 9600); put32(b, 1);  // 1 layer
    put32(b, 1); b.push_back('L'); b.push_back(1);  // name "L", visible
    put32(b, 0xFF0000FFu);                          // one blue pixel, no blend bytes (v1)
    const std::filesystem::path v1path = dir / "pr_adv_v1.prproj";
    { std::ofstream out(v1path, std::ios::binary); out.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size())); }
    auto v1 = LoadProject(v1path);
    CHECK(v1 != nullptr);
    if (v1) {
        CHECK(v1->Layers().size() == 1);
        CHECK(v1->Layers()[0].Metadata().blend == 0);
        CHECK(v1->Layers()[0].Metadata().opacity == 100);
    }
    std::filesystem::remove(v1path, ec);
    // v2 file with an out-of-range blend is rejected, like any corrupt header.
    std::vector<std::uint8_t> bad{'P', 'R', 'P', 'R', 'O', 'J', '2', 0};
    put32(bad, 1); put32(bad, 1); put32(bad, 0xFFFFFFFFu); bad.push_back(1);
    put32(bad, 9600); put32(bad, 9600); put32(bad, 1);
    put32(bad, 1); bad.push_back('L'); bad.push_back(1);
    put32(bad, 99); put32(bad, 50);  // blend 99: invalid
    put32(bad, 0xFF0000FFu);
    const std::filesystem::path badpath = dir / "pr_adv_badblend.prproj";
    { std::ofstream out(badpath, std::ios::binary); out.write(reinterpret_cast<const char*>(bad.data()), static_cast<std::streamsize>(bad.size())); }
    CHECK(LoadProject(badpath) == nullptr);
    std::filesystem::remove(badpath, ec);
}

static void TestHistoryJump() {
    // The history panel's click-to-jump is COperationStock::JumpTo: position
    // is the number of edits the document is at (0 = untouched).
    auto image = Image::Create(Size{4, 4}, palette::White());
    COperationStock stock;
    stock.Commit(MakeFillRectOperation(*image, Rect{0, 0, 2, 2}, palette::Red()));
    stock.Commit(MakeFillRectOperation(*image, Rect{2, 0, 2, 2}, palette::Green()));
    stock.Commit(MakeFillRectOperation(*image, Rect{0, 2, 2, 2}, palette::Blue()));
    CHECK(stock.UndoCount() == 3 && stock.RedoCount() == 0);
    CHECK(image->GetPixel(Point{0, 0}).argb == palette::Red().argb);
    CHECK(image->GetPixel(Point{2, 0}).argb == palette::Green().argb);
    CHECK(image->GetPixel(Point{0, 2}).argb == palette::Blue().argb);
    CHECK(stock.JumpTo(*image, 1));  // back to after the first edit only
    CHECK(stock.UndoCount() == 1 && stock.RedoCount() == 2);
    CHECK(image->GetPixel(Point{0, 0}).argb == palette::Red().argb);
    CHECK(image->GetPixel(Point{2, 0}).argb == palette::White().argb);
    CHECK(image->GetPixel(Point{0, 2}).argb == palette::White().argb);
    CHECK(stock.JumpTo(*image, 0));  // untouched document
    CHECK(image->GetPixel(Point{0, 0}).argb == palette::White().argb);
    CHECK(stock.JumpTo(*image, 3));  // forward again to the latest edit
    CHECK(stock.UndoCount() == 3 && stock.RedoCount() == 0);
    CHECK(image->GetPixel(Point{0, 2}).argb == palette::Blue().argb);
    CHECK(!stock.JumpTo(*image, 4));  // out of range: no change
    CHECK(stock.UndoCount() == 3);
    CHECK(!stock.JumpTo(*image, 99));
}

static void TestSelectAndPanPreserved() {
    // What Advanced mode must NOT change: the Select tool drags a rectangle
    // (fast, direct, no dialog) and panning is a clamped scroll offset.
    // These are the behaviours the user values most; the dock layout only
    // moves where the canvas sits, never how selection/pan work.
    auto image = Image::Create(Size{20, 20});
    COperationStock stock;
    CAttributeStore attributes;
    ToolContext context{*image, stock, attributes, palette::Red(), palette::White()};
    auto select = CreatePaintTool(context, PaintToolKind::Selection);
    select->OnStylusDown(Point{3, 4});
    select->OnStylusMove(Point{11, 9});
    select->OnStylusUp(Point{11, 9});
    const Rect r = select->SelectionRect();
    CHECK(r.x == 3 && r.y == 4 && r.w == 8 && r.h == 5);
    CHECK(select->SelectionRects().size() == 1);
    // Dragging backwards normalises to the same rectangle.
    select->OnStylusDown(Point{11, 9});
    select->OnStylusMove(Point{3, 4});
    select->OnStylusUp(Point{3, 4});
    const Rect r2 = select->SelectionRect();
    CHECK(r2.x == 3 && r2.y == 4 && r2.w == 8 && r2.h == 5);
    // A click without a drag is not a selection (no accidental lift).
    select->OnStylusDown(Point{5, 5});
    select->OnStylusUp(Point{5, 5});
    CHECK(select->SelectionRect().w == 0 && select->SelectionRect().h == 0);
    // The palette (the Advanced-mode home for tools) contains Select and
    // the Magnifier, so both stay one click away in Advanced mode.
    CHECK(IsAdvancedPaletteCommand(800));  // Select
    CHECK(IsAdvancedPaletteCommand(805));  // Magnifier / zoom (pan while zoomed)
    // Pan bounds: a zoomed canvas can scroll, but never past its edges.
    CHECK(ClampScrollOffset(0, 400) == 0);
    CHECK(ClampScrollOffset(399, 400) == 399);
    CHECK(ClampScrollOffset(401, 400) == 400);
}

static void TestPsd() {
    using Bytes = std::vector<std::uint8_t>;
    auto u16 = [](Bytes& b, unsigned v) { b.push_back(static_cast<std::uint8_t>(v >> 8)); b.push_back(static_cast<std::uint8_t>(v & 0xFF)); };
    auto u32 = [](Bytes& b, unsigned v) { for (int s = 24; s >= 0; s -= 8) b.push_back(static_cast<std::uint8_t>((v >> s) & 0xFF)); };
    auto header = [&](Bytes& b, unsigned channels, unsigned h, unsigned w, unsigned mode) {
        b.insert(b.end(), {'8', 'B', 'P', 'S'});
        u16(b, 1);
        for (int i = 0; i < 6; ++i) b.push_back(0);
        u16(b, channels); u32(b, h); u32(b, w); u16(b, 8); u16(b, mode);
        u32(b, 0); u32(b, 0); u32(b, 0);   // colour mode data, resources, layer info
    };

    // 3x2 RGB, raw: channel planes one after another, row by row.
    Bytes raw;
    header(raw, 3, 2, 3, 3);
    u16(raw, 0);   // compression: raw
    const std::uint8_t r[6] = {255, 0, 0, 0, 255, 0};
    const std::uint8_t g[6] = {10, 20, 30, 40, 50, 60};
    const std::uint8_t bch[6] = {1, 2, 3, 4, 5, 6};
    for (std::uint8_t v : r) raw.push_back(v);
    for (std::uint8_t v : g) raw.push_back(v);
    for (std::uint8_t v : bch) raw.push_back(v);
    CHECK(LooksLikePsd(raw));
    auto img = DecodePsd(raw);
    CHECK(img && img->width() == 3 && img->height() == 2);
    if (img) {
        CHECK(Red(img->GetPixel(Point{0, 0})) == 255 && Green(img->GetPixel(Point{0, 0})) == 10 &&
              Blue(img->GetPixel(Point{0, 0})) == 1);
        CHECK(Red(img->GetPixel(Point{1, 1})) == 255 && Green(img->GetPixel(Point{1, 1})) == 50);
        CHECK(Alpha(img->GetPixel(Point{2, 0})) == 255);
    }

    // 3x2 grey with alpha, RLE: one PackBits literal run per row.
    Bytes rle;
    header(rle, 2, 2, 3, 1);
    u16(rle, 1);   // compression: RLE
    for (int i = 0; i < 2 * 2; ++i) u16(rle, 4);   // 4 bytes per compressed row: ctrl 2 + 3 values
    auto literalRow = [&](Bytes& out, std::uint8_t a, std::uint8_t b, std::uint8_t c) {
        out.push_back(2); out.push_back(a); out.push_back(b); out.push_back(c);
    };
    literalRow(rle, 10, 20, 30); literalRow(rle, 40, 50, 60);   // grey rows
    literalRow(rle, 128, 200, 255); literalRow(rle, 255, 255, 0);   // alpha rows
    auto grey = DecodePsd(rle);
    CHECK(grey && grey->width() == 3 && grey->height() == 2);
    if (grey) {
        CHECK(Red(grey->GetPixel(Point{2, 0})) == 30 && Green(grey->GetPixel(Point{2, 0})) == 30);
        CHECK(Alpha(grey->GetPixel(Point{1, 1})) == 255 && Alpha(grey->GetPixel(Point{2, 1})) == 0);
    }

    // Rejections: not a PSD, truncated.
    Bytes junk = {1, 2, 3, 4};
    CHECK(!LooksLikePsd(junk) && !DecodePsd(junk));
    Bytes cut = raw;
    cut.resize(30);
    CHECK(!DecodePsd(cut));
    CHECK(!DecodePsdLayers(raw));   // no layer section: caller uses the composite

    auto headerV = [&](Bytes& b, unsigned version, unsigned channels, unsigned h, unsigned w,
                       unsigned depth, unsigned mode, const Bytes& layerSection) {
        b.insert(b.end(), {'8', 'B', 'P', 'S'});
        u16(b, version);
        for (int i = 0; i < 6; ++i) b.push_back(0);
        u16(b, channels); u32(b, h); u32(b, w); u16(b, depth); u16(b, mode);
        u32(b, 0); u32(b, 0);   // colour mode data, resources
        if (version == 2) u32(b, 0);   // PSB layer/mask length is 8 bytes
        u32(b, static_cast<unsigned>(layerSection.size()));
        b.insert(b.end(), layerSection.begin(), layerSection.end());
    };

    // 16-bit RGB raw, 2x1: samples scale to 8-bit (0x8000 -> 128).
    {
        Bytes b;
        headerV(b, 1, 3, 1, 2, 16, 3, {});
        u16(b, 0);
        const unsigned planes[3][2] = {{0xFFFF, 0x8000}, {0x0000, 0x4000}, {0x1234, 0xFF00}};
        for (auto& plane : planes)
            for (unsigned v : plane) u16(b, v);
        auto img16 = DecodePsd(b);
        CHECK(img16 && img16->width() == 2);
        if (img16) {
            CHECK(Red(img16->GetPixel(Point{0, 0})) == 255 && Green(img16->GetPixel(Point{0, 0})) == 0 &&
                  Blue(img16->GetPixel(Point{0, 0})) == 0x12);
            CHECK(Red(img16->GetPixel(Point{1, 0})) == 128 && Green(img16->GetPixel(Point{1, 0})) == 64 &&
                  Blue(img16->GetPixel(Point{1, 0})) == 254);
        }
    }

    // 32-bit float RGB 2x1 (Photoshop HDR): raw and ZIP-with-prediction (bytes shuffled per row, then
    // differenced). Linear 1.0 / 0.5 / 0.25 / 2.0 become sRGB 255 / 188 / 137 / 255.
    {
        const float planes32[3][2] = {{1.0f, 0.5f}, {0.0f, 0.0f}, {0.25f, 2.0f}};
        Bytes b;
        headerV(b, 1, 3, 1, 2, 32, 3, {});
        u16(b, 0);
        for (auto& plane : planes32)
            for (float v : plane) {
                std::uint32_t bits;
                std::memcpy(&bits, &v, 4);
                u32(b, bits);
            }
        auto raw32 = DecodePsd(b);
        CHECK(raw32 && raw32->width() == 2);
        if (raw32) {
            CHECK(Red(raw32->GetPixel(Point{0, 0})) == 255 && Green(raw32->GetPixel(Point{0, 0})) == 0 &&
                  Blue(raw32->GetPixel(Point{0, 0})) == 137);
            CHECK(Red(raw32->GetPixel(Point{1, 0})) == 188 && Blue(raw32->GetPixel(Point{1, 0})) == 255);
        }
        const std::uint8_t pred32[] = {120, 156, 179, 103, 112, 108, 96, 64, 2, 118, 76, 14, 96, 62, 0, 28, 20, 2, 1};
        Bytes z;
        headerV(z, 1, 3, 1, 2, 32, 3, {});
        u16(z, 3);
        z.insert(z.end(), pred32, pred32 + sizeof(pred32));
        auto zip32 = DecodePsd(z);
        CHECK(zip32 && zip32->width() == 2);
        if (zip32) {
            CHECK(Red(zip32->GetPixel(Point{0, 0})) == 255 && Blue(zip32->GetPixel(Point{0, 0})) == 137);
            CHECK(Red(zip32->GetPixel(Point{1, 0})) == 188 && Blue(zip32->GetPixel(Point{1, 0})) == 255);
        }
    }

    // ZIP (2) and ZIP-with-prediction (3) composite, 4x2 RGB. Streams are
    // real zlib output (Python zlib.compress) over the planes / row diffs.
    {
        const std::uint8_t zipStream[] = {120,218,227,18,145,211,48,178,113,11,96,100,98,102,97,101,
                                          99,231,56,177,111,203,170,5,211,122,154,0,53,184,6,181};
        const std::uint8_t predStream[] = {120,218,227,226,226,226,50,2,98,70,32,96,5,226,19,223,
                                           190,125,91,0,196,0,42,4,7,177};
        for (int compression = 2; compression <= 3; ++compression) {
            Bytes b;
            headerV(b, 1, 3, 2, 4, 8, 3, {});
            u16(b, static_cast<unsigned>(compression));
            const std::uint8_t* stream = compression == 2 ? zipStream : predStream;
            const std::size_t streamSize = compression == 2 ? sizeof(zipStream) : sizeof(predStream);
            b.insert(b.end(), stream, stream + streamSize);
            auto imgZip = DecodePsd(b);
            CHECK(imgZip && imgZip->width() == 4 && imgZip->height() == 2);
            if (imgZip) {
                CHECK(imgZip->GetPixel(Point{0, 0}).argb == MakeColor(10, 1, 200).argb);
                CHECK(imgZip->GetPixel(Point{3, 1}).argb == MakeColor(80, 8, 130).argb);
            }
        }
    }

    // RLE composite with unequal row lengths: counts are channel-major
    // (all rows of R, then G, then B), matching the planar data order.
    {
        Bytes b;
        headerV(b, 1, 3, 2, 3, 8, 3, {});
        u16(b, 1);
        // R rows: literal 3 (4 bytes), run of 3 (2 bytes). G: run, literal. B: literal, literal.
        const unsigned counts[6] = {4, 2, 2, 4, 4, 4};
        for (unsigned n : counts) u16(b, n);
        const std::uint8_t data[] = {2, 10, 20, 30, 254, 99,        // R
                                     254, 7, 2, 1, 2, 3,             // G
                                     2, 200, 201, 202, 2, 203, 204, 205};   // B
        b.insert(b.end(), data, data + sizeof(data));
        auto imgRle = DecodePsd(b);
        CHECK(imgRle != nullptr);
        if (imgRle) {
            CHECK(imgRle->GetPixel(Point{0, 0}).argb == MakeColor(10, 7, 200).argb);
            CHECK(imgRle->GetPixel(Point{2, 0}).argb == MakeColor(30, 7, 202).argb);
            CHECK(imgRle->GetPixel(Point{1, 1}).argb == MakeColor(99, 2, 204).argb);
        }
    }

    // PSB composite: raw and RLE (u32 row counts).
    {
        Bytes b;
        headerV(b, 2, 3, 1, 2, 8, 3, {});
        u16(b, 0);
        const std::uint8_t planes[] = {255, 0, 10, 20, 1, 2};
        b.insert(b.end(), planes, planes + sizeof(planes));
        auto imgPsb = DecodePsd(b);
        CHECK(imgPsb && imgPsb->GetPixel(Point{0, 0}).argb == MakeColor(255, 10, 1).argb);
        Bytes r;
        headerV(r, 2, 1, 2, 3, 8, 1, {});
        u16(r, 1);
        u32(r, 4); u32(r, 2);   // row counts are 4 bytes in PSB
        const std::uint8_t rows[] = {2, 10, 20, 30, 254, 77};
        r.insert(r.end(), rows, rows + sizeof(rows));
        auto greyPsb = DecodePsd(r);
        CHECK(greyPsb && Red(greyPsb->GetPixel(Point{2, 0})) == 30 &&
              Red(greyPsb->GetPixel(Point{1, 1})) == 77);
    }

    // Layered PSD: 4x3 canvas, full-canvas base + offset 2x2 top layer
    // (multiply, 50% opacity, hidden, Unicode name wins).
    auto buildLayered = [&](unsigned version) {
        Bytes layerInfo;
        u16(layerInfo, static_cast<unsigned>(-2) & 0xFFFF);   // 2 layers, alpha is transparency
        struct Chan { int id; Bytes data; };   // data includes compression code
        auto record = [&](int top, int left, int bottom, int right,
                          const std::vector<Chan>& chans, const char* blendKey,
                          unsigned opacity, unsigned flags, const std::string& name,
                          const std::string& unicodeName) {
            u32(layerInfo, static_cast<unsigned>(top));
            u32(layerInfo, static_cast<unsigned>(left));
            u32(layerInfo, static_cast<unsigned>(bottom));
            u32(layerInfo, static_cast<unsigned>(right));
            u16(layerInfo, static_cast<unsigned>(chans.size()));
            for (const Chan& c : chans) {
                u16(layerInfo, static_cast<unsigned>(c.id) & 0xFFFF);
                if (version == 2) u32(layerInfo, 0);   // PSB channel length is 8 bytes
                u32(layerInfo, static_cast<unsigned>(c.data.size()));
            }
            layerInfo.insert(layerInfo.end(), {'8', 'B', 'I', 'M'});
            for (int i = 0; i < 4; ++i) layerInfo.push_back(static_cast<std::uint8_t>(blendKey[i]));
            layerInfo.push_back(static_cast<std::uint8_t>(opacity));
            layerInfo.push_back(0);   // clipping
            layerInfo.push_back(static_cast<std::uint8_t>(flags));
            layerInfo.push_back(0);   // filler
            Bytes extra;
            u32(extra, 0);   // layer mask data
            u32(extra, 0);   // blending ranges
            extra.push_back(static_cast<std::uint8_t>(name.size()));
            extra.insert(extra.end(), name.begin(), name.end());
            const std::size_t namePad = (4 - (name.size() + 1) % 4) % 4;
            for (std::size_t i = 0; i < namePad; ++i) extra.push_back(0);
            if (!unicodeName.empty()) {
                extra.insert(extra.end(), {'8', 'B', 'I', 'M', 'l', 'u', 'n', 'i'});
                u32(extra, static_cast<unsigned>(4 + unicodeName.size() * 2));
                u32(extra, static_cast<unsigned>(unicodeName.size()));
                for (char ch : unicodeName) u16(extra, static_cast<unsigned>(ch));
            }
            u32(layerInfo, static_cast<unsigned>(extra.size()));
            layerInfo.insert(layerInfo.end(), extra.begin(), extra.end());
        };
        auto rawChan = [&](int id, std::vector<std::uint8_t> plane) {
            Bytes data;
            u16(data, 0);   // raw
            data.insert(data.end(), plane.begin(), plane.end());
            return Chan{id, data};
        };
        // Base 4x3: R=30 G=20 B=10 A=255 everywhere.
        std::vector<Chan> base = {rawChan(0, std::vector<std::uint8_t>(12, 30)),
                                  rawChan(1, std::vector<std::uint8_t>(12, 20)),
                                  rawChan(2, std::vector<std::uint8_t>(12, 10)),
                                  rawChan(-1, std::vector<std::uint8_t>(12, 255))};
        // Top 2x2 at (1,1): RLE red rows, raw green/blue/alpha.
        Bytes redRle;
        u16(redRle, 1);
        if (version == 2) { u32(redRle, 2); u32(redRle, 3); }   // PSB row counts are u32
        else { u16(redRle, 2); u16(redRle, 3); }
        redRle.push_back(255); redRle.push_back(200);   // run of 2
        redRle.push_back(1); redRle.push_back(201); redRle.push_back(202);
        std::vector<Chan> top = {Chan{0, redRle}, rawChan(1, {100, 100, 100, 100}),
                                 rawChan(2, {50, 50, 50, 50}), rawChan(-1, {255, 255, 128, 255})};
        record(0, 0, 3, 4, base, "norm", 255, 0x08, "Base", "");
        record(1, 1, 3, 3, top, "mul ", 128, 0x0A, "Top", "TopU");
        for (const Chan& c : base) layerInfo.insert(layerInfo.end(), c.data.begin(), c.data.end());
        for (const Chan& c : top) layerInfo.insert(layerInfo.end(), c.data.begin(), c.data.end());
        Bytes section;
        if (version == 2) u32(section, 0);
        u32(section, static_cast<unsigned>(layerInfo.size()));
        section.insert(section.end(), layerInfo.begin(), layerInfo.end());
        Bytes b;
        headerV(b, version, 3, 3, 4, 8, 3, section);
        u16(b, 0);   // composite: raw planes
        for (int i = 0; i < 36; ++i) b.push_back(9);
        return b;
    };
    for (unsigned version : {1u, 2u}) {
        const Bytes layered = buildLayered(version);
        auto stack = DecodePsdLayers(layered);
        CHECK(stack != nullptr && stack->Layers().size() == 2);
        if (stack && stack->Layers().size() == 2) {
            CHECK(stack->size().w == 4 && stack->size().h == 3);
            CHECK(stack->Layers()[0].Metadata().name == "Base");
            CHECK(stack->Layers()[0].Metadata().visible &&
                  stack->Layers()[0].Metadata().opacity == 100 &&
                  stack->Layers()[0].Metadata().blend == 0);
            CHECK(stack->Layers()[0].Bitmap().GetPixel(Point{3, 2}).argb == MakeColor(30, 20, 10).argb);
            CHECK(stack->Layers()[1].Metadata().name == "TopU");
            CHECK(!stack->Layers()[1].Metadata().visible);
            CHECK(stack->Layers()[1].Metadata().opacity == 50);
            CHECK(stack->Layers()[1].Metadata().blend == 1);   // multiply
            CHECK(stack->Layers()[1].Bitmap().GetPixel(Point{0, 0}).argb == 0);
            CHECK(stack->Layers()[1].Bitmap().GetPixel(Point{1, 1}).argb == MakeColor(200, 100, 50).argb);
            CHECK(stack->Layers()[1].Bitmap().GetPixel(Point{2, 2}).argb == MakeColor(202, 100, 50).argb);
            CHECK(Alpha(stack->Layers()[1].Bitmap().GetPixel(Point{1, 2})) == 128);
        }
        // The composite still decodes from the same file.
        auto composite = DecodePsd(layered);
        CHECK(composite && composite->GetPixel(Point{0, 0}).argb == MakeColor(9, 9, 9).argb);
        // Truncating inside the layer section rejects the stack whole.
        Bytes truncated = layered;
        truncated.resize(layered.size() - 40);
        CHECK(!DecodePsdLayers(truncated));
    }
}

static void TestUncurve() {
    // A column ramp: after the uncurve, output column c reads the curved source position.
    Image ramp(Size{200, 40});
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 200; ++x)
            ramp.SetPixel(Point{x, y}, MakeColor(x * 255 / 199, 0, 0, 255));
    Image untouched(ramp);
    CHECK(!UncurvePage(untouched, 0, SpineSide::Left));   // curve 0 changes nothing
    CHECK(Red(untouched.GetPixel(Point{100, 20})) == Red(ramp.GetPixel(Point{100, 20})));

    // Spine on the left: squeezed near x=0, expanded at the outer edge.
    Image left(ramp);
    CHECK(UncurvePage(left, 50, SpineSide::Left));
    const double k = 0.009 * 50;
    auto expected = [&](int c) {
        const double t = (c + 0.5) / 200.0;
        return ((1 - k) * t + k * t * t) * 200.0 - 0.5;
    };
    CHECK(std::abs(Red(left.GetPixel(Point{100, 20})) - expected(100) * 255 / 199) <= 3);
    // Two pixels in from the spine the source is compressed ...
    CHECK(Red(left.GetPixel(Point{2, 20})) < Red(ramp.GetPixel(Point{2, 20})) + 4);
    CHECK(Red(left.GetPixel(Point{2, 20})) <= 4);
    // ... and the outer edge is unchanged.
    CHECK(Red(left.GetPixel(Point{199, 20})) == Red(ramp.GetPixel(Point{199, 20})));

    // Mirrored spine: the compression is on the right edge (the outer left edge is unchanged).
    Image right(ramp);
    CHECK(UncurvePage(right, 50, SpineSide::Right));
    CHECK(Red(right.GetPixel(Point{0, 20})) == Red(ramp.GetPixel(Point{0, 20})));
    {
        const double t = 100.5 / 200.0;
        const double s = 1.0 - ((1 - k) * (1 - t) + k * (1 - t) * (1 - t));
        CHECK(std::abs(Red(right.GetPixel(Point{100, 20})) - (s * 200.0 - 0.5) * 255 / 199) <= 3);
    }

    // Vertical orientation runs and keeps alpha.
    Image top(ramp);
    CHECK(UncurvePage(top, 50, SpineSide::Top));
    CHECK(Alpha(top.GetPixel(Point{10, 20})) == 255);

    // Recordable round trip: the replayed step bends exactly like the direct call.
    Step st = Step{};
    st.kind = StepKind::Uncurve;
    st.p[0] = 40; st.p[1] = 0;   // spine left
    std::vector<Step> back;
    CHECK(StepsFromText(StepsToText({st}), back) && back.size() == 1);
    if (back.size() == 1) {
        Image r(ramp);
        CHECK(ApplyStep(r, back[0], nullptr));
        const double kk = 0.009 * 40;
        const double t = 100.5 / 200.0;
        const double exp = (((1 - kk) * t + kk * t * t) * 200.0 - 0.5) * 255 / 199;
        CHECK(std::abs(Red(r.GetPixel(Point{100, 20})) - exp) <= 3);
    }
}

static void TestPhotoFixes() {
    // Levels: the black and white points hit the ends, alpha stays.
    Image img(Size{4, 1}, MakeColor(100, 100, 100));
    img.SetPixel(Point{1, 0}, MakeColor(50, 50, 50));
    img.SetPixel(Point{2, 0}, MakeColor(200, 200, 200));
    img.SetPixel(Point{3, 0}, MakeColor(100, 100, 100, 7));
    ApplyLevels(img, 50, 100, 200);
    CHECK(Red(img.GetPixel(Point{1, 0})) == 0);
    CHECK(Red(img.GetPixel(Point{2, 0})) == 255);
    CHECK(Red(img.GetPixel(Point{0, 0})) == 85);
    CHECK(Alpha(img.GetPixel(Point{3, 0})) == 7);
    ApplyLevels(img, 0, 200, 255);
    CHECK(Red(img.GetPixel(Point{0, 0})) > 85);

    // Auto fix widens a washed-out picture and leaves a flat one alone.
    Image dull(Size{100, 10}, MakeColor(90, 90, 90));
    dull.FillRect(Rect{50, 0, 50, 10}, MakeColor(160, 160, 160));
    AutoFix(dull);
    CHECK(Red(dull.GetPixel(Point{10, 5})) < 5);
    CHECK(Red(dull.GetPixel(Point{90, 5})) > 250);
    Image flat(Size{8, 8}, MakeColor(120, 130, 140));
    AutoFix(flat);
    CHECK(flat.GetPixel(Point{0, 0}).argb == MakeColor(120, 130, 140).argb);

    // Hue / saturation / lightness.
    Image red(Size{1, 1}, MakeColor(255, 0, 0));
    AdjustHueSaturation(red, 120, 0, 0);
    CHECK(Green(red.GetPixel(Point{0, 0})) == 255 && Red(red.GetPixel(Point{0, 0})) == 0);
    AdjustHueSaturation(red, 0, -100, 0);
    CHECK(Red(red.GetPixel(Point{0, 0})) == Green(red.GetPixel(Point{0, 0})));
    AdjustHueSaturation(red, 0, 0, 100);
    CHECK(red.GetPixel(Point{0, 0}).argb == MakeColor(255, 255, 255).argb);

    // Straighten trims to a smaller picture of the same shape with no empty corners.
    Image tilted(Size{400, 200}, MakeColor(10, 20, 30));
    CHECK(!Straighten(tilted, 0.0));
    CHECK(Straighten(tilted, 5.0));
    CHECK(tilted.width() < 400 && tilted.height() < 200);
    CHECK(std::abs(tilted.width() - tilted.height() * 2) <= 2);
    CHECK(!tilted.HasTransparentPixels());
    CHECK(tilted.GetPixel(Point{0, 0}).argb == MakeColor(10, 20, 30).argb);

    // Page flattening: an upright rectangle is copied exactly.
    Image sheet(Size{60, 40}, MakeColor(0, 0, 0));
    sheet.FillRect(Rect{10, 5, 30, 20}, MakeColor(250, 250, 250));
    sheet.SetPixel(Point{12, 8}, MakeColor(200, 0, 0));
    Quad upright;
    upright.x = {10, 40, 40, 10};
    upright.y = {5, 5, 25, 25};
    CHECK(QuadIsUsable(upright));
    CHECK(FlattenPage(sheet, upright));
    CHECK(sheet.width() == 30 && sheet.height() == 20);
    CHECK(sheet.GetPixel(Point{2, 3}).argb == MakeColor(200, 0, 0).argb);
    CHECK(sheet.GetPixel(Point{0, 0}).argb == MakeColor(250, 250, 250).argb);
    Quad crossed;
    crossed.x = {0, 10, 0, 10};
    crossed.y = {0, 0, 10, 10};
    CHECK(!QuadIsUsable(crossed));

    // A page seen at an angle: corners are found, and the result is the page only,
    // with its dark top-left mark back in the top-left.
    Image photo(Size{300, 300}, MakeColor(40, 40, 40));
    const double px[4] = {70, 230, 270, 30}, py[4] = {40, 50, 260, 250};
    for (int y = 0; y < 300; ++y)
        for (int x = 0; x < 300; ++x) {
            bool inside = true;
            for (int i = 0; i < 4; ++i) {
                const int j = (i + 1) % 4;
                if ((px[j] - px[i]) * (y - py[i]) - (py[j] - py[i]) * (x - px[i]) < 0) inside = false;
            }
            if (inside) photo.SetPixel(Point{x, y}, MakeColor(240, 240, 240));
        }
    photo.FillRect(Rect{80, 60, 20, 20}, MakeColor(0, 0, 0));
    Quad page;
    CHECK(DetectPageCorners(photo, page));
    for (int i = 0; i < 4; ++i) CHECK(std::fabs(page.x[i] - px[i]) <= 4 && std::fabs(page.y[i] - py[i]) <= 4);
    CHECK(FlattenPage(photo, page));
    CHECK(Red(photo.GetPixel(Point{photo.width() - 4, 4})) > 200);
    CHECK(Red(photo.GetPixel(Point{4, photo.height() - 4})) > 200);
    CHECK(Red(photo.GetPixel(Point{photo.width() - 4, photo.height() - 4})) > 200);
    bool mark = false;
    for (int y = 0; y < photo.height() / 4; ++y)
        for (int x = 0; x < photo.width() / 4; ++x)
            if (Red(photo.GetPixel(Point{x, y})) < 60) mark = true;
    CHECK(mark);
    Image blank(Size{100, 100}, MakeColor(255, 255, 255));
    CHECK(!DetectPageCorners(blank, page));
}
static void TestZoom() {
    CHECK(400 * Zoom(0.25) == 100);
    CHECK(100 / Zoom(0.25) == 400);
    CHECK(399 / Zoom(4) == 99);
    CHECK(-3 / Zoom(4) == 0);
    CHECK(37 * Zoom(8) / Zoom(8) == 37);
    CHECK(ZoomedOut(Zoom(1)) == Zoom(0.5));
    CHECK(ZoomedOut(Zoom(0.125)) == Zoom(0.125));
    CHECK(ZoomedOut(Zoom(0.05)) == Zoom(0.05));
    CHECK(ZoomedIn(Zoom(0.3)) == Zoom(0.5));
    CHECK(ZoomedIn(Zoom(3)) == Zoom(4));
    CHECK(ZoomedIn(Zoom(16)) == Zoom(16));
    CHECK(ZoomStop(0) == Zoom(0.125) && ZoomStop(3) == Zoom(1) && ZoomStop(kZoomStopCount - 1) == Zoom(16));
    for (int i = 0; i < kZoomStopCount; ++i) CHECK(ZoomStopIndex(ZoomStop(i)) == i);
    const Zoom fit = ZoomToFit(4000, 3000, 1000, 600);
    CHECK(4000 * fit <= 1000 && 3000 * fit == 600);
    CHECK(ZoomToFit(100, 100, 1000, 650) == Zoom(6));
}
static void TestBatch() {
    BatchOptions o;
    CHECK(BatchSize(Size{4000, 3000}, o).w == 4000);
    o.resize = BatchResize::Percent; o.percent = 25;
    CHECK(BatchSize(Size{4000, 3000}, o).w == 1000 && BatchSize(Size{4000, 3000}, o).h == 750);
    o.resize = BatchResize::Fit; o.maxW = 1000; o.maxH = 1000;
    CHECK(BatchSize(Size{4000, 3000}, o).w == 1000 && BatchSize(Size{4000, 3000}, o).h == 750);
    CHECK(BatchSize(Size{3000, 4000}, o).w == 750 && BatchSize(Size{3000, 4000}, o).h == 1000);
    CHECK(BatchSize(Size{500, 400}, o).w == 500);   // never enlarged
    CHECK(BatchOutputFormat(ImageFormat::Bmp, o) == ImageFormat::Bmp);
    CHECK(BatchOutputFormat(ImageFormat::Unknown, o) == ImageFormat::Png);
    o.format = ImageFormat::Jpeg;
    CHECK(BatchOutputFormat(ImageFormat::Png, o) == ImageFormat::Jpeg);

    BatchOptions same;
    CHECK(BatchIsCopyOnly(ImageFormat::Jpeg, Size{100, 80}, same));
    CHECK(!BatchIsCopyOnly(ImageFormat::Png, Size{100, 80}, same));
    same.watermark = L"x";
    CHECK(!BatchIsCopyOnly(ImageFormat::Jpeg, Size{100, 80}, same));
    same.watermark.clear(); same.resize = BatchResize::Percent; same.percent = 50;
    CHECK(!BatchIsCopyOnly(ImageFormat::Jpeg, Size{100, 80}, same));
    same.resize = BatchResize::None; same.format = ImageFormat::Png;
    CHECK(!BatchIsCopyOnly(ImageFormat::Jpeg, Size{100, 80}, same));

    // Names: suffix, extension of the new format, and nothing is ever taken over.
    BatchOptions n;
    std::vector<std::wstring> taken;
    auto exists = [&](const std::wstring& p) { return std::find(taken.begin(), taken.end(), p) != taken.end(); };
    CHECK(BatchOutputPath(L"C:\\out\\", L"D:\\pics\\holiday.JPG", ImageFormat::Png, n, exists) == L"C:\\out\\holiday_edit.png");
    taken.push_back(L"C:\\out\\holiday_edit.png");
    CHECK(BatchOutputPath(L"C:\\out", L"D:\\pics\\holiday.JPG", ImageFormat::Png, n, exists) == L"C:\\out\\holiday_edit (2).png");
    taken.push_back(L"C:\\out\\holiday_edit (2).png");
    CHECK(BatchOutputPath(L"C:\\out", L"D:\\pics\\holiday.JPG", ImageFormat::Png, n, exists) == L"C:\\out\\holiday_edit (3).png");
    n.suffix.clear();
    CHECK(BatchOutputPath(L"C:\\out", L"holiday.png", ImageFormat::Jpeg, n, exists) == L"C:\\out\\holiday.jpg");

    // Scaling and marks.
    Image big(Size{400, 200}, MakeColor(10, 20, 30));
    auto shrunk = ScaleToSize(big, Size{100, 50});
    CHECK(shrunk->width() == 100 && shrunk->height() == 50 && shrunk->GetPixel(Point{50, 25}).argb == MakeColor(10, 20, 30).argb);
    CHECK(ScaleToSize(big, Size{800, 400})->width() == 400);   // never enlarged
    Image empty(Size{10, 10}, MakeColor(0, 0, 0, 0));
    CHECK(OpaqueBounds(empty).w == 0);
    empty.SetPixel(Point{3, 4}, MakeColor(1, 1, 1, 9));
    empty.SetPixel(Point{6, 7}, MakeColor(1, 1, 1, 255));
    const Rect ink = OpaqueBounds(empty);
    CHECK(ink.x == 3 && ink.y == 4 && ink.w == 4 && ink.h == 4);
    CHECK(MarkPosition(Size{100, 80}, Size{20, 10}, MarkPlace::BottomRight, 5).x == 75);
    CHECK(MarkPosition(Size{100, 80}, Size{20, 10}, MarkPlace::BottomRight, 5).y == 65);
    CHECK(MarkPosition(Size{100, 80}, Size{20, 10}, MarkPlace::TopLeft, 5).x == 5);
    CHECK(MarkPosition(Size{100, 80}, Size{20, 10}, MarkPlace::Center, 5).x == 40);
    CHECK(MarkPosition(Size{10, 10}, Size{50, 50}, MarkPlace::BottomRight, 5).x == 0);   // too big: stays on the picture
    Image page(Size{20, 20}, MakeColor(0, 0, 0));
    Image mark(Size{4, 4}, MakeColor(255, 255, 255));
    StampMark(page, mark, Point{2, 2}, 100);
    CHECK(page.GetPixel(Point{3, 3}).argb == MakeColor(255, 255, 255).argb && page.GetPixel(Point{1, 1}).argb == MakeColor(0, 0, 0).argb);
    StampMark(page, mark, Point{10, 10}, 50);
    CHECK(Red(page.GetPixel(Point{11, 11})) >= 126 && Red(page.GetPixel(Point{11, 11})) <= 129 && Alpha(page.GetPixel(Point{11, 11})) == 255);
    StampMark(page, mark, Point{18, 18}, 100);   // partly off the picture: clipped, no crash
    CHECK(Red(page.GetPixel(Point{19, 19})) == 255);
}
static void TestSteps() {
    std::vector<Step> steps;
    auto add = [&](StepKind k, int a = 0, int b = 0, int c = 0) { Step s; s.kind = k; s.p[0] = a; s.p[1] = b; s.p[2] = c; steps.push_back(s); };
    add(StepKind::AutoFix); add(StepKind::Levels, 10, 120, 240); add(StepKind::HueSat, -30, 5, -5); add(StepKind::Straighten, -25);
    add(StepKind::Effect, 408); add(StepKind::Invert); add(StepKind::FlipH); add(StepKind::FlipV); add(StepKind::Rotate, 3); add(StepKind::ResizePercent, 50);
    Step cr; cr.kind = StepKind::Crop; cr.p = {1, 2, 3, 4}; steps.push_back(cr);
    Step rz; rz.kind = StepKind::ResizePixels; rz.p = {640, 480}; steps.push_back(rz);
    Step adj; adj.kind = StepKind::Adjust; adj.p = {5, -6, 7, -8, 9, 10, 3, 80}; steps.push_back(adj);
    const std::string text = StepsToText(steps);
    std::vector<Step> back;
    CHECK(StepsFromText(text, back) && back.size() == steps.size());
    bool same = back.size() == steps.size();
    for (size_t i = 0; same && i < steps.size(); ++i) same = back[i].kind == steps[i].kind && StepsToText({back[i]}) == StepsToText({steps[i]});
    CHECK(same);
    CHECK(back.back().p[7] == 80 && back.back().p[4] == 9);
    std::vector<Step> junk;
    CHECK(!StepsFromText("autofix\nbogus 1\n", junk) && junk.empty());
    CHECK(!StepsFromText("levels 1 2\n", junk));
    CHECK(!StepsFromText("levels 1 2 3 4\n", junk));
    CHECK(!StepsFromText("rotate x\n", junk));
    CHECK(StepsFromText("", junk) && junk.empty());
    CHECK(StepsFromText("invert\r\n\r\nfliph\r\n", junk) && junk.size() == 2);

    // They really run, in order.
    Image img(Size{40, 20}, MakeColor(200, 100, 50));
    img.SetPixel(Point{0, 0}, MakeColor(1, 2, 3));
    std::vector<Step> run;
    Step flip; flip.kind = StepKind::FlipH; run.push_back(flip);
    Step inv; inv.kind = StepKind::Invert; run.push_back(inv);
    Step rot; rot.kind = StepKind::Rotate; rot.p[0] = 1; run.push_back(rot);
    CHECK(ApplySteps(img, run, nullptr));
    CHECK(img.width() == 20 && img.height() == 40);
    CHECK(img.GetPixel(Point{10, 10}).argb == MakeColor(55, 155, 205).argb);
    Step half; half.kind = StepKind::ResizePercent; half.p[0] = 50;
    CHECK(ApplyStep(img, half, nullptr) && img.width() == 10 && img.height() == 20);
    Step px; px.kind = StepKind::ResizePixels; px.p[0] = 20; px.p[1] = 30;
    CHECK(ApplyStep(img, px, nullptr) && img.width() == 20 && img.height() == 30);
    Step crop; crop.kind = StepKind::Crop; crop.p = {5, 10, 10, 15};
    CHECK(ApplyStep(img, crop, nullptr) && img.width() == 10 && img.height() == 15);
    Step badCrop; badCrop.kind = StepKind::Crop; badCrop.p = {5, 0, 10, 15};
    CHECK(!ApplyStep(img, badCrop, nullptr) && img.width() == 10 && img.height() == 15);   // does not fit: unchanged
    badCrop.p = {-1, 0, 5, 5};
    CHECK(!ApplyStep(img, badCrop, nullptr));
    Step badPx; badPx.kind = StepKind::ResizePixels; badPx.p[0] = 0; badPx.p[1] = 10;
    CHECK(!ApplyStep(img, badPx, nullptr) && img.width() == 10);
    CHECK(DescribeStep(crop).find(L"Crop") != std::wstring::npos);
    CHECK(DescribeStep(px).find(L"20 x 30") != std::wstring::npos);
    Step bad; bad.kind = StepKind::ResizePercent; bad.p[0] = 0;
    CHECK(!ApplyStep(img, bad, nullptr));
    bad.kind = StepKind::Rotate; bad.p[0] = 4;
    CHECK(!ApplyStep(img, bad, nullptr));
    Step fx; fx.kind = StepKind::Effect; fx.p[0] = 7;
    CHECK(!ApplyStep(img, fx, nullptr));
    int seen = -1;
    CHECK(ApplyStep(img, fx, [&](int id, Image&) { seen = id; return true; }) && seen == 7);
    Step lv; lv.kind = StepKind::Levels; lv.p = {50, 100, 200};
    Image ramp(Size{3, 1}, MakeColor(50, 50, 50));
    ramp.SetPixel(Point{2, 0}, MakeColor(200, 200, 200));
    CHECK(ApplyStep(ramp, lv, nullptr) && Red(ramp.GetPixel(Point{0, 0})) == 0 && Red(ramp.GetPixel(Point{2, 0})) == 255);
    CHECK(!DescribeStep(steps[1]).empty() && DescribeStep(steps[1]).find(L"1.20") != std::wstring::npos);

    BatchOptions o;
    CHECK(BatchIsCopyOnly(ImageFormat::Jpeg, Size{10, 10}, o));
    o.applySteps = true;
    CHECK(!BatchIsCopyOnly(ImageFormat::Jpeg, Size{10, 10}, o));
}

static void TestRobustnessSweeps() {
    // Session 262: the same truncation/corruption sweep .paint got in Session 261,
    // for the other untrusted-input parsers (PSD, BMP, .prproj), plus the specific
    // hostile headers the sweep design exposed. Every case must reject cleanly or
    // yield a bounded result -- never crash or allocate from header claims alone.
    const std::filesystem::path dir = std::filesystem::temp_directory_path();
    std::error_code ec;
    auto writeBytes = [&](const char* name, const std::vector<std::uint8_t>& bytes) {
        const std::filesystem::path path = dir / name;
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.close();
        return path;
    };
    auto readBytes = [&](const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)),
                                         std::istreambuf_iterator<char>());
    };

    // Format detection: 5-char extensions and short names.
    CHECK(DetectFormat(L"photo.jpeg") == ImageFormat::Jpeg);
    CHECK(DetectFormat(L"photo.JPEG") == ImageFormat::Jpeg);
    CHECK(DetectFormat(L"scan.tiff") == ImageFormat::Tiff);
    CHECK(DetectFormat(L"scan.tif") == ImageFormat::Tiff);
    CHECK(DetectFormat(L"jpeg") == ImageFormat::Unknown);
    CHECK(DetectFormat(L"x.jpg") == ImageFormat::Jpeg);
    CHECK(DetectFormat(L"a.psd") == ImageFormat::Psd);
    CHECK(DetectFormat(L"a.PSB") == ImageFormat::Psb);
    CHECK(DetectFormat(L"a.paint") == ImageFormat::Paint);
    CHECK(DetectFormat(L"a.webp") == ImageFormat::WebP);
    CHECK(DetectFormat(L"a.heic") == ImageFormat::Heif);
    CHECK(DetectFormat(L"a.jfif") == ImageFormat::Jpeg);
    CHECK(DetectFormat(L"a.dib") == ImageFormat::Bmp);
    CHECK(DetectFormat(L"paint") == ImageFormat::Unknown);

    // PSD: every truncation rejected; every single-byte corruption rejected or bounded.
    {
        std::vector<std::uint8_t> raw = {'8','B','P','S',0,1,0,0,0,0,0,0,0,3,
            0,0,0,2,0,0,0,3,0,8,0,3, 0,0,0,0,0,0,0,0,0,0,0,0, 0,0};
        for (int i = 0; i < 18; ++i) raw.push_back(static_cast<std::uint8_t>(i * 7));
        CHECK(DecodePsd(raw) != nullptr);
        bool truncOk = true;
        for (std::size_t n = 0; n < raw.size(); ++n)
            truncOk = truncOk && !DecodePsd(std::vector<std::uint8_t>(raw.begin(), raw.begin() + n));
        CHECK(truncOk);
        bool corruptOk = true;
        for (std::size_t i = 0; i < raw.size(); ++i) {
            auto bad = raw; bad[i] ^= 0xFF;
            auto img = DecodePsd(bad);
            corruptOk = corruptOk && (!img || (img->width() > 0 && img->height() > 0 &&
                static_cast<long long>(img->width()) * img->height() <= 120000000LL));
        }
        CHECK(corruptOk);
        // Hostile header: 1x120M, 56 channels, RLE, no row counts in the file.
        std::vector<std::uint8_t> hostile = {'8','B','P','S',0,1,0,0,0,0,0,0,0,56,
            0x07,0x27,0x0E,0x00, 0,0,0,1, 0,8,0,1, 0,0,0,0,0,0,0,0,0,0,0,0, 0,1};
        CHECK(!DecodePsd(hostile));
    }

    // BMP: round-trip bytes, then truncation/corruption sweeps through LoadBmp.
    {
        auto image = Image::Create(Size{5, 4}, MakeColor(9, 8, 7, 255));
        const std::wstring bmpPath = (dir / L"pr_sweep.bmp").wstring();
        CHECK(SaveBmp(*image, bmpPath));
        const auto bytes = readBytes(dir / "pr_sweep.bmp");
        bool truncOk = true;
        for (std::size_t n = 0; n < bytes.size(); ++n) {
            writeBytes("pr_sweep.bmp", std::vector<std::uint8_t>(bytes.begin(), bytes.begin() + n));
            truncOk = truncOk && !LoadBmp(bmpPath);
        }
        CHECK(truncOk);
        bool corruptOk = true;
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            auto bad = bytes; bad[i] ^= 0xFF;
            writeBytes("pr_sweep.bmp", bad);
            auto img = LoadBmp(bmpPath);
            corruptOk = corruptOk && (!img || (img->width() > 0 && img->height() > 0 &&
                static_cast<long long>(img->width()) * img->height() <=
                    static_cast<long long>(bytes.size())));
        }
        CHECK(corruptOk);
        // Height = INT32_MIN (negating it would overflow).
        auto bad = bytes;
        bad[22] = 0; bad[23] = 0; bad[24] = 0; bad[25] = 0x80;
        writeBytes("pr_sweep.bmp", bad);
        CHECK(!LoadBmp(bmpPath));
        std::filesystem::remove(dir / "pr_sweep.bmp", ec);
    }

    // .prproj: truncation sweep on a real saved project; corruption stays bounded.
    {
        LayerStack stack(Size{4, 3});
        stack.InsertLayer(Image::Create(Size{4, 3}, palette::Blue()), "L1");
        const std::string projPath = (dir / "pr_sweep.prproj").string();
        CHECK(SaveProject(stack, projPath));
        const auto bytes = readBytes(dir / "pr_sweep.prproj");
        bool truncOk = true;
        for (std::size_t n = 0; n < bytes.size(); ++n) {
            writeBytes("pr_sweep.prproj", std::vector<std::uint8_t>(bytes.begin(), bytes.begin() + n));
            truncOk = truncOk && !LoadProject(dir / "pr_sweep.prproj");
        }
        CHECK(truncOk);
        bool corruptOk = true;
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            auto bad = bytes; bad[i] ^= 0xFF;
            writeBytes("pr_sweep.prproj", bad);
            auto loaded = LoadProject(dir / "pr_sweep.prproj");
            corruptOk = corruptOk && (!loaded || (loaded->size().w > 0 && loaded->size().h > 0 &&
                static_cast<long long>(loaded->size().w) * loaded->size().h <= 100000000LL &&
                loaded->Layers().size() <= 1024));
        }
        CHECK(corruptOk);
        std::filesystem::remove(dir / "pr_sweep.prproj", ec);
    }

    // JPEG: a tiny file claiming 65535x65535 is not "supported" for lossless work
    // (the coefficient grid would be allocated from the header claim).
    {
        std::vector<std::uint8_t> jpg = {0xFF,0xD8, 0xFF,0xC0, 0,17, 8, 0xFF,0xFF, 0xFF,0xFF, 3,
            1,0x11,0, 2,0x11,0, 3,0x11,0,
            0xFF,0xDA, 0,12, 3, 1,0x00, 2,0x11, 3,0x11, 0,63,0, 0x7F, 0xFF,0xD9};
        writeBytes("pr_huge.jpg", jpg);
        const auto info = InspectJpeg((dir / L"pr_huge.jpg").wstring());
        CHECK(info.width == 65535 && !info.supported);
        std::filesystem::remove(dir / "pr_huge.jpg", ec);
    }

    // Steps: hostile crop coordinates reject without overflow, picture unchanged.
    {
        Image img(Size{10, 10}, palette::Red());
        Step crop; crop.kind = StepKind::Crop; crop.p = {2147483647, 0, 2147483647, 5};
        CHECK(!ApplyStep(img, crop, nullptr) && img.width() == 10 && img.height() == 10);
    }
}
int main() {
    CHECK(sizeof(std::uint32_t) == 4);  // Stage 0 harness check
    TestGeometry();
    TestColor();
    TestAttributes();
    TestImage();
    TestOperations();
    TestDirtyTracking();
    TestInvertSelection();
    TestLockedAspectStaysOnCanvas();
    TestPointInPolygon();
    TestCropLossless();
    TestResizeBilinear();
    TestJpegLossless();
    TestTools();
    TestCodec();
    TestProjectAndClipboard();
    TestProjectMalformed();
    TestPaintImportDetect();
    TestPaintProject();
    TestPaintWriter();
    TestPaintLarge();
    TestShapes();
    TestFidelityTools();
    TestShapeBrushStyles();
    TestColorEffects();
    TestImageFilters();
    TestMoreImageEffects();
    TestEditRecipe();
    TestFeatureRegistry();
    TestTheme();
    TestMagicSelect();
    TestMagicSelectRect();
    TestMagicSelectRefine();
    TestMagicSelectEdge();
    TestSelectionMask();
    TestRetouch();
    TestGradient();
    TestGuides();
    TestAlign();
    TestTextLayer();
    TestExportOptions();
    TestLayersA4();
    TestViewScale();
    TestCompositeCache();
    TestCurves();
    TestDetail();
    TestStylize();
    TestBorder();
    TestFrameMask();
    TestLens();
    TestBumpMap();
    TestEraserToClear();
    TestMagicSelectAutofill();
    TestFloatingRotationAndRevision();
    TestLayerGeometryFill();
    TestSprayAndPixelPen();
    TestExifOrientation();
    TestJpegMetadataKeep();
    TestLayerDoc();
    TestStampsAndTextures();
    TestAdvancedMode();
    TestLayerBlendOpacity();
    TestBorderLayers();
    TestLayerProjectBlendRoundTrip();
    TestHistoryJump();
    TestSelectAndPanPreserved();
    TestUncurve();
    TestPsd();
    TestPhotoFixes();
    TestZoom();

    TestBatch();
    TestSteps();
    TestRobustnessSweeps();
    std::printf("pr_selftest: %d checks, %d FAIL\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
