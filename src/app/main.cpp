// PaintRebuild — native Win32 shell (PaintUI analog).
// Classic Paint workflow: tool box on the left, colour box at the bottom,
// canvas in the middle, menus and status bar. All drawing runs on our own
// Image/tool model; no Paint DLL or asset is loaded at runtime.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef _MSC_VER
// Common Controls v6 so buttons, combo boxes and trackbars use visual styles (and the dark theme).
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif
#include <commdlg.h>
#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cwctype>
#include <cstring>
#include <cstdint>
#include <condition_variable>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../core/clipboard.h"
#include "../core/codec.h"
#include "../core/advanced_mode.h"
#include "../core/jpeg_lossless.h"
#include "../core/textures.h"
#include "../core/edit_recipe.h"
#include "../core/photo.h"
#include "../core/psd.h"
#include "../core/paint_import.h"
#include "../core/selection_mask.h"
#include "../core/view_scale.h"
#include "../core/guides.h"
#include "../core/align.h"
#include "../core/text_layer.h"
#include "../core/export_options.h"
#include "export_dialog.h"
#include "batch_win.h"
#include "../core/steps.h"
#include "../core/zoom.h"
#include "photo_dialog.h"
#include "curves_dialog.h"
#include "../core/detail.h"
#include "../core/stylize.h"
#include "../core/border.h"
#include "../core/frame_mask.h"
#include "../core/lens.h"
#include "../core/bump_map.h"
#include "../core/curves.h"
#include "aa_draw.h"
#include "../core/feature_registry.h"
#include "clipboard_win.h"
#include "dialogs_win.h"
#include "extra_ui.h"
#include "icons.h"
#include "layers_panel.h"
#include "../core/layer_doc.h"
#include "../core/project.h"
#include "brush_grid.h"
#include "icon_menu.h"
#include "history_popup.h"
#include "sticker_grid.h"
#include "stickers.h"
#include "print_win.h"
#include "recovery.h"
#include "share_win.h"
#include "plugin_host.h"
#include "text_render.h"
#include "video_export.h"
#include "ui_theme.h"
#include "../core/image.h"
#include "../core/operation.h"
#include "../tools/tool.h"

using namespace pr;

namespace {

// Paint 11 layout (from UIA observation, 2026-11-27): top command bar with
// grouped sections, left vertical sliders, bottom status bar.  Excluded from
// the reference layout: Copilot, Layers, BG removal, Share, sign-in (cloud/AI).
// Sizes scale with ui_theme::Px() (DPI-derived); macros keep every use site unchanged.
#define kCommandBarHeight (ui_theme::Px(108))
#define kMenuBarHeight 0  // no separate menu row; tabs start at client top
#define kRibbonTabHeight (ui_theme::Px(30))
#define kRibbonChromeHeight (kMenuBarHeight + kRibbonTabHeight)
#define kStatusHeight (ui_theme::Px(32))
#define kDocTabHeight (ui_theme::Px(32))   // open-image tab strip below the ribbon
constexpr int kLeftPanelWidth = 0;  // hidden for Paint-faithful layout; size/tolerance in ribbon
#define kRulerSize (ui_theme::Px(20))

bool g_commandBarVisible = true;
bool g_ribbonAutoHide = false;   // the ribbon opens from a tab and closes after work on the canvas
constexpr UINT kHideRibbonMessage = WM_APP + 41;
// Hand (pan): a view mode, not a paint tool, so the selection and tool stay as they are.
bool g_handMode = false;
// Recorded steps (Advanced mode): whole-picture fixes that can be replayed on other pictures.
std::vector<pr::Step> g_steps;
bool g_recording = false;
int g_stepsSkipped = 0;   // edits made on a selection while recording
std::vector<size_t> g_stepDepth;                          // undo-stack size each recorded step left behind
std::vector<std::pair<pr::Step, size_t>> g_stepRedo;      // recorded steps whose edit was undone, for Redo
bool g_panning = false;
POINT g_panLast{};
bool g_statusBarVisible = true;
static EditorMode g_mode = EditorMode::Easy;
int g_activeRibbonTab = 0;  // 0 = Home, 1 = Image, 2 = View, 3 = Text, 4 = Edit
HMENU g_mainMenu = nullptr; // stored when the native menu bar is hidden
int g_hoverMenu = -1;       // custom menu-bar hover index
HWND g_hwndTip = nullptr;   // ribbon command tooltip
bool g_rulerVisible = false;
pr::Guides g_guides;          // guide lines of the active document (Advanced mode)
bool g_snapOn = false;        // snap points to guides, and to the grid when it is shown
// A guide being dragged out of a ruler or moved along it.
struct GuideDrag { bool active = false; bool vertical = false; int index = -1; int position = 0; };
GuideDrag g_guideDrag;
double g_commandBarScale = 1.0;
int g_ribbonScroll = 0;      // horizontal scroll of the ribbon groups (Colors stays pinned at the right)
int g_ribbonMaxScroll = 0;   // 0 when everything fits

int ScaledIconSize(int px) {
    return std::max(10, static_cast<int>(std::lround(px * ui_theme::g_scale * g_commandBarScale)));
}

bool HitRect(const RECT& r, int x, int y) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

struct GroupLayout {
    const wchar_t* name = nullptr;
    int left = 0;
    int right = 0;
};

struct CommandButton {
    RECT rect{};
    int command = 0;
    const wchar_t* label = nullptr;
    const char* icon = nullptr;  // assets/icons/<icon>
    bool toggle = false;
    bool dropdown = false;
    bool enabled = true;
};

struct CommandLayout {
    std::vector<GroupLayout> groups;
    std::vector<CommandButton> buttons;
    RECT color1{};
    RECT color2{};
    RECT editColors{};
    std::vector<RECT> palette;
    RECT shapeGrid{};
    std::vector<CommandButton> shapeButtons;
    RECT textToolbar{};
    RECT scrollClip{};   // non-empty: the ribbon is wider than the window; everything but Colors scrolls inside it
};

// Owner-drawn clipboard menu entries reuse generic Office icons from the
// sibling rebuilds (owner permission, 2026-11-28); Paint's own tool icons
// remain sourced from the vendored Paint 11 SVGs.
struct MenuIconItem {
    const char* icon;
    const wchar_t* label;
};
static const MenuIconItem kMenuCut{"office_cut.png", L"Cut\tCtrl+X"};
static const MenuIconItem kMenuCopy{"office_copy.png", L"Copy\tCtrl+C"};
static const MenuIconItem kMenuPaste{"office_paste.png", L"Paste\tCtrl+V"};
static const MenuIconItem kMenuFlipH{"flip.png", L"Flip horizontal"};
static const MenuIconItem kMenuFlipV{"ms_flip_v.png", L"Flip vertical"};
static const MenuIconItem kMenuRotRight{"rotate.png", L"Rotate right 90\u00B0"};
static const MenuIconItem kMenuRotLeft{"ms_rotate_x.png", L"Rotate left 90\u00B0"};
static const MenuIconItem kMenuRot180{"ms_rotate_y.png", L"Rotate 180\u00B0"};
static const MenuIconItem kMenuRotCustom{"resize.png", L"Custom rotate..."};
static const MenuIconItem kMenuOutline{"shape_stroke.png", L"Solid color outline"};
static const MenuIconItem kMenuFill{"shape_fill.png", L"Solid color fill"};
static const MenuIconItem kMenuSize{"size.png", L"Brush size"};
static const MenuIconItem kMenuSize1{"size.png", L"1px"};
static const MenuIconItem kMenuSize3{"size.png", L"3px"};
static const MenuIconItem kMenuSize5{"size.png", L"5px"};
static const MenuIconItem kMenuSize8{"size.png", L"8px"};

int CommandBarTop() { return kRibbonChromeHeight; }  // below custom menu + tabs
// Open-image tab strip: directly below the command bar (ribbon), like PDF-XChange's document tabs.
int DocTabTop() { return kRibbonChromeHeight + (g_commandBarVisible ? kCommandBarHeight : 0); }
int g_activeDoc = 0;
void DrawDocTabs(HDC hdc);
static void DrawAdvancedDocks(HDC hdc);  // Advanced mode docks (defined below, after the feature registry)
static bool HandleAdvancedDocksClick(int x, int y);
static void ShowBlendMenu(const RECT& anchor);
static void ShowLayerOptionsMenu(const RECT& anchor);
bool HandleDocTabClick(int x, int y);
bool UpdateDocTabHover(int x, int y);

int g_activeColorSlot = 1;  // 1 = Color 1 (foreground), 2 = Color 2 (background)
int g_hoverCmd = 0;
int g_hoverShapeIdx = -1;
int g_hoverPaletteIdx = -1;
bool g_hoverColor1 = false;
bool g_hoverColor2 = false;
bool g_hoverEditColors = false;
int g_hoverStatusPart = 0;  // 1=fit, 2=zoom-, 3=zoom+
int g_dragControl = 0;      // 1=size slider, 2=opacity slider, 3=zoom slider
int g_scrollX = 0;
int g_scrollY = 0;
int g_opacityPercent = 100;
int g_dpiX = 96, g_dpiY = 96;
int g_displayUnit = 0;  // 0 px, 1 inch, 2 cm (REA ImageProperties/StatusBar units)

struct AppState {
    std::unique_ptr<Image> image;
    std::unique_ptr<ToolContext> context;
    std::unique_ptr<CPaintTool> tool;
    COperationStock stock;
    CAttributeStore attributes;
    SelectionClipboard clipboard;
    PaintToolKind toolKind = PaintToolKind::Pencil;
    Color foreground = palette::Black();
    Color background = palette::White();
    pr::Zoom zoom;
    int cursorX = -1;
    int cursorY = -1;
    bool showGrid = false;
    bool drawing = false;
    int resizeEdge = 0; // 0=none, 1=right, 2=bottom, 3=corner
    std::wstring filePath;
    std::vector<std::wstring> folderFiles;
    int folderIndex = -1;
    std::mutex prefetchMutex;
    std::vector<std::pair<std::wstring, std::unique_ptr<Image>>> prefetched;
    std::thread prefetchThread;
    std::atomic<bool> prefetchCancel{false};
    HWND hwnd = nullptr;
};

AppState g;

// Layers module: the active layer lives in g.image, the others in g_layers.
pr::LayerDoc g_layers;
bool g_layersDirty = false;      // layer structure changed since the last save
bool g_floatDirty = false;       // a floating object has been placed or changed but not committed
bool DocDirty() { return g.stock.IsDirty() || g_layersDirty || g_floatDirty; }

// What the canvas shows (and what flattened output writes): the composite when there are
// several layers, otherwise the one image itself.
static pr::CompositeCache g_composite;
std::uint64_t DisplaySignature() {
    return g_layers.NeedsComposite() ? g_layers.Signature(*g.image) : g.image->revision();
}
const pr::Image* DisplayImage() {
    if (!g_layers.NeedsComposite()) return g.image.get();
    return &g_composite.Update(g_layers, *g.image);
}
// An image for save / print / wallpaper / copy-merged: a private flattened copy.
std::unique_ptr<pr::Image> FlattenedCopy() {
    return g_layers.NeedsComposite() ? g_layers.Composite(*g.image) : std::make_unique<pr::Image>(*g.image);
}
ShapeKind g_shapeKind = ShapeKind::Rectangle;
bool g_shapeFilled = false;
bool g_transparentSelection = false;
bool g_magicAutofill = true;   // Magic select: fill the hole left by a lifted cutout
                               // (neighbour diffusion, NOT content-aware fill)
bool g_transparentCanvas = false;
pr::Mask8 g_gradientLimit;   // selection that the gradient tools stay inside (empty = whole layer)
pr::CloneState g_clone;
const Image* g_cloneImage = nullptr;   // picture the clone source belongs to
POINT g_retouchMouse{-1, -1};          // client position, for the brush ring
int g_selAspectW = 0, g_selAspectH = 0; // 0 = free selection aspect
std::shared_ptr<const Image> g_fillTexture;   // Fill tool repeats this tile when set
std::shared_ptr<const Image> g_stampImage;   // picture stamp source / texture tile
int g_stampTexture = -1;                     // procedural texture index, -1 = picture / selection
int g_stickerSize = 1;  // 0 small, 1 medium, 2 large (fraction of the shorter canvas side)
int g_stickerOpacity = 100;   // sticker opacity percent (0-100), from the sticker panel slider
ShapeBrushStyle g_outlineStyle = ShapeBrushStyle::Color;
ShapeBrushStyle g_fillStyle = ShapeBrushStyle::Color;
int g_resizeOrigW = 0, g_resizeOrigH = 0, g_resizeStartX = 0, g_resizeStartY = 0;

void WholeImageOperation(OperationKind kind, const std::function<void(Image&)>& mutate);
void RebuildToolAfterLayerChange();
bool HasActiveSelection();
bool SelectionIsInverted();
bool PaletteColor(int index, Color& out);
bool g_themeFollowsSystem = false;   // theme choice "Use system"
void SetSelectionRect(const Rect& rect);

HWND g_textEdit = nullptr;
HFONT g_textFont = nullptr;
constexpr UINT kTextRevertMessage = WM_APP + 1;
WNDPROC g_originalTextEditProc = nullptr;
std::wstring g_fileSizeText;
std::vector<std::wstring> g_recentFiles;
constexpr int kMaxRecentFiles = 8;
constexpr int kRecentFileCmdBase = 120;

// The Edit child owns keyboard focus while typing, so the parent WndProc never
// sees VK_ESCAPE. Forward it explicitly so Esc really reverts the text edit.
LRESULT CALLBACK TextEditProc(HWND editor, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_KEYDOWN && wParam == VK_ESCAPE) {
        PostMessageW(GetParent(editor), kTextRevertMessage, 0, 0);
        return 0;
    }
    return CallWindowProcW(g_originalTextEditProc, editor, message, wParam, lParam);
}
pr::Point g_textPos{};
bool g_textAsLayer = true;   // Advanced mode: new text becomes its own layer that can be edited later
int g_editTextLayer = -1;    // layer whose text is being edited, -1 = new text

// Text command-bar state (font family, size, B/I/U/S, opaque background).
std::wstring g_textFontFamily = L"Segoe UI";
int g_textFontSizePx = 16;
bool g_textBold = false;
bool g_textItalic = false;
bool g_textUnderline = false;
bool g_textStrikeOut = false;
bool g_textOpaqueBackground = false;
int g_textEffect = 0;  // 0 none, 1 outline, 2 shadow, 3 glow (drawn in Color 2)
int g_textAlign = 0;  // 0 = left, 1 = center, 2 = right (TextToolbarViewModel)

// Drag-inside-selection move state (Paint's move selection workflow).
struct SelectionDragState {
    bool active = false;
    bool floatingPending = false;  // pasted/floating content placed but not committed
    Rect src{};
    Point start{};
    bool freshLift = false;           // lifted by the current gesture and not changed yet
    std::unique_ptr<Image> original;  // the canvas under the floating content (lift: with the hole filled)
    std::unique_ptr<Image> content;   // lifted/pasted pixels, positioned at src (may overhang the canvas)
    std::unique_ptr<Image> unrotated; // content before free rotation, so repeated turns do not blur it
    double angle = 0.0;               // free rotation applied to `unrotated`
    std::unique_ptr<Image> undoBefore; // when set: the image to undo to (lift, or paste that grew the canvas)
    const Image& UndoBeforeImage() const { return undoBefore ? *undoBefore : *original; }
};
SelectionDragState g_selDrag;

void SetTitle();
void RebuildTool();

void ResetFloat() {
    g_floatDirty = false;
    g_selDrag.floatingPending = false;
    g_selDrag.active = false;
    g_selDrag.freshLift = false;
    g_selDrag.original.reset();
    g_selDrag.content.reset();
    g_selDrag.unrotated.reset();
    g_selDrag.angle = 0.0;
    g_selDrag.undoBefore.reset();
}

void CommitFloatingSelection() {
    if (!g_selDrag.floatingPending || !g_selDrag.original) return;
    auto before = std::make_unique<Image>(g_selDrag.UndoBeforeImage());
    auto after = std::make_unique<Image>(*g.image);
    g.stock.Commit(std::make_unique<SnapshotOperation>(OperationKind::FillRectangle, std::move(before), std::move(after)));
    ResetFloat();
    SetTitle();
}

void CancelFloatingSelection() {
    if (!g_selDrag.floatingPending || !g_selDrag.original) return;
    *g.image = g_selDrag.UndoBeforeImage();
    ResetFloat();
    if (g.tool) g.tool->OnCancel();
    SetTitle();
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

// Keeps at least one pixel of a floating object on the canvas.
Point ClampFloatPos(Point at) {
    at.x = std::max(1 - g_selDrag.content->width(), std::min(at.x, g.image->width() - 1));
    at.y = std::max(1 - g_selDrag.content->height(), std::min(at.y, g.image->height() - 1));
    return at;
}

// Redraws the floating content with its top-left corner at `at` and outlines the visible part.
void ComposeFloat(Point at) {
    if (!g_selDrag.original || !g_selDrag.content) return;
    const int cw = g_selDrag.content->width(), ch = g_selDrag.content->height();
    *g.image = *g_selDrag.original;
    at = ClampFloatPos(at);
    g.image->Blit(*g_selDrag.content, at, g_transparentSelection, g.background);
    g_floatDirty = !g_selDrag.freshLift;
    if (g.toolKind != PaintToolKind::Selection) {   // a floating object is outlined by its box
        g.toolKind = PaintToolKind::Selection;
        g.tool = std::make_unique<SelectionTool>(*g.context);
    }
    if (!g.tool) return;
    const int left = std::max(0, static_cast<int>(at.x)), top = std::max(0, static_cast<int>(at.y));
    const int right = std::min(g.image->width(), static_cast<int>(at.x) + cw);
    const int bottom = std::min(g.image->height(), static_cast<int>(at.y) + ch);
    g.tool->OnStylusDown(Point{left, top});
    g.tool->OnStylusMove(Point{right, bottom});   // the tool's end point is exclusive
    g.tool->OnStylusUp(Point{right, bottom});
}

// Lifts the selected pixels off the canvas (leaving Color 2 behind) so they can be moved,
// turned or flipped. Nothing visible changes until the float is first altered.
bool LiftSelection(const Rect& sel);

// What a cut, delete or move leaves behind: see-through on a transparent canvas and on
// layers above the bottom one, otherwise Color 2.
Color HoleColor() {
    return (g_transparentCanvas || g_layers.EditingMask() || (g_layers.Multi() && g_layers.Active() > 0))
               ? MakeColor(0, 0, 0, 0)
                                                                               : g.background;
}

// The selected pixels alone, following free-form, magic and inverted shapes. Pixels outside
// the shape are see-through (white underneath, for programs that ignore transparency).
// `bounds` receives their place on the canvas. Null when nothing is selected.
std::unique_ptr<Image> SelectedPixels(Rect& bounds) {
    if (!g.tool) return nullptr;
    const bool inverted = g.tool->SelectionInverted();
    const Rect canvas{0, 0, g.image->width(), g.image->height()};
    const auto regions = g.tool->SelectionRects();
    bounds = inverted ? canvas : Intersect(g.tool->SelectionRect(), canvas);
    if (bounds.w <= 0 || bounds.h <= 0 || regions.empty()) return nullptr;
    auto out = std::make_unique<Image>(Size{bounds.w, bounds.h}, MakeColor(255, 255, 255, 0));
    const bool shaped = g.tool->HasMask();
    for (int y = 0; y < bounds.h; ++y)
        for (int x = 0; x < bounds.w; ++x) {
            const Point p{bounds.x + x, bounds.y + y};
            const int cover = shaped ? g.tool->Coverage(p) : 255;
            if (cover == 0) continue;
            if (inverted && std::none_of(regions.begin(), regions.end(),
                                         [&p](const Rect& r) { return Contains(r, p); })) continue;
            const Color pixel = g.image->GetPixel(p);
            out->SetPixel(Point{x, y}, cover == 255 ? pixel
                          : WithAlpha(pixel, static_cast<std::uint8_t>(Alpha(pixel) * cover / 255)));
        }
    out->RefreshTransparency();
    return out;
}

bool LiftSelection(const Rect& sel) {
    if (sel.w <= 0 || sel.h <= 0 || sel.x < 0 || sel.y < 0 ||
        sel.x + sel.w > g.image->width() || sel.y + sel.h > g.image->height()) return false;
    ResetFloat();
    g_selDrag.content = std::make_unique<Image>(Size{sel.w, sel.h}, MakeColor(0, 0, 0, 0));
    g_selDrag.undoBefore = std::make_unique<Image>(*g.image);
    g_selDrag.original = std::make_unique<Image>(*g.image);
    const bool shaped = g.tool && g.tool->HasMask();   // free-form: only the drawn shape comes off
    for (int sy = 0; sy < sel.h; ++sy)
        for (int sx = 0; sx < sel.w; ++sx) {
            const Point from{sel.x + sx, sel.y + sy};
            const int cover = shaped ? g.tool->Coverage(from) : 255;
            if (cover == 0) continue;
            const Color pixel = g.image->GetPixel(from);
            g_selDrag.content->SetPixel(
                Point{sx, sy}, cover == 255 ? pixel : WithAlpha(pixel, static_cast<std::uint8_t>(Alpha(pixel) * cover / 255)));
            g_selDrag.original->SetPixel(from, pr::MixByCoverage(pixel, HoleColor(), cover));
        }
    g_selDrag.content->RefreshTransparency();
    if (auto* ms = dynamic_cast<MagicSelectTool*>(g.tool.get()); ms && ms->Autofill() && !ms->IsSoft() && !ms->IsExternal()) {
        // Fill the hole the cutout left behind by neighbour-average diffusion
        // (NOT Paint 3D's content-aware fill: no reference data for that
        // exists in the repo) and feather the cutout's edge 1-2 px.
        ms->AutofillBackground(*g_selDrag.original);
        ms->FeatherCutout(*g_selDrag.content, sel.x, sel.y);
    }
    g_selDrag.src = sel;
    g_selDrag.floatingPending = true;
    g_selDrag.freshLift = true;
    return true;
}

// Ends a gesture that lifted the selection but changed nothing: put the canvas back as it was.
void DropFreshLift() {
    if (g_selDrag.undoBefore) *g.image = *g_selDrag.undoBefore;
    ResetFloat();
}

// Applies a size / orientation change to every layer. Only the bottom layer gets an opaque fill
// where the change uncovers new area; the layers above stay see-through there.
void ApplyToAllLayers(const std::function<void(Image&)>& change) {
    g_layers.ForEachLayer(*g.image, [&](Image& image, bool bottom) {
        if (bottom) { change(image); return; }
        const pr::UncoveredFillScope clear(MakeColor(0, 0, 0, 0));
        change(image);
        image.RefreshTransparency();
    });
}

bool StartFloatingPaste(std::unique_ptr<Image> pasted, Point origin = Point{0, 0}) {
    if (!pasted) return false;
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    origin.x = std::max(0, std::min(origin.x, g.image->width() - pasted->width()));
    origin.y = std::max(0, std::min(origin.y, g.image->height() - pasted->height()));
    std::unique_ptr<Image> beforeGrow;
    const int nw = std::max(g.image->width(), pasted->width());
    const int nh = std::max(g.image->height(), pasted->height());
    if (nw != g.image->width() || nh != g.image->height()) {
        // A bigger paste enlarges the canvas (existing pixels are not stretched). With several
        // layers all of them grow and the single-image undo history is dropped.
        if (g_layers.Multi() || g_layers.HasMask(0)) {
            const Color fill = g_transparentCanvas ? MakeColor(0, 0, 0, 0) : g.background;
            ApplyToAllLayers([&](Image& i) { i.ResizeCanvas(Size{nw, nh}, fill); });
            g.stock.Clear();
            g_layersDirty = true;
        } else {
            beforeGrow = std::make_unique<Image>(*g.image);
            g.image->ResizeCanvas(Size{nw, nh}, g.background);
        }
    }
    auto base = std::make_unique<Image>(*g.image);
    ResetFloat();   // nothing pending while the tool is rebuilt
    g.toolKind = PaintToolKind::Selection;
    RebuildTool();
    g_selDrag.src = Rect{origin.x, origin.y, pasted->width(), pasted->height()};
    g_selDrag.content = std::move(pasted);
    g_selDrag.original = std::move(base);
    g_selDrag.undoBefore = std::move(beforeGrow);
    g_selDrag.floatingPending = true;
    ComposeFloat(origin);
    SetTitle();
    InvalidateRect(g.hwnd, nullptr, TRUE);
    return true;
}

// Swaps the floating content for a transformed one, keeping its centre where it was.
void SetFloatContent(std::unique_ptr<Image> next, double cx, double cy) {
    if (!next) return;
    const Point at{static_cast<int>(std::floor(cx - next->width() / 2.0 + 0.5)),
                   static_cast<int>(std::floor(cy - next->height() / 2.0 + 0.5))};
    g_selDrag.src = Rect{at.x, at.y, next->width(), next->height()};
    g_selDrag.content = std::move(next);
    g_selDrag.freshLift = false;
    ComposeFloat(at);
}

// Selections whose pixels can be dragged, turned and flipped as an object.
bool IsMovableSelectionTool() {
    return g.toolKind == PaintToolKind::Selection || g.toolKind == PaintToolKind::FreeFormSelection ||
           g.toolKind == PaintToolKind::MagicSelect;
}

// A press here grabs the selection: the selected pixels for magic select, otherwise the box.
bool HitsSelectedContent(Point p) {
    if (!g.tool) return false;
    if (g.toolKind == PaintToolKind::MagicSelect) return g.tool->InSelection(p);
    return Contains(g.tool->SelectionRect(), p);
}

// Delete / Cut of a floating object removes just the object: what lies under it stays.
void RemoveFloatingContent() {
    if (!g_selDrag.floatingPending || !g_selDrag.original) return;
    *g.image = *g_selDrag.original;
    if (g_selDrag.undoBefore)   // lifted pixels (or a paste that grew the canvas) need an undo step
        g.stock.Commit(std::make_unique<SnapshotOperation>(
            OperationKind::Erase, std::make_unique<Image>(*g_selDrag.undoBefore), std::make_unique<Image>(*g.image)));
    ResetFloat();
    if (g.tool) g.tool->OnCancel();
    SetTitle();
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

// Paint's Rotate/Flip act on the selection when there is one: the selected pixels are lifted,
// transformed (rotation grows the box around its centre) and left floating, so they can still
// be moved; one undo step restores the image from before the transform.
bool TransformSelection(const std::function<void(Image&)>& transform) {
    if (!g.tool || !HasActiveSelection() || SelectionIsInverted()) return false;
    if (!IsMovableSelectionTool()) return false;
    if (!g_selDrag.floatingPending && !LiftSelection(g.tool->SelectionRect())) return false;
    auto next = std::make_unique<Image>(*g_selDrag.content);
    transform(*next);
    const double cx = g_selDrag.src.x + g_selDrag.src.w / 2, cy = g_selDrag.src.y + g_selDrag.src.h / 2;
    g_selDrag.unrotated.reset();
    g_selDrag.angle = 0.0;
    SetFloatContent(std::move(next), cx, cy);
    SetTitle();
    InvalidateRect(g.hwnd, nullptr, TRUE);
    return true;
}

// Paint 3D-style free rotation: drag the round handle above the selection (Shift: 15 degree steps).
struct SelectionRotateDrag {
    bool active = false;
    double cx = 0, cy = 0;          // centre in image coordinates
    double screenX = 0, screenY = 0; // centre in client coordinates
    double startPointer = 0, startAngle = 0;
};
SelectionRotateDrag g_selRotate;

// Paint-style selection handles (8: 4 corners + 4 edges).
struct SelectionHandleDrag {
    bool active = false;
    int handle = 0;
    Rect original{};
    int startX = 0, startY = 0;
};
SelectionHandleDrag g_selHandle;

pr::TextFormat CurrentTextFormat() {
    pr::TextFormat f;
    f.fontFamily = g_textFontFamily;
    // The on-screen editor scales with zoom; the committed image pixels must
    // keep the chosen font size regardless of the current view scale.
    f.heightPx = std::max(8, g_textFontSizePx);
    f.bold = g_textBold;
    f.italic = g_textItalic;
    f.underline = g_textUnderline;
    f.strikeOut = g_textStrikeOut;
    f.align = static_cast<pr::TextAlign>(g_textAlign);
    f.opaqueBackground = g_textOpaqueBackground;
    f.background = g.background;
    f.effect = static_cast<pr::TextFormat::Effect>(g_textEffect);
    f.effectColor = g.background;
    return f;
}

void ApplyTextFormatToEditor() {
    if (!g_textEdit || !IsWindow(g_textEdit)) return;
    if (g_textFont) DeleteObject(g_textFont);
    g_textFont = CreateFontW(std::max(8, g_textFontSizePx * g.zoom), 0, 0, 0,
                             g_textBold ? FW_BOLD : FW_NORMAL,
                             g_textItalic ? TRUE : FALSE,
                             g_textUnderline ? TRUE : FALSE,
                             g_textStrikeOut ? TRUE : FALSE,
                             DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                             ANTIALIASED_QUALITY, FF_DONTCARE, g_textFontFamily.c_str());
    SendMessageW(g_textEdit, WM_SETFONT, reinterpret_cast<WPARAM>(g_textFont), TRUE);
    LONG_PTR style = GetWindowLongPtrW(g_textEdit, GWL_STYLE);
    style &= ~(ES_CENTER | ES_RIGHT);
    if (g_textAlign == 1) style |= ES_CENTER;
    else if (g_textAlign == 2) style |= ES_RIGHT;
    SetWindowLongPtrW(g_textEdit, GWL_STYLE, style);
    InvalidateRect(g_textEdit, nullptr, TRUE);
    SetFocus(g_textEdit);
}

// Draws a text layer's record into `image` (which should start see-through).
void RenderTextLayerData(Image& image, const pr::TextLayerData& d) {
    pr::TextFormat f;
    f.fontFamily = d.font; f.heightPx = d.heightPx; f.align = static_cast<pr::TextAlign>(d.align);
    f.bold = d.bold; f.italic = d.italic; f.underline = d.underline; f.strikeOut = d.strikeOut;
    f.opaqueBackground = d.opaqueBackground; f.background = pr::Color{d.background};
    f.effect = static_cast<pr::TextFormat::Effect>(d.effect); f.effectColor = pr::Color{d.effectColor};
    RenderTextIntoImage(image, pr::Point{d.x, d.y}, d.text, pr::Color{d.color}, f);
}

void FinishTextEditor(bool commit) {
    HWND editor = g_textEdit;
    g_textEdit = nullptr;  // guard against re-entrant EN_KILLFOCUS
    if (!editor) return;
    if (commit) {
        const int length = GetWindowTextLengthW(editor);
        std::wstring text(static_cast<std::size_t>(std::max(0, length)), L'\0');
        if (!text.empty())
            GetWindowTextW(editor, text.data(), static_cast<int>(text.size()) + 1);
        const bool asLayer = g_mode == EditorMode::Advanced && (g_editTextLayer >= 0 || g_textAsLayer) && g.image;
        if (!text.empty() && asLayer) {
            pr::TextLayerData d;
            d.text = text; d.x = g_textPos.x; d.y = g_textPos.y; d.color = g.foreground.argb;
            d.font = g_textFontFamily; d.heightPx = std::max(8, g_textFontSizePx); d.align = g_textAlign;
            d.bold = g_textBold; d.italic = g_textItalic; d.underline = g_textUnderline; d.strikeOut = g_textStrikeOut;
            d.effect = g_textEffect; d.effectColor = g.background.argb;
            d.opaqueBackground = g_textOpaqueBackground; d.background = g.background.argb;
            if (g_editTextLayer < 0) {
                g_layers.Add(g.image);
                std::string label;   // plain letters only for the layer name
                for (wchar_t wc : text) label += (wc >= 32 && wc <= 126) ? static_cast<char>(wc) : ' ';
                if (label.size() > 18) label = label.substr(0, 18);
                g_layers.SetName(g_layers.Active(), "Text: " + label);
            }
            *g.image = pr::Image(g.image->size(), pr::MakeColor(0, 0, 0, 0));
            RenderTextLayerData(*g.image, d);
            g.image->RefreshTransparency();
            g_layers.SetTextData(g_layers.Active(), pr::EncodeTextLayer(d));
            g.stock.Clear();   // like every layer structure change, history cannot span it
            g_layersDirty = true;
            RebuildToolAfterLayerChange();
        } else if (!text.empty()) {
            const pr::Point at = g_textPos;
            const pr::Color color = g.foreground;
            const pr::TextFormat format = CurrentTextFormat();
            WholeImageOperation(OperationKind::Text, [&](Image& image) {
                RenderTextIntoImage(image, at, text, color, format);
            });
        }
    }
    g_editTextLayer = -1;
    DestroyWindow(editor);
    if (g_textFont) {
        DeleteObject(g_textFont);
        g_textFont = nullptr;
    }
    if (g.hwnd) InvalidateRect(g.hwnd, nullptr, TRUE);
}

static bool IsSelectionKind(PaintToolKind k) {
    return k == PaintToolKind::Selection || k == PaintToolKind::FreeFormSelection ||
           k == PaintToolKind::MagicSelect;
}

const std::array<PaintToolKind, 18> kTools = {
    PaintToolKind::Selection, PaintToolKind::FreeFormSelection,
    PaintToolKind::Eraser, PaintToolKind::FloodFill,
    PaintToolKind::PickColor, PaintToolKind::Zoom,
    PaintToolKind::Pencil, PaintToolKind::Brush,
    PaintToolKind::Airbrush, PaintToolKind::Calligraphic,
    PaintToolKind::Text, PaintToolKind::Line,
    PaintToolKind::Curve, PaintToolKind::Polygon,
    PaintToolKind::Rectangle, PaintToolKind::Ellipse,
    PaintToolKind::RoundedRectangle, PaintToolKind::Inactive};

static void UpdateRecentFilesMenu();

void RebuildTool() {
    if (g.tool && g.context && &g.context->image == g.image.get()) g.tool->Commit();
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    g.context = std::make_unique<ToolContext>(*g.image, g.stock, g.attributes,
                                              g.foreground, g.background);
    g.context->stamp = g_stampImage;
    if (g_cloneImage != g.image.get()) { g_clone = pr::CloneState{}; g_cloneImage = g.image.get(); }
    g.context->clone = &g_clone;
    g.context->limit = g_gradientLimit.empty() ? nullptr : &g_gradientLimit;
    g.context->fillTexture = g.toolKind == PaintToolKind::FloodFill ? g_fillTexture : nullptr;
    g.tool = g.toolKind == PaintToolKind::AutoShape
                 ? CreateAutoShapeTool(*g.context, g_shapeKind, g_shapeFilled)
                 : CreatePaintTool(*g.context, g.toolKind, g_shapeFilled);
    if (g.tool) {
        int thickness = 1;
        if (g.attributes.GetValue(1, thickness)) g.tool->SetThickness(thickness);
        double tolerance = 0.0;
        if (g.attributes.GetValue(2, tolerance)) g.tool->SetTolerance(tolerance);
        g.tool->SetOpacity(g_opacityPercent / 100.0);
        g.tool->SetShapeStyles(g_outlineStyle, g_fillStyle);
        if (auto* sel = dynamic_cast<SelectionTool*>(g.tool.get()))
            sel->SetAspectRatio(g_selAspectW, g_selAspectH);
        if (auto* ms = dynamic_cast<MagicSelectTool*>(g.tool.get()))
            ms->SetAutofill(g_magicAutofill);
    }
    if (g.toolKind == PaintToolKind::Text) g_activeRibbonTab = 3;
    else if (g_activeRibbonTab == 3) g_activeRibbonTab = 0;
}

void RebuildToolAfterLayerChange() { RebuildTool(); }

// ---- Advanced mode: better selections -------------------------------------------------
// A refined or combined selection is an 8-bit mask held by a MagicSelectTool. g_maskDrawKind
// remembers which selection tool the user was drawing with, so the next drag uses it again.
static pr::SelectOp g_selectOp = pr::SelectOp::New;      // the menu's "Combine new shapes"
static pr::SelectOp g_activeOp = pr::SelectOp::New;      // for the drag in progress
static pr::Mask8 g_combineBase;                          // selection before that drag
static PaintToolKind g_maskDrawKind = PaintToolKind::MagicSelect;

// The current selection as a canvas-sized mask; empty when nothing is selected.
static pr::Mask8 CurrentSelectionMask() {
    if (!g.tool || !IsSelectionKind(g.toolKind) || !HasActiveSelection()) return {};
    if (auto* magic = dynamic_cast<MagicSelectTool*>(g.tool.get())) {
        pr::Mask8 mask = magic->SoftMask();
        if (mask.size() != static_cast<std::size_t>(g.image->width()) * g.image->height()) return {};
        return mask;
    }
    const int w = g.image->width(), h = g.image->height();
    pr::Mask8 mask(static_cast<std::size_t>(w) * h, 0);
    const bool shaped = g.tool->HasMask();
    for (const Rect& region : g.tool->SelectionRects()) {
        const Rect r = Intersect(region, Rect{0, 0, w, h});
        for (int y = r.y; y < r.y + r.h; ++y)
            for (int x = r.x; x < r.x + r.w; ++x)
                if (!shaped || g.tool->InSelection(Point{x, y})) mask[static_cast<std::size_t>(y) * w + x] = 255;
    }
    return mask;
}

static void UseSelectionMask(const pr::Mask8& mask, PaintToolKind drawKind) {
    auto* magic = dynamic_cast<MagicSelectTool*>(g.tool.get());
    const bool external = !magic || magic->IsExternal();   // a refined magic flood still auto-fills
    if (!magic) {
        g.toolKind = PaintToolKind::MagicSelect;
        RebuildTool();
        magic = dynamic_cast<MagicSelectTool*>(g.tool.get());
        g_maskDrawKind = drawKind;
    }
    if (magic) magic->SetSoftMask(g.image->width(), g.image->height(), mask, external);
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

// Goes back from a mask holder to the tool the user draws with.
static void ResumeDrawingTool() {
    auto* magic = dynamic_cast<MagicSelectTool*>(g.tool.get());
    if (!magic || g_maskDrawKind == PaintToolKind::MagicSelect) return;
    g.toolKind = g_maskDrawKind;
    RebuildTool();
}

// Called before a drag that starts a new shape. Keys override the menu: Shift adds,
// Ctrl subtracts, both together intersect.
static pr::SelectOp SelectOpForClick() {
    if (g_mode != EditorMode::Advanced || !IsSelectionKind(g.toolKind)) return pr::SelectOp::New;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (shift && ctrl) return pr::SelectOp::Intersect;
    if (shift) return pr::SelectOp::Add;
    if (ctrl) return pr::SelectOp::Subtract;
    return g_selectOp;
}

static void FinishCombine() {
    if (g_activeOp == pr::SelectOp::New) return;
    pr::Mask8 drawn = CurrentSelectionMask();
    if (drawn.empty()) drawn.assign(g_combineBase.size(), 0);
    pr::CombineMask(g_combineBase, drawn, g_activeOp);
    g_activeOp = pr::SelectOp::New;
    const PaintToolKind drawKind = g.toolKind;
    UseSelectionMask(g_combineBase, drawKind);
    g_combineBase.clear();
}

static void RefineSelection(const std::function<pr::Mask8(const pr::Mask8&, int, int)>& change) {
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    const pr::Mask8 mask = CurrentSelectionMask();
    if (mask.empty()) {
        MessageBoxW(g.hwnd, L"Select an area first.", L"Selection", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    const pr::Mask8 out = change(mask, g.image->width(), g.image->height());
    SetCursor(old);
    UseSelectionMask(out, g.toolKind);
}

// A selection is kept as a greyscale picture: white = selected.
static bool PickSelectionFile(bool save, wchar_t (&path)[MAX_PATH]) {
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g.hwnd;
    ofn.lpstrFilter = L"Selection picture (*.png)\0*.png\0All files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"png";
    ofn.Flags = save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST;
    return (save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn)) != FALSE;
}

static bool SaveSelectionTo(const std::wstring& path) {
    const pr::Mask8 mask = CurrentSelectionMask();
    if (mask.empty()) return false;
    const int w = g.image->width(), h = g.image->height();
    Image out(Size{w, h}, MakeColor(0, 0, 0, 255));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int v = mask[static_cast<std::size_t>(y) * w + x];
            out.SetPixel(Point{x, y}, MakeColor(v, v, v, 255));
        }
    return SaveImageWic(out, path);
}

static bool LoadSelectionFrom(const std::wstring& path) {
    const auto picture = LoadImageWic(path);
    if (!picture) return false;
    const int w = g.image->width(), h = g.image->height();
    pr::Mask8 mask(static_cast<std::size_t>(w) * h, 0);
    for (int y = 0; y < std::min(h, picture->height()); ++y)
        for (int x = 0; x < std::min(w, picture->width()); ++x) {
            const Color c = picture->GetPixel(Point{x, y});
            const int grey = (Red(c) * 77 + Green(c) * 150 + Blue(c) * 29) >> 8;
            mask[static_cast<std::size_t>(y) * w + x] = static_cast<std::uint8_t>(grey * Alpha(c) / 255);
        }
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    const PaintToolKind drawKind = IsSelectionKind(g.toolKind) ? g.toolKind : PaintToolKind::Selection;
    if (!IsSelectionKind(g.toolKind)) g.toolKind = PaintToolKind::Selection, RebuildTool();
    UseSelectionMask(mask, drawKind);
    return true;
}

static constexpr int kFeatherPx[] = {2, 5, 10, 20};      // commands 460-463
static constexpr int kGrowPx[] = {1, 2, 5, 10};          // 464-467 grow, 468-471 shrink
// 472 smooth edge, 473 save, 474 load, 475-478 new / add / subtract / intersect

static void AppendSelectionRefineMenu(HMENU m) {
    const auto sizes = [](int base, const int (&px)[4]) {
        HMENU sub = CreatePopupMenu();
        for (int i = 0; i < 4; ++i)
            AppendMenuW(sub, MF_STRING, base + i, (std::to_wstring(px[i]) + L" pixels").c_str());
        return reinterpret_cast<UINT_PTR>(sub);
    };
    HMENU combine = CreatePopupMenu();
    const wchar_t* names[] = {L"Replace the selection", L"Add (Shift)", L"Subtract (Ctrl)", L"Intersect (Shift+Ctrl)"};
    for (int i = 0; i < 4; ++i)
        AppendMenuW(combine, MF_STRING | (static_cast<int>(g_selectOp) == i ? MF_CHECKED : 0), 475 + i, names[i]);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(combine), L"Combine new shapes");
    AppendMenuW(m, MF_POPUP, sizes(460, kFeatherPx), L"Feather (soft edge)");
    AppendMenuW(m, MF_POPUP, sizes(464, kGrowPx), L"Grow");
    AppendMenuW(m, MF_POPUP, sizes(468, kGrowPx), L"Shrink");
    AppendMenuW(m, MF_STRING, 472, L"Smooth edge");
    AppendMenuW(m, MF_STRING, 473, L"Save selection...");
    AppendMenuW(m, MF_STRING, 474, L"Load selection...");
}

static void DoSelectionRefine(int id) {
    if (id >= 475) { g_selectOp = static_cast<pr::SelectOp>(id - 475); return; }
    if (id >= 460 && id < 464) {
        const int px = kFeatherPx[id - 460];
        RefineSelection([px](const pr::Mask8& m, int w, int h) { return pr::FeatherMask(m, w, h, px); });
    } else if (id >= 464 && id < 468) {
        const int px = kGrowPx[id - 464];
        RefineSelection([px](const pr::Mask8& m, int w, int h) { return pr::GrowMask(m, w, h, px); });
    } else if (id >= 468 && id < 472) {
        const int px = kGrowPx[id - 468];
        RefineSelection([px](const pr::Mask8& m, int w, int h) { return pr::ShrinkMask(m, w, h, px); });
    } else if (id == 472) {
        RefineSelection([](const pr::Mask8& m, int w, int h) { return pr::SmoothMask(m, w, h, 3); });
    } else {
        const bool save = id == 473;
        if (save && CurrentSelectionMask().empty()) {
            MessageBoxW(g.hwnd, L"Select an area first.", L"Selection", MB_OK | MB_ICONINFORMATION);
            return;
        }
        wchar_t path[MAX_PATH] = L"";
        if (!PickSelectionFile(save, path)) return;
        if (!(save ? SaveSelectionTo(path) : LoadSelectionFrom(path)))
            MessageBoxW(g.hwnd, save ? L"The selection could not be saved." : L"The file could not be read.",
                        L"Selection", MB_OK | MB_ICONERROR);
    }
}

void UpdateRecentFilesMenu();

void NewDocument(int width, int height) {
    FinishTextEditor(false);
    g.image = Image::Create(Size{width, height}, g_transparentCanvas ? MakeColor(0, 0, 0, 0) : MakeColor(255, 255, 255, 255));
    g.stock.Clear();
    g_layers.Reset(); g_layersDirty = false; RefreshLayersPanel();
    g.filePath.clear();
    g.cursorX = g.cursorY = -1;
    g_scrollX = g_scrollY = 0;
    g.zoom = 1;
    RebuildTool();
    UpdateThumbnailImage(g.image.get());
    UpdatePrintPreviewImage(g.image.get());
    InvalidateRect(g.hwnd, nullptr, TRUE);
    UpdateRecentFilesMenu();
}

void SetTitle() {
    std::wstring name = g.filePath.empty() ? L"Untitled" : g.filePath;
    std::wstring title = name + L" - PaintRebuild";
    if (g.folderIndex >= 0 && !g.folderFiles.empty()) {
        title += L" [" + std::to_wstring(g.folderIndex + 1) + L"/" +
                 std::to_wstring(g.folderFiles.size()) + L"]";
    }
    if (DocDirty()) title = L"* " + title;
    if (g_recording) title += L"   [recording steps]";
    SetWindowTextW(g.hwnd, title.c_str());

    // REA: StatusBarViewModel exposes FileSize/SetFileSize.
    g_fileSizeText.clear();
    if (!g.filePath.empty()) {
        HANDLE file = CreateFileW(g.filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER size{};
            if (GetFileSizeEx(file, &size)) {
                const ULONGLONG bytes = static_cast<ULONGLONG>(size.QuadPart);
                if (bytes < 1024) {
                    g_fileSizeText = std::to_wstring(bytes) + L" B";
                } else if (bytes < 1024 * 1024) {
                    const int kb = static_cast<int>((bytes + 512) / 1024);
                    g_fileSizeText = std::to_wstring(kb) + L" KB";
                } else {
                    const int mb = static_cast<int>((bytes + 512 * 1024) / (1024 * 1024));
                    g_fileSizeText = std::to_wstring(mb) + L" MB";
                }
            }
            CloseHandle(file);
        }
    }
}

std::wstring g_nextOpLabel;   // History name for the next WholeImageOperation (cleared after use)

static std::wstring PlainLabel(std::wstring text) {   // drop "&" mnemonics, trailing dots and shortcuts
    const size_t tab = text.find(L'\t');
    if (tab != std::wstring::npos) text.resize(tab);
    text.erase(std::remove(text.begin(), text.end(), L'&'), text.end());
    while (!text.empty() && (text.back() == L'.' || text.back() == L' ')) text.pop_back();
    return text;
}

void WholeImageOperation(OperationKind kind, const std::function<void(Image&)>& mutate) {
    const std::wstring opLabel = std::move(g_nextOpLabel);
    g_nextOpLabel.clear();
    struct BusyCursor {   // hourglass while a big picture is processed
        HCURSOR before = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        ~BusyCursor() { SetCursor(before); }
    } busy;
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    const bool geometry = (g_layers.Multi() || g_layers.HasMask(0)) &&
        (kind == OperationKind::Crop || kind == OperationKind::Resize || kind == OperationKind::Rotate ||
         kind == OperationKind::FlipHorizontal || kind == OperationKind::FlipVertical ||
         kind == OperationKind::Skew);
    if (geometry) {
        // Size/orientation edits apply to every layer; the undo history cannot span layers.
        ApplyToAllLayers(mutate);
        g.stock.Clear();
        g_layersDirty = true;
        RebuildToolAfterLayerChange();
    } else {
    auto before = std::make_unique<Image>(*g.image);
    mutate(*g.image);
    auto after = std::make_unique<Image>(*g.image);
    auto op = std::make_unique<SnapshotOperation>(kind, std::move(before), std::move(after));
    if (!opLabel.empty()) op->SetLabel(opLabel);
    g.stock.Commit(std::move(op));
    }
    if (g.tool) g.tool->OnCancel();
    SetTitle();
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

int CommandBarHeight() {
    return DocTabTop() + kDocTabHeight;
}
int StatusBarHeight() { return g_statusBarVisible ? kStatusHeight : 0; }

// Advanced-mode dock widths, DPI-scaled like the ribbon. Easy mode: 0.
int AdvancedLeftWidth() { return ui_theme::Px(AdvancedLeftDockWidth(g_mode)); }
int AdvancedRightWidth() { return ui_theme::Px(AdvancedRightDockWidth(g_mode)); }

RECT WorkspaceRect() {
    // Advanced mode docks the tools palette on the left and the
    // Layers/History/Effects panels on the right; the workspace (and with it
    // the viewport, canvas and scroll clamping) sits between them. Easy mode
    // has no docks, so this is exactly the old rectangle there.
    RECT client;
    GetClientRect(g.hwnd, &client);
    return RECT{AdvancedLeftWidth(), CommandBarHeight(),
                client.right - AdvancedRightWidth(),
                std::max<LONG>(CommandBarHeight(), client.bottom - StatusBarHeight())};
}

RECT ViewportRect() {
    const RECT ws = WorkspaceRect();
    const int margin = g_rulerVisible ? kRulerSize : 0;
    return RECT{ws.left + margin + 12, ws.top + margin + 12,
                std::max<LONG>(ws.left + margin + 13, ws.right - 12),
                std::max<LONG>(ws.top + margin + 13, ws.bottom - 12)};
}

void UpdateScrollBars() {
    if (!g.hwnd || !g.image) return;
    const RECT vp = ViewportRect();
    const int vw = std::max(0, static_cast<int>(vp.right - vp.left));
    const int vh = std::max(0, static_cast<int>(vp.bottom - vp.top));
    const int dw = g.image->width() * g.zoom;
    const int dh = g.image->height() * g.zoom;
    SCROLLINFO si{sizeof(SCROLLINFO), SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL, 0, 0, 0, 0, 0};
    si.nMax = dw; si.nPage = static_cast<UINT>(vw); si.nPos = g_scrollX;
    SetScrollInfo(g.hwnd, SB_HORZ, &si, TRUE);
    si.nMax = dh; si.nPage = static_cast<UINT>(vh); si.nPos = g_scrollY;
    SetScrollInfo(g.hwnd, SB_VERT, &si, TRUE);
}

void ClampScroll() {
    if (!g.hwnd || !g.image) return;
    const RECT vp = ViewportRect();
    const int vw = vp.right - vp.left;
    const int vh = vp.bottom - vp.top;
    const int dw = g.image->width() * g.zoom;
    const int dh = g.image->height() * g.zoom;
    const int maxX = std::max(0, dw - vw);
    const int maxY = std::max(0, dh - vh);
    // Same clamp the self-test checks (ClampScrollOffset): panning never
    // moves the canvas past its edges, in either mode.
    g_scrollX = ClampScrollOffset(g_scrollX, maxX);
    g_scrollY = ClampScrollOffset(g_scrollY, maxY);
    UpdateScrollBars();
}

RECT CanvasRect() {
    const RECT vp = ViewportRect();
    const int vw = vp.right - vp.left;
    const int vh = vp.bottom - vp.top;
    const int dw = g.image ? g.image->width() * g.zoom : 0;
    const int dh = g.image ? g.image->height() * g.zoom : 0;
    ClampScroll();
    const int left = (dw <= vw) ? (vp.left + (vw - dw) / 2) : (vp.left - g_scrollX);
    const int top = (dh <= vh) ? (vp.top + (vh - dh) / 2) : (vp.top - g_scrollY);
    return RECT{left, top, left + dw, top + dh};
}

pr::Point ToImagePoint(int x, int y) {
    const RECT canvas = CanvasRect();
    return pr::Point{(x - canvas.left) / g.zoom, (y - canvas.top) / g.zoom};
}

// The point a tool receives: snapped to guides (and the shown grid) when snapping is on.
pr::Point ToToolPoint(int x, int y) {
    const pr::Point p = ToImagePoint(x, y);
    if (!g_snapOn || g_mode != EditorMode::Advanced) return p;
    const int range = std::max(1, 6 / g.zoom);
    return pr::SnapPoint(p, g_guides, true, g.showGrid ? 8 : 0, range);
}

// Rulers: where the two bands are, so a drag from one starts a guide.
static bool GuidesAvailable() { return g_mode == EditorMode::Advanced && g_rulerVisible && g.image; }
static RECT TopRulerRect() {
    const RECT ws = WorkspaceRect();
    return RECT{ws.left + kRulerSize, ws.top, ws.right, ws.top + kRulerSize};
}
static RECT LeftRulerRect() {
    const RECT ws = WorkspaceRect();
    return RECT{ws.left, ws.top + kRulerSize, ws.left + kRulerSize, ws.bottom};
}

void FillRectValue(HDC hdc, RECT rect, HBRUSH brush) { FillRect(hdc, &rect, brush); }

// Fluent-style vertical surface gradient (msimg32 is already linked for icons).
void FillVerticalGradient(HDC hdc, const RECT& r, COLORREF top, COLORREF bottom) {
    if (r.right <= r.left || r.bottom <= r.top) return;
    // TRIVERTEX colour components are 16-bit intensities, not 8-bit COLORREFs.
    const auto c16 = [](BYTE v) -> COLOR16 {
        return static_cast<COLOR16>(static_cast<unsigned>(v) * 257u);
    };
    TRIVERTEX verts[2] = {
        {r.left, r.top, c16(GetRValue(top)), c16(GetGValue(top)), c16(GetBValue(top)), 0},
        {r.right, r.bottom, c16(GetRValue(bottom)), c16(GetGValue(bottom)),
         c16(GetBValue(bottom)), 0}};
    GRADIENT_RECT gr{0, 1};
    GradientFill(hdc, verts, 2, &gr, 1, GRADIENT_FILL_RECT_V);
}

enum class ResizeEdge { None, Right, Bottom, Corner };
ResizeEdge CanvasResizeHit(int x, int y, const RECT& canvas) {
    const int w = g.image->width() * g.zoom, h = g.image->height() * g.zoom;
    const int rx = canvas.left + w, by = canvas.top + h;
    auto hit = [&](int cx, int cy) { return x >= cx - 4 && x <= cx + 4 && y >= cy - 4 && y <= cy + 4; };
    if (hit(rx, by)) return ResizeEdge::Corner;
    if (hit(rx, canvas.top + h / 2)) return ResizeEdge::Right;
    if (hit(canvas.left + w / 2, by)) return ResizeEdge::Bottom;
    return ResizeEdge::None;
}
void DrawCanvasResizeHandles(HDC hdc, const RECT& canvas) {
    const int w = g.image->width() * g.zoom, h = g.image->height() * g.zoom;
    const POINT pts[] = {{canvas.left + w, canvas.top + h / 2}, {canvas.left + w / 2, canvas.top + h}, {canvas.left + w, canvas.top + h}};
    for (auto p : pts) {
        RECT r{p.x - 3, p.y - 3, p.x + 4, p.y + 4};
        FillRect(hdc, &r, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        FrameRect(hdc, &r, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    }
}

POINT SelectionHandlePoint(const RECT& canvas, const Rect& r, int handle) {
    const int left = canvas.left + r.x * g.zoom;
    const int top = canvas.top + r.y * g.zoom;
    const int right = left + r.w * g.zoom;
    const int bottom = top + r.h * g.zoom;
    const int cx = (left + right) / 2;
    const int cy = (top + bottom) / 2;
    switch (handle) {
        case 1: return POINT{left, cy};
        case 2: return POINT{right, cy};
        case 3: return POINT{cx, top};
        case 4: return POINT{cx, bottom};
        case 5: return POINT{left, top};
        case 6: return POINT{right, top};
        case 7: return POINT{left, bottom};
        default: return POINT{right, bottom};
    }
}

int HitSelectionHandle(int x, int y) {
    if (!g.tool || !HasActiveSelection()) return 0;
    if (g.toolKind != PaintToolKind::Selection &&
        g.toolKind != PaintToolKind::FreeFormSelection) return 0;
    const RECT canvas = CanvasRect();
    const Rect r = g.tool->SelectionRect();
    for (int handle = 1; handle <= 8; ++handle) {
        const POINT p = SelectionHandlePoint(canvas, r, handle);
        if (std::abs(p.x - x) <= 5 && std::abs(p.y - y) <= 5) return handle;
    }
    return 0;
}

void DrawSelectionHandles(HDC hdc, const RECT& canvas, const Rect& r) {
    for (int handle = 1; handle <= 8; ++handle) {
        const POINT p = SelectionHandlePoint(canvas, r, handle);
        RECT box{p.x - 3, p.y - 3, p.x + 3, p.y + 3};
        HBRUSH br = CreateSolidBrush(RGB(255, 255, 255));
        HPEN pen = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kSliderFill);
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op = SelectObject(hdc, pen);
        Rectangle(hdc, box.left, box.top, box.right, box.bottom);
        SelectObject(hdc, op);
        SelectObject(hdc, ob);
        DeleteObject(pen);
        DeleteObject(br);
    }
}

POINT RotateHandlePoint(const RECT& canvas, const Rect& r) {
    const POINT top = SelectionHandlePoint(canvas, r, 3);
    if (top.y - 22 >= ViewportRect().top + 6) return POINT{top.x, top.y - 22};
    const POINT bottom = SelectionHandlePoint(canvas, r, 4);
    return POINT{bottom.x, bottom.y + 22};
}

bool HitRotateHandle(int x, int y) {
    if (!g.tool || !HasActiveSelection() || SelectionIsInverted()) return false;
    if (!IsMovableSelectionTool()) return false;
    const Rect r = g.tool->SelectionRect();
    if (r.w <= 1 || r.h <= 1) return false;
    const POINT p = RotateHandlePoint(CanvasRect(), r);
    return std::abs(p.x - x) <= 7 && std::abs(p.y - y) <= 7;
}

void DrawRotateHandle(HDC hdc, const RECT& canvas, const Rect& r) {
    if (r.w <= 1 || r.h <= 1) return;
    const POINT p = RotateHandlePoint(canvas, r);
    const bool above = p.y < SelectionHandlePoint(canvas, r, 3).y;
    const POINT edge = SelectionHandlePoint(canvas, r, above ? 3 : 4);
    HPEN pen = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kSliderFill);
    HBRUSH br = CreateSolidBrush(RGB(255, 255, 255));
    HGDIOBJ op = SelectObject(hdc, pen);
    HGDIOBJ ob = SelectObject(hdc, br);
    MoveToEx(hdc, edge.x, edge.y + (above ? -3 : 3), nullptr);
    LineTo(hdc, p.x, p.y);
    Ellipse(hdc, p.x - 6, p.y - 6, p.x + 7, p.y + 7);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

// A shape still being edited: a handle's place on screen, turned with the shape.
POINT TurnAbout(const RECT& canvas, const Rect& r, POINT p, double radians) {
    const double cx = canvas.left + (r.x + r.w / 2.0) * g.zoom, cy = canvas.top + (r.y + r.h / 2.0) * g.zoom;
    const double c = std::cos(radians), s = std::sin(radians), dx = p.x - cx, dy = p.y - cy;
    return POINT{static_cast<LONG>(std::lround(cx + dx * c - dy * s)),
                 static_cast<LONG>(std::lround(cy + dx * s + dy * c))};
}

POINT ShapeRotateHandlePoint(const RECT& canvas, const Rect& r, double radians) {
    POINT top = SelectionHandlePoint(canvas, r, 3);
    top.y -= 22;
    const POINT above = TurnAbout(canvas, r, top, radians);
    const RECT vp = ViewportRect();
    if (HitRect(vp, above.x, above.y)) return above;
    POINT bottom = SelectionHandlePoint(canvas, r, 4);   // no room that side: use the other
    bottom.y += 22;
    return TurnAbout(canvas, r, bottom, radians);
}

bool HitShapeRotateHandle(int x, int y) {
    if (!g.tool) return false;
    const Rect r = g.tool->EditRect();
    if (r.w <= 1 || r.h <= 1) return false;
    const POINT p = ShapeRotateHandlePoint(CanvasRect(), r, g.tool->EditAngle());
    return std::abs(p.x - x) <= 7 && std::abs(p.y - y) <= 7;
}

struct ShapeRotateDrag { bool active = false; double screenX = 0, screenY = 0, startPointer = 0, startAngle = 0; };
ShapeRotateDrag g_shapeRotate;

void BeginShapeRotate(int x, int y) {
    const RECT canvas = CanvasRect();
    const Rect r = g.tool->EditRect();
    g_shapeRotate.active = true;
    g_shapeRotate.screenX = canvas.left + (r.x + r.w / 2.0) * g.zoom;
    g_shapeRotate.screenY = canvas.top + (r.y + r.h / 2.0) * g.zoom;
    g_shapeRotate.startPointer = std::atan2(y - g_shapeRotate.screenY, x - g_shapeRotate.screenX);
    g_shapeRotate.startAngle = g.tool->EditAngle();
}

void ApplyShapeRotate(int x, int y, bool snap) {
    if (!g.tool) return;
    constexpr double kStep = 3.14159265358979323846 / 12.0;
    double angle = g_shapeRotate.startAngle +
                   std::atan2(y - g_shapeRotate.screenY, x - g_shapeRotate.screenX) - g_shapeRotate.startPointer;
    if (snap) angle = std::round(angle / kStep) * kStep;
    g.tool->SetEditAngle(angle);
}

bool BeginSelectionRotate(int x, int y) {
    const Rect sel = g.tool->SelectionRect();
    const POINT mid{(SelectionHandlePoint(CanvasRect(), sel, 5).x + SelectionHandlePoint(CanvasRect(), sel, 8).x) / 2,
                    (SelectionHandlePoint(CanvasRect(), sel, 5).y + SelectionHandlePoint(CanvasRect(), sel, 8).y) / 2};
    if (!g_selDrag.floatingPending && !LiftSelection(sel)) return false;
    if (!g_selDrag.unrotated) {
        g_selDrag.unrotated = std::make_unique<Image>(*g_selDrag.content);
        g_selDrag.angle = 0.0;
    }
    g_selRotate.active = true;
    g_selRotate.cx = g_selDrag.src.x + g_selDrag.src.w / 2.0;
    g_selRotate.cy = g_selDrag.src.y + g_selDrag.src.h / 2.0;
    g_selRotate.screenX = mid.x;
    g_selRotate.screenY = mid.y;
    g_selRotate.startPointer = std::atan2(y - g_selRotate.screenY, x - g_selRotate.screenX);
    g_selRotate.startAngle = g_selDrag.angle;
    return true;
}

void ApplySelectionRotate(int x, int y, bool snap) {
    if (!g_selDrag.unrotated) return;
    constexpr double kStep = 3.14159265358979323846 / 12.0;
    double angle = g_selRotate.startAngle +
                   std::atan2(y - g_selRotate.screenY, x - g_selRotate.screenX) - g_selRotate.startPointer;
    if (snap) angle = std::round(angle / kStep) * kStep;
    if (std::abs(angle - g_selDrag.angle) < 1e-9) return;
    g_selDrag.angle = angle;
    SetFloatContent(std::make_unique<Image>(pr::RotatedSmooth(*g_selDrag.unrotated, angle)),
                    g_selRotate.cx, g_selRotate.cy);
}

void ApplySelectionHandleDrag(int x, int y) {
    if (!g.image) return;
    const int dx = (x - g_selHandle.startX) / g.zoom;
    const int dy = (y - g_selHandle.startY) / g.zoom;
    Rect r = g_selHandle.original;
    const int h = g_selHandle.handle;
    if (h == 1 || h == 5 || h == 7) { r.x += dx; r.w -= dx; }
    if (h == 2 || h == 6 || h == 8) { r.w += dx; }
    if (h == 3 || h == 5 || h == 6) { r.y += dy; r.h -= dy; }
    if (h == 4 || h == 7 || h == 8) { r.h += dy; }
    r.x = std::max(0, std::min(r.x, g.image->width() - 1));
    r.y = std::max(0, std::min(r.y, g.image->height() - 1));
    r.w = std::max(1, std::min(r.w, g.image->width() - r.x));
    r.h = std::max(1, std::min(r.h, g.image->height() - r.y));
    SetSelectionRect(r);
}

// Cached source-resolution bitmap. Rebuilt only when the image data changes,
// never on scroll/zoom repaints — this is the main canvas view fast path.
struct CanvasBitmapCache {
    const pr::Image* image = nullptr;
    std::uint64_t revision = 0;
    std::uint64_t sig = 0;
    int w = 0, h = 0;
    bool hasAlpha = false;
    HBITMAP dib = nullptr;
    void* bits = nullptr;
};
static CanvasBitmapCache g_canvasCache;

// The canvas bitmap shrunk to the size on screen, used below 100% zoom. Rescaling a large
// photo on every repaint is slow; this redoes only the part that changed.
struct ScaledViewCache {
    int w = 0, h = 0;
    HBITMAP dib = nullptr;
    void* bits = nullptr;
    pr::Rect stale{0, 0, 0, 0};   // part of the canvas bitmap not yet shrunk
};
static ScaledViewCache g_scaledView;

static void MarkScaledViewStale(const pr::Rect& area) {
    pr::Rect& s = g_scaledView.stale;
    if (area.w <= 0 || area.h <= 0) return;
    if (s.w <= 0) { s = area; return; }
    const int x0 = std::min(s.x, area.x), y0 = std::min(s.y, area.y);
    const int x1 = std::max(s.x + s.w, area.x + area.w), y1 = std::max(s.y + s.h, area.y + area.h);
    s = pr::Rect{x0, y0, x1 - x0, y1 - y0};
}

static HBITMAP ScaledView(HDC hdc, int dw, int dh) {
    const int w = g_canvasCache.w, h = g_canvasCache.h;
    if (!g_scaledView.dib || g_scaledView.w != dw || g_scaledView.h != dh) {
        if (g_scaledView.dib) DeleteObject(g_scaledView.dib);
        g_scaledView = ScaledViewCache{};
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = dw;
        info.bmiHeader.biHeight = -dh;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        g_scaledView.dib = CreateDIBSection(hdc, &info, DIB_RGB_COLORS, &g_scaledView.bits, nullptr, 0);
        if (!g_scaledView.dib) return nullptr;
        g_scaledView.w = dw;
        g_scaledView.h = dh;
        g_scaledView.stale = pr::Rect{0, 0, w, h};
    }
    if (g_scaledView.stale.w > 0) {
        GdiFlush();
        pr::AverageDown(static_cast<const std::uint32_t*>(g_canvasCache.bits), w, h,
                        static_cast<std::uint32_t*>(g_scaledView.bits), dw, dh,
                        pr::ViewAreaFor(g_scaledView.stale, w, h, dw, dh));
        g_scaledView.stale = pr::Rect{0, 0, 0, 0};
    }
    return g_scaledView.dib;
}

static void EnsureCanvasBitmap(HDC hdc) {
    if (!g.image) return;
    const pr::Image* img = DisplayImage();
    const std::uint64_t dsig = DisplaySignature();
    const bool same = g_canvasCache.image == img && g_canvasCache.w == img->width() &&
                      g_canvasCache.h == img->height() && g_canvasCache.dib;
    if (same && g_canvasCache.sig == dsig && g_canvasCache.revision == img->revision()) return;
    const bool hasAlpha = img->HasTransparentPixels();
    // With several layers the composite says which part it rewrote; otherwise all of it.
    pr::Rect area{0, 0, img->width(), img->height()};
    const pr::Rect changed = g_composite.TakeChanged();
    const bool keep = same && g_canvasCache.hasAlpha == hasAlpha;
    if (keep && g_layers.NeedsComposite()) area = changed;
    // One opaque layer: the bitmap holds the same bytes, so compare to find what was painted.
    if (keep && !g_layers.NeedsComposite() && !hasAlpha) {
        const auto* held = static_cast<const std::uint32_t*>(g_canvasCache.bits);
        const std::uint32_t* now = img->Bitmap();
        const int w = img->width();
        int x0 = w, x1 = -1, y0 = -1, y1 = -1;
        GdiFlush();
        for (int y = 0; y < img->height(); ++y) {
            const std::uint32_t* a = now + static_cast<std::size_t>(y) * w;
            const std::uint32_t* b = held + static_cast<std::size_t>(y) * w;
            if (std::memcmp(a, b, static_cast<std::size_t>(w) * 4u) == 0) continue;
            int first = 0, last = w - 1;
            while (a[first] == b[first]) ++first;
            while (a[last] == b[last]) --last;
            x0 = std::min(x0, first);
            x1 = std::max(x1, last);
            if (y0 < 0) y0 = y;
            y1 = y;
        }
        area = y0 < 0 ? pr::Rect{0, 0, 0, 0} : pr::Rect{x0, y0, x1 - x0 + 1, y1 - y0 + 1};
    }

    if (!g_canvasCache.dib || g_canvasCache.w != img->width() || g_canvasCache.h != img->height()) {
        if (g_canvasCache.dib) DeleteObject(g_canvasCache.dib);
        g_canvasCache = CanvasBitmapCache{};
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = img->width();
        info.bmiHeader.biHeight = -img->height();
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        HDC mem = CreateCompatibleDC(hdc);
        g_canvasCache.dib = CreateDIBSection(mem, &info, DIB_RGB_COLORS, &g_canvasCache.bits,
                                             nullptr, 0);
        DeleteDC(mem);
        area = pr::Rect{0, 0, img->width(), img->height()};
    }
    g_canvasCache.image = img;
    g_canvasCache.revision = img->revision();
    g_canvasCache.sig = dsig;
    g_canvasCache.w = img->width();
    g_canvasCache.h = img->height();
    g_canvasCache.hasAlpha = hasAlpha;
    if (!g_canvasCache.dib || !g_canvasCache.bits || area.w <= 0 || area.h <= 0) return;
    MarkScaledViewStale(area);

    GdiFlush();   // GDI may still be reading the bitmap from the last repaint
    for (int y = area.y; y < area.y + area.h; ++y) {
        const std::size_t at = (static_cast<std::size_t>(y) * img->width() + area.x) * 4u;
        const std::uint8_t* src = reinterpret_cast<const std::uint8_t*>(img->Bitmap()) + at;
        std::uint8_t* dst = static_cast<std::uint8_t*>(g_canvasCache.bits) + at;
        const std::size_t count = static_cast<std::size_t>(area.w) * 4u;
        if (!hasAlpha) {
            // Opaque image: bulk copy, no per-pixel premultiply.
            std::memcpy(dst, src, count);
            continue;
        }
        for (std::size_t i = 0; i < count; i += 4) {
            const std::uint8_t a = src[i + 3];
            dst[i] = static_cast<std::uint8_t>((src[i] * a + 127) / 255);
            dst[i + 1] = static_cast<std::uint8_t>((src[i + 1] * a + 127) / 255);
            dst[i + 2] = static_cast<std::uint8_t>((src[i + 2] * a + 127) / 255);
            dst[i + 3] = a;
        }
    }
}

void DrawCanvas(HDC hdc, const RECT& canvas) {
    const int w = g.image->width();
    const int h = g.image->height();
    const int dw = w * g.zoom, dh = h * g.zoom;
    EnsureCanvasBitmap(hdc);

    if (g_canvasCache.hasAlpha) {
        // One pattern fill replaces the previous thousands of tile brushes.
        static HBRUSH checker = nullptr;
        if (!checker) {
            BITMAPINFO ci{};
            ci.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            ci.bmiHeader.biWidth = 16; ci.bmiHeader.biHeight = -16;
            ci.bmiHeader.biPlanes = 1; ci.bmiHeader.biBitCount = 32;
            ci.bmiHeader.biCompression = BI_RGB;
            HDC tmp = CreateCompatibleDC(hdc);
            void* tileBits = nullptr;
            HBITMAP tile = CreateDIBSection(tmp, &ci, DIB_RGB_COLORS, &tileBits, nullptr, 0);
            if (tile && tileBits) {
                auto* px = static_cast<std::uint32_t*>(tileBits);
                for (int y = 0; y < 16; ++y)
                    for (int x = 0; x < 16; ++x)
                        px[y * 16 + x] = ((x / 8 + y / 8) % 2 == 0)
                                             ? RGB(255, 255, 255) : RGB(204, 204, 204);
                checker = CreatePatternBrush(tile);
            }
            if (tile) DeleteObject(tile);
            DeleteDC(tmp);
        }
        RECT full{canvas.left, canvas.top, canvas.left + dw, canvas.top + dh};
        if (checker) FillRect(hdc, &full, checker);
    }

    if (g_canvasCache.dib) {
        const HBITMAP shrunk = dw > 0 && dh > 0 && dw < w && dh < h ? ScaledView(hdc, dw, dh) : nullptr;
        HDC mem = CreateCompatibleDC(hdc);
        HGDIOBJ old = SelectObject(mem, shrunk ? shrunk : g_canvasCache.dib);
        if (g_canvasCache.hasAlpha) {
            BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            AlphaBlend(hdc, canvas.left, canvas.top, dw, dh, mem, 0, 0, shrunk ? dw : w, shrunk ? dh : h, bf);
        } else if (shrunk) {
            BitBlt(hdc, canvas.left, canvas.top, dw, dh, mem, 0, 0, SRCCOPY);
        } else if (g.zoom == 1) {
            BitBlt(hdc, canvas.left, canvas.top, w, h, mem, 0, 0, SRCCOPY);
        } else {
            SetStretchBltMode(hdc, g.zoom < 1 ? HALFTONE : COLORONCOLOR);
            SetBrushOrgEx(hdc, 0, 0, nullptr);
            StretchBlt(hdc, canvas.left, canvas.top, dw, dh, mem, 0, 0, w, h, SRCCOPY);
        }
        SelectObject(mem, old);
        DeleteDC(mem);
    }

    if (g_mode == EditorMode::Advanced && (!g_guides.Empty() || g_guideDrag.active)) {
        HPEN guide = CreatePen(PS_SOLID, 1, RGB(0, 160, 220));
        const HPEN before = static_cast<HPEN>(SelectObject(hdc, guide));
        const int gw = g.image->width(), gh = g.image->height();
        auto vertical = [&](int px) {
            const int sx = canvas.left + px * g.zoom + (1 * g.zoom) / 2;
            MoveToEx(hdc, sx, canvas.top, nullptr);
            LineTo(hdc, sx, canvas.top + gh * g.zoom);
        };
        auto horizontal = [&](int py) {
            const int sy = canvas.top + py * g.zoom + (1 * g.zoom) / 2;
            MoveToEx(hdc, canvas.left, sy, nullptr);
            LineTo(hdc, canvas.left + gw * g.zoom, sy);
        };
        for (int i = 0; i < static_cast<int>(g_guides.vertical.size()); ++i)
            if (!(g_guideDrag.active && g_guideDrag.vertical && g_guideDrag.index == i)) vertical(g_guides.vertical[i]);
        for (int i = 0; i < static_cast<int>(g_guides.horizontal.size()); ++i)
            if (!(g_guideDrag.active && !g_guideDrag.vertical && g_guideDrag.index == i)) horizontal(g_guides.horizontal[i]);
        if (g_guideDrag.active) {
            if (g_guideDrag.vertical) vertical(g_guideDrag.position); else horizontal(g_guideDrag.position);
        }
        SelectObject(hdc, before);
        DeleteObject(guide);
    }

    if (g.showGrid && g.zoom >= 4) {
        HPEN grid = CreatePen(PS_SOLID, 1, RGB(190, 190, 190));
        const HPEN old = static_cast<HPEN>(SelectObject(hdc, grid));
        const int step = 8 * g.zoom;
        for (int x = canvas.left; x <= canvas.left + w * g.zoom; x += step) {
            MoveToEx(hdc, x, canvas.top, nullptr);
            LineTo(hdc, x, canvas.top + h * g.zoom);
        }
        for (int y = canvas.top; y <= canvas.top + h * g.zoom; y += step) {
            MoveToEx(hdc, canvas.left, y, nullptr);
            LineTo(hdc, canvas.left + w * g.zoom, y);
        }
        SelectObject(hdc, old);
        DeleteObject(grid);
    }

    if (g.tool && IsSelectionKind(g.tool->Kind())) {
        if (auto* ms = dynamic_cast<MagicSelectTool*>(g.tool.get())) {
            // Marching outline of the mask (cached by the tool).
            const int cell = std::max(1, 1 * g.zoom);
            HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
            HBRUSH dark = CreateSolidBrush(ui_theme::ActiveTokens().kSliderFill);
            for (const Point& op : ms->Outline()) {
                RECT cr{canvas.left + op.x * g.zoom, canvas.top + op.y * g.zoom, 0, 0};
                cr.right = cr.left + cell; cr.bottom = cr.top + cell;
                FillRect(hdc, &cr, ((op.x + op.y) & 2) ? white : dark);
            }
            DeleteObject(white);
            DeleteObject(dark);
        }
        if (auto* ff = dynamic_cast<FreeFormSelectionTool*>(g.tool.get())) {
            const auto& pts = ff->Points();
            if (pts.size() >= 2) {
                std::vector<POINT> screenPts;
                screenPts.reserve(pts.size());
                for (const auto& pt : pts)
                    screenPts.push_back(POINT{canvas.left + pt.x * g.zoom, canvas.top + pt.y * g.zoom});
                HPEN lpen = CreatePen(PS_DOT, 1, ui_theme::ActiveTokens().kSliderFill);
                HGDIOBJ oldPen = SelectObject(hdc, lpen);
                Polyline(hdc, screenPts.data(), static_cast<int>(screenPts.size()));
                SelectObject(hdc, oldPen);
                DeleteObject(lpen);
            }
        }
    }
    if (g.tool) {
        {
            const Rect er = g.tool->EditRect();   // a shape still being edited: dashed box + 8 handles
            if (er.w > 0 && er.h > 0) {
                HGDIOBJ oldBr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
                HPEN dash = CreatePen(PS_DASH, 1, ui_theme::ActiveTokens().kSliderFill);
                HGDIOBJ oldPen = SelectObject(hdc, dash);
                const double angle = g.tool->EditAngle();
                POINT box[5];
                const int corners[5] = {5, 6, 8, 7, 5};
                for (int i = 0; i < 5; ++i)
                    box[i] = TurnAbout(canvas, er, SelectionHandlePoint(canvas, er, corners[i]), angle);
                const int oldBk = SetBkMode(hdc, TRANSPARENT);   // the shape shows between the dashes
                Polyline(hdc, box, 5);
                SetBkMode(hdc, oldBk);
                const POINT knob = ShapeRotateHandlePoint(canvas, er, angle);
                HPEN solid = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kSliderFill);
                SelectObject(hdc, solid);
                SelectObject(hdc, GetStockObject(WHITE_BRUSH));
                Ellipse(hdc, knob.x - 6, knob.y - 6, knob.x + 7, knob.y + 7);
                for (int handle = 1; handle <= 8; ++handle) {
                    const POINT p = TurnAbout(canvas, er, SelectionHandlePoint(canvas, er, handle), angle);
                    Rectangle(hdc, p.x - 3, p.y - 3, p.x + 3, p.y + 3);
                }
                SelectObject(hdc, oldPen);
                SelectObject(hdc, oldBr);
                DeleteObject(solid);
                DeleteObject(dash);
            }
        }
    }
    if (g.tool && IsSelectionKind(g.tool->Kind())) {
        const auto regions = g.tool->SelectionRects();
        for (const Rect& r : regions) {
            if (r.w <= 0 || r.h <= 0) continue;
            const int left = canvas.left + r.x * g.zoom;
            const int top = canvas.top + r.y * g.zoom;
            const int right = left + r.w * g.zoom;
            const int bottom = top + r.h * g.zoom;
            HGDIOBJ oldBr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
            HPEN wpen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
            HGDIOBJ oldPen = SelectObject(hdc, wpen);
            Rectangle(hdc, left, top, right, bottom);
            HPEN dash = CreatePen(PS_DASH, 1, ui_theme::ActiveTokens().kSliderFill);
            SelectObject(hdc, dash);
            Rectangle(hdc, left, top, right, bottom);
            SelectObject(hdc, oldPen);
            SelectObject(hdc, oldBr);
            DeleteObject(wpen);
            DeleteObject(dash);
            if (regions.size() == 1) {
                if (g.toolKind != PaintToolKind::MagicSelect)   // a magic mask has no box to resize
                    DrawSelectionHandles(hdc, canvas, r);
                if (IsMovableSelectionTool() && !SelectionIsInverted()) DrawRotateHandle(hdc, canvas, r);
            }
        }
    }
}

static void DrawVSeparator(HDC hdc, int x, int top, int bottom) {
    HPEN pen = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
    HGDIOBJ old = SelectObject(hdc, pen);
    MoveToEx(hdc, x, top + 8, nullptr);
    LineTo(hdc, x, bottom - 8);
    SelectObject(hdc, old);
    DeleteObject(pen);
}

// Draws a one-line label in the current font, using a smaller size when the rect is too narrow
// for it (the ribbon is squeezed on narrow windows but the font is not). Returns false, drawing
// nothing, when even the smallest readable size would not fit.
static bool DrawFittedLabel(HDC hdc, const wchar_t* text, RECT r, UINT format) {
    const int avail = r.right - r.left;
    const HGDIOBJ current = GetCurrentObject(hdc, OBJ_FONT);
    LOGFONTW lf{};
    if (avail <= 0 || !GetObjectW(current, sizeof(lf), &lf)) return false;
    const int full = std::abs(lf.lfHeight), smallest = std::min(full, 10);
    HFONT fitted = nullptr;
    bool fits = false;
    for (int height = full; height >= smallest && !fits; --height) {
        if (height < full) {
            if (fitted) {
                SelectObject(hdc, current);
                DeleteObject(fitted);
            }
            lf.lfHeight = -height;
            fitted = CreateFontIndirectW(&lf);
            SelectObject(hdc, fitted);
        }
        SIZE size{};
        GetTextExtentPoint32W(hdc, text, static_cast<int>(wcslen(text)), &size);
        fits = size.cx <= avail;
    }
    if (fits) DrawTextW(hdc, text, -1, &r, format | DT_SINGLELINE | DT_NOPREFIX);
    if (fitted) {
        SelectObject(hdc, current);
        DeleteObject(fitted);
    }
    return fits;
}

static void DrawCmdBtn(HDC hdc, const RECT& r, const char* icon, const wchar_t* label,
                       bool selected, bool hovered, bool iconOnly, bool dropdown = false,
                       bool enabled = true) {
    COLORREF bg = selected ? ui_theme::ActiveTokens().kBtnChecked
                           : (hovered && enabled ? ui_theme::ActiveTokens().kBtnHover : ui_theme::ActiveTokens().kSurface);
    COLORREF border = selected ? ui_theme::ActiveTokens().kBtnCheckedBorder
                               : (hovered && enabled ? ui_theme::ActiveTokens().kDivider : ui_theme::ActiveTokens().kCardBorder);
    HBRUSH br = CreateSolidBrush(bg);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    HGDIOBJ oldBr = SelectObject(hdc, br);
    RoundRect(hdc, r.left, r.top, r.right, r.bottom, ui_theme::Px(6), ui_theme::Px(6));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);

    // Fluent top-edge light on active/hovered controls.
    if (enabled && (selected || hovered)) {
        HPEN hl = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
        HGDIOBJ old = SelectObject(hdc, hl);
        MoveToEx(hdc, r.left + 4, r.top + 1, nullptr);
        LineTo(hdc, r.right - 4, r.top + 1);
        SelectObject(hdc, old);
        DeleteObject(hl);
    }

    const int bw = r.right - r.left;
    const int bh = r.bottom - r.top;
    const bool compactHoriz = (!iconOnly && bh <= ui_theme::Px(40));

    SetIconDisabled(!enabled);
    if (icon) {
        if (compactHoriz) {
            const int isz = ScaledIconSize(18);
            DrawIconAtSize(hdc, icon, r.left + ui_theme::Px(5), r.top + (bh - isz) / 2, isz);
        } else {
            // Paint 11 measured (Session 259): 20px icons in 40px tool buttons,
            // 30px in its 50x67 split buttons. Ours sit between: 24px in the
            // tall labelled buttons, 20px icon-only.
            int isz = ScaledIconSize(iconOnly ? 20 : 24);
            // An icon-only button keeps a small margin so the icon never outgrows its box.
            if (iconOnly) isz = std::max(8, std::min(isz, std::min(bw, bh) - ui_theme::Px(6)));
            const int ix = r.left + (bw - isz) / 2;
            const int iy = r.top + (iconOnly ? (bh - isz) / 2 : ui_theme::Px(10));
            DrawIconFilled(hdc, icon, ix, iy, isz);
        }
    }
    SetIconDisabled(false);
    if (label && !iconOnly) {
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, enabled ? ui_theme::ActiveTokens().kTextPrimary : ui_theme::ActiveTokens().kDisabledText);
        if (compactHoriz) {
            // The label starts after the icon as drawn (which shrinks with the ribbon).
            const int lead = icon ? ui_theme::Px(5) + ScaledIconSize(18) + ui_theme::Px(3) : ui_theme::Px(4);
            const RECT tr{r.left + lead, r.top, r.right - (dropdown ? 13 : ui_theme::Px(3)), r.bottom};
            // Too narrow even for small type: the icon (with its tooltip) stands alone. A button
            // without an icon has nothing else to show, so its label is cut instead.
            if (!DrawFittedLabel(hdc, label, tr, icon ? DT_LEFT | DT_VCENTER : DT_CENTER | DT_VCENTER) && !icon) {
                RECT cut = tr;
                DrawTextW(hdc, label, -1, &cut, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            }
        } else {
            const RECT tr{r.left + 2, r.top + ui_theme::Px(40), r.right - 2, r.bottom - ui_theme::Px(4)};
            if (!DrawFittedLabel(hdc, label, tr, DT_CENTER | DT_VCENTER) && !icon) {
                RECT cut = tr;
                DrawTextW(hdc, label, -1, &cut, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            }
        }
    }
    if (dropdown) {
        const int cx = r.right - 8;
        // On a large button the arrow sits beside the icon, clear of the label.
        const int cy = bh <= ui_theme::Px(40) ? (r.top + bh / 2) : (r.top + ui_theme::Px(23));
        POINT pts[3] = {{cx - 3, cy - 1}, {cx + 3, cy - 1}, {cx, cy + 2}};
        const COLORREF arrowCol = enabled ? ui_theme::ActiveTokens().kGroupText : ui_theme::ActiveTokens().kDisabledText;
        HBRUSH ar = CreateSolidBrush(arrowCol);
        HPEN ap = CreatePen(PS_SOLID, 1, arrowCol);
        HGDIOBJ oa = SelectObject(hdc, ar);
        HGDIOBJ op = SelectObject(hdc, ap);
        Polygon(hdc, pts, 3);
        SelectObject(hdc, op);
        SelectObject(hdc, oa);
        DeleteObject(ap);
        DeleteObject(ar);
    }
}

// Cut / Delete: replaces the selected pixels with `hole`, following soft and shaped masks.
void EraseSelected(Image& image, Color hole) {
    if (!g.tool) return;
    if (!g.tool->HasMask()) {
        for (const Rect& r : g.tool->SelectionRects())
            if (r.w > 0 && r.h > 0) image.FillRect(r, hole);
        return;
    }
    const Rect r = g.tool->SelectionRect();
    for (int y = r.y; y < r.y + r.h; ++y)
        for (int x = r.x; x < r.x + r.w; ++x) {
            const int cover = g.tool->Coverage(Point{x, y});
            if (cover) image.SetPixel(Point{x, y}, pr::MixByCoverage(image.GetPixel(Point{x, y}), hole, cover));
        }
}

bool HasActiveSelection() {
    if (!g.tool) return false;
    for (const Rect& r : g.tool->SelectionRects())
        if (r.w > 0 && r.h > 0) return true;
    return false;
}

bool SelectionIsInverted() {
    return g.tool && g.tool->SelectionInverted();
}

void SetSelectionRect(const Rect& rect) {
    if (!g.tool) return;
    const Point end{rect.x + std::max(0, rect.w), rect.y + std::max(0, rect.h)};
    g.tool->OnStylusDown(Point{rect.x, rect.y});
    g.tool->OnStylusMove(end);
}

void ApplySelectionDragPreview(int dx, int dy) {
    ComposeFloat(Point{g_selDrag.src.x + dx, g_selDrag.src.y + dy});
}

// ---- Fix page (perspective): its own fit-to-window view with four draggable corners ----
bool g_pageFix = false;
pr::Quad g_pageQuad;
int g_pageDrag = -1;
const Image* g_pageImage = nullptr;   // the picture the corners belong to
Size g_pageImageSize{};

bool PageFixActive() {
    if (g_pageFix && (g.image.get() != g_pageImage || g.image->width() != g_pageImageSize.w ||
                      g.image->height() != g_pageImageSize.h)) {
        g_pageFix = false;
        g_pageDrag = -1;
    }
    return g_pageFix;
}

// Where the whole picture sits while the corners are being placed, and its scale.
RECT PageFixRect(double& scale) {
    const RECT vp = ViewportRect();
    const int vw = std::max(1, static_cast<int>(vp.right - vp.left) - 24);
    const int vh = std::max(1, static_cast<int>(vp.bottom - vp.top) - 56);
    scale = std::min(8.0, std::min(vw / static_cast<double>(g.image->width()),
                                   vh / static_cast<double>(g.image->height())));
    const int w = std::max(1, static_cast<int>(g.image->width() * scale));
    const int h = std::max(1, static_cast<int>(g.image->height() * scale));
    const int left = vp.left + (static_cast<int>(vp.right - vp.left) - w) / 2;
    const int top = vp.top + 32 + (vh - h) / 2;
    return RECT{left, top, left + w, top + h};
}

POINT PageCornerPoint(int i) {
    double scale = 1;
    const RECT r = PageFixRect(scale);
    return POINT{r.left + static_cast<LONG>(std::lround(g_pageQuad.x[i] * scale)),
                 r.top + static_cast<LONG>(std::lround(g_pageQuad.y[i] * scale))};
}

int HitPageCorner(int x, int y) {
    int best = -1;
    double distance = 28.0;
    for (int i = 0; i < 4; ++i) {
        const POINT p = PageCornerPoint(i);
        const double d = std::hypot(p.x - x, p.y - y);
        if (d < distance) { distance = d; best = i; }
    }
    return best;
}

void MovePageCorner(int i, int x, int y) {
    double scale = 1;
    const RECT r = PageFixRect(scale);
    g_pageQuad.x[i] = std::max(0.0, std::min<double>(g.image->width(), (x - r.left) / scale));
    g_pageQuad.y[i] = std::max(0.0, std::min<double>(g.image->height(), (y - r.top) / scale));
}

// Outline of the retouch brush under the mouse, plus a cross where the clone stamp reads.
void DrawRetouchRing(HDC dc) {
    if (!pr::RetouchTool::Handles(g.toolKind) || !g.tool) return;
    const RECT view = ViewportRect();
    const double zoom = g.zoom.factor;
    const RECT canvas = CanvasRect();
    const int saved = SaveDC(dc);
    IntersectClipRect(dc, view.left, view.top, view.right, view.bottom);
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    const int radius = std::max(2, static_cast<int>(std::lround(pr::RetouchTool::RadiusFor(g.tool->GetThickness()) * zoom)));
    const bool inside = PtInRect(&view, g_retouchMouse) != FALSE;
    if (inside)
        for (int ring = 0; ring < 2; ++ring) {   // dark outside, light inside: visible on any picture
            SetDCPenColor(dc, ring ? RGB(255, 255, 255) : RGB(0, 0, 0));
            const int r = radius - ring;
            Ellipse(dc, g_retouchMouse.x - r, g_retouchMouse.y - r, g_retouchMouse.x + r + 1, g_retouchMouse.y + r + 1);
        }
    if (g.toolKind == PaintToolKind::CloneStamp && g_clone.hasSource) {
        int sx = canvas.left + static_cast<int>(std::lround(g_clone.source.x * zoom));
        int sy = canvas.top + static_cast<int>(std::lround(g_clone.source.y * zoom));
        if (g_clone.hasOffset && inside) {
            sx = g_retouchMouse.x + static_cast<int>(std::lround(g_clone.offset.x * zoom));
            sy = g_retouchMouse.y + static_cast<int>(std::lround(g_clone.offset.y * zoom));
        }
        for (int pass = 0; pass < 2; ++pass) {
            SetDCPenColor(dc, pass ? RGB(255, 255, 255) : RGB(0, 0, 0));
            MoveToEx(dc, sx - 8, sy + pass, nullptr); LineTo(dc, sx + 9, sy + pass);
            MoveToEx(dc, sx + pass, sy - 8, nullptr); LineTo(dc, sx + pass, sy + 9);
        }
    }
    RestoreDC(dc, saved);
}

void DrawPageFix(HDC dc) {
    const RECT ws = WorkspaceRect();
    HBRUSH back = CreateSolidBrush(RGB(58, 58, 58));
    FillRect(dc, &ws, back);
    DeleteObject(back);
    double scale = 1;
    const RECT r = PageFixRect(scale);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = g.image->width();
    info.bmiHeader.biHeight = -g.image->height();
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchDIBits(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, 0, 0, g.image->width(),
                  g.image->height(), g.image->Bitmap(), &info, DIB_RGB_COLORS, SRCCOPY);

    POINT corners[5];
    for (int i = 0; i < 4; ++i) corners[i] = PageCornerPoint(i);
    corners[4] = corners[0];
    const bool usable = pr::QuadIsUsable(g_pageQuad);
    HPEN pen = CreatePen(PS_SOLID, 2, usable ? RGB(0, 150, 255) : RGB(230, 60, 60));
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(WHITE_BRUSH));
    Polyline(dc, corners, 5);
    for (int i = 0; i < 4; ++i)
        Ellipse(dc, corners[i].x - 8, corners[i].y - 8, corners[i].x + 9, corners[i].y + 9);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);

    RECT hint{ws.left, ws.top + 8, ws.right, ws.top + 32};
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    HGDIOBJ oldFont = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    DrawTextW(dc, L"Drag the four dots onto the page corners.  Enter = apply,  Esc = cancel", -1, &hint,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, oldFont);
}

CommandLayout BuildCommandLayout() {
    CommandLayout L;
    const int top = CommandBarTop() + 4;
    const int tab = g_activeRibbonTab;  // 0 Home, 1 Image, 2 View, 3 Text
    const bool hasSel = HasActiveSelection();
    int x = 8;

    auto addBtn = [&](int bx, int by, int bw, int bh, int cmd, const wchar_t* label,
                      const char* icon, bool sel = false, bool dropdown = false,
                      bool enabled = true) {
        CommandButton b;
        b.rect = RECT{bx, by, bx + bw, by + bh};
        b.command = cmd;
        b.label = label;
        b.icon = icon;
        b.toggle = sel;
        b.dropdown = dropdown;
        b.enabled = enabled;
        L.buttons.push_back(b);
    };

    // Quick Actions & Clipboard (3x2: Save, Undo, Redo / Cut, Copy, Paste)
    const int qatLeft = x;
    addBtn(x + 4, top + 4, 28, 34, 102, nullptr, "save.png", false, false, true);
    addBtn(x + 34, top + 4, 28, 34, 200, nullptr,
           g.stock.CanUndo() ? "ms_undo.png" : "ms_undo_disabled.png",
           false, false, g.stock.CanUndo());
    addBtn(x + 64, top + 4, 28, 34, 201, nullptr,
           g.stock.CanRedo() ? "ms_redo.png" : "ms_redo_disabled.png",
           false, false, g.stock.CanRedo());
    addBtn(x + 4, top + 42, 28, 34, 202, nullptr, "office_cut.png", false, false, hasSel);
    addBtn(x + 34, top + 42, 28, 34, 203, nullptr, "office_copy.png", false, false, hasSel);
    addBtn(x + 64, top + 42, 28, 34, 204, nullptr, "office_paste.png", false, false, true);
    x += 96;
    L.groups.push_back({L"Clipboard", qatLeft, x});
    x += 6;

    if (tab == 0) {
    // Image group - same order as the Paint on this PC (Select, Crop, Resize,
    // Rotate); the icons and commands are ours and unchanged.
    const int imgLeft = x;
    const bool selActive = IsSelectionKind(g.toolKind);
    const char* selIcon =
        (g.toolKind == PaintToolKind::MagicSelect) ? "magic.png"
        : (g.toolKind == PaintToolKind::FreeFormSelection) ? "freeform.png" : "select.png";
    addBtn(x + 4, top + 4, 48, 72, 9004, L"Select", selIcon, selActive, true);
    addBtn(x + 56, top + 4, 44, 72, 407, L"Crop", "crop.png", false, false, hasSel);
    addBtn(x + 104, top + 4, 48, 72, 405, L"Resize", "resize.png", false, false);
    addBtn(x + 156, top + 4, 78, 34, 9006, L"Rotate", "rotate.png", false, true);
    addBtn(x + 156, top + 42, 78, 34, 9005, L"Flip", "flip.png", false, true);
    addBtn(x + 238, top + 4, 58, 72, 421, L"Cutout", "remove_bg.png");
    x += 300;
    L.groups.push_back({L"Image", imgLeft, x});
    x += 6;

    // Tools group (2 rows x 3) — Easy mode only. In Advanced mode the docked
    // tools palette on the left is the single source for tools, so this group
    // is hidden rather than duplicated. Every other Home group is unchanged.
    if (RibbonToolsGroupVisible(g_mode)) {
    const int toolsLeft = x;
    const int tx[] = {x + 4, x + 38, x + 72};
    addBtn(tx[0], top + 4, 30, 34, 806, nullptr, "pencil.png", g.toolKind == PaintToolKind::Pencil);
    addBtn(tx[1], top + 4, 30, 34, 803, nullptr, "fill.png", g.toolKind == PaintToolKind::FloodFill);
    addBtn(tx[2], top + 4, 30, 34, 810, nullptr, "text.png", g.toolKind == PaintToolKind::Text);
    addBtn(tx[0], top + 42, 30, 34, 802, nullptr, "eraser.png", g.toolKind == PaintToolKind::Eraser);
    addBtn(tx[1], top + 42, 30, 34, 804, nullptr, "picker.png", g.toolKind == PaintToolKind::PickColor);
    addBtn(tx[2], top + 42, 30, 34, 805, nullptr, "zoom.png", g.toolKind == PaintToolKind::Zoom);
    addBtn(x + 106, top + 4, 30, 34, 325, nullptr, "hand_glyph.png", g_handMode);
    x += 140;
    L.groups.push_back({L"Tools", toolsLeft, x});
    x += 6;
    }
    }  // tab == Home

    if (tab == 1) {
        if (g_mode == EditorMode::Advanced) {
            // Compact groups: the main command stays a button and the rest
            // live in one dropdown each, so the tab fits a normal window.
            const int photoLeft = x;
            addBtn(x + 4, top + 4, 88, 34, 430, L"Auto fix", "autofix_glyph.png");
            addBtn(x + 4, top + 42, 88, 34, 431, L"Levels", "levels_glyph.png");
            addBtn(x + 96, top + 4, 88, 34, 438, L"Curves", "curves_glyph.png");
            addBtn(x + 96, top + 42, 88, 34, 504, PageFixActive() ? L"Apply / Cancel" : L"More photo",
                   PageFixActive() ? "apply_glyph.png" : "page_glyph.png", PageFixActive(), true);
            x += 188;
            L.groups.push_back({L"Photo", photoLeft, x});
            x += 6;
            const int detailLeft = x;
            addBtn(x + 4, top + 4, 76, 72, 503, L"Detail", "sharpen_glyph.png", false, true);
            x += 84;
            L.groups.push_back({L"Detail", detailLeft, x});
            x += 6;
            const int retouchLeft = x;
            addBtn(x + 4, top + 4, 76, 72, 479, L"Retouch", "brush.png", pr::RetouchTool::Handles(g.toolKind), true);
            x += 84;
            L.groups.push_back({L"Retouch", retouchLeft, x});
            x += 6;
            const int createLeft = x;
            addBtn(x + 4, top + 4, 76, 72, 502, L"Create", "fill.png", false, true);
            x += 84;
            L.groups.push_back({L"Create", createLeft, x});
            x += 6;
        }
        // Image tab: large image-operation buttons with sibling-style glyphs.
        const int imgLeft = x;
        addBtn(x + 4, top + 4, 56, 72, 407, L"Crop", "crop.png", false, false, hasSel);
        addBtn(x + 64, top + 4, 78, 34, 9006, L"Rotate", "rotate.png", false, true);
        addBtn(x + 64, top + 42, 78, 34, 9005, L"Flip", "flip.png", false, true);
        addBtn(x + 146, top + 4, 58, 72, 405, L"Resize", "resize.png");
        addBtn(x + 208, top + 4, 64, 72, 505, L"More", "properties.png", false, true);
        x += 276;
        L.groups.push_back({L"Image", imgLeft, x});
        x += 6;
    }

    if (tab == 2) {
        // View tab: zoom, grid/rulers, window modes and print preview.
        // Zoom presets live in one dropdown (like browser tab overflow): the
        // commands and percentages are unchanged, the group is 330px not 616px.
        const int viewLeft = x;
        addBtn(x + 4, top + 4, 64, 72, 506, L"Zoom", "zoom.png", false, true);
        addBtn(x + 72, top + 4, 66, 34, 304, L"Grid", "grid.png", g.showGrid);
        addBtn(x + 72, top + 42, 66, 34, 307, L"Rulers", "ruler.png", g_rulerVisible);
        addBtn(x + 142, top + 4, 84, 34, 308, L"Ribbon", "ribbon.png", g_commandBarVisible);
        addBtn(x + 142, top + 42, 84, 34, 309, L"Full screen", "fullscreen.png", IsFullScreen());
        addBtn(x + 230, top + 4, 96, 34, 310, L"Thumbnail", "thumbnail.png", IsThumbnailVisible());
        addBtn(x + 230, top + 42, 96, 34, 108, L"Print preview", "printpreview.png");
        x += 330;
        L.groups.push_back({L"View", viewLeft, x});
        x += 6;
        if (g_mode == EditorMode::Advanced) {
            const int guidesLeft = x;
            addBtn(x + 4, top + 4, 120, 34, 493, L"Snap", "grid.png", g_snapOn);
            addBtn(x + 4, top + 42, 120, 34, 494, L"Clear guides", "cancel_glyph.png");
            x += 132;
            L.groups.push_back({L"Guides", guidesLeft, x});
            x += 6;
        }
        const int themeLeft = x;
        addBtn(x + 4, top + 4, 110, 34, 322, L"Dark theme", "colors.png",
               ui_theme::CurrentTheme() == ui_theme::Theme::Dark);
        addBtn(x + 4, top + 42, 110, 34, 323, L"Use system", "colors.png", g_themeFollowsSystem);
        x += 120;
        L.groups.push_back({L"Theme", themeLeft, x});
        x += 6;
        const int hideLeft = x;
        addBtn(x + 4, top + 4, 104, 34, 324, L"Auto-hide", "ribbon.png", g_ribbonAutoHide);
        addBtn(x + 4, top + 42, 104, 34, 325, L"Hand (H)", "hand_glyph.png", g_handMode);
        x += 114;
        L.groups.push_back({L"Toolbar", hideLeft, x});
        x += 6;
    }

    if (tab == 4) {
        // Edit tab: everything the old "Menu" button held (Edit / View mode / Help).
        const int editLeft = x;
        addBtn(x + 4, top + 4, 96, 34, 206, L"Select all", "select.png");
        addBtn(x + 4, top + 42, 96, 34, 207, L"Copy merged", "office_copy.png");
        addBtn(x + 104, top + 4, 104, 34, 208, L"Invert selection", "invert.png", false, false, hasSel);
        addBtn(x + 104, top + 42, 104, 34, 112, L"Paste from...", "office_paste.png");
        addBtn(x + 212, top + 4, 96, 34, 205, L"Clear image", "eraser.png");
        addBtn(x + 212, top + 42, 96, 34, 113, L"Copy to...", "office_copy.png");
        x += 312;
        L.groups.push_back({L"Edit", editLeft, x});
        x += 6;
        const int modeLeft = x;
        addBtn(x + 4, top + 4, 112, 34, 320, L"Advanced mode", "ms_palette.png", g_mode == EditorMode::Advanced);
        addBtn(x + 4, top + 42, 112, 34, 321, L"View mode", "thumbnail.png");
        x += 120;
        L.groups.push_back({L"Mode", modeLeft, x});
        x += 6;
        const int helpLeft = x;
        addBtn(x + 4, top + 4, 76, 72, 500, L"About", "properties.png");
        x += 86;
        L.groups.push_back({L"Help", helpLeft, x});
        x += 6;
    }

    if (tab == 3) {
        // Paint shows a contextual Text tab in place of Brushes/Shapes/Size.
        const int textLeft = x;
        L.textToolbar = RECT{x + 2, top + 2, x + 306, top + 88};
        static std::wstring familyLabel;
        familyLabel = g_textFontFamily;
        if (familyLabel.size() > 14) familyLabel = familyLabel.substr(0, 14);
        static std::wstring sizeLabel;
        sizeLabel = std::to_wstring(g_textFontSizePx) + L"px";
        addBtn(x + 4, top + 4, 100, 24, 9300, familyLabel.c_str(), nullptr, false, true);
        addBtn(x + 108, top + 4, 66, 24, 9310, sizeLabel.c_str(), nullptr, false, true);
        // Polished Word 16 style glyphs from the sibling rebuild (owner
        // permission, Session 62); icon-only toggles keep the 28px rhythm.
        addBtn(x + 4, top + 32, 28, 24, 9320, nullptr, "office_bold.png", g_textBold);
        addBtn(x + 34, top + 32, 28, 24, 9321, nullptr, "office_italic.png", g_textItalic);
        addBtn(x + 64, top + 32, 28, 24, 9322, nullptr, "office_underline.png", g_textUnderline);
        addBtn(x + 94, top + 32, 28, 24, 9323, nullptr, "office_strikethrough.png", g_textStrikeOut);
        addBtn(x + 126, top + 32, 80, 24, 9324,
               g_textOpaqueBackground ? L"Opaque" : L"Clear", "office_font_color.png",
               g_textOpaqueBackground);
        addBtn(x + 210, top + 32, 84, 24, 9325, L"Done", nullptr);
        // TextToolbarViewModel alignment commands (left/center/right).
        addBtn(x + 4, top + 60, 40, 24, 9330, L"Left", nullptr, g_textAlign == 0);
        addBtn(x + 50, top + 60, 40, 24, 9331, L"Center", nullptr, g_textAlign == 1);
        addBtn(x + 96, top + 60, 40, 24, 9332, L"Right", nullptr, g_textAlign == 2);
        static const wchar_t* const effectLabels[] = {L"Effect: None", L"Effect: Outline", L"Effect: Shadow", L"Effect: Glow"};
        addBtn(x + 142, top + 60, 152, 24, 9340, effectLabels[g_textEffect & 3], nullptr, g_textEffect != 0);
        x += 306;
        if (g_mode == EditorMode::Advanced) {
            addBtn(x + 4, top + 4, 110, 34, 9341, L"Text layers", "text.png", g_textAsLayer);
            x += 118;
        }
        L.groups.push_back({L"Text", textLeft, x});
        x += 6;
    } else if (tab == 0) {
        // Brushes group
        const int brushLeft = x;
        const bool brushActive = (g.toolKind == PaintToolKind::Brush ||
                                  g.toolKind == PaintToolKind::Airbrush ||
                                  g.toolKind == PaintToolKind::Calligraphic ||
                                  g.toolKind == PaintToolKind::CalligraphyBrush ||
                                  g.toolKind == PaintToolKind::OilBrush ||
                                  g.toolKind == PaintToolKind::Watercolor ||
                                  g.toolKind == PaintToolKind::Marker ||
                                  g.toolKind == PaintToolKind::Crayon ||
                                  g.toolKind == PaintToolKind::NaturalPencil ||
                                  g.toolKind == PaintToolKind::SprayCan ||
                                  g.toolKind == PaintToolKind::PixelPen ||
                                  g.toolKind == PaintToolKind::PictureStamp ||
                                  g.toolKind == PaintToolKind::TextureBrush);
        const char* brushIcon = (g.toolKind == PaintToolKind::Airbrush) ? "airbrush.png"
                              : (g.toolKind == PaintToolKind::Calligraphic ||
                                 g.toolKind == PaintToolKind::CalligraphyBrush) ? "calligraphy.png"
                              : "brush.png";
        addBtn(x + 6, top + 4, 64, 72, 807, L"Brushes", brushIcon, brushActive, true);
        x += 72;
        L.groups.push_back({L"Brushes", brushLeft, x});
        x += 6;

        // Stickers group (Paint 3D 2D feature): vector stickers pasted as a floating selection
        const int stickerLeft = x;
        addBtn(x + 6, top + 4, 58, 72, 830, L"Stickers", "heart_sticker.png", false, true);
        x += 66;
        L.groups.push_back({L"Stickers", stickerLeft, x});
        x += 6;

        // Layers group (source module): opens the Layers panel
        const int layersLeft = x;
        addBtn(x + 6, top + 4, 58, 72, kLayerToggle, L"Layers", "layers_glyph.png", IsLayersPanelVisible() || DockedPanelsVisible(g_mode), false);
        addBtn(x + 68, top + 4, 58, 72, 9900, L"History", "history_glyph.png", DockedPanelsVisible(g_mode), false);
        x += 132;
        L.groups.push_back({L"Layers", layersLeft, x});
        x += 6;

        // Shapes group (8 cols x 3 rows = 24 slots for 23 shapes)
        const int shapesLeft = x;
        L.shapeGrid = RECT{x + 4, top + 4, x + 188, top + 79};
        static const struct { const char* icon; ShapeKind shape; int cmd; } shapeDefs[] = {
            {"line.png", ShapeKind::Rectangle, 811}, {"curve.png", ShapeKind::Rectangle, 812},
            {"oval.png", ShapeKind::Ellipse, 815}, {"rectangle.png", ShapeKind::Rectangle, 814},
            {"rounded_rect.png", ShapeKind::RoundedRectangle, 816}, {"polygon.png", ShapeKind::Rectangle, 813},
            {"triangle.png", ShapeKind::Triangle, 600 + (int)ShapeKind::Triangle},
            {"right_triangle.png", ShapeKind::RightTriangle, 600 + (int)ShapeKind::RightTriangle},
            {"diamond.png", ShapeKind::Diamond, 600 + (int)ShapeKind::Diamond},
            {"pentagon.png", ShapeKind::Pentagon, 600 + (int)ShapeKind::Pentagon},
            {"hexagon.png", ShapeKind::Hexagon, 600 + (int)ShapeKind::Hexagon},
            {"right_arrow.png", ShapeKind::RightArrow, 600 + (int)ShapeKind::RightArrow},
            {"left_arrow.png", ShapeKind::LeftArrow, 600 + (int)ShapeKind::LeftArrow},
            {"up_arrow.png", ShapeKind::UpArrow, 600 + (int)ShapeKind::UpArrow},
            {"down_arrow.png", ShapeKind::DownArrow, 600 + (int)ShapeKind::DownArrow},
            {"four_point_star.png", ShapeKind::FourPointedStar, 600 + (int)ShapeKind::FourPointedStar},
            {"five_point_star.png", ShapeKind::FivePointedStar, 600 + (int)ShapeKind::FivePointedStar},
            {"six_point_star.png", ShapeKind::SixPointedStar, 600 + (int)ShapeKind::SixPointedStar},
            {"rounded_rect_callout.png", ShapeKind::RoundedRectangularCallout, 600 + (int)ShapeKind::RoundedRectangularCallout},
            {"oval_callout.png", ShapeKind::OvalCallout, 600 + (int)ShapeKind::OvalCallout},
            {"cloud_callout.png", ShapeKind::CloudCallout, 600 + (int)ShapeKind::CloudCallout},
            {"heart.png", ShapeKind::Heart, 600 + (int)ShapeKind::Heart},
            {"lightning.png", ShapeKind::Lightning, 600 + (int)ShapeKind::Lightning},
        };
        for (int i = 0; i < 23; ++i) {
            const int col = i % 8;
            const int row = i / 8;
            CommandButton sb;
            sb.rect = RECT{L.shapeGrid.left + col * 23, L.shapeGrid.top + row * 25,
                           L.shapeGrid.left + col * 23 + 21, L.shapeGrid.top + row * 25 + 23};
            sb.command = shapeDefs[i].cmd;
            sb.icon = shapeDefs[i].icon;
            if (sb.command == 811) sb.toggle = (g.toolKind == PaintToolKind::Line);
            else if (sb.command == 812) sb.toggle = (g.toolKind == PaintToolKind::Curve);
            else if (sb.command == 813) sb.toggle = (g.toolKind == PaintToolKind::Polygon);
            else if (sb.command == 814) sb.toggle = (g.toolKind == PaintToolKind::Rectangle);
            else if (sb.command == 815) sb.toggle = (g.toolKind == PaintToolKind::Ellipse);
            else if (sb.command == 816) sb.toggle = (g.toolKind == PaintToolKind::RoundedRectangle);
            else sb.toggle = (g.toolKind == PaintToolKind::AutoShape && g_shapeKind == shapeDefs[i].shape);
            L.shapeButtons.push_back(sb);
        }
        x += 192;
        int outlineThickness = 1;
        g.attributes.GetValue(1, outlineThickness);
        addBtn(x + 2, top + 4, 82, 34, 9001, L"Outline",
               outlineThickness > 0 ? "shape_outline.png" : "shape_nofill.png",
               outlineThickness > 0, true);
        addBtn(x + 2, top + 42, 82, 34, 9002, L"Fill",
               g_shapeFilled ? "shape_fill.png" : "shape_nofill.png",
               g_shapeFilled, true);
        x += 88;
        L.groups.push_back({L"Shapes", shapesLeft, x});
        x += 6;

        // Size group
        const int sizeLeft = x;
        addBtn(x + 4, top + 4, 44, 72, 9003, L"Size", "ms_size.png", false, true);
        x += 52;
        if (g.toolKind == PaintToolKind::FloodFill || g.toolKind == PaintToolKind::MagicSelect) {
            addBtn(x + 4, top + 4, 58, 72, 9007, L"Tolerance", "ms_tolerance.png", false, true);
            x += 66;
        }
        L.groups.push_back({L"Size", sizeLeft, x});
        x += 6;
    }

    // Colors group
    const int colorsLeft = x;
    L.color1 = RECT{x + 4, top + 2, x + 48, top + 44};
    L.color2 = RECT{x + 8, top + 45, x + 44, top + 79};
    for (int i = 0; i < 30; ++i) {   // two rows of standard colours, one of custom colours
        const int col = i % 10;
        const int row = i / 10;
        L.palette.push_back(RECT{x + 56 + col * 21, top + 7 + row * 22,
                                 x + 56 + col * 21 + 17, top + 7 + row * 22 + 17});
    }
    L.editColors = RECT{x + 266, top + 20, x + 306, top + 62};
    x += 310;
    L.groups.push_back({L"Colors", colorsLeft, x});

    // UI size scale: grow every rect around the layout origin (x=8, y=top).
    {
        const double S = ui_theme::g_scale;
        auto up = [&](RECT& r) {
            r.left = 8 + static_cast<int>(std::lround((r.left - 8) * S));
            r.right = 8 + static_cast<int>(std::lround((r.right - 8) * S));
            r.top = top + static_cast<int>(std::lround((r.top - top) * S));
            r.bottom = top + static_cast<int>(std::lround((r.bottom - top) * S));
        };
        for (auto& grp : L.groups) {
            grp.left = 8 + static_cast<int>(std::lround((grp.left - 8) * S));
            grp.right = 8 + static_cast<int>(std::lround((grp.right - 8) * S));
        }
        for (auto& b : L.buttons) up(b.rect);
        for (auto& sb : L.shapeButtons) up(sb.rect);
        for (auto& r : L.palette) up(r);
        up(L.color1);
        up(L.color2);
        up(L.editColors);
        up(L.shapeGrid);
        x = 8 + static_cast<int>(std::lround((x - 8) * S));
    }

    // A ribbon wider than the window scrolls (wheel or the edge arrows) with the Colors group
    // pinned at the right, so labels keep their size instead of being squeezed. Only a window
    // too narrow for that falls back to shrinking everything.
    RECT client{};
    GetClientRect(g.hwnd, &client);
    LONG maxRight = x + 8;
    for (const auto& b : L.buttons) maxRight = std::max(maxRight, b.rect.right);
    for (const auto& sb : L.shapeButtons) maxRight = std::max(maxRight, sb.rect.right);
    for (const auto& r : L.palette) maxRight = std::max(maxRight, r.right);
    maxRight = std::max({maxRight, L.editColors.right, L.color2.right, L.shapeGrid.right});
    const int available = client.right - 16;
    g_commandBarScale = 1.0;
    g_ribbonMaxScroll = 0;
    L.scrollClip = RECT{0, 0, 0, 0};
    const GroupLayout colorsGroup = L.groups.back();
    const int colorsW = static_cast<int>(colorsGroup.right - colorsGroup.left);
    const int newColorsLeft = client.right - 8 - colorsW;
    const int viewRight = newColorsLeft - 4;
    const int contentRight = static_cast<int>(colorsGroup.left);
    // Fit first (shrink moderately to fit, like a browser tab bar compressing):
    // only when shrinking would make the ribbon unreadably small does it
    // scroll instead, with the overflow arrows at the end of the icons.
    const double fitScale = (maxRight > 8 && available > 8)
                                ? static_cast<double>(available - 8) / static_cast<double>(maxRight - 8)
                                : 1.0;
    if (maxRight > 8 && available > 8 && maxRight > available && L.groups.size() > 1 &&
        viewRight >= ui_theme::Px(320) && fitScale < 0.72) {
        g_ribbonMaxScroll = std::max(0, contentRight - viewRight);
        g_ribbonScroll = std::max(0, std::min(g_ribbonScroll, g_ribbonMaxScroll));
        const int dxScroll = -g_ribbonScroll;
        const int dxColors = newColorsLeft - static_cast<int>(colorsGroup.left);
        auto moveRect = [](RECT& r, int dx) { r.left += dx; r.right += dx; };
        for (size_t i = 0; i + 1 < L.groups.size(); ++i) { L.groups[i].left += dxScroll; L.groups[i].right += dxScroll; }
        L.groups.back().left += dxColors; L.groups.back().right += dxColors;
        for (auto& b : L.buttons) moveRect(b.rect, dxScroll);
        for (auto& sb : L.shapeButtons) moveRect(sb.rect, dxScroll);
        moveRect(L.shapeGrid, dxScroll);
        for (auto& r : L.palette) moveRect(r, dxColors);
        moveRect(L.color1, dxColors);
        moveRect(L.color2, dxColors);
        moveRect(L.editColors, dxColors);
        L.scrollClip = RECT{0, CommandBarTop(), viewRight, CommandBarTop() + kCommandBarHeight};
        // Drop controls that are wholly out of view so they cannot be hovered or clicked.
        auto hidden = [&](const RECT& r) { return r.right <= 0 || r.left >= viewRight; };
        L.buttons.erase(std::remove_if(L.buttons.begin(), L.buttons.end(),
                                       [&](const CommandButton& b) { return hidden(b.rect); }), L.buttons.end());
        L.shapeButtons.erase(std::remove_if(L.shapeButtons.begin(), L.shapeButtons.end(),
                                            [&](const CommandButton& b) { return hidden(b.rect); }), L.shapeButtons.end());
    } else if (maxRight > 8 && available > 8 && maxRight > available) {
        g_ribbonScroll = 0;
        const double scale = static_cast<double>(available - 8) / (maxRight - 8);
        g_commandBarScale = scale;
        auto shrink = [scale](RECT& r) {
            r.left = 8 + static_cast<int>(std::lround((r.left - 8) * scale));
            r.right = 8 + static_cast<int>(std::lround((r.right - 8) * scale));
        };
        for (auto& grp : L.groups) {
            grp.left = 8 + static_cast<int>(std::lround((grp.left - 8) * scale));
            grp.right = 8 + static_cast<int>(std::lround((grp.right - 8) * scale));
        }
        for (auto& b : L.buttons) shrink(b.rect);
        for (auto& sb : L.shapeButtons) shrink(sb.rect);
        for (auto& r : L.palette) shrink(r);
        shrink(L.color1);
        shrink(L.color2);
        shrink(L.editColors);
        shrink(L.shapeGrid);
    } else {
        g_ribbonScroll = 0;
    }

    return L;
}

// Tab row geometry (scaled). Word-style: plain text tabs, no filled pill.
static int TabLeft(int index) {      // 0 File, 1 Home, 2 Image, 3 View, 4 Text
    return ui_theme::Px(8) + index * ui_theme::Px(72);
}
static RECT TabRect(int index) {
    return RECT{TabLeft(index), kMenuBarHeight, TabLeft(index) + ui_theme::Px(68),
                kMenuBarHeight + kRibbonTabHeight};
}
RECT FileTabRect() { return TabRect(0); }
RECT HomeTabRect() { return TabRect(1); }
RECT ImageTabRect() { return TabRect(2); }
RECT ViewTabRect() { return TabRect(3); }
RECT TextTabRect() { return TabRect(4); }
RECT EditTabRect() { return TabRect(5); }
// Flat tab strips sit a shade darker than the ribbon in both themes.
static COLORREF TabStripColor() {
    return ui_theme::CurrentTheme() == ui_theme::Theme::Dark ? RGB(22, 22, 22) : RGB(237, 237, 237);
}

void DrawRibbonTabs(HDC hdc) {
    RECT client{};
    GetClientRect(g.hwnd, &client);
    // Tab strip: a flat bar a shade darker than the ribbon (like PDF-XChange) so the raised
    // active tab stands out and every other tab has a visible hover box.
    {
        HBRUSH sb = CreateSolidBrush(TabStripColor());
        RECT sr{0, 0, client.right, kRibbonChromeHeight};
        FillRect(hdc, &sr, sb);
        DeleteObject(sb);
    }
    HGDIOBJ oldFont = SelectObject(hdc, ui_theme::g_fonts.hRibbonFont);
    SetBkMode(hdc, TRANSPARENT);

    // Raised tab like PDF-XChange / classic Office: the active tab is filled with the
    // ribbon colour, has a 1 px border on its left/top/right and is open at the
    // bottom so it merges into the ribbon below (the baseline is skipped under it).
    RECT activeTab{0, 0, 0, 0};
    auto drawTab = [&](const RECT& r, const wchar_t* label, bool active, bool hover) {
        if (hover && !active) {
            HBRUSH hb = CreateSolidBrush(ui_theme::ActiveTokens().kBtnHover);
            HPEN hp = CreatePen(PS_SOLID, 1, RGB(200, 198, 196));
            HGDIOBJ ohb = SelectObject(hdc, hb);
            HGDIOBJ ohp = SelectObject(hdc, hp);
            RoundRect(hdc, r.left + 1, r.top + 4, r.right - 1, r.bottom - 1, 6, 6);
            SelectObject(hdc, ohp);
            SelectObject(hdc, ohb);
            DeleteObject(hp);
            DeleteObject(hb);
        }
        if (active) {
            activeTab = r;
            HBRUSH fb = CreateSolidBrush(ui_theme::ActiveTokens().kSurfaceTop);
            RECT fr{r.left, r.top + 2, r.right, r.bottom};
            FillRect(hdc, &fr, fb);
            DeleteObject(fb);
            HPEN bp = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
            HGDIOBJ ob = SelectObject(hdc, bp);
            MoveToEx(hdc, r.left, r.bottom - 1, nullptr);
            LineTo(hdc, r.left, r.top + 4);
            LineTo(hdc, r.left + 3, r.top + 2);          // rounded top-left corner
            LineTo(hdc, r.right - 4, r.top + 2);
            LineTo(hdc, r.right - 1, r.top + 5);         // rounded top-right corner
            LineTo(hdc, r.right - 1, r.bottom);
            SelectObject(hdc, ob);
            DeleteObject(bp);
        }
        SetTextColor(hdc, ui_theme::ActiveTokens().kTitleText);
        DrawTextW(hdc, label, -1, const_cast<RECT*>(&r), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    };
    drawTab(FileTabRect(), L"File", false, g_hoverMenu == 0);
    drawTab(HomeTabRect(), L"Home", g_activeRibbonTab == 0, g_hoverMenu == 1);
    drawTab(ImageTabRect(), L"Image", g_activeRibbonTab == 1, g_hoverMenu == 2);
    drawTab(ViewTabRect(), L"View", g_activeRibbonTab == 2, g_hoverMenu == 3);
    drawTab(TextTabRect(), L"Text", g_activeRibbonTab == 3, g_hoverMenu == 4);
    drawTab(EditTabRect(), L"Edit", g_activeRibbonTab == 4, g_hoverMenu == 5);

    HPEN line = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
    HGDIOBJ old = SelectObject(hdc, line);
    if (activeTab.right > activeTab.left) {   // leave a gap so the raised tab opens into the ribbon
        MoveToEx(hdc, 0, kRibbonChromeHeight - 1, nullptr);
        LineTo(hdc, activeTab.left + 1, kRibbonChromeHeight - 1);
        MoveToEx(hdc, activeTab.right - 1, kRibbonChromeHeight - 1, nullptr);
        LineTo(hdc, client.right, kRibbonChromeHeight - 1);
    } else {
        MoveToEx(hdc, 0, kRibbonChromeHeight - 1, nullptr);
        LineTo(hdc, client.right, kRibbonChromeHeight - 1);
    }
    SelectObject(hdc, old);
    DeleteObject(line);
    SelectObject(hdc, oldFont);
}

void DrawCommandBar(HDC hdc) {
    if (!g_commandBarVisible) return;
    RECT client;
    GetClientRect(g.hwnd, &client);
    const int top = CommandBarTop();
    const int h = kCommandBarHeight;
    HGDIOBJ oldFont = SelectObject(hdc, ui_theme::g_fonts.hRibbonFont);
    FillVerticalGradient(hdc, RECT{0, top, client.right, top + h},
                         ui_theme::ActiveTokens().kSurfaceTop, ui_theme::ActiveTokens().kSurface);
    HPEN line = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
    HGDIOBJ oldPen = SelectObject(hdc, line);
    MoveToEx(hdc, 0, top + h - 1, nullptr);
    LineTo(hdc, client.right, top + h - 1);
    SelectObject(hdc, oldPen);
    DeleteObject(line);

    CommandLayout L = BuildCommandLayout();
    SetBkMode(hdc, TRANSPARENT);
    const bool scrolling = L.scrollClip.right > L.scrollClip.left;
    const int clipState = SaveDC(hdc);
    if (scrolling) IntersectClipRect(hdc, L.scrollClip.left, L.scrollClip.top, L.scrollClip.right, L.scrollClip.bottom);

    const HGDIOBJ oldGroupFont = SelectObject(hdc, ui_theme::g_fonts.hGroupFont);
    auto drawGroup = [&](size_t i) {
        const auto& grp = L.groups[i];
        if (i + 1 < L.groups.size())
            DrawVSeparator(hdc, grp.right + 2, top, top + h);
        RECT lr{grp.left, top + h - ui_theme::Px(22), grp.right, top + h - ui_theme::Px(4)};
        SetTextColor(hdc, ui_theme::ActiveTokens().kGroupText);
        DrawFittedLabel(hdc, grp.name, lr, DT_CENTER | DT_VCENTER);
    };
    for (size_t i = 0; i < L.groups.size(); ++i)
        if (!(scrolling && i + 1 == L.groups.size())) drawGroup(i);
    SelectObject(hdc, oldGroupFont);

    for (const auto& b : L.buttons) {
        const bool iconOnly = (b.label == nullptr) || (b.icon == nullptr && b.label != nullptr);
        const bool hovered = (g_hoverCmd == b.command && b.command != 0);
        if (b.icon == nullptr && b.label != nullptr) {
            // Glyph-only button (e.g. Undo / Redo)
            DrawCmdBtn(hdc, b.rect, nullptr, nullptr, b.toggle, hovered, true, b.dropdown, b.enabled);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, b.enabled ? ui_theme::ActiveTokens().kTextPrimary : ui_theme::ActiveTokens().kDisabledText);
            RECT tr = b.rect;
            DrawTextW(hdc, b.label, -1, &tr, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        } else {
            DrawCmdBtn(hdc, b.rect, b.icon, b.label, b.toggle, hovered, iconOnly, b.dropdown, b.enabled);
        }
    }

    for (int i = 0; i < static_cast<int>(L.shapeButtons.size()); ++i) {
        const auto& sb = L.shapeButtons[i];
        const bool sel = sb.toggle;
        const bool hov = (g_hoverShapeIdx == i);
        COLORREF sbg = sel ? ui_theme::ActiveTokens().kBtnChecked
                           : (hov ? ui_theme::ActiveTokens().kBtnHover : ui_theme::ActiveTokens().kSurface);
        COLORREF sbd = sel ? ui_theme::ActiveTokens().kBtnCheckedBorder
                           : (hov ? ui_theme::ActiveTokens().kDivider : sbg);
        HBRUSH br = CreateSolidBrush(sbg);
        HPEN p = CreatePen(PS_SOLID, 1, sbd);
        HGDIOBJ op = SelectObject(hdc, p);
        HGDIOBJ ob = SelectObject(hdc, br);
        RoundRect(hdc, sb.rect.left, sb.rect.top, sb.rect.right, sb.rect.bottom, 4, 4);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(p);
        DeleteObject(br);
        DrawIconAtSize(hdc, sb.icon, sb.rect.left + 2, sb.rect.top + 2, ScaledIconSize(18));
    }

    if (scrolling) {   // back to the whole bar: pinned Colors group, its separator and the scroll arrows
        RestoreDC(hdc, clipState);
        const HGDIOBJ gf = SelectObject(hdc, ui_theme::g_fonts.hGroupFont);
        drawGroup(L.groups.size() - 1);
        DrawVSeparator(hdc, L.groups.back().left - 3, top, top + h);
        SelectObject(hdc, gf);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, ui_theme::ActiveTokens().kTextPrimary);
        const int aw = ui_theme::Px(16);
        const int inset = ui_theme::Px(4);
        // Overflow arrows sit at the end of the icons (like browser tab
        // overflow), just before the pinned Colors group — never at the
        // left screen edge.
        if (g_ribbonScroll > 0) {
            RECT a{L.scrollClip.right - inset - 2 * aw, L.scrollClip.top, L.scrollClip.right - inset - aw, L.scrollClip.bottom};
            HBRUSH ab = CreateSolidBrush(ui_theme::ActiveTokens().kBtnHover);
            FillRect(hdc, &a, ab);
            DeleteObject(ab);
            DrawTextW(hdc, L"\u2039", -1, &a, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        if (g_ribbonScroll < g_ribbonMaxScroll) {
            RECT a{L.scrollClip.right - inset - aw, L.scrollClip.top, L.scrollClip.right - inset, L.scrollClip.bottom};
            HBRUSH ab = CreateSolidBrush(ui_theme::ActiveTokens().kBtnHover);
            FillRect(hdc, &a, ab);
            DeleteObject(ab);
            DrawTextW(hdc, L"\u203A", -1, &a, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }

    // Color 1 / Color 2 as in Paint 11: a large circle above a smaller one, ringed when active.
    auto drawActiveColorBtn = [&](const RECT& r, Color c, int radius, bool active, bool hovered) {
        const int cx = (r.left + r.right) / 2;
        const int cy = (r.top + r.bottom) / 2;
        const int rad = std::min(ui_theme::Px(radius), static_cast<int>(r.bottom - r.top) / 2 - 3);
        if (active || hovered) {
            const int ring = rad + ui_theme::Px(3);
            AaEllipse(hdc, cx - ring, cy - ring, cx + ring, cy + ring, CLR_NONE,
                      active ? ui_theme::ActiveTokens().kSliderFill : ui_theme::ActiveTokens().kDisabledText,
                      active ? 2.0f : 1.0f);
        }
        AaEllipse(hdc, cx - rad, cy - rad, cx + rad, cy + rad, RGB(Red(c), Green(c), Blue(c)),
                  ui_theme::ActiveTokens().kDisabledText, 1.0f);
    };
    drawActiveColorBtn(L.color1, g.foreground, 16, g_activeColorSlot == 1, g_hoverColor1);
    drawActiveColorBtn(L.color2, g.background, 13, g_activeColorSlot == 2, g_hoverColor2);

    const Color activeCol = (g_activeColorSlot == 1) ? g.foreground : g.background;
    for (int i = 0; i < static_cast<int>(L.palette.size()); ++i) {
        const RECT r = L.palette[i];
        // Build a square bounding box from the centre so the swatch is a true
        // circle even after the command bar is scaled to a narrow window.
        const int cx = (r.left + r.right) / 2;
        const int cy = (r.top + r.bottom) / 2;
        const int d = std::min(r.right - r.left, r.bottom - r.top);
        if (d < 8) continue;
        const RECT circle{cx - d / 2, cy - d / 2, cx - d / 2 + d, cy - d / 2 + d};
        Color c{};
        if (!PaletteColor(i, c)) {   // third row: a custom slot nobody has filled yet
            AaEllipse(hdc, circle.left, circle.top, circle.right, circle.bottom,
                      CLR_NONE, ui_theme::ActiveTokens().kDisabledText, 1.0f);
            continue;
        }
        const bool match = (Red(c) == Red(activeCol) && Green(c) == Green(activeCol) &&
                            Blue(c) == Blue(activeCol));
        const bool hov = (g_hoverPaletteIdx == i);
        if (match || hov) {
            const int g2 = ui_theme::Px(2);
            AaEllipse(hdc, circle.left - g2, circle.top - g2, circle.right + g2, circle.bottom + g2,
                      CLR_NONE, match ? ui_theme::ActiveTokens().kSliderFill : ui_theme::ActiveTokens().kDisabledText,
                      match ? 2.0f : 1.0f);
        }
        AaEllipse(hdc, circle.left, circle.top, circle.right, circle.bottom,
                  RGB(Red(c), Green(c), Blue(c)), ui_theme::ActiveTokens().kSwatchOutline, 1.0f);
    }
    DrawCmdBtn(hdc, L.editColors, nullptr, nullptr, false, g_hoverEditColors, false);
    const int wheel = std::min(static_cast<int>(L.editColors.right - L.editColors.left), ui_theme::Px(36));
    DrawIconAtSize(hdc, "colors_edit.png", (L.editColors.left + L.editColors.right - wheel) / 2,
                   (L.editColors.top + L.editColors.bottom - wheel) / 2, wheel);
    SelectObject(hdc, oldFont);
}

struct LeftSliderGeom {
    int sx = 0;
    int sy1 = 0, sy2 = 0;
    int oy1 = 0, oy2 = 0;
    int ty1 = 0, ty2 = 0;
    int sliderH = 0;
    bool tolerance = false;
};

LeftSliderGeom GetLeftSliderGeom() {
    RECT client;
    GetClientRect(g.hwnd, &client);
    const int top = CommandBarHeight();
    const int bottom = std::max<LONG>(top + 120, client.bottom - StatusBarHeight());
    const int avail = bottom - top;
    LeftSliderGeom G;
    G.sx = kLeftPanelWidth / 2;
    G.tolerance = g.toolKind == PaintToolKind::FloodFill || g.toolKind == PaintToolKind::MagicSelect;
    if (G.tolerance) {
        // REA: FloodTool exposes a tolerance attribute (GetToleranceAttributeId).
        G.sliderH = std::max(40, std::min(120, (avail - 174) / 3));
        G.sy1 = top + 22;
        G.sy2 = G.sy1 + G.sliderH;
        G.oy1 = G.sy2 + 38;
        G.oy2 = G.oy1 + G.sliderH;
        G.ty1 = G.oy2 + 38;
        G.ty2 = G.ty1 + G.sliderH;
    } else {
        G.sliderH = std::max(50, std::min(150, (avail - 116) / 2));
        G.sy1 = top + 28;
        G.sy2 = G.sy1 + G.sliderH;
        G.oy1 = G.sy2 + 52;
        G.oy2 = G.oy1 + G.sliderH;
    }
    return G;
}

void DrawVerticalSlider(HDC hdc, int cx, int y1, int y2, double frac) {
    frac = std::max(0.0, std::min(1.0, frac));
    const int h = y2 - y1;
    const int thumbY = y2 - static_cast<int>(frac * h);
    HBRUSH track = CreateSolidBrush(ui_theme::ActiveTokens().kSliderTrack);
    HPEN tp = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kSliderTrack);
    HGDIOBJ op = SelectObject(hdc, tp);
    HGDIOBJ ob = SelectObject(hdc, track);
    RoundRect(hdc, cx - 2, y1, cx + 2, y2, 4, 4);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(tp);
    DeleteObject(track);

    if (thumbY < y2) {
        HBRUSH fill = CreateSolidBrush(ui_theme::ActiveTokens().kSliderFill);
        HPEN fp = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kSliderFill);
        op = SelectObject(hdc, fp);
        ob = SelectObject(hdc, fill);
        RoundRect(hdc, cx - 2, thumbY, cx + 2, y2, 4, 4);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(fp);
        DeleteObject(fill);
    }

    AaEllipse(hdc, cx - ui_theme::Px(7), thumbY - ui_theme::Px(7), cx + ui_theme::Px(7),
              thumbY + ui_theme::Px(7), RGB(255, 255, 255), ui_theme::ActiveTokens().kSwatchOutline, 1.0f);
    AaEllipse(hdc, cx - ui_theme::Px(4), thumbY - ui_theme::Px(4), cx + ui_theme::Px(4),
              thumbY + ui_theme::Px(4), ui_theme::ActiveTokens().kSliderFill, CLR_NONE);
}

void DrawLeftPanel(HDC hdc) {
    if (kLeftPanelWidth <= 0) return;
    RECT client;
    GetClientRect(g.hwnd, &client);
    const int top = CommandBarHeight();
    const int bottom = client.bottom - StatusBarHeight();
    HGDIOBJ oldFont = SelectObject(hdc, ui_theme::g_fonts.hGroupFont);
    FillVerticalGradient(hdc, RECT{0, top, kLeftPanelWidth, bottom},
                         ui_theme::ActiveTokens().kSurfaceTop, ui_theme::ActiveTokens().kSurface);
    HPEN line = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
    HGDIOBJ op = SelectObject(hdc, line);
    MoveToEx(hdc, kLeftPanelWidth - 1, top, nullptr);
    LineTo(hdc, kLeftPanelWidth - 1, bottom);
    SelectObject(hdc, op);
    DeleteObject(line);

    const LeftSliderGeom G = GetLeftSliderGeom();
    int thickness = 1;
    g.attributes.GetValue(1, thickness);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, ui_theme::ActiveTokens().kGroupText);

    RECT sl{2, G.sy1 - 20, kLeftPanelWidth - 2, G.sy1 - 4};
    DrawTextW(hdc, L"Size", -1, &sl, DT_CENTER | DT_SINGLELINE);
    DrawVerticalSlider(hdc, G.sx, G.sy1, G.sy2, (thickness - 1) / 39.0);
    std::wstring sizeVal = std::to_wstring(thickness) + L"px";
    RECT sv{2, G.sy2 + 4, kLeftPanelWidth - 2, G.sy2 + 20};
    DrawTextW(hdc, sizeVal.c_str(), -1, &sv, DT_CENTER | DT_SINGLELINE);

    DrawIconAtSize(hdc, "ms_opacity.png", 2, G.oy1 - 17, 10);
    RECT ol{14, G.oy1 - 20, kLeftPanelWidth - 2, G.oy1 - 4};
    DrawTextW(hdc, L"Opacity", -1, &ol, DT_CENTER | DT_SINGLELINE);
    DrawVerticalSlider(hdc, G.sx, G.oy1, G.oy2, g_opacityPercent / 100.0);
    std::wstring opVal = std::to_wstring(g_opacityPercent) + L"%";
    RECT ov{2, G.oy2 + 4, kLeftPanelWidth - 2, G.oy2 + 20};
    DrawTextW(hdc, opVal.c_str(), -1, &ov, DT_CENTER | DT_SINGLELINE);

    if (G.tolerance) {
        double tolerance = 0.0;
        g.attributes.GetValue(2, tolerance);
        DrawIconAtSize(hdc, "ms_tolerance.png", 2, G.ty1 - 17, 10);
        RECT tl{14, G.ty1 - 20, kLeftPanelWidth - 2, G.ty1 - 4};
        DrawTextW(hdc, L"Tolerance", -1, &tl, DT_CENTER | DT_SINGLELINE);
        DrawVerticalSlider(hdc, G.sx, G.ty1, G.ty2, tolerance / 255.0);
        std::wstring tv = std::to_wstring(static_cast<int>(tolerance));
        RECT tval{2, G.ty2 + 4, kLeftPanelWidth - 2, G.ty2 + 20};
        DrawTextW(hdc, tv.c_str(), -1, &tval, DT_CENTER | DT_SINGLELINE);
    }

    SelectObject(hdc, oldFont);
}

struct StatusGeom {
    RECT fit{};
    RECT pct{};
    RECT zoomOut{};
    RECT slider{};
    RECT zoomIn{};
};

StatusGeom GetStatusGeom(const RECT& client) {
    const int zy = client.bottom - StatusBarHeight() + 4;
    StatusGeom S;
    S.fit = RECT{client.right - 310, zy, client.right - 282, zy + 24};
    S.pct = RECT{client.right - 278, zy, client.right - 230, zy + 24};
    S.zoomOut = RECT{client.right - 226, zy, client.right - 198, zy + 24};
    S.slider = RECT{client.right - 192, zy, client.right - 48, zy + 24};
    S.zoomIn = RECT{client.right - 42, zy, client.right - 14, zy + 24};
    return S;
}

void DrawStatus(HDC hdc) {
    if (!g_statusBarVisible) return;
    RECT client;
    GetClientRect(g.hwnd, &client);
    const int top = client.bottom - StatusBarHeight();
    HGDIOBJ oldFont = SelectObject(hdc, ui_theme::g_fonts.hStatusFont);
    FillVerticalGradient(hdc, RECT{0, top, client.right, client.bottom},
                         ui_theme::ActiveTokens().kStatusTop, ui_theme::ActiveTokens().kStatusBg);
    HPEN line = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
    HGDIOBJ op = SelectObject(hdc, line);
    MoveToEx(hdc, 0, top, nullptr);
    LineTo(hdc, client.right, top);
    SelectObject(hdc, op);
    DeleteObject(line);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, ui_theme::ActiveTokens().kStatusText);

    // Left: cursor pos (when inside image), selection size (when active), canvas size
    if (g.cursorX >= 0 && g.cursorY >= 0 && g.image &&
        g.cursorX < g.image->width() && g.cursorY < g.image->height()) {
        std::wstring pos = std::to_wstring(g.cursorX) + L", " +
                           std::to_wstring(g.cursorY) + L"px";
        TextOutW(hdc, 14, top + 8, pos.c_str(), static_cast<int>(pos.size()));
    }
    const Rect selRect = g.tool ? g.tool->SelectionRect() : Rect{};
    if (selRect.w > 0 && selRect.h > 0) {
        std::wstring selStr = std::to_wstring(selRect.w) + L" \u00D7 " +
                              std::to_wstring(selRect.h) + L"px";
        TextOutW(hdc, 124, top + 8, selStr.c_str(), static_cast<int>(selStr.size()));
    }
    if (g.image) {
        wchar_t buf[80] = {};
        if (g_displayUnit == 0) {
            swprintf(buf, 80, L"%d \u00D7 %dpx", g.image->width(), g.image->height());
        } else {
            const double factor = g_displayUnit == 1 ? 1.0 : 2.54;
            swprintf(buf, 80, L"%.2f \u00D7 %.2f %s",
                     g.image->width() * factor / std::max(1, g_dpiX),
                     g.image->height() * factor / std::max(1, g_dpiY),
                     g_displayUnit == 1 ? L"in" : L"cm");
        }
        const std::wstring size(buf);
        TextOutW(hdc, 240, top + 8, size.c_str(), static_cast<int>(size.size()));
    }
    if (!g_fileSizeText.empty())
        TextOutW(hdc, 350, top + 8, g_fileSizeText.c_str(), static_cast<int>(g_fileSizeText.size()));
    // REA: StatusBarViewModel.SetPrintResolution / SetDisplayUnits.
    wchar_t dpiText[48] = {};
    swprintf(dpiText, 48, L"%d DPI", std::max(g_dpiX, g_dpiY));
    TextOutW(hdc, 450, top + 8, dpiText, static_cast<int>(wcslen(dpiText)));
    DrawVSeparator(hdc, 114, top - 2, client.bottom + 2);
    DrawVSeparator(hdc, 230, top - 2, client.bottom + 2);
    DrawVSeparator(hdc, 344, top - 2, client.bottom + 2);

    const StatusGeom S = GetStatusGeom(client);
    auto drawSBtn = [&](const RECT& r, const char* icon, const wchar_t* fallback, bool hov) {
        if (hov) {
            HBRUSH hb = CreateSolidBrush(ui_theme::ActiveTokens().kStatusHover);
            HPEN hp = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
            HGDIOBJ ohp = SelectObject(hdc, hp);
            HGDIOBJ ohb = SelectObject(hdc, hb);
            RoundRect(hdc, r.left, r.top, r.right, r.bottom, 4, 4);
            SelectObject(hdc, ohb);
            SelectObject(hdc, ohp);
            DeleteObject(hp);
            DeleteObject(hb);
        }
        if (Image* img = icon ? GetIconAtSize(icon, 16) : nullptr) {
            DrawToolIcon(hdc, *img, r.left + 6, r.top + 4, 16);
        } else if (fallback) {
            DrawTextW(hdc, fallback, -1, const_cast<RECT*>(&r), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    };

    drawSBtn(S.fit, "fit_window.png", L"\u229F", g_hoverStatusPart == 1);
    wchar_t zstr[16];
    swprintf(zstr, 16, L"%g%%", std::floor(g.zoom.factor * 1000.0 + 0.5) / 10.0);
    DrawTextW(hdc, zstr, -1, const_cast<RECT*>(&S.pct), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    drawSBtn(S.zoomOut, "zoom_out.png", L"\u2212", g_hoverStatusPart == 2);

    // Zoom slider
    const int sl = S.slider.left + 8;
    const int sr = S.slider.right - 8;
    const int cy = (S.slider.top + S.slider.bottom) / 2;
    const int zx = sl + pr::ZoomStopIndex(g.zoom) * (sr - sl) / (pr::kZoomStopCount - 1);
    HBRUSH trk = CreateSolidBrush(ui_theme::ActiveTokens().kSliderTrack);
    HPEN trkp = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kSliderTrack);
    HGDIOBJ op0 = SelectObject(hdc, trkp);
    HGDIOBJ ob0 = SelectObject(hdc, trk);
    RoundRect(hdc, sl, cy - 2, sr, cy + 2, 4, 4);
    SelectObject(hdc, ob0);
    SelectObject(hdc, op0);
    DeleteObject(trkp);
    DeleteObject(trk);
    if (zx > sl) {
        HBRUSH fl = CreateSolidBrush(ui_theme::ActiveTokens().kSliderFill);
        HPEN flp = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kSliderFill);
        op0 = SelectObject(hdc, flp);
        ob0 = SelectObject(hdc, fl);
        RoundRect(hdc, sl, cy - 2, zx, cy + 2, 4, 4);
        SelectObject(hdc, ob0);
        SelectObject(hdc, op0);
        DeleteObject(flp);
        DeleteObject(fl);
    }
    AaEllipse(hdc, zx - ui_theme::Px(7), cy - ui_theme::Px(7), zx + ui_theme::Px(7),
              cy + ui_theme::Px(7), RGB(255, 255, 255), ui_theme::ActiveTokens().kSwatchOutline, 1.0f);
    AaEllipse(hdc, zx - ui_theme::Px(4), cy - ui_theme::Px(4), zx + ui_theme::Px(4),
              cy + ui_theme::Px(4), ui_theme::ActiveTokens().kSliderFill, CLR_NONE);

    drawSBtn(S.zoomIn, "zoom_in.png", L"+", g_hoverStatusPart == 3);
    SelectObject(hdc, oldFont);
}

void DrawRuler(HDC hdc, const RECT& canvas) {
    if (!g_rulerVisible) return;
    const RECT ws = WorkspaceRect();
    HGDIOBJ oldFont = SelectObject(hdc, ui_theme::g_fonts.hRulerFont);
    HBRUSH face = CreateSolidBrush(ui_theme::ActiveTokens().kRulerFace);
    FillRectValue(hdc, RECT{ws.left, ws.top, ws.right, ws.top + kRulerSize}, face);
    FillRectValue(hdc, RECT{ws.left, ws.top, ws.left + kRulerSize, ws.bottom}, face);
    DeleteObject(face);

    HPEN border = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
    HGDIOBJ old = SelectObject(hdc, border);
    MoveToEx(hdc, ws.left, ws.top + kRulerSize - 1, nullptr);
    LineTo(hdc, ws.right, ws.top + kRulerSize - 1);
    MoveToEx(hdc, ws.left + kRulerSize - 1, ws.top, nullptr);
    LineTo(hdc, ws.left + kRulerSize - 1, ws.bottom);
    SelectObject(hdc, old);
    DeleteObject(border);

    HPEN pen = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kRulerTick);
    old = SelectObject(hdc, pen);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, ui_theme::ActiveTokens().kRulerText);
    int step = (g.zoom >= 4) ? 10 : 20;
    int major = 100;
    while (major * g.zoom < 50) major *= 2;
    if (major > 100) step = major / 5;
    for (int px = 0; px <= g.image->width(); px += step) {
        const int x = canvas.left + px * g.zoom;
        if (x < ws.left + kRulerSize) continue;
        if (x > ws.right) break;
        const int length = (px % major == 0) ? 10 : 5;
        MoveToEx(hdc, x, ws.top + kRulerSize - 1, nullptr);
        LineTo(hdc, x, ws.top + kRulerSize - 1 - length);
        if (px % major == 0) {
            const std::wstring label = std::to_wstring(px);
            TextOutW(hdc, x + 2, ws.top + 1, label.c_str(), static_cast<int>(label.size()));
        }
    }
    for (int py = 0; py <= g.image->height(); py += step) {
        const int y = canvas.top + py * g.zoom;
        if (y < ws.top + kRulerSize) continue;
        if (y > ws.bottom) break;
        const int length = (py % major == 0) ? 10 : 5;
        MoveToEx(hdc, ws.left + kRulerSize - 1, y, nullptr);
        LineTo(hdc, ws.left + kRulerSize - 1 - length, y);
        if (py % major == 0) {
            const std::wstring label = std::to_wstring(py);
            TextOutW(hdc, ws.left + 1, y + 2, label.c_str(), static_cast<int>(label.size()));
        }
    }
    // Small markers where guides are, to grab and move them.
    if (g_mode == EditorMode::Advanced) {
        HBRUSH marker = CreateSolidBrush(RGB(0, 160, 220));
        const HGDIOBJ oldBrush = SelectObject(hdc, marker);
        for (int px : g_guides.vertical) {
            const int x = canvas.left + px * g.zoom + (1 * g.zoom) / 2;
            if (x < ws.left + kRulerSize || x > ws.right) continue;
            const POINT tri[3] = {{x - 4, ws.top + kRulerSize - 7}, {x + 4, ws.top + kRulerSize - 7}, {x, ws.top + kRulerSize - 1}};
            Polygon(hdc, tri, 3);
        }
        for (int py : g_guides.horizontal) {
            const int y = canvas.top + py * g.zoom + (1 * g.zoom) / 2;
            if (y < ws.top + kRulerSize || y > ws.bottom) continue;
            const POINT tri[3] = {{ws.left + kRulerSize - 7, y - 4}, {ws.left + kRulerSize - 7, y + 4}, {ws.left + kRulerSize - 1, y}};
            Polygon(hdc, tri, 3);
        }
        SelectObject(hdc, oldBrush);
        DeleteObject(marker);
    }
    SelectObject(hdc, old);
    DeleteObject(pen);
    SelectObject(hdc, oldFont);
}

// ---- View mode (IrfanView-style full-screen viewer) ------------------------
// Double-click the canvas to enter; double-click / Esc / Enter to return to
// edit mode. Black background, fit-to-screen, cached high-quality downscale,
// keyboard / wheel browsing through the folder (prefetched), zoom and pan.
bool OpenAdjacentFile(int delta);
static std::wstring PathFileName(const std::wstring& path);
static void ToggleViewMode();
static bool g_viewMode = false;
static bool g_viewEnteredFullscreen = false;
static bool g_viewFit = true;        // fit image to window (never enlarges unless g_viewUpscale)
static bool g_viewUpscale = false;   // U: also enlarge small images to fit
static bool g_viewInfo = false;      // I: info overlay
static double g_viewScale = 1.0;
static int g_viewPanX = 0, g_viewPanY = 0;   // screen-pixel offset of the image centre
static bool g_viewDragging = false;
static POINT g_viewDragLast{};
static std::uint64_t g_revBeforeDown = 0;

struct ViewCache {
    HDC dc = nullptr;
    HBITMAP bmp = nullptr;
    HGDIOBJ old = nullptr;
    const Image* img = nullptr;
    std::uint64_t rev = 0;
    int w = 0, h = 0;
};
static ViewCache g_vc;

static void FreeViewCache() {
    if (g_vc.dc) {
        SelectObject(g_vc.dc, g_vc.old);
        DeleteObject(g_vc.bmp);
        DeleteDC(g_vc.dc);
    }
    g_vc = ViewCache{};
}

static double ViewFitScale(const RECT& client) {
    const int cw = std::max(1, static_cast<int>(client.right - client.left));
    const int ch = std::max(1, static_cast<int>(client.bottom - client.top));
    double s = std::min(static_cast<double>(cw) / g.image->width(),
                        static_cast<double>(ch) / g.image->height());
    if (!g_viewUpscale && s > 1.0) s = 1.0;
    return s;
}

static void PaintViewMode(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    const int cw = client.right, ch = client.bottom;
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, std::max(1, cw), std::max(1, ch));
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(mem, &client, black);
    DeleteObject(black);

    if (g.image && g.image->width() > 0 && g.image->height() > 0 && cw > 0 && ch > 0) {
        const int iw = g.image->width(), ih = g.image->height();
        if (g_viewFit) g_viewScale = ViewFitScale(client);
        const int dw = std::max(1, static_cast<int>(iw * g_viewScale + 0.5));
        const int dh = std::max(1, static_cast<int>(ih * g_viewScale + 0.5));
        // Centre; when larger than the window, clamp the pan so edges stay reachable.
        auto place = [](int dest, int win, int& pan) {
            if (dest <= win) { pan = 0; return (win - dest) / 2; }
            const int lo = win - dest;
            int x = (win - dest) / 2 + pan;
            if (x > 0) x = 0;
            if (x < lo) x = lo;
            pan = x - (win - dest) / 2;
            return x;
        };
        const int dx = place(dw, cw, g_viewPanX);
        const int dy = place(dh, ch, g_viewPanY);

        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = iw;
        bi.bmiHeader.biHeight = -ih;     // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        if (dw < iw) {
            // Down-scaling: render once with HALFTONE into a cache, then blit.
            const pr::Image* vimg = DisplayImage();
            const std::uint64_t vrev = DisplaySignature();
            if (!g_vc.dc || g_vc.img != vimg || g_vc.rev != vrev ||
                g_vc.w != dw || g_vc.h != dh) {
                FreeViewCache();
                g_vc.dc = CreateCompatibleDC(hdc);
                g_vc.bmp = CreateCompatibleBitmap(hdc, dw, dh);
                g_vc.old = SelectObject(g_vc.dc, g_vc.bmp);
                SetStretchBltMode(g_vc.dc, HALFTONE);
                SetBrushOrgEx(g_vc.dc, 0, 0, nullptr);
                StretchDIBits(g_vc.dc, 0, 0, dw, dh, 0, 0, iw, ih, vimg->Bitmap(), &bi,
                              DIB_RGB_COLORS, SRCCOPY);
                g_vc.img = vimg; g_vc.rev = vrev;
                g_vc.w = dw; g_vc.h = dh;
            }
            const int sx = std::max(0, -dx), sy = std::max(0, -dy);
            const int bw = std::min(dw - sx, cw - std::max(0, dx));
            const int bh = std::min(dh - sy, ch - std::max(0, dy));
            if (bw > 0 && bh > 0)
                BitBlt(mem, std::max(0, dx), std::max(0, dy), bw, bh, g_vc.dc, sx, sy, SRCCOPY);
        } else {
            SetStretchBltMode(mem, COLORONCOLOR);   // crisp pixels when magnified
            StretchDIBits(mem, dx, dy, dw, dh, 0, 0, iw, ih, DisplayImage()->Bitmap(), &bi,
                          DIB_RGB_COLORS, SRCCOPY);
        }

        if (g_viewInfo) {
            std::wstring text = PathFileName(g.filePath.empty() ? std::wstring(L"Untitled") : g.filePath);
            if (g.folderIndex >= 0 && !g.folderFiles.empty())
                text += L"   [" + std::to_wstring(g.folderIndex + 1) + L"/" +
                        std::to_wstring(g.folderFiles.size()) + L"]";
            text += L"   " + std::to_wstring(iw) + L" x " + std::to_wstring(ih) + L"   " +
                    std::to_wstring(static_cast<int>(g_viewScale * 100.0 + 0.5)) + L"%";
            SelectObject(mem, GetStockObject(DEFAULT_GUI_FONT));
            SetBkMode(mem, TRANSPARENT);
            SetTextColor(mem, RGB(0, 0, 0));
            TextOutW(mem, 13, 11, text.c_str(), static_cast<int>(text.size()));
            SetTextColor(mem, RGB(235, 235, 235));
            TextOutW(mem, 12, 10, text.c_str(), static_cast<int>(text.size()));
        }
    }
    BitBlt(hdc, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

void Paint(HWND hwnd) {
    if (g_viewMode) { PaintViewMode(hwnd); return; }
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bitmap = CreateCompatibleBitmap(hdc, client.right, client.bottom);
    HGDIOBJ old = SelectObject(mem, bitmap);
    HBRUSH wsBrush = CreateSolidBrush(ui_theme::ActiveTokens().kWorkspaceBg);
    FillRect(mem, &client, wsBrush);
    DeleteObject(wsBrush);

    const RECT ws = WorkspaceRect();
    const RECT vp = ViewportRect();
    const int clipLeft = g_rulerVisible ? (ws.left + kRulerSize) : ws.left;
    const int clipTop = g_rulerVisible ? (ws.top + kRulerSize) : ws.top;
    (void)vp;
    const int saved = SaveDC(mem);
    IntersectClipRect(mem, clipLeft, clipTop, ws.right, ws.bottom);

    const RECT canvas = CanvasRect();
    {
        const int cw = g.image->width() * g.zoom, ch = g.image->height() * g.zoom;
        RECT outer{canvas.left + 4, canvas.top + 4, canvas.left + cw + 4, canvas.top + ch + 4};
        HBRUSH sh = CreateSolidBrush(ui_theme::ActiveTokens().kShadowLight);
        FillRect(mem, &outer, sh);
        DeleteObject(sh);
        RECT inner{canvas.left + 2, canvas.top + 2, canvas.left + cw + 2, canvas.top + ch + 2};
        sh = CreateSolidBrush(ui_theme::ActiveTokens().kShadowDark);
        FillRect(mem, &inner, sh);
        DeleteObject(sh);
    }
    DrawCanvas(mem, canvas);
    DrawCanvasResizeHandles(mem, canvas);
    DrawRetouchRing(mem);
        if (PageFixActive()) DrawPageFix(mem);
    RestoreDC(mem, saved);

    DrawRuler(mem, canvas);
    DrawRibbonTabs(mem);
    DrawCommandBar(mem);
    DrawDocTabs(mem);
    DrawLeftPanel(mem);
    DrawAdvancedDocks(mem);
    DrawStatus(mem);
    BitBlt(hdc, 0, 0, client.right, client.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bitmap);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

static const char* PanelIconForId(UINT id) {
    switch (id) {
        case 100: return "file_new.png";
        case 101: return "file_open.png";
        case 104: return "exit.png";
        case 105: case 106: case 124: return "wallpaper.png";
        case 109: return "page_setup.png";
        case 110: return "file_next.png";
        case 111: return "file_prev.png";
        case 114: return "clear_list.png";
        case 115: return "file_location.png";
        case 209: return "transparent.png";
        case 314: case 315: case 316: case 317: case 318: return "aspect.png";
        case 440: case 441: case 442: case 443: case 444: case 445: case 446: case 447: case 448: return "aspect.png";
        case 102: case 103: return "save.png";
        case 107: case 108: return "printpreview.png";
        case 200: return "ms_undo.png";
        case 201: return "ms_redo.png";
        case 202: return "office_cut.png";
        case 203: case 207: case 113: return "office_copy.png";
        case 204: case 112: return "office_paste.png";
        case 205: case 210: return "eraser.png";
        case 206: case 800: return "select.png";
        case 208: case 400: return "invert.png";
        case 801: return "freeform.png";
        case 818: return "magic.png";
        case 300: case 301: case 302: case 303: case 326: case 327: case 328: return "zoom.png";
        case 304: return "grid.png";
        case 307: return "ruler.png";
        case 308: return "ribbon.png";
        case 309: return "fullscreen.png";
        case 310: return "thumbnail.png";
        case 311: return "fit_window.png";
        case 312: return "statusbar.png";
        case 313: return "transparent.png";
        case 319: return "ms_size.png";
        case 401: return "flip.png";
        case 402: return "ms_flip_v.png";
        case 403: case 406: return "rotate.png";
        case 404: case 500: return "properties.png";
        case 405: return "resize.png";
        case 407: return "crop.png";
        case 410: return "ms_opacity.png";
        case 9900: return "history_glyph.png";
        case 9231: case 9232: case 9233: case 9234: case 9235:
        case 9241: case 9242: case 9243: case 9244: case 9245: return "brush.png";
        default: break;
    }
    if (id >= 408 && id <= 421) return "ms_palette.png";
    if (id >= kRecentFileCmdBase && id < kRecentFileCmdBase + kMaxRecentFiles) return "recent_file.png";
    if (id == kLayerToggle) return "layers_glyph.png";
    return nullptr;
}
static bool PanelDecodeOwnerDraw(ULONG_PTR data, const wchar_t** label, const char** icon) {
    const auto* item = reinterpret_cast<const MenuIconItem*>(data);
    if (!item) return false;
    *label = item->label;
    *icon = item->icon;
    return true;
}
// Shows a menu tree as the icon-button panel (replaces TrackPopupMenuEx); returns the chosen id or 0.
static HBITMAP UserStickerThumb(int index, int px);   // defined with the sticker list below

// Texture swatches (ids 9750..) show their own pattern, box-averaged to the icon size.
static HBITMAP PanelThumbForId(UINT id, int px) {
    static HBITMAP cache[kTextureCount];
    static int cachedPx = 0;
    if (id >= 9700 && id < 9750 && px >= 4) return UserStickerThumb(static_cast<int>(id - 9700), px);
    if (id < 9750 || id >= 9750 + static_cast<UINT>(kTextureCount) || px < 4) return nullptr;
    if (cachedPx != px) {
        for (HBITMAP& b : cache) { if (b) DeleteObject(b); b = nullptr; }
        cachedPx = px;
    }
    HBITMAP& slot = cache[id - 9750];
    if (slot) return slot;
    const auto tex = MakeTexture(static_cast<int>(id - 9750));
    if (!tex || tex->width() < 1 || tex->height() < 1) return nullptr;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = px;
    bi.bmiHeader.biHeight = -px;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    slot = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!slot || !bits) { slot = nullptr; return nullptr; }
    auto* out = static_cast<std::uint32_t*>(bits);
    const int tw = tex->width(), th = tex->height();
    const std::uint32_t* src = tex->Bitmap();
    for (int y = 0; y < px; ++y)
        for (int x = 0; x < px; ++x) {
            const int x0 = x * tw / px, x1 = std::max(x0 + 1, (x + 1) * tw / px);
            const int y0 = y * th / px, y1 = std::max(y0 + 1, (y + 1) * th / px);
            std::uint32_t sr = 0, sg = 0, sb = 0, n = 0;
            for (int yy = y0; yy < y1 && yy < th; ++yy)
                for (int xx = x0; xx < x1 && xx < tw; ++xx) {
                    const std::uint32_t c = src[static_cast<size_t>(yy) * tw + xx];
                    sr += (c >> 16) & 0xFF; sg += (c >> 8) & 0xFF; sb += c & 0xFF; ++n;
                }
            if (!n) n = 1;
            out[static_cast<size_t>(y) * px + x] = (sr / n << 16) | (sg / n << 8) | (sb / n);
        }
    return slot;
}

static int PanelMenu(HMENU menu, int x, int y) {
    pr::IconMenuResolver r;
    r.iconForId = PanelIconForId;
    r.thumbForId = PanelThumbForId;
    r.decodeOwnerDraw = PanelDecodeOwnerDraw;
    return pr::ShowIconMenu(g.hwnd, POINT{x, y}, menu, r);
}

void DoCommand(WORD id);

bool HandleRibbonTabClick(int x, int y) {
    if (y >= kRibbonChromeHeight) return false;
    RECT client{};
    GetClientRect(g.hwnd, &client);
    if (g_mainMenu && HitRect(FileTabRect(), x, y)) {
        HMENU popup = GetSubMenu(g_mainMenu, 0);
        if (popup) {
            POINT screen{x, y};
            ClientToScreen(g.hwnd, &screen);
            const int sel = PanelMenu(popup, screen.x, screen.y + kRibbonTabHeight);
            if (sel) PostMessageW(g.hwnd, WM_COMMAND, static_cast<WPARAM>(sel), 0);
        }
        return true;
    }
    const RECT tabRects[] = {HomeTabRect(), ImageTabRect(), ViewTabRect(), TextTabRect(), EditTabRect()};
    for (int i = 0; i < 5; ++i) {
        if (HitRect(tabRects[i], x, y)) {
            g_activeRibbonTab = i;
            g_ribbonScroll = 0;
            if (g_ribbonAutoHide) g_commandBarVisible = true;
            InvalidateRect(g.hwnd, nullptr, TRUE);
            return true;
        }
    }
    return true;  // consume clicks on the tab strip background
}

bool HandleCommandBarClick(int x, int y, bool rightButton) {
    if (!g_commandBarVisible || y < CommandBarTop() || y >= CommandBarTop() + kCommandBarHeight)
        return false;
    CommandLayout L = BuildCommandLayout();
    if (L.scrollClip.right > L.scrollClip.left) {
        const int aw = ui_theme::Px(16), step = ui_theme::Px(240), inset = ui_theme::Px(4);
        if (g_ribbonScroll > 0 && x >= L.scrollClip.right - inset - 2 * aw &&
            x < L.scrollClip.right - inset - aw) {
            g_ribbonScroll = std::max(0, g_ribbonScroll - step);
            InvalidateRect(g.hwnd, nullptr, FALSE);
            return true;
        }
        if (g_ribbonScroll < g_ribbonMaxScroll && x >= L.scrollClip.right - inset - aw &&
            x < L.scrollClip.right - inset) {
            g_ribbonScroll = std::min(g_ribbonMaxScroll, g_ribbonScroll + step);
            InvalidateRect(g.hwnd, nullptr, FALSE);
            return true;
        }
    }
    for (const auto& b : L.buttons) {
        if (HitRect(b.rect, x, y)) {
            if (b.enabled) DoCommand(static_cast<WORD>(b.command));
            return true;
        }
    }
    for (const auto& sb : L.shapeButtons) {
        if (HitRect(sb.rect, x, y)) {
            DoCommand(static_cast<WORD>(sb.command));
            return true;
        }
    }
    if (HitRect(L.color1, x, y)) {
        g_activeColorSlot = 1;
        InvalidateRect(g.hwnd, nullptr, FALSE);
        return true;
    }
    if (HitRect(L.color2, x, y)) {
        g_activeColorSlot = 2;
        InvalidateRect(g.hwnd, nullptr, FALSE);
        return true;
    }
    for (int i = 0; i < static_cast<int>(L.palette.size()); ++i) {
        if (HitRect(L.palette[i], x, y)) {
            Color c{};
            if (!PaletteColor(i, c)) return true;
            if (rightButton || g_activeColorSlot == 2) g.background = c;
            else g.foreground = c;
            RebuildTool();
            InvalidateRect(g.hwnd, nullptr, FALSE);
            return true;
        }
    }
    if (HitRect(L.editColors, x, y)) {
        DoCommand(501);
        return true;
    }
    return true;
}

void ApplySizeSliderY(int y) {
    const LeftSliderGeom G = GetLeftSliderGeom();
    const double frac = 1.0 - static_cast<double>(y - G.sy1) / std::max(1, G.sliderH);
    const int t = std::max(1, std::min(40, 1 + static_cast<int>(frac * 39.0 + 0.5)));
    g.attributes.SetValue(1, t);
    if (g.tool) g.tool->SetThickness(static_cast<unsigned>(t));
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

void ApplyOpacitySliderY(int y) {
    const LeftSliderGeom G = GetLeftSliderGeom();
    const double frac = 1.0 - static_cast<double>(y - G.oy1) / std::max(1, G.sliderH);
    g_opacityPercent = std::max(0, std::min(100, static_cast<int>(frac * 100.0 + 0.5)));
    if (g.tool) g.tool->SetOpacity(g_opacityPercent / 100.0);
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

void ApplyToleranceSliderY(int y) {
    const LeftSliderGeom G = GetLeftSliderGeom();
    const double frac = 1.0 - static_cast<double>(y - G.ty1) / std::max(1, G.sliderH);
    const int value = std::max(0, std::min(255, static_cast<int>(frac * 255.0 + 0.5)));
    g.attributes.SetValue(2, static_cast<double>(value));
    if (g.tool) g.tool->SetTolerance(static_cast<double>(value));
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

bool HandleLeftPanelClick(int x, int y) {
    if (x >= kLeftPanelWidth) return false;
    RECT client;
    GetClientRect(g.hwnd, &client);
    const int top = CommandBarHeight();
    if (y < top || y >= client.bottom - StatusBarHeight()) return false;
    const LeftSliderGeom G = GetLeftSliderGeom();
    if (y >= G.sy1 - 6 && y <= G.sy2 + 6) {
        g_dragControl = 1;
        SetCapture(g.hwnd);
        ApplySizeSliderY(y);
        return true;
    }
    if (y >= G.oy1 - 6 && y <= G.oy2 + 6) {
        g_dragControl = 2;
        SetCapture(g.hwnd);
        ApplyOpacitySliderY(y);
        return true;
    }
    if (G.tolerance && y >= G.ty1 - 6 && y <= G.ty2 + 6) {
        g_dragControl = 4;
        SetCapture(g.hwnd);
        ApplyToleranceSliderY(y);
        return true;
    }
    return true;
}

void ApplyZoomSliderX(int x) {
    RECT client;
    GetClientRect(g.hwnd, &client);
    const StatusGeom S = GetStatusGeom(client);
    const int sl = S.slider.left + 8;
    const int sr = S.slider.right - 8;
    const double frac = static_cast<double>(x - sl) / std::max(1, sr - sl);
    g.zoom = pr::ZoomStop(static_cast<int>(std::floor(frac * (pr::kZoomStopCount - 1) + 0.5)));
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

bool HandleStatusBarClick(int x, int y) {
    if (!g_statusBarVisible) return false;
    RECT client;
    GetClientRect(g.hwnd, &client);
    const int top = client.bottom - StatusBarHeight();
    if (y < top) return false;
    const StatusGeom S = GetStatusGeom(client);
    if (HitRect(S.fit, x, y)) { DoCommand(311); return true; }
    if (HitRect(S.zoomOut, x, y)) {
        g.zoom = pr::ZoomedOut(g.zoom);
        InvalidateRect(g.hwnd, nullptr, FALSE);
        return true;
    }
    if (HitRect(S.slider, x, y)) {
        g_dragControl = 3;
        SetCapture(g.hwnd);
        ApplyZoomSliderX(x);
        return true;
    }
    if (HitRect(S.zoomIn, x, y)) {
        g.zoom = pr::ZoomedIn(g.zoom);
        InvalidateRect(g.hwnd, nullptr, FALSE);
        return true;
    }
    return true;
}

const wchar_t* CommandTooltipText(int cmd) {
    switch (cmd) {
        case 102: return L"Save (Ctrl+S)";
        case 110: return L"Next file (PgDn)";
        case 111: return L"Previous file (PgUp)";
        case 496: return L"Border: add a frame around the picture in colour 1";
        case 497: return L"Frame mask: keep a rounded or oval window and make the rest transparent";
        case 498: return L"Lens: bulge (or pinch with a minus value) the middle of the picture";
        case 499: return L"Bump map: light the picture as if its brightness were raised relief";
        case 495: return L"Align the active layer: move its content to an edge or the centre of the picture";
        case 493: return L"Snap to guides, and to the grid when it is shown. Drag from a ruler to make a guide";
        case 494: return L"Remove every guide";
        case 479: return L"Retouch brushes: clone, heal, red-eye, blur, sharpen, lighten, darken";
        case 487: return L"Gradient fill: drag from where it starts (colour 1) to where it ends (colour 2)";
        case 430: return L"Auto fix: better contrast and colour in one click";
        case 431: return L"Levels: set black, midtones and white";
        case 439: return L"Sharpen: make edges and fine detail crisper";
        case 449: return L"Reduce noise: smooth grain in photos but keep edges";
        case 438: return L"Curves: drag a line to lighten, darken or add contrast, with ready-made quick fixes";
        case 432: return L"Hue, saturation and lightness";
        case 433: return L"Straighten a tilted picture";
        case 434: return L"Fix page: flatten a page photographed or scanned at an angle";
        case 426: return L"Uncurve page: straighten the bend of a book page (do Fix page first)";
        case 502: return L"Create: gradient, align, border, frame mask, lens and bump map";
        case 503: return L"Detail: sharpen and reduce noise";
        case 504: return L"More photo fixes: hue, straighten, fix page, crop ratio, uncurve";
        case 505: return L"More image commands: invert, adjust, transparency, canvas size, effects";
        case 506: return L"Zoom: 12.5% to 800%, fit to window, status bar";
        case 435: return L"Select a fixed shape, then press Crop";
        case 436: return L"Apply page fix (Enter)";
        case 437: return L"Cancel page fix (Esc)";
        case 311: return L"Fit to window";
        case 312: return L"Status bar";
        case 313: return L"Transparent canvas";
        case 200: return L"Undo (Ctrl+Z)";
        case 201: return L"Redo (Ctrl+Y)";
        case 202: return L"Cut (Ctrl+X)";
        case 203: return L"Copy (Ctrl+C)";
        case 204: return L"Paste (Ctrl+V)";
        case 9004: return L"Select";
        case 407: return L"Crop";
        case 9006: return L"Rotate";
        case 421: return L"Remove background";
        case 325: return L"Hand: drag to move a zoomed picture (H, Space+drag or middle drag)";
        case 9005: return L"Flip";
        case 405: return L"Resize";
        case 806: return L"Pencil";
        case 803: return L"Fill with color";
        case 810: return L"Text";
        case 802: return L"Eraser";
        case 804: return L"Color picker";
        case 805: return L"Zoom";
        case 807: return L"Brushes";
        case 830: return L"Stickers";
        case kLayerToggle: return L"Layers panel";
        case 9900: return L"History";
        case 9001: return L"Outline";
        case 9002: return L"Fill";
        case 9003: return L"Size";
        case 9007: return L"Tolerance";
        case 9300: return L"Font";
        case 9310: return L"Font size";
        case 9320: return L"Bold";
        case 9321: return L"Italic";
        case 9322: return L"Underline";
        case 9323: return L"Strikethrough";
        case 9324: return L"Background";
        case 9325: return L"Done";
        case 9341: return L"New text becomes its own layer; click that text again to change it";
        case 9340: return L"Text effect (uses Color 2): none, outline, shadow, glow";
        case 9330: return L"Align left";
        case 9331: return L"Center";
        case 9332: return L"Align right";
        case 501: return L"Edit colors";
        case 326: return L"Zoom 50%";
        case 327: return L"Zoom 25%";
        case 328: return L"Zoom 12.5%";
        case 300: return L"Zoom 100%";
        case 301: return L"Zoom 200%";
        case 302: return L"Zoom 400%";
        case 303: return L"Zoom 800%";
        case 304: return L"Show grid";
        case 307: return L"Rulers";
        case 308: return L"Ribbon";
        case 309: return L"Full screen";
        case 310: return L"Thumbnail";
        case 108: return L"Print preview";
        case 400: return L"Invert colors";
        case 408: return L"Grayscale";
        case 409: return L"Sepia";
        case 410: return L"Adjust";
        case 411: return L"Blur";
        case 412: return L"Sharpen";
        case 413: return L"Pixelate";
        case 414: return L"Auto Contrast";
        case 415: return L"Posterize";
        case 416: return L"Edge Detect";
        case 417: return L"Emboss";
        case 418: return L"Black and white (threshold)";
        case 404: return L"Image properties";
        case 319: return L"Canvas size";
        default: break;
    }
    if (cmd >= 600 && cmd <= 619) return L"Shape";
    return nullptr;
}

void UpdateCommandTooltip(int cmd, int x, int y) {
    if (!g_hwndTip) return;
    const wchar_t* text = cmd ? CommandTooltipText(cmd) : nullptr;
    if (!text) {
        SendMessageW(g_hwndTip, TTM_TRACKACTIVATE, FALSE, 0);
        return;
    }
    static bool added = false;
    TTTOOLINFOW ti{sizeof(ti)};
    ti.hwnd = g.hwnd;
    ti.uId = 1;
    ti.uFlags = TTF_TRACK | TTF_ABSOLUTE;
    ti.lpszText = const_cast<wchar_t*>(text);
    if (!added) {
        SendMessageW(g_hwndTip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
        added = true;
    } else {
        SendMessageW(g_hwndTip, TTM_SETTOOLINFOW, 0, reinterpret_cast<LPARAM>(&ti));
    }
    SendMessageW(g_hwndTip, TTM_TRACKPOSITION, 0, MAKELPARAM(x + 14, y + 20));
    SendMessageW(g_hwndTip, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&ti));
}

void UpdateHover(int x, int y) {
    int newCmd = 0;
    int newShape = -1;
    int newPal = -1;
    bool newC1 = false, newC2 = false, newEdit = false;
    int newStatus = 0;

    if (y < CommandBarTop() + kCommandBarHeight) {
        CommandLayout L = BuildCommandLayout();
        for (const auto& b : L.buttons) {
            if (HitRect(b.rect, x, y)) { newCmd = b.command; break; }
        }
        if (newCmd == 0) {
            for (int i = 0; i < static_cast<int>(L.shapeButtons.size()); ++i) {
                if (HitRect(L.shapeButtons[i].rect, x, y)) { newShape = i; break; }
            }
        }
        if (HitRect(L.color1, x, y)) newC1 = true;
        else if (HitRect(L.color2, x, y)) newC2 = true;
        else if (HitRect(L.editColors, x, y)) newEdit = true;
        else {
            for (int i = 0; i < static_cast<int>(L.palette.size()); ++i) {
                if (HitRect(L.palette[i], x, y)) { newPal = i; break; }
            }
        }
    } else {
        RECT client;
        GetClientRect(g.hwnd, &client);
        if (y >= client.bottom - StatusBarHeight()) {
            const StatusGeom S = GetStatusGeom(client);
            if (HitRect(S.fit, x, y)) newStatus = 1;
            else if (HitRect(S.zoomOut, x, y)) newStatus = 2;
            else if (HitRect(S.zoomIn, x, y)) newStatus = 3;
        }
    }

    if (newCmd != g_hoverCmd || newShape != g_hoverShapeIdx || newPal != g_hoverPaletteIdx ||
        newC1 != g_hoverColor1 || newC2 != g_hoverColor2 || newEdit != g_hoverEditColors ||
        newStatus != g_hoverStatusPart) {
        g_hoverCmd = newCmd;
        g_hoverShapeIdx = newShape;
        g_hoverPaletteIdx = newPal;
        g_hoverColor1 = newC1;
        g_hoverColor2 = newC2;
        g_hoverEditColors = newEdit;
        g_hoverStatusPart = newStatus;
        UpdateCommandTooltip(g_hoverCmd, x, y);
        InvalidateRect(g.hwnd, nullptr, FALSE);
    }
}

static bool IsSupportedImageExt(const std::wstring& extLower) {
    return extLower == L".bmp" || extLower == L".png" || extLower == L".jpg" ||
           extLower == L".jpeg" || extLower == L".gif" || extLower == L".tif" ||
           extLower == L".tiff";
}

static std::wstring PathExtLower(const std::wstring& path) {
    const auto dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos) return {};
    std::wstring ext = path.substr(dot);
    for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
    return ext;
}

static std::wstring PathDir(const std::wstring& path) {
    const auto slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

static std::wstring PathFileName(const std::wstring& path) {
    const auto slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

struct DecodedCacheEntry {
    std::wstring path;
    std::unique_ptr<Image> image;
    unsigned long long tick = 0;
};
static std::vector<DecodedCacheEntry> g_decodeCache;

static std::unique_ptr<Image> TakeCachedImage(const std::wstring& p) {
    for (auto& e : g_decodeCache) {
        if (_wcsicmp(e.path.c_str(), p.c_str()) == 0 && e.image) {
            e.tick = GetTickCount64();
            return std::make_unique<Image>(*e.image);
        }
    }
    return nullptr;
}

static void PutCachedImage(const std::wstring& p, std::unique_ptr<Image> img) {
    if (!img || p.empty()) return;
    for (auto it = g_decodeCache.begin(); it != g_decodeCache.end(); ++it) {
        if (_wcsicmp(it->path.c_str(), p.c_str()) == 0) { g_decodeCache.erase(it); break; }
    }
    DecodedCacheEntry e;
    e.path = p;
    e.image = std::move(img);
    e.tick = GetTickCount64();
    g_decodeCache.push_back(std::move(e));
    constexpr size_t kMaxCache = 6;
    while (g_decodeCache.size() > kMaxCache) g_decodeCache.erase(g_decodeCache.begin());
}

static bool IsPaintProjectPath(const std::wstring& p);
static std::unique_ptr<Image> LoadImageFile(const std::wstring& p) {
    if (auto cached = TakeCachedImage(p)) return cached;
    if (DetectFormat(p) == ImageFormat::Bmp) return LoadBmp(p);
    if (auto psd = pr::LoadPsd(p)) return psd;   // null unless the file really is a PSD
    // A .paint project pasted/imported as a picture brings its flattened look.
    if (IsPaintProjectPath(p))
        if (auto stack = pr::LoadPaintProject(std::filesystem::path(p))) return stack->Flatten();
    return LoadImageWic(p);
}

// ---- Lossless engine context -------------------------------------------
// Keeps the decoded source plus the chain of geometric recipes applied to it.
// Every geometric edit is computed in memory from the untouched base (exact,
// instant); the file is only written once, at save time, through the
// DCT-domain JPEG engine. The context self-verifies against the live image, so
// undo/redo or any pixel edit simply makes it fall back to the normal path.
struct LosslessCtx {
    std::wstring src;
    std::unique_ptr<Image> base;
    std::vector<EditRecipe> states;
    int mcuW = 1;
    int mcuH = 1;
    int trimAnswer = -1;  // partial-MCU edge: -1 not asked yet, 0 keep pixels (re-encode), 1 trim (lossless)
};
static LosslessCtx g_ll;
static bool SaveDocumentTo(const std::wstring& p);

// Cheap on open: only remembers the source path. The expensive parts (a copy
// of the decoded base and the JPEG header scan) are created lazily by
// EnsureLosslessBase() on the first geometric edit / lossless save.
static void ResetLosslessContext(const std::wstring& path, const Image* img) {
    g_ll = LosslessCtx{};
    if (path.empty() || !img) return;
    if (static_cast<unsigned long long>(img->width()) * img->height() > 80000000ULL) return;
    g_ll.src = path;
}

static void EnsureLosslessBase() {
    if (g_ll.base || g_ll.src.empty() || !g.image) return;
    // The live image must still be the untouched decode of the source file.
    if (DocDirty() || _wcsicmp(g.filePath.c_str(), g_ll.src.c_str()) != 0) return;
    // EXIF-oriented JPEGs: the live image is the upright picture, the base must be the
    // raw file pixels (what the DCT engine sees), so undo the orientation exactly.
    int orient = 1;
    if (IsJpegFile(g_ll.src)) orient = JpegExifOrientation(g_ll.src);
    if (orient > 1) {
        auto raw = RecipeForExifOrientation(g.image->size(), InverseExifOrientation(orient)).Apply(*g.image);
        if (!raw) return;
        g_ll.base = std::move(raw);
        g_ll.states.push_back(RecipeForExifOrientation(g_ll.base->size(), orient));
    } else {
        g_ll.base = std::make_unique<Image>(*g.image);
        g_ll.states.push_back(EditRecipe::ForSource(g.image->size()));
    }
    if (IsJpegFile(g_ll.src)) {
        const JpegLosslessInfo info = InspectJpeg(g_ll.src);
        if (info.supported) { g_ll.mcuW = info.mcuWidth; g_ll.mcuH = info.mcuHeight; }
    }
}

static bool SamePixels(const Image& a, const Image& b) {
    return a.width() == b.width() && a.height() == b.height() &&
           std::memcmp(a.Bitmap(), b.Bitmap(),
                       static_cast<size_t>(a.width()) * a.height() * sizeof(std::uint32_t)) == 0;
}

// Index of the recipe state whose result equals the live image, or -1.
static int MatchLosslessState() {
    EnsureLosslessBase();
    if (!g_ll.base || !g.image) return -1;
    for (int i = static_cast<int>(g_ll.states.size()) - 1; i >= 0; --i) {
        const Size vs = g_ll.states[static_cast<size_t>(i)].ViewSize();
        if (vs.w != g.image->width() || vs.h != g.image->height()) continue;
        auto v = g_ll.states[static_cast<size_t>(i)].Apply(*g_ll.base);
        if (v && SamePixels(*v, *g.image)) return i;
    }
    return -1;
}

static int g_navDelta = 1;  // last browse direction (+1 next / -1 previous)

// Single long-lived prefetch worker. The UI thread never waits for it: a new
// request just replaces the pending target list and bumps a generation number;
// a decode that finishes for an older generation is discarded.
static std::condition_variable g_pfCv;
static std::vector<std::wstring> g_pfTargets;
static unsigned g_pfGen = 0;
static bool g_pfStop = false;

static void PrefetchWorker() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    for (;;) {
        std::vector<std::wstring> targets;
        unsigned gen = 0;
        {
            std::unique_lock<std::mutex> lock(g.prefetchMutex);
            g_pfCv.wait(lock, [] { return g_pfStop || !g_pfTargets.empty(); });
            if (g_pfStop) break;
            targets.swap(g_pfTargets);
            gen = g_pfGen;
        }
        for (const std::wstring& target : targets) {
            {
                std::lock_guard<std::mutex> lock(g.prefetchMutex);
                if (g_pfStop || gen != g_pfGen) break;
                bool have = false;
                for (const auto& e : g.prefetched)
                    if (_wcsicmp(e.first.c_str(), target.c_str()) == 0) { have = true; break; }
                if (have) continue;
            }
            // Decode directly: the UI-thread decode cache is not thread-safe.
            auto img = (DetectFormat(target) == ImageFormat::Bmp) ? LoadBmp(target) : LoadImageWic(target);
            if (!img) continue;
            std::lock_guard<std::mutex> lock(g.prefetchMutex);
            if (g_pfStop || gen != g_pfGen) break;   // user moved on: discard
            g.prefetched.emplace_back(target, std::move(img));
        }
    }
    CoUninitialize();
}

static void StopPrefetch() {   // shutdown only
    {
        std::lock_guard<std::mutex> lock(g.prefetchMutex);
        g_pfStop = true;
    }
    g_pfCv.notify_all();
    if (g.prefetchThread.joinable()) g.prefetchThread.join();
}

static std::unique_ptr<Image> TakePrefetched(const std::wstring& path) {
    std::lock_guard<std::mutex> lock(g.prefetchMutex);
    for (auto it = g.prefetched.begin(); it != g.prefetched.end(); ++it) {
        if (_wcsicmp(it->first.c_str(), path.c_str()) == 0 && it->second) {
            auto img = std::move(it->second);
            g.prefetched.erase(it);
            return img;
        }
    }
    return nullptr;
}

// Queues both neighbours (travel direction first). Returns immediately.
static void StartPrefetchAdjacent(int delta) {
    if (g.folderFiles.empty() || g.folderIndex < 0) return;
    const int count = static_cast<int>(g.folderFiles.size());
    std::vector<std::wstring> targets;
    for (int step : {delta >= 0 ? 1 : -1, delta >= 0 ? -1 : 1}) {
        int next = (g.folderIndex + step) % count;
        if (next < 0) next += count;
        if (next == g.folderIndex) continue;
        const std::wstring& t = g.folderFiles[static_cast<size_t>(next)];
        if (std::find(targets.begin(), targets.end(), t) == targets.end()) targets.push_back(t);
    }
    {
        std::lock_guard<std::mutex> lock(g.prefetchMutex);
        // Keep only images that are still neighbours of the new position.
        g.prefetched.erase(std::remove_if(g.prefetched.begin(), g.prefetched.end(),
            [&](const auto& e) {
                return std::find_if(targets.begin(), targets.end(), [&](const std::wstring& t) {
                    return _wcsicmp(t.c_str(), e.first.c_str()) == 0; }) == targets.end();
            }), g.prefetched.end());
        g_pfTargets = targets;
        ++g_pfGen;
        if (!g.prefetchThread.joinable()) g.prefetchThread = std::thread(PrefetchWorker);
    }
    g_pfCv.notify_one();
}

static void RebuildFolderFileList(const std::wstring& currentPath) {
    g.folderFiles.clear();
    g.folderIndex = -1;
    if (currentPath.empty()) return;
    const std::wstring dir = PathDir(currentPath);
    const std::wstring pattern = dir + L"\\*.*";
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::wstring name = fd.cFileName;
        if (!IsSupportedImageExt(PathExtLower(name))) continue;
        g.folderFiles.push_back(dir + L"\\" + name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(g.folderFiles.begin(), g.folderFiles.end(), [](const std::wstring& a, const std::wstring& b) {
        return _wcsicmp(a.c_str(), b.c_str()) < 0;
    });
    const std::wstring curName = PathFileName(currentPath);
    for (size_t i = 0; i < g.folderFiles.size(); ++i) {
        if (_wcsicmp(PathFileName(g.folderFiles[i]).c_str(), curName.c_str()) == 0) {
            g.folderIndex = static_cast<int>(i);
            break;
        }
    }
}

bool PromptSaveIfDirty();
bool OpenInTab(const std::wstring& p);
void NewDocTab();
bool PromptSaveAllTabs();
void SwitchDocRelative(int delta);
void CloseDocTab(int index);
static void AddRecentFile(const std::wstring& path);
bool OpenDocumentPath(const std::wstring& p);
static bool IsProjectPath(const std::wstring& p);
static bool IsPaintProjectPath(const std::wstring& p);
static bool IsPsdPath(const std::wstring& p);
static bool LoadLayersProject(const std::wstring& p);

bool OpenAdjacentFile(int delta) {
    if (g.folderFiles.empty() || g.folderIndex < 0) {
        if (!g.filePath.empty()) RebuildFolderFileList(g.filePath);
    }
    if (g.folderFiles.empty() || g.folderIndex < 0) return false;
    if (DocDirty() && !PromptSaveIfDirty()) return false;
    const int count = static_cast<int>(g.folderFiles.size());
    int next = (g.folderIndex + delta) % count;
    if (next < 0) next += count;
    const std::wstring target = g.folderFiles[static_cast<size_t>(next)];
    // Update the index first so the prefetch started by OpenDocumentPath
    // targets the neighbours of the NEW file, in the direction of travel.
    const int previousIndex = g.folderIndex;
    g.folderIndex = next;
    g_navDelta = delta >= 0 ? 1 : -1;
    if (!OpenDocumentPath(target)) {
        g.folderIndex = previousIndex;
        return false;
    }
    return true;
}

bool OpenDocumentPath(const std::wstring& p) {
    // A PSD/PSB with a usable layer section opens layered; one without
    // (or whose layers we cannot read) falls through to the composite.
    if (IsProjectPath(p) || IsPaintProjectPath(p) || IsPsdPath(p)) {
        FinishTextEditor(false);
        if (!LoadLayersProject(p)) {
            if (!IsPsdPath(p)) return false;
        } else {
        g.stock.Clear();
        g.filePath = p;
        g_layersDirty = false;
        g_scrollX = g_scrollY = 0;
        g.zoom = 1;
        RebuildTool();
        UpdateThumbnailImage(g.image.get());
        UpdatePrintPreviewImage(g.image.get());
        SetTitle();
        RefreshLayersPanel();
        InvalidateRect(g.hwnd, nullptr, TRUE);
        AddRecentFile(p);
        return true;
        }
    }
    std::unique_ptr<Image> loaded = TakePrefetched(p);
    if (!loaded) loaded = LoadImageFile(p);
    if (!loaded) return false;
    FinishTextEditor(false);
    if (g.image && !g.filePath.empty() && !DocDirty()) {
        PutCachedImage(g.filePath, std::make_unique<Image>(*g.image));
    }
    g.image = std::move(loaded);
    g.stock.Clear();
    g_layers.Reset(); g_layersDirty = false; RefreshLayersPanel();
    g.filePath = p;
    ResetLosslessContext(p, g.image.get());
    g_scrollX = g_scrollY = 0;
    // Fit large images to window on open for a Paint-like initial view.
    {
        const RECT vp = ViewportRect();
        const pr::Zoom fit = pr::ZoomToFit(g.image->width(), g.image->height(), vp.right - vp.left, vp.bottom - vp.top);
        g.zoom = fit < 1 ? fit : pr::Zoom(1);
    }
    RebuildFolderFileList(p);
    PutCachedImage(p, std::make_unique<Image>(*g.image));
    RebuildTool();
    UpdateThumbnailImage(g.image.get());
    UpdatePrintPreviewImage(g.image.get());
    SetTitle();
    InvalidateRect(g.hwnd, nullptr, TRUE);
    if (g.folderIndex < 0 || g.folderIndex >= static_cast<int>(g.folderFiles.size()) ||
        _wcsicmp(g.folderFiles[static_cast<size_t>(g.folderIndex)].c_str(), p.c_str()) != 0)
        RebuildFolderFileList(p);   // opened from elsewhere: re-index its folder
    StartPrefetchAdjacent(g_navDelta);
    AddRecentFile(p);
    return true;
}

bool PromptSaveIfDirty() {
    // Never mutate the document before the user answers: Cancel must leave
    // both the image and the undo stack exactly as they were.
    const bool floatingDirty = g_selDrag.floatingPending && !g_selDrag.active;
    if (!DocDirty() && !g_textEdit && !floatingDirty) return true;
    const std::wstring name = g.filePath.empty() ? L"Untitled" : g.filePath;
    const std::wstring msg = L"Do you want to save changes to " + name + L"?";
    const int ans = MessageBoxW(g.hwnd, msg.c_str(), L"PaintRebuild",
                                MB_YESNOCANCEL | MB_ICONQUESTION);
    if (ans == IDCANCEL) return false;
    if (ans == IDYES) {
        if (floatingDirty) CommitFloatingSelection();
        FinishTextEditor(true);   // commit pending text into the saved image
        DoCommand(102);
        return !DocDirty();
    }
    if (floatingDirty) CancelFloatingSelection();
    FinishTextEditor(false);      // "Don't save": discard pending text too
    return true;
}

static bool RefreshRecovery();
// ---- Open-image tabs ----------------------------------------------------
// The active document lives in `g` / g_layers / g_ll exactly as before (so no tool or
// operation changed); the other open images are parked in a DocSlot. Switching swaps the two.
struct DocSlot {
    std::unique_ptr<Image> image;
    COperationStock stock;
    pr::LayerDoc layers;
    bool layersDirty = false;
    std::wstring filePath;
    pr::Zoom zoom;
    int scrollX = 0, scrollY = 0;
    std::vector<std::wstring> folderFiles;
    int folderIndex = -1;
    LosslessCtx ll;
    pr::Guides guides;
    RECT tabRc{}, closeRc{};
};
static std::vector<std::unique_ptr<DocSlot>> g_docs;   // g_docs[g_activeDoc] is an empty shell
static int g_hoverDocTab = -1, g_hoverDocClose = -1;
static bool g_hoverDocPlus = false;
static RECT g_docPlusRc{};

static void EnsureDocTabs() {
    if (g_docs.empty()) { g_docs.push_back(std::make_unique<DocSlot>()); g_activeDoc = 0; }
}

static void CommitPendingEdits() {
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    FinishTextEditor(true);
}

static void StashActive(DocSlot& s) {
    if (g.tool) g.tool->Commit();   // settle an editable shape into this document's history
    s.image = std::move(g.image);
    s.stock = std::move(g.stock);
    g.stock.Clear();
    s.layers = std::move(g_layers);
    g_layers.Reset();
    s.layersDirty = g_layersDirty;
    g_layersDirty = false;
    s.filePath = std::move(g.filePath);
    g.filePath.clear();
    s.zoom = g.zoom;
    s.scrollX = g_scrollX;
    s.scrollY = g_scrollY;
    s.folderFiles = std::move(g.folderFiles);
    g.folderFiles.clear();
    s.folderIndex = g.folderIndex;
    g.folderIndex = -1;
    s.ll = std::move(g_ll);
    g_ll = LosslessCtx{};
    s.guides = std::move(g_guides);
    g_guides.Clear();
    g_composite = pr::CompositeCache{};
}

static void ActivateFromSlot(DocSlot& s) {
    g.image = std::move(s.image);
    g.stock = std::move(s.stock);
    s.stock.Clear();
    g_layers = std::move(s.layers);
    s.layers.Reset();
    g_layersDirty = s.layersDirty;
    g.filePath = std::move(s.filePath);
    s.filePath.clear();
    g.zoom = s.zoom;
    g_scrollX = s.scrollX;
    g_scrollY = s.scrollY;
    g.folderFiles = std::move(s.folderFiles);
    s.folderFiles.clear();
    g.folderIndex = s.folderIndex;
    g_ll = std::move(s.ll);
    s.ll = LosslessCtx{};
    g_guides = std::move(s.guides);
    s.guides.Clear();
    g_composite = pr::CompositeCache{};
    g.cursorX = g.cursorY = -1;
    g.drawing = false;
    RebuildTool();
    UpdateThumbnailImage(g.image.get());
    UpdatePrintPreviewImage(g.image.get());
    RefreshLayersPanel();
    ClampScroll();
    SetTitle();
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

static bool DocSlotDirty(int i) {
    if (i == g_activeDoc) return DocDirty();
    return g_docs[static_cast<size_t>(i)]->stock.IsDirty() || g_docs[static_cast<size_t>(i)]->layersDirty;
}

static const std::wstring& DocSlotPath(int i) {
    return i == g_activeDoc ? g.filePath : g_docs[static_cast<size_t>(i)]->filePath;
}

static void SwitchToDoc(int i) {
    EnsureDocTabs();
    if (i < 0 || i >= static_cast<int>(g_docs.size()) || i == g_activeDoc) return;
    CommitPendingEdits();
    StashActive(*g_docs[static_cast<size_t>(g_activeDoc)]);
    g_activeDoc = i;
    ActivateFromSlot(*g_docs[static_cast<size_t>(i)]);
}

void SwitchDocRelative(int delta) {
    EnsureDocTabs();
    const int n = static_cast<int>(g_docs.size());
    if (n < 2) return;
    SwitchToDoc(((g_activeDoc + delta) % n + n) % n);
}

// Opens a new empty tab (the previous document is parked); undone by AbortNewTab.
static int BeginNewTab() {
    EnsureDocTabs();
    CommitPendingEdits();
    const int prev = g_activeDoc;
    StashActive(*g_docs[static_cast<size_t>(prev)]);
    g_docs.push_back(std::make_unique<DocSlot>());
    g_activeDoc = static_cast<int>(g_docs.size()) - 1;
    return prev;
}

static void AbortNewTab(int prev) {
    g_docs.pop_back();
    g_activeDoc = prev;
    ActivateFromSlot(*g_docs[static_cast<size_t>(prev)]);
}

void NewDocTab() {
    BeginNewTab();
    NewDocument(800, 600);
    SetTitle();
}

static bool BlankActiveDoc() {
    return g.image && g.filePath.empty() && !DocDirty() && !g_layers.NeedsComposite() &&
           !g.stock.CanUndo() && !g.stock.CanRedo();
}

bool OpenInTab(const std::wstring& p) {
    EnsureDocTabs();
    for (int i = 0; i < static_cast<int>(g_docs.size()); ++i) {
        if (!DocSlotPath(i).empty() && _wcsicmp(DocSlotPath(i).c_str(), p.c_str()) == 0) {
            SwitchToDoc(i);
            return true;
        }
    }
    if (BlankActiveDoc()) return OpenDocumentPath(p);   // reuse the untouched Untitled tab
    const int prev = BeginNewTab();
    if (!OpenDocumentPath(p)) {
        AbortNewTab(prev);
        return false;
    }
    return true;
}

void CloseDocTab(int index) {
    EnsureDocTabs();
    if (index < 0 || index >= static_cast<int>(g_docs.size())) return;
    if (index != g_activeDoc) SwitchToDoc(index);
    if (!PromptSaveIfDirty()) return;
    FinishTextEditor(false);
    if (g_docs.size() == 1) {            // last tab: keep an empty Untitled one
        g_ll = LosslessCtx{};
        NewDocument(800, 600);
        SetTitle();
        RefreshRecovery();
        return;
    }
    g_docs.erase(g_docs.begin() + index);
    g_activeDoc = std::min(index, static_cast<int>(g_docs.size()) - 1);
    g.image.reset();
    ActivateFromSlot(*g_docs[static_cast<size_t>(g_activeDoc)]);
    RefreshRecovery();
}

bool PromptSaveAllTabs() {
    EnsureDocTabs();
    for (int i = 0; i < static_cast<int>(g_docs.size()); ++i) {
        if (i == g_activeDoc || DocSlotDirty(i)) {
            if (i != g_activeDoc) SwitchToDoc(i);
            if (!PromptSaveIfDirty()) return false;
        }
    }
    return true;
}

static std::wstring DocTabTitle(int i) {
    const std::wstring& path = DocSlotPath(i);
    std::wstring name = path.empty() ? std::wstring(L"Untitled") : PathFileName(path);
    return DocSlotDirty(i) ? L"* " + name : name;
}

static void LayoutDocTabs(int clientW) {
    EnsureDocTabs();
    const int top = DocTabTop();
    const int plusW = ui_theme::Px(28);
    const int n = static_cast<int>(g_docs.size());
    const int maxW = ui_theme::Px(190), minW = ui_theme::Px(72);
    const int avail = std::max(minW, clientW - ui_theme::Px(8) - plusW - ui_theme::Px(4));
    const int tabW = std::max(minW, std::min(maxW, avail / std::max(1, n)));
    int x = ui_theme::Px(4);
    for (int i = 0; i < n; ++i) {
        DocSlot& d = *g_docs[static_cast<size_t>(i)];
        d.tabRc = RECT{x, top + ui_theme::Px(3), x + tabW, top + kDocTabHeight};
        const int cs = ui_theme::Px(20);
        const int cy = d.tabRc.top + (d.tabRc.bottom - d.tabRc.top - cs) / 2;
        d.closeRc = RECT{d.tabRc.right - cs - ui_theme::Px(4), cy, d.tabRc.right - ui_theme::Px(4), cy + cs};
        x += tabW + ui_theme::Px(2);
    }
    g_docPlusRc = RECT{x + ui_theme::Px(2), top + ui_theme::Px(5), x + ui_theme::Px(2) + plusW,
                       top + kDocTabHeight - ui_theme::Px(2)};
}

void DrawDocTabs(HDC hdc) {
    RECT client{};
    GetClientRect(g.hwnd, &client);
    LayoutDocTabs(client.right);
    const int top = DocTabTop();
    // Flat strip a shade darker than the ribbon (same idea as the ribbon tab bar); the raised
    // active tab merges into the workspace below.
    {
        HBRUSH sb = CreateSolidBrush(TabStripColor());
        RECT sr{0, top, client.right, top + kDocTabHeight};
        FillRect(hdc, &sr, sb);
        DeleteObject(sb);
    }
    HGDIOBJ oldFont = SelectObject(hdc, ui_theme::g_fonts.hRibbonFont);
    SetBkMode(hdc, TRANSPARENT);
    auto hoverBox = [&](const RECT& r, int inset) {
        HBRUSH hb = CreateSolidBrush(ui_theme::ActiveTokens().kBtnHover);
        HPEN hp = CreatePen(PS_SOLID, 1, RGB(200, 198, 196));
        HGDIOBJ ohb = SelectObject(hdc, hb);
        HGDIOBJ ohp = SelectObject(hdc, hp);
        RoundRect(hdc, r.left + inset, r.top + inset, r.right - inset, r.bottom - inset, 6, 6);
        SelectObject(hdc, ohp);
        SelectObject(hdc, ohb);
        DeleteObject(hp);
        DeleteObject(hb);
    };
    RECT activeRc{0, 0, 0, 0};
    for (int i = 0; i < static_cast<int>(g_docs.size()); ++i) {
        const DocSlot& d = *g_docs[static_cast<size_t>(i)];
        const bool active = i == g_activeDoc;
        const bool hover = i == g_hoverDocTab;
        if (active) {
            activeRc = d.tabRc;
            HBRUSH fb = CreateSolidBrush(ui_theme::ActiveTokens().kSurfaceTop);
            RECT fr = d.tabRc;
            FillRect(hdc, &fr, fb);
            DeleteObject(fb);
            HPEN bp = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
            HGDIOBJ ob = SelectObject(hdc, bp);
            MoveToEx(hdc, d.tabRc.left, d.tabRc.bottom, nullptr);
            LineTo(hdc, d.tabRc.left, d.tabRc.top + 3);
            LineTo(hdc, d.tabRc.left + 3, d.tabRc.top);
            LineTo(hdc, d.tabRc.right - 4, d.tabRc.top);
            LineTo(hdc, d.tabRc.right - 1, d.tabRc.top + 3);
            LineTo(hdc, d.tabRc.right - 1, d.tabRc.bottom);
            SelectObject(hdc, ob);
            DeleteObject(bp);
        } else if (hover) {
            hoverBox(d.tabRc, 1);
        }
        const bool showClose = active || hover;
        if (showClose) {
            if (i == g_hoverDocClose) hoverBox(d.closeRc, 0);
            SetTextColor(hdc, ui_theme::ActiveTokens().kTextPrimary);
            RECT cr = d.closeRc;
            DrawTextW(hdc, L"×", -1, &cr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        RECT tr{d.tabRc.left + ui_theme::Px(10), d.tabRc.top,
                (showClose ? d.closeRc.left : d.tabRc.right) - ui_theme::Px(4), d.tabRc.bottom};
        SetTextColor(hdc, active ? ui_theme::ActiveTokens().kTitleText : ui_theme::ActiveTokens().kTextPrimary);
        const std::wstring title = DocTabTitle(i);
        DrawTextW(hdc, title.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    if (g_hoverDocPlus) hoverBox(g_docPlusRc, 0);
    SetTextColor(hdc, ui_theme::ActiveTokens().kTextPrimary);
    RECT plus = g_docPlusRc;
    DrawTextW(hdc, L"+", -1, &plus, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    // Baseline under the strip, open beneath the active tab.
    HPEN line = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
    HGDIOBJ old = SelectObject(hdc, line);
    const int by = top + kDocTabHeight - 1;
    if (activeRc.right > activeRc.left) {
        MoveToEx(hdc, 0, by, nullptr);
        LineTo(hdc, activeRc.left + 1, by);
        MoveToEx(hdc, activeRc.right - 1, by, nullptr);
        LineTo(hdc, client.right, by);
    } else {
        MoveToEx(hdc, 0, by, nullptr);
        LineTo(hdc, client.right, by);
    }
    SelectObject(hdc, old);
    DeleteObject(line);
    SelectObject(hdc, oldFont);
}

bool UpdateDocTabHover(int x, int y) {
    EnsureDocTabs();
    int tab = -1, close = -1;
    bool plus = false;
    if (y >= DocTabTop() && y < DocTabTop() + kDocTabHeight) {
        for (int i = 0; i < static_cast<int>(g_docs.size()); ++i) {
            const DocSlot& d = *g_docs[static_cast<size_t>(i)];
            if (HitRect(d.tabRc, x, y)) {
                tab = i;
                if (HitRect(d.closeRc, x, y)) close = i;
                break;
            }
        }
        plus = HitRect(g_docPlusRc, x, y);
    }
    const bool changed = tab != g_hoverDocTab || close != g_hoverDocClose || plus != g_hoverDocPlus;
    g_hoverDocTab = tab; g_hoverDocClose = close; g_hoverDocPlus = plus;
    return changed;
}

bool HandleDocTabClick(int x, int y) {
    if (y < DocTabTop() || y >= DocTabTop() + kDocTabHeight) return false;
    EnsureDocTabs();
    for (int i = 0; i < static_cast<int>(g_docs.size()); ++i) {
        const DocSlot& d = *g_docs[static_cast<size_t>(i)];
        if (!HitRect(d.tabRc, x, y)) continue;
        const bool onClose = HitRect(d.closeRc, x, y);
        if (onClose) CloseDocTab(i);
        else SwitchToDoc(i);
        g_hoverDocTab = g_hoverDocClose = -1;
        InvalidateRect(g.hwnd, nullptr, FALSE);
        return true;
    }
    if (HitRect(g_docPlusRc, x, y)) {
        NewDocTab();
        InvalidateRect(g.hwnd, nullptr, FALSE);
    }
    return true;   // clicks on the strip background are consumed
}

static std::wstring RecentFilesPath() {
    wchar_t localAppData[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH) == 0) return {};
    std::wstring dir = std::wstring(localAppData) + L"\\PaintRebuild";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\recent_files.txt";
}

// ---- Feature registry / editor mode ---------------------------------------
// Pixel features register themselves here; menus are generated from the
// registry and filtered by the active mode. An Advanced editor adds features
// by registering more entries, with no change to the shell.
static FeatureRegistry g_features;
static HMENU g_effectsMenu = nullptr;
constexpr WORD kCmdAdvancedMode = 320;
constexpr WORD kCmdViewMode = 321;
constexpr WORD kCmdDarkTheme = 322;
constexpr WORD kCmdSystemTheme = 323;

// The theme Windows uses for apps (Settings > Personalisation > Colours).
static ui_theme::Theme SystemTheme() {
    DWORD light = 1, size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light ? ui_theme::Theme::Light : ui_theme::Theme::Dark;
}

static void RegisterBuiltInFeatures() {
    auto add = [](int id, const wchar_t* name, const wchar_t* tip, EditorMode mode,
                  std::function<void(Image&)> fn) {
        Feature f;
        f.id = id; f.name = name; f.tooltip = tip; f.category = L"Effects";
        f.minMode = mode; f.apply = std::move(fn);
        g_features.Register(std::move(f));
    };
    add(408, L"&Grayscale", L"Grayscale", EditorMode::Easy, [](Image& i) { i.ToGrayscale(); });
    add(409, L"&Sepia", L"Sepia", EditorMode::Easy, [](Image& i) { i.ToSepia(); });
    add(418, L"&Black and White", L"Black and white (threshold)", EditorMode::Easy, [](Image& i) { i.Threshold(128); });
    add(414, L"Auto &Contrast", L"Auto Contrast", EditorMode::Easy, [](Image& i) { i.AutoContrast(); });
    add(411, L"&Blur", L"Blur", EditorMode::Advanced, [](Image& i) { i.BoxBlur(1); });
    add(412, L"S&harpen", L"Sharpen", EditorMode::Advanced, [](Image& i) { i.Sharpen(); });
    add(413, L"&Pixelate", L"Pixelate", EditorMode::Advanced, [](Image& i) { i.Pixelate(8); });
    add(415, L"P&osterize", L"Posterize", EditorMode::Advanced, [](Image& i) { i.Posterize(4); });
    add(416, L"&Edge Detect", L"Edge Detect", EditorMode::Advanced, [](Image& i) { i.EdgeDetect(); });
    add(417, L"E&mboss", L"Emboss", EditorMode::Advanced, [](Image& i) { i.Emboss(); });
    add(419, L"S&ketch", L"Pencil sketch", EditorMode::Easy, [](Image& i) { i.Sketch(); });
    add(420, L"&Oil paint", L"Oil paint", EditorMode::Advanced, [](Image& i) { i.OilPaint(3); });
    add(421, L"&Remove background", L"Make the background (corner colour) transparent", EditorMode::Easy,
        [](Image& i) { i.RemoveBackground(60); });
    add(422, L"Motion &blur", L"Motion blur (12 px)", EditorMode::Advanced, [](Image& i) { pr::MotionBlur(i, 0, 12); });
    add(423, L"&Zoom blur", L"Zoom blur (radial)", EditorMode::Advanced, [](Image& i) { pr::ZoomBlur(i, 40); });
    add(424, L"Add &noise", L"Add noise", EditorMode::Advanced, [](Image& i) { pr::AddNoise(i, 24, 1); });
    add(425, L"L&ighting", L"Lighting from the top left", EditorMode::Advanced, [](Image& i) { pr::ApplyLighting(i, 135, 40); });

    // Plugin DLLs from the app's plugins folder become Effects entries (ids 9800+).
    LoadPlugins();
    RegisterPluginFeatures(g_features);
}

static void RebuildEffectsMenu() {
    if (!g_effectsMenu) return;
    while (GetMenuItemCount(g_effectsMenu) > 0) DeleteMenu(g_effectsMenu, 0, MF_BYPOSITION);
    for (const Feature* f : g_features.Visible(L"Effects", g_mode))
        AppendMenuW(g_effectsMenu, MF_STRING, static_cast<UINT>(f->id), f->name.c_str());
    if (g_mode == EditorMode::Easy) {
        AppendMenuW(g_effectsMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(g_effectsMenu, MF_STRING | MF_GRAYED, 0, L"More effects: Edit tab > Advanced mode");
    }
}

static std::wstring ModeFilePath() {
    std::wstring p = RecentFilesPath();
    const auto slash = p.find_last_of(L'\\');
    return slash == std::wstring::npos ? L"" : p.substr(0, slash) + L"\\mode.txt";
}

// ---- Advanced mode docks --------------------------------------------------
// Paint.NET / Photoshop-style docked layout, reimplemented in this project's
// own owner-drawn style (no Paint.NET code, icons or assets; the ribbon's
// DrawCmdBtn and the existing tool icons are reused). The docks are fixed
// in this phase — no floating or dragging of panels — and they exist only in
// Advanced mode: in Easy mode every function here returns early and the
// workspace is exactly the old Paint 11 rectangle.
//
//   left dock  : tools palette (the 18 palette tools, 2 columns).
//   right dock : Layers (rows + blend/opacity for the active layer),
//                History (undo stack, click to jump),
//                Effects & Adjustments (the registry's Effects features
//                plus the existing Adjust dialog).
// The document is never touched by layout: switching modes, clicking a dock
// header, or resizing the window cannot change the image, the undo stock
// or the layer stack. Select / move / cut / paste / pan keep working
// exactly as before — they operate on the canvas, which only sits in a
// narrower viewport while the docks are shown.

static const char* ToolPaletteIcon(int commandId) {
    switch (commandId) {
        case 800: return "select.png";
        case 801: return "freeform.png";
        case 818: return "magic.png";
        case 802: return "eraser.png";
        case 803: return "fill.png";
        case 804: return "picker.png";
        case 805: return "zoom.png";
        case 806: return "pencil.png";
        case 807: return "brush.png";
        case 808: return "airbrush.png";
        case 809: return "calligraphy.png";
        case 810: return "text.png";
        case 811: return "line.png";
        case 812: return "curve.png";
        case 813: return "polygon.png";
        case 814: return "rectangle.png";
        case 815: return "oval.png";
        case 816: return "rounded_rect.png";
        default: return nullptr;
    }
}

static bool PaletteCellSelected(int commandId) {
    if (commandId == 818) return g.toolKind == PaintToolKind::MagicSelect;
    if (commandId < 800 || commandId > 817) return false;
    return g.toolKind == kTools[commandId - 800];
}

// History entries shared by the docked History section and the Easy-mode
// History popup (id 9900): entries[0] is the untouched document, the rest
// are the edits in order, then the undone edits; `current` is the index the
// document is at now.
static std::pair<std::vector<std::wstring>, int> HistoryEntries() {
    static const wchar_t* const kindNames[] = {L"Pixel", L"Fill rectangle", L"Stroke", L"Fill", L"Erase", L"Clear image",
        L"Crop", L"Resize", L"Rotate", L"Flip horizontal", L"Flip vertical", L"Skew", L"Invert colors", L"Selection", L"Text", L"Align"};
    std::vector<std::wstring> entries{L"Original"};
    auto nameOf = [&](const Operation& op) {
        if (!op.Label().empty()) return op.Label();
        const size_t k = static_cast<size_t>(op.Kind());
        return std::wstring(k < sizeof(kindNames) / sizeof(kindNames[0]) ? kindNames[k] : L"Edit");
    };
    for (size_t i = 0; i < g.stock.UndoCount(); ++i) entries.push_back(nameOf(g.stock.UndoAt(i)));
    const int current = static_cast<int>(g.stock.UndoCount());
    for (size_t i = 0; i < g.stock.RedoCount(); ++i) entries.push_back(nameOf(g.stock.RedoAt(i)));
    return {std::move(entries), current};
}

struct AdvancedDockGeom {
    RECT leftDock{};
    RECT rightDock{};
    RECT paletteCells[kAdvancedPaletteCount]{};
    RECT layersBox{};
    RECT layerRows[64]{};       // one per layer, top layer first
    int layerFirst = 0;         // first layer row shown (wheel scrolls)
    int layerRowCount = 0;
    RECT blendRect{};           // blend-mode button (opens the list of modes)
    RECT optionsRect{};         // mask, effects, adjustment and group menu
    RECT opacityTrack{};        // opacity slider track for the active layer
    RECT layerBtns[6]{};        // Add / Duplicate / Up / Down / Merge / Delete
    RECT historyBox{};
    int historyFirst = 0;       // first history entry shown (wheel scrolls)
    int historyVisible = 0;
    RECT historyRows[64]{};
    RECT effectsBox{};
    RECT adjustRow{};           // "Adjust..." opens the existing Adjust dialog
    int effectFirst = 0;        // first registry feature shown (wheel scrolls)
    RECT effectRows[32]{};
    int effectRowCount = 0;
};

// Wheel-scroll offsets for the three right-dock sections (a small window
// cannot show every layer / history entry / effect at once; the wheel over a
// section scrolls that section by 3 rows). Clamped in AdvancedDockLayout,
// so a stale offset after undo / layer changes can never hide everything.
static int g_layerDockTop = 0, g_historyDockTop = 0, g_effectDockTop = 0;

static AdvancedDockGeom AdvancedDockLayout() {
    AdvancedDockGeom G;
    if (!DockedPanelsVisible(g_mode) || !g.hwnd) return G;
    RECT client{};
    GetClientRect(g.hwnd, &client);
    const int top = CommandBarHeight();
    const int bottom = client.bottom - StatusBarHeight();
    const int leftW = AdvancedLeftWidth();
    const int rightW = AdvancedRightWidth();
    G.leftDock = RECT{0, top, leftW, bottom};
    G.rightDock = RECT{client.right - rightW, top, client.right, bottom};

    // Left palette: header + 2 columns of square icon buttons.
    const int cell = ui_theme::Px(28), gap = ui_theme::Px(4);
    const int headH = ui_theme::Px(22);
    for (size_t i = 0; i < kAdvancedPaletteCount; ++i) {
        const int col = static_cast<int>(i) % 2, row = static_cast<int>(i) / 2;
        const int x = gap + col * (cell + gap);
        const int y = top + headH + gap + row * (cell + gap);
        G.paletteCells[i] = RECT{x, y, x + cell, y + cell};
    }

    // Right dock: Layers 42% / History 28% / Effects the rest.
    const int dockH = bottom - top;
    const int layersH = dockH * 42 / 100;
    const int historyH = dockH * 28 / 100;
    G.layersBox = RECT{G.rightDock.left, top, G.rightDock.right, top + layersH};
    G.historyBox = RECT{G.rightDock.left, top + layersH, G.rightDock.right, top + layersH + historyH};
    G.effectsBox = RECT{G.rightDock.left, top + layersH + historyH, G.rightDock.right, bottom};
    const int pad = ui_theme::Px(6);
    const int rowH = ui_theme::Px(24);
    const int innerW = rightW - 2 * pad;

    // Layers: rows (top layer first), then blend + opacity for the active
    // layer, then the six structure buttons in two rows of three.
    const int rowsTop = G.layersBox.top + headH;
    const int btnH = ui_theme::Px(22);
    const int detailH = headH + btnH + 2 * ui_theme::Px(4);  // blend row + opacity row
    const int rowsAvail = std::max(0, static_cast<int>(G.layersBox.bottom) - detailH - 2 * btnH - 3 * ui_theme::Px(4) - rowsTop);
    const int maxLayerRows = std::max(0, rowsAvail / rowH);
    // After the active layer changes bring it into view; the wheel can still scroll away.
    static std::pair<int, int> seenLayers{0, -1};
    const std::pair<int, int> nowLayers{g_layers.Count(), g_layers.Active()};
    if (nowLayers != seenLayers && maxLayerRows > 0) {
        seenLayers = nowLayers;
        const int row = g_layers.Count() - 1 - g_layers.Active();   // top layer is row 0
        g_layerDockTop = std::max(0, std::min(std::max(g_layerDockTop, row - maxLayerRows + 1), row));
    }
    G.layerFirst = std::max(0, std::min(g_layerDockTop, std::max(0, g_layers.Count() - maxLayerRows)));
    G.layerRowCount = std::min(g_layers.Count() - G.layerFirst, maxLayerRows);
    for (int i = 0; i < G.layerRowCount; ++i) {
        const int y = rowsTop + i * rowH;
        G.layerRows[i] = RECT{G.layersBox.left + pad, y, G.layersBox.right - pad, y + rowH};
    }
    const int detailTop = G.layersBox.bottom - detailH - 2 * btnH - 2 * ui_theme::Px(4);
    const int blendW = innerW * 62 / 100;
    G.blendRect = RECT{G.layersBox.left + pad, detailTop, G.layersBox.left + pad + blendW, detailTop + btnH};
    G.optionsRect = RECT{G.blendRect.right + gap, detailTop, G.layersBox.right - pad, detailTop + btnH};
    G.opacityTrack = RECT{G.layersBox.left + pad + ui_theme::Px(52), detailTop + btnH + ui_theme::Px(4),
                          G.layersBox.right - pad, detailTop + 2 * btnH + ui_theme::Px(4)};
    for (int b = 0; b < 6; ++b) {
        const int col = b % 3, row = b / 3;
        const int bw = (innerW - 2 * gap) / 3;
        const int x = G.layersBox.left + pad + col * (bw + gap);
        const int y = G.layersBox.bottom - 2 * btnH - ui_theme::Px(4) + row * (btnH + ui_theme::Px(4));
        G.layerBtns[b] = RECT{x, y, x + bw, y + btnH};
    }

    // History: a scrolling window of entries (oldest first); the wheel over
    // the section scrolls it, so every entry stays reachable. Undone entries
    // are shown dimmed.
    const auto hist = HistoryEntries();
    const int histRowsTop = G.historyBox.top + headH;
    G.historyVisible = std::max(0, (static_cast<int>(G.historyBox.bottom) - histRowsTop) / rowH);
    // After an edit, undo or redo bring the current step into view; the wheel can still scroll away.
    static std::pair<std::size_t, int> seenHistory{0, -1};
    const std::pair<std::size_t, int> nowHistory{hist.first.size(), hist.second};
    if (nowHistory != seenHistory && G.historyVisible > 0) {
        seenHistory = nowHistory;
        g_historyDockTop = std::max(0, std::min(std::max(g_historyDockTop, hist.second - G.historyVisible + 1), hist.second));
    }
    G.historyFirst = std::max(0, std::min(g_historyDockTop,
                                          std::max(0, static_cast<int>(hist.first.size()) - G.historyVisible)));
    const int shown = std::min(G.historyVisible, static_cast<int>(hist.first.size()) - G.historyFirst);
    for (int i = 0; i < shown && i < 64; ++i) {
        const int y = histRowsTop + i * rowH;
        G.historyRows[i] = RECT{G.historyBox.left + pad, y, G.historyBox.right - pad, y + rowH};
    }

    // Effects: "Adjust..." row, then the registry's Effects features in
    // registration order (all of them in Advanced mode).
    const int effTop = G.effectsBox.top + headH;
    G.adjustRow = RECT{G.effectsBox.left + pad, effTop, G.effectsBox.right - pad, effTop + rowH};
    const auto features = g_features.Visible(L"Effects", g_mode);
    const int effAvail = std::max(0, (static_cast<int>(G.effectsBox.bottom) - effTop - rowH) / rowH);
    G.effectFirst = std::max(0, std::min(g_effectDockTop,
                                         std::max(0, static_cast<int>(features.size()) - effAvail)));
    G.effectRowCount = std::min(static_cast<int>(features.size()) - G.effectFirst, std::min(effAvail, 32));
    for (int i = 0; i < G.effectRowCount; ++i) {
        const int y = effTop + (i + 1) * rowH;
        G.effectRows[i] = RECT{G.effectsBox.left + pad, y, G.effectsBox.right - pad, y + rowH};
    }
    return G;
}

static void DrawDockHeader(HDC hdc, const RECT& box, const wchar_t* title) {
    HBRUSH bg = CreateSolidBrush(ui_theme::ActiveTokens().kSurfaceTop);
    RECT hr{box.left, box.top, box.right, box.top + ui_theme::Px(22)};
    FillRect(hdc, &hr, bg);
    DeleteObject(bg);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, ui_theme::ActiveTokens().kGroupText);
    HGDIOBJ oldFont = SelectObject(hdc, ui_theme::g_fonts.hGroupFont);
    RECT tr{hr.left + ui_theme::Px(6), hr.top, hr.right - ui_theme::Px(6), hr.bottom};
    DrawTextW(hdc, title, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(hdc, oldFont);
    HPEN line = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
    HGDIOBJ op = SelectObject(hdc, line);
    MoveToEx(hdc, box.left, hr.bottom - 1, nullptr);
    LineTo(hdc, box.right, hr.bottom - 1);
    MoveToEx(hdc, box.left, box.bottom - 1, nullptr);
    LineTo(hdc, box.right, box.bottom - 1);
    SelectObject(hdc, op);
    DeleteObject(line);
}

static void DrawAdvancedDocks(HDC hdc) {
    if (!DockedPanelsVisible(g_mode)) return;
    const AdvancedDockGeom G = AdvancedDockLayout();
    HBRUSH bg = CreateSolidBrush(ui_theme::ActiveTokens().kSurface);
    FillRect(hdc, &G.leftDock, bg);
    FillRect(hdc, &G.rightDock, bg);
    DeleteObject(bg);
    HPEN div = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
    HGDIOBJ op = SelectObject(hdc, div);
    MoveToEx(hdc, G.leftDock.right - 1, G.leftDock.top, nullptr);
    LineTo(hdc, G.leftDock.right - 1, G.leftDock.bottom);
    MoveToEx(hdc, G.rightDock.left, G.rightDock.top, nullptr);
    LineTo(hdc, G.rightDock.left, G.rightDock.bottom);
    SelectObject(hdc, op);
    DeleteObject(div);
    SetBkMode(hdc, TRANSPARENT);

    DrawDockHeader(hdc, G.leftDock, L"Tools");
    HGDIOBJ oldFont = SelectObject(hdc, ui_theme::g_fonts.hRibbonFont);
    for (size_t i = 0; i < kAdvancedPaletteCount; ++i) {
        const int cmd = AdvancedPaletteCommandAt(static_cast<int>(i));
        DrawCmdBtn(hdc, G.paletteCells[i], ToolPaletteIcon(cmd), nullptr,
                   PaletteCellSelected(cmd), false, true);
    }

    // Layers section.
    DrawDockHeader(hdc, G.layersBox,
                   g_layers.EditingMask() ? L"Layers - painting the mask (black hides)" : L"Layers");
    const int n = g_layers.Count();
    for (int i = 0; i < G.layerRowCount; ++i) {
        const int li = n - 1 - (G.layerFirst + i);  // row 0 on screen is the top layer
        const RECT& r = G.layerRows[i];
        if (li == g_layers.Active()) {
            HBRUSH hb = CreateSolidBrush(ui_theme::ActiveTokens().kBtnChecked);
            FillRect(hdc, &r, hb);
            DeleteObject(hb);
        }
        // Eye glyph (same Segoe Fluent Icons glyphs as the floating panel).
        HFONT icons = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                  DEFAULT_PITCH | FF_DONTCARE, L"Segoe Fluent Icons");
        HGDIOBJ prevFont = SelectObject(hdc, icons);
        const bool vis = g_layers.Visible(li);
        SetTextColor(hdc, vis ? ui_theme::ActiveTokens().kTextPrimary
                              : ui_theme::ActiveTokens().kDisabledText);
        const wchar_t glyph[2] = {static_cast<wchar_t>(vis ? 0xE7B3 : 0xED1A), 0};
        RECT er{r.left, r.top, r.left + ui_theme::Px(24), r.bottom};
        DrawTextW(hdc, glyph, 1, &er, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, prevFont);
        DeleteObject(icons);
        // Name + blend/opacity summary for non-default layers.
        SelectObject(hdc, ui_theme::g_fonts.hRibbonFont);
        SetTextColor(hdc, ui_theme::ActiveTokens().kTextPrimary);
        std::wstring name(g_layers.Name(li).begin(), g_layers.Name(li).end());
        if (g_layers.Blend(li) != LayerBlend::Normal || g_layers.Opacity(li) != 100) {
            name += L"  (";
            const char* bn = LayerBlendName(g_layers.Blend(li));
            name += std::wstring(bn, bn + std::strlen(bn));
            name += L" " + std::to_wstring(g_layers.Opacity(li)) + L"%)";
        }
        if (g_layers.HasMask(li) && g_layers.Adjust(li) == pr::LayerAdjust::None) name += L"  [mask]";
        if (g_layers.Style(li).Any()) name += L"  [fx]";
        int indent = 0;
        if (const pr::LayerGroup* group = g_layers.FindGroup(g_layers.Group(li))) {
            indent = ui_theme::Px(12);
            name += L"  G" + std::to_wstring(group->id);
            if (!group->visible) name += L" hidden";
            else if (group->opacity != 100) name += L" " + std::to_wstring(group->opacity) + L"%";
        }
        RECT nr{r.left + ui_theme::Px(26) + indent, r.top, r.right - ui_theme::Px(4), r.bottom};
        DrawTextW(hdc, name.c_str(), -1, &nr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    // Active layer detail: blend button (click cycles) + opacity slider.
    if (n > 0) {
        const int ai = g_layers.Active();
        const char* bn = LayerBlendName(g_layers.Blend(ai));
        std::wstring blendLabel = g_layers.Adjust(ai) != pr::LayerAdjust::None
                                      ? std::wstring(L"Adjustment")
                                      : L"Blend: " + std::wstring(bn, bn + std::strlen(bn));
        DrawCmdBtn(hdc, G.blendRect, nullptr, blendLabel.c_str(), false, false, false);
        DrawCmdBtn(hdc, G.optionsRect, nullptr, L"Options...", false, false, false);
        SetTextColor(hdc, ui_theme::ActiveTokens().kGroupText);
        RECT ol{G.layersBox.left + ui_theme::Px(6), G.opacityTrack.top - ui_theme::Px(2),
                G.layersBox.left + ui_theme::Px(52), G.opacityTrack.bottom};
        DrawTextW(hdc, (std::to_wstring(g_layers.Opacity(ai)) + L"%").c_str(), -1, &ol,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        // Thin slider bar centred in the (taller) hit rect, with a fill.
        const int barTop = (G.opacityTrack.top + G.opacityTrack.bottom) / 2 - ui_theme::Px(4);
        const RECT bar{G.opacityTrack.left, barTop, G.opacityTrack.right, barTop + ui_theme::Px(8)};
        HBRUSH track = CreateSolidBrush(ui_theme::ActiveTokens().kSliderTrack);
        FillRect(hdc, &bar, track);
        DeleteObject(track);
        const int tw = bar.right - bar.left;
        const int fillW = tw * g_layers.Opacity(ai) / 100;
        if (fillW > 0) {
            HBRUSH fill = CreateSolidBrush(ui_theme::ActiveTokens().kSliderFill);
            RECT fr{bar.left, bar.top, bar.left + fillW, bar.bottom};
            FillRect(hdc, &fr, fill);
            DeleteObject(fill);
        }
        static const wchar_t* const btnLabels[6] = {L"Add", L"Copy", L"Up", L"Down", L"Merge", L"Delete"};
        for (int b = 0; b < 6; ++b)
            DrawCmdBtn(hdc, G.layerBtns[b], nullptr, btnLabels[b], false, false, false);
    }

    // History section.
    DrawDockHeader(hdc, G.historyBox, L"History");
    const auto hist = HistoryEntries();
    for (int i = 0; i < 64; ++i) {
        if (G.historyRows[i].bottom == 0) break;
        const int idx = G.historyFirst + i;
        if (idx >= static_cast<int>(hist.first.size())) break;
        const RECT& r = G.historyRows[i];
        if (idx == hist.second) {
            HBRUSH hb = CreateSolidBrush(ui_theme::ActiveTokens().kBtnChecked);
            FillRect(hdc, &r, hb);
            DeleteObject(hb);
        }
        SetTextColor(hdc, idx > hist.second ? ui_theme::ActiveTokens().kDisabledText
                                            : ui_theme::ActiveTokens().kTextPrimary);
        RECT tr{r.left + ui_theme::Px(4), r.top, r.right - ui_theme::Px(4), r.bottom};
        DrawTextW(hdc, hist.first[static_cast<size_t>(idx)].c_str(), -1, &tr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    // Effects & Adjustments section.
    DrawDockHeader(hdc, G.effectsBox, L"Effects");
    DrawCmdBtn(hdc, G.adjustRow, "ms_opacity.png", L"Adjust...", false, false, false);
    const auto features = g_features.Visible(L"Effects", g_mode);
    for (int i = 0; i < G.effectRowCount; ++i) {
        const RECT& r = G.effectRows[i];
        SetTextColor(hdc, ui_theme::ActiveTokens().kTextPrimary);
        RECT tr{r.left + ui_theme::Px(4), r.top, r.right - ui_theme::Px(4), r.bottom};
        DrawTextW(hdc, features[static_cast<size_t>(G.effectFirst + i)]->name.c_str(), -1, &tr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    SelectObject(hdc, oldFont);
}

static void ApplyLayerOpacitySliderX(int x) {
    const AdvancedDockGeom G = AdvancedDockLayout();
    const int tw = std::max(1, static_cast<int>(G.opacityTrack.right - G.opacityTrack.left));
    const double frac = static_cast<double>(x - G.opacityTrack.left) / tw;
    const int pct = std::max(0, std::min(100, static_cast<int>(frac * 100.0 + 0.5)));
    g_layers.SetOpacity(g_layers.Active(), pct);
    g_layersDirty = true;
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

// Returns true when the click was inside an Advanced dock (and handled).
static bool HandleAdvancedDocksClick(int x, int y) {
    if (!DockedPanelsVisible(g_mode)) return false;
    const AdvancedDockGeom G = AdvancedDockLayout();
    if (HitRect(G.leftDock, x, y)) {
        for (size_t i = 0; i < kAdvancedPaletteCount; ++i) {
            if (HitRect(G.paletteCells[i], x, y)) {
                DoCommand(static_cast<WORD>(AdvancedPaletteCommandAt(static_cast<int>(i))));
                return true;
            }
        }
        return true;  // header / gaps: consume, do not start a canvas stroke
    }
    if (!HitRect(G.rightDock, x, y)) return false;
    if (HitRect(G.layersBox, x, y)) {
        const int n = g_layers.Count();
        for (int i = 0; i < G.layerRowCount; ++i) {
            if (!HitRect(G.layerRows[i], x, y)) continue;
            const int li = n - 1 - (G.layerFirst + i);
            // Clicking the eye toggles visibility; clicking the name selects.
            DoCommand(static_cast<WORD>((x < G.layerRows[i].left + ui_theme::Px(24) ? kLayerEyeBase : kLayerSelectBase) + li));
            return true;
        }
        if (HitRect(G.blendRect, x, y) && n > 0) {
            if (g_layers.Adjust(g_layers.Active()) == pr::LayerAdjust::None) ShowBlendMenu(G.blendRect);
            else ShowLayerOptionsMenu(G.blendRect);
            return true;
        }
        if (HitRect(G.optionsRect, x, y) && n > 0) {
            ShowLayerOptionsMenu(G.optionsRect);
            return true;
        }
        if (HitRect(G.opacityTrack, x, y) && n > 0) {
            g_dragControl = 5;  // layer opacity drag (released by WM_LBUTTONUP)
            SetCapture(g.hwnd);
            ApplyLayerOpacitySliderX(x);
            return true;
        }
        static const int kBtnCmd[6] = {kLayerAdd, kLayerDuplicate, kLayerUp, kLayerDown, kLayerMergeDown, kLayerDelete};
        for (int b = 0; b < 6; ++b) {
            if (HitRect(G.layerBtns[b], x, y)) {
                DoCommand(static_cast<WORD>(kBtnCmd[b]));
                return true;
            }
        }
        return true;
    }
    if (HitRect(G.historyBox, x, y)) {
        const auto hist = HistoryEntries();
        for (int i = 0; i < 64; ++i) {
            if (G.historyRows[i].bottom == 0) break;
            const int idx = G.historyFirst + i;
            if (idx >= static_cast<int>(hist.first.size())) break;
            if (HitRect(G.historyRows[i], x, y) && idx != hist.second) {
                if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
                if (g.tool) g.tool->OnCancel();
                g.stock.JumpTo(*g.image, static_cast<size_t>(idx));
                SetTitle();
                InvalidateRect(g.hwnd, nullptr, TRUE);
            }
            if (HitRect(G.historyRows[i], x, y)) return true;
        }
        return true;
    }
    if (HitRect(G.effectsBox, x, y)) {
        if (HitRect(G.adjustRow, x, y)) {
            DoCommand(410);  // existing Adjust dialog (brightness/contrast/...)
            return true;
        }
        const auto features = g_features.Visible(L"Effects", g_mode);
        for (int i = 0; i < G.effectRowCount; ++i) {
            if (HitRect(G.effectRows[i], x, y)) {
                DoCommand(static_cast<WORD>(features[static_cast<size_t>(G.effectFirst + i)]->id));
                return true;
            }
        }
        return true;
    }
    return true;
}


static void LoadEditorMode() {
    const std::wstring path = ModeFilePath();
    if (path.empty()) return;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    char c[5] = {0, 0, 0, 0, 0}; DWORD n = 0;
    if (ReadFile(f, c, 5, &n, nullptr) && n >= 1) {
        g_ribbonAutoHide = n >= 5 && c[4] == 'H';
        if (g_ribbonAutoHide) g_commandBarVisible = false;
        g_mode = DecodeModeChar(c[0]);
        if (n >= 2 && c[1] >= '0' && c[1] <= '2') g_stickerSize = c[1] - '0';  // 2nd byte: sticker size
        g_themeFollowsSystem = n >= 3 && c[2] == 'S';
        if (g_themeFollowsSystem) ui_theme::SetTheme(SystemTheme());
        else if (n >= 3) ui_theme::SetTheme(ui_theme::DecodeThemeChar(c[2]));  // 3rd byte: theme ('D'/'L'); old 2-byte files load as Light
        if (n >= 4) { const int o = static_cast<unsigned char>(c[3]); if (o <= 100) g_stickerOpacity = o; }  // 4th byte: sticker opacity 0-100
    }
    CloseHandle(f);
}

static void SaveEditorMode() {
    const std::wstring path = ModeFilePath();
    if (path.empty()) return;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    const char c[5] = {EncodeModeChar(g_mode), static_cast<char>('0' + g_stickerSize),
                       g_themeFollowsSystem ? 'S' : ui_theme::EncodeThemeChar(ui_theme::CurrentTheme()),
                       static_cast<char>(g_stickerOpacity), g_ribbonAutoHide ? 'H' : '-'};
    DWORD n = 0; WriteFile(f, c, 5, &n, nullptr);
    CloseHandle(f);
}

static void ToggleEditorMode() {
    // Switching modes never touches the document: no NewDocument, no stock
    // clear, no layer change — only the layout changes, so work in progress
    // (including a floating selection) survives the switch.
    g_mode = (g_mode == EditorMode::Easy) ? EditorMode::Advanced : EditorMode::Easy;
    if (g_mode == EditorMode::Easy && (pr::RetouchTool::Handles(g.toolKind) || pr::GradientTool::Handles(g.toolKind))) {
        g.toolKind = PaintToolKind::Pencil;
        RebuildTool();
    }
    SaveEditorMode();
    if (g_mainMenu)
        CheckMenuItem(g_mainMenu, kCmdAdvancedMode,
                      MF_BYCOMMAND | (g_mode == EditorMode::Advanced ? MF_CHECKED : MF_UNCHECKED));
    // Entering Advanced mode docks the layers panel on the right; close the
    // floating popup version so the same panel never appears twice.
    if (g_mode == EditorMode::Advanced && IsLayersPanelVisible()) ToggleLayersPanel(g.hwnd);
    RebuildEffectsMenu();
    ClampScroll();
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

static void ApplyTheme(ui_theme::Theme theme) {
    ui_theme::SetTheme(theme);
    SaveEditorMode();
    if (g_mainMenu) {
        CheckMenuItem(g_mainMenu, kCmdDarkTheme,
                      MF_BYCOMMAND | (theme == ui_theme::Theme::Dark ? MF_CHECKED : MF_UNCHECKED));
        CheckMenuItem(g_mainMenu, kCmdSystemTheme, MF_BYCOMMAND | (g_themeFollowsSystem ? MF_CHECKED : MF_UNCHECKED));
    }
    InvalidateRect(g.hwnd, nullptr, TRUE);  // instant apply, no restart
}

static void ToggleTheme() {
    g_themeFollowsSystem = false;
    ApplyTheme(ui_theme::CurrentTheme() == ui_theme::Theme::Dark ? ui_theme::Theme::Light : ui_theme::Theme::Dark);
}

static void ToggleSystemTheme() {
    g_themeFollowsSystem = !g_themeFollowsSystem;
    ApplyTheme(g_themeFollowsSystem ? SystemTheme() : ui_theme::CurrentTheme());
}

static void LoadRecentFiles() {
    g_recentFiles.clear();
    const std::wstring path = RecentFilesPath();
    if (path.empty()) return;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER sz{}; GetFileSizeEx(f, &sz);
    if (sz.QuadPart <= 0 || sz.QuadPart > 1024 * 64) { CloseHandle(f); return; }
    std::string buf(static_cast<size_t>(sz.QuadPart), '\0');
    DWORD read = 0; ReadFile(f, buf.data(), static_cast<DWORD>(buf.size()), &read, nullptr);
    CloseHandle(f);
    buf.resize(read);
    // UTF-8 or ANSI simple; convert assuming UTF-8
    int wlen = MultiByteToWideChar(CP_UTF8, 0, buf.data(), static_cast<int>(buf.size()), nullptr, 0);
    if (wlen <= 0) return;
    std::wstring wbuf(wlen, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, buf.data(), static_cast<int>(buf.size()), wbuf.data(), wlen);
    size_t start = 0;
    while (start < wbuf.size()) {
        size_t end = wbuf.find_first_of(L"\r\n", start);
        std::wstring line = wbuf.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
        if (!line.empty() && GetFileAttributesW(line.c_str()) != INVALID_FILE_ATTRIBUTES)
            g_recentFiles.push_back(line);
        if (end == std::wstring::npos) break;
        start = wbuf.find_first_not_of(L"\r\n", end);
        if (start == std::wstring::npos) break;
    }
    if (g_recentFiles.size() > kMaxRecentFiles) g_recentFiles.resize(kMaxRecentFiles);
}

static void SaveRecentFiles() {
    const std::wstring path = RecentFilesPath();
    if (path.empty()) return;
    std::wstring wbuf;
    for (const auto& p : g_recentFiles) { wbuf += p; wbuf += L"\r\n"; }
    int len = WideCharToMultiByte(CP_UTF8, 0, wbuf.data(), static_cast<int>(wbuf.size()), nullptr, 0, nullptr, nullptr);
    std::string buf(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wbuf.data(), static_cast<int>(wbuf.size()), buf.data(), len, nullptr, nullptr);
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD written = 0; WriteFile(f, buf.data(), static_cast<DWORD>(buf.size()), &written, nullptr);
    CloseHandle(f);
}

static HMENU BuildFileMenu() {
    HMENU file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, 100, L"&New");
    AppendMenuW(file, MF_STRING, 101, L"&Open...");
    AppendMenuW(file, MF_STRING, 112, L"&Import to canvas...");
    AppendMenuW(file, MF_STRING, 110, L"Next &file\tPgDn");
    AppendMenuW(file, MF_STRING, 111, L"Pre&vious file\tPgUp");
    AppendMenuW(file, MF_STRING, 102, L"&Save");
    AppendMenuW(file, MF_STRING, 103, L"Save &As...");
    AppendMenuW(file, MF_STRING, 116, L"Save as pro&ject...");
    AppendMenuW(file, MF_STRING, 117, L"S&hare...");
    if (g_mode == EditorMode::Advanced) AppendMenuW(file, MF_STRING, 118, L"E&xport with preview...");
    if (g_mode == EditorMode::Advanced) AppendMenuW(file, MF_STRING, 119, L"&Batch convert / resize...");
    if (g_mode == EditorMode::Advanced) {
        AppendMenuW(file, MF_STRING, 120, g_recording ? L"Stop recording steps" : L"Record steps");
        AppendMenuW(file, MF_STRING | ((g_steps.empty() || g_recording) ? MF_GRAYED : 0), 121, L"Replay recorded steps");
        AppendMenuW(file, MF_STRING | (g_steps.empty() ? MF_GRAYED : 0), 122, L"Recorded steps...");
        AppendMenuW(file, MF_STRING | (g_recording ? MF_GRAYED : 0), 123, L"Export &history as video...");
    }
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, 105, L"Set as Wallpaper (fill)");
    AppendMenuW(file, MF_STRING, 106, L"Set as Wallpaper (tiled)");
    AppendMenuW(file, MF_STRING, 124, L"Set as Wallpaper (centred)");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, 107, L"&Print...");
    AppendMenuW(file, MF_STRING, 108, L"Print &Preview");
    AppendMenuW(file, MF_STRING, 109, L"Page set&up...");
    if (!g.filePath.empty()) {
        AppendMenuW(file, MF_STRING, 115, L"Open file &location");
    }
    if (!g_recentFiles.empty()) {
        AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
        for (int i = 0; i < static_cast<int>(g_recentFiles.size()) && i < kMaxRecentFiles; ++i) {
            const std::wstring label = L"&" + std::to_wstring(i + 1) + L" " + g_recentFiles[i];
            AppendMenuW(file, MF_STRING, kRecentFileCmdBase + i, label.c_str());
        }
        AppendMenuW(file, MF_STRING, 114, L"Clear recent files");
    }
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, 404, L"Image &Properties...");
    AppendMenuW(file, MF_STRING, 104, L"E&xit");
    return file;
}

static void UpdateRecentFilesMenu() {
    if (!g_mainMenu) return;
    HMENU oldFile = GetSubMenu(g_mainMenu, 0);
    HMENU file = BuildFileMenu();
    ModifyMenuW(g_mainMenu, 0, MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(file), L"&File");
    if (oldFile) DestroyMenu(oldFile);
    DrawMenuBar(g.hwnd);
}

static void AddRecentFile(const std::wstring& path) {
    if (path.empty()) return;
    auto it = std::remove_if(g_recentFiles.begin(), g_recentFiles.end(), [&](const std::wstring& p){ return _wcsicmp(p.c_str(), path.c_str()) == 0; });
    g_recentFiles.erase(it, g_recentFiles.end());
    g_recentFiles.insert(g_recentFiles.begin(), path);
    if (g_recentFiles.size() > kMaxRecentFiles) g_recentFiles.resize(kMaxRecentFiles);
    SaveRecentFiles();
    UpdateRecentFilesMenu();
}

// The file to hand to the share sheet: the saved file when it is up to date, otherwise a
// PNG copy of the picture as it looks now (PNG, so nothing is lost). Empty on failure.
static std::wstring PrepareShareFile() {
    if (!g.filePath.empty() && !DocDirty() && !IsProjectPath(g.filePath) &&
        GetFileAttributesW(g.filePath.c_str()) != INVALID_FILE_ATTRIBUTES)
        return g.filePath;
    wchar_t temp[MAX_PATH] = {};
    if (GetTempPathW(MAX_PATH, temp) == 0) return {};
    const std::wstring dir = std::wstring(temp) + L"PaintRebuild";
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring name = g.filePath.substr(g.filePath.find_last_of(L'\\') + 1);
    name = name.substr(0, name.rfind(L'.'));
    const std::wstring path = dir + L"\\" + (name.empty() ? L"Untitled" : name) + L".png";
    return SaveImageWic(*FlattenedCopy(), path) ? path : std::wstring{};
}

void SelectFile(bool save, bool project = false) {
    wchar_t path[MAX_PATH] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g.hwnd;
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"Paint images\0*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.tif;*.psd;*.psb;*.paint;*.dng;*.cr2;*.cr3;*.nef;*.arw;*.orf;*.rw2;*.raf;*.prproj\0BMP\0*.bmp\0PNG\0*.png\0JPEG\0*.jpg\0Photoshop (layers)\0*.psd;*.psb\0Camera RAW (needs the Windows RAW codec)\0*.dng;*.cr2;*.cr3;*.nef;*.arw;*.orf;*.rw2;*.raf\0Paint project (layers)\0*.prproj\0Paint 11 project (layers)\0*.paint\0All files\0*.*\0\0";
    ofn.Flags = save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST;
    ofn.lpstrDefExt = L"bmp";
    if (project) {   // preselect the layered project type
        ofn.nFilterIndex = 7;   // Paint project (layers)
        ofn.lpstrDefExt = L"prproj";
    }
    const BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    if (!ok) return;
    if (save) {
        const std::wstring p(path);
        const bool written = SaveDocumentTo(p);
        if (written) {
            g.filePath = p;
            ResetLosslessContext(p, g.image.get());
            g.stock.MarkSaved(); g_layersDirty = false;
            RefreshRecovery();
            SetTitle();
            AddRecentFile(p);
        } else {
            MessageBoxW(g.hwnd, L"The image could not be saved.", L"PaintRebuild", MB_OK);
        }
    } else {
        if (!OpenInTab(path))
            MessageBoxW(g.hwnd, L"The image could not be opened.", L"PaintRebuild", MB_OK);
    }
}

// Applies one geometric edit through the recipe engine (exact, in memory,
// lossless against the source). Returns false when the document no longer
// matches the recipe chain (pixel edits happened) so callers fall back.
static bool TryRecipeEdit(OperationKind kind, const std::function<bool(EditRecipe&)>& edit) {
    if (g_layers.NeedsComposite()) return false;   // layered documents edit through the layer-aware path
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    const int idx = MatchLosslessState();
    if (idx < 0) return false;
    EditRecipe r = g_ll.states[static_cast<size_t>(idx)];
    if (!edit(r)) return false;
    auto result = r.Apply(*g_ll.base);
    if (!result) return false;
    auto before = std::make_unique<Image>(*g.image);
    g.image = std::move(result);
    auto after = std::make_unique<Image>(*g.image);
    g.stock.Commit(std::make_unique<SnapshotOperation>(kind, std::move(before), std::move(after)));
    g_ll.states.resize(static_cast<size_t>(idx) + 1);
    g_ll.states.push_back(r);
    if (g_ll.states.size() > 24) g_ll.states.erase(g_ll.states.begin() + 1);
    RebuildTool();
    UpdateThumbnailImage(g.image.get());
    UpdatePrintPreviewImage(g.image.get());
    SetTitle();
    InvalidateRect(g.hwnd, nullptr, TRUE);
    return true;
}

// A JPEG whose size is not a multiple of its MCU (usually 16 px) has a partial
// block at the right/bottom edge. Mirroring or rotating would move that block
// to the left/top, which cannot be done without re-encoding - unless the
// partial strip (< 16 px) is trimmed, as jpegtran -trim does. Ask once per file.
static void MaybeTrimPartialMcu(EditRecipe& r) {
    if (g_ll.mcuW <= 1 && g_ll.mcuH <= 1) return;
    const int rx = (r.crop.x + r.crop.w == r.source.w) ? r.source.w % g_ll.mcuW : 0;
    const int ry = (r.crop.y + r.crop.h == r.source.h) ? r.source.h % g_ll.mcuH : 0;
    if (rx == 0 && ry == 0) return;
    if (g_ll.trimAnswer < 0) {
        wchar_t msg[480];
        swprintf(msg, 480,
                 L"This JPEG is %d x %d px, which is not a multiple of its %d x %d px block size."
                 L"\n\nRotating or flipping it without any quality loss requires trimming up to %d px "
                 L"from the right and bottom edge."
                 L"\n\nTrim the edge and keep the file lossless?"
                 L"\n(No = keep every pixel; the file is re-encoded when saved.)",
                 r.source.w, r.source.h, g_ll.mcuW, g_ll.mcuH, std::max(rx, ry));
        g_ll.trimAnswer =
            MessageBoxW(g.hwnd, msg, L"Lossless rotate / flip", MB_YESNO | MB_ICONQUESTION) == IDYES ? 1 : 0;
    }
    if (g_ll.trimAnswer == 1) {
        r.crop.w -= rx;
        r.crop.h -= ry;
    }
}

static bool TryLosslessJpegTransform(int angleDeg, bool flipH, bool flipV, OperationKind kind) {
    return TryRecipeEdit(kind, [&](EditRecipe& r) {
        MaybeTrimPartialMcu(r);
        if (angleDeg) r.AddRotate(angleDeg / 90);
        if (flipH) r.AddFlipH();
        if (flipV) r.AddFlipV();
        return true;
    });
}

// Crop in view space; for JPEG sources the rectangle is widened to MCU
// boundaries so the saved file is a pure DCT-block crop (view == file).
static bool TryRecipeCrop(const Rect& viewRect) {
    return TryRecipeEdit(OperationKind::Crop, [&](EditRecipe& r) {
        if (!r.AddCrop(viewRect)) return false;
        if (g_ll.mcuW > 1 || g_ll.mcuH > 1) {
            Rect c = r.crop;
            const int x0 = (c.x / g_ll.mcuW) * g_ll.mcuW;
            const int y0 = (c.y / g_ll.mcuH) * g_ll.mcuH;
            int x1 = ((c.x + c.w + g_ll.mcuW - 1) / g_ll.mcuW) * g_ll.mcuW;
            int y1 = ((c.y + c.h + g_ll.mcuH - 1) / g_ll.mcuH) * g_ll.mcuH;
            x1 = std::min(x1, r.source.w);
            y1 = std::min(y1, r.source.h);
            r.crop = Rect{x0, y0, x1 - x0, y1 - y0};
            // an already rotated/flipped photo (e.g. EXIF-oriented) needs the same trim
            if (r.rotation != 0 || r.flipH || r.flipV) MaybeTrimPartialMcu(r);
        }
        return true;
    });
}

// Single place that writes the document. Order of preference:
//  1. byte copy when nothing changed, 2. DCT-domain lossless JPEG when only
//  geometric edits happened, 3. normal encode.
static bool IsProjectPath(const std::wstring& p) {
    const size_t dot = p.rfind(L'.');
    return dot != std::wstring::npos && _wcsicmp(p.c_str() + dot, L".prproj") == 0;
}
// Paint 11's own layered project (.paint, HEIF-based): opened through the
// same layered path as .prproj, but never written back in that format (see
// SaveDocumentTo).
static bool IsPaintProjectPath(const std::wstring& p) {
    const size_t dot = p.rfind(L'.');
    return dot != std::wstring::npos && _wcsicmp(p.c_str() + dot, L".paint") == 0;
}
static bool IsPsdPath(const std::wstring& p) {
    const pr::ImageFormat format = pr::DetectFormat(p);
    return format == pr::ImageFormat::Psd || format == pr::ImageFormat::Psb;
}
// The document as a layer stack, for the layered project writers.
static pr::LayerStack BuildLayerStack(const pr::LayerDoc& layers, const pr::Image& live,
                                      const pr::Guides& guides) {
    pr::LayerStack stack(live.size());
    stack.GetBackground().visible = false;
    for (int i = 0; i < layers.Count(); ++i) {
        stack.InsertLayer(std::make_unique<pr::Image>(layers.LayerImage(i, live)), layers.Name(i));
        stack.Layers().back().Metadata().visible = layers.Visible(i);
        stack.Layers().back().Metadata().blend = static_cast<int>(layers.Blend(i));
        stack.Layers().back().Metadata().opacity = layers.Opacity(i);
        stack.Layers().back().Metadata().style = layers.Style(i);
        stack.Layers().back().Metadata().adjust = static_cast<int>(layers.Adjust(i));
        stack.Layers().back().Metadata().group = layers.Group(i);
        stack.Layers().back().Metadata().text = layers.TextData(i);
        if (const pr::Image* mask = layers.MaskImage(i, live))
            stack.Layers().back().mask = std::make_unique<pr::Image>(*mask);
    }
    stack.Groups() = layers.Groups();
    stack.GetGuides() = guides;
    return stack;
}
// Save every layer (not a flattened image) as a PaintRebuild project.
static bool SaveLayersProject(const std::wstring& p, const pr::LayerDoc& layers, const pr::Image& live,
                              const pr::Guides& guides) {
    return pr::SaveProject(BuildLayerStack(layers, live, guides), std::filesystem::path(p));
}
static bool LoadLayersProject(const std::wstring& p) {
    auto stack = IsPaintProjectPath(p) ? pr::LoadPaintProject(std::filesystem::path(p))
                 : IsPsdPath(p)        ? pr::LoadPsdLayers(std::filesystem::path(p))
                                       : pr::LoadProject(std::filesystem::path(p));
    if (!stack || stack->Layers().empty()) return false;
    std::vector<std::unique_ptr<pr::Image>> images;
    std::vector<std::string> names;
    std::vector<bool> vis;
    std::vector<pr::LayerBlend> blends;
    std::vector<int> opacities;
    std::vector<pr::LayerExtras> extras;
    for (auto& layer : stack->Layers()) {
        pr::LayerExtras extra;
        extra.mask = std::move(layer.mask);
        extra.style = layer.Metadata().style;
        extra.adjust = static_cast<pr::LayerAdjust>(layer.Metadata().adjust);
        extra.group = layer.Metadata().group;
        extra.text = layer.Metadata().text;
        extras.push_back(std::move(extra));
        images.push_back(std::make_unique<pr::Image>(layer.Bitmap()));
        images.back()->RefreshTransparency();
        names.push_back(layer.Metadata().name);
        vis.push_back(layer.Metadata().visible);
        const int b = layer.Metadata().blend;
        blends.push_back(b >= 0 && b < pr::kLayerBlendCount
                             ? static_cast<pr::LayerBlend>(b) : pr::LayerBlend::Normal);
        opacities.push_back(layer.Metadata().opacity);
    }
    const int top = static_cast<int>(images.size()) - 1;
    g_layers.SetAll(std::move(images), std::move(names), std::move(vis), top, g.image,
                    std::move(blends), std::move(opacities),
                    std::move(extras), stack->Groups());
    g_guides = stack->GetGuides();
    return true;
}

// ---- Autorecovery -------------------------------------------------------
// Writes a new snapshot of every document with unsaved work, then removes this copy's older
// ones. Nothing old is removed unless the whole new set was written.
static bool RefreshRecovery() {
    EnsureDocTabs();
    static int generation = 0;
    ++generation;
    std::vector<std::wstring> written;
    bool complete = true;
    for (int i = 0; i < static_cast<int>(g_docs.size()); ++i) {
        const DocSlot& slot = *g_docs[static_cast<size_t>(i)];
        const bool active = i == g_activeDoc;
        const pr::Image* live = active ? g.image.get() : slot.image.get();
        if (!live || !DocSlotDirty(i)) continue;
        const std::wstring file = NewRecoveryPath(generation, i);
        if (!file.empty() && SaveLayersProject(file, active ? g_layers : slot.layers, *live,
                                               active ? g_guides : slot.guides) &&
            WriteRecoveryInfo(file, DocSlotPath(i))) {
            written.push_back(file);
        } else {
            ClearRecovery(file);
            complete = false;
        }
    }
    if (complete) ClearOwnRecovery(written);
    return complete;
}

// Puts one snapshot back into a tab, marked unsaved.
static bool RestoreRecovery(const RecoveryEntry& entry) {
    EnsureDocTabs();
    const bool reuse = BlankActiveDoc();
    const int prev = reuse ? -1 : BeginNewTab();
    bool ok = false;
    if (IsProjectPath(entry.path)) {
        ok = LoadLayersProject(entry.path);
    } else if (auto image = LoadBmp(entry.path)) {
        g.image = std::move(image);
        g_layers.Reset();
        ok = true;
    }
    if (!ok) {
        if (!reuse) AbortNewTab(prev);
        return false;
    }
    g.stock.Clear();
    g_layersDirty = true;
    g_ll = LosslessCtx{};
    // Keep the original name unless that file has changed since the snapshot was taken.
    g.filePath = IsNewerThanSnapshot(entry.originalPath, entry.path) ? std::wstring() : entry.originalPath;
    g.folderFiles.clear();
    g.folderIndex = -1;
    g_scrollX = g_scrollY = 0;
    g.zoom = 1;
    g_composite = pr::CompositeCache{};
    RebuildTool();
    UpdateThumbnailImage(g.image.get());
    UpdatePrintPreviewImage(g.image.get());
    RefreshLayersPanel();
    SetTitle();
    InvalidateRect(g.hwnd, nullptr, TRUE);
    return true;
}

static void OfferRecovery(HWND hwnd) {
    std::vector<std::wstring> superseded;
    const std::vector<RecoveryEntry> entries = ListRecovery(&superseded);
    if (entries.empty()) return;
    const std::wstring question =
        entries.size() == 1 ? std::wstring(L"An unsaved PaintRebuild image was recovered. Open it?")
                            : std::to_wstring(entries.size()) +
                                  L" unsaved PaintRebuild images were recovered. Open them?";
    if (MessageBoxW(hwnd, question.c_str(), L"Document Recovery", MB_YESNO | MB_ICONQUESTION) == IDYES) {
        std::vector<std::wstring> restored;
        for (const RecoveryEntry& entry : entries)
            if (RestoreRecovery(entry)) restored.push_back(entry.path);
        if (restored.size() < entries.size())
            MessageBoxW(hwnd, L"Some recovered images could not be read. Their files were kept.",
                        L"Document Recovery", MB_OK | MB_ICONWARNING);
        if (!RefreshRecovery()) return;   // keep the old snapshots while no new copy exists
        for (const std::wstring& path : restored) ClearRecovery(path);
    } else {
        for (const RecoveryEntry& entry : entries) ClearRecovery(entry.path);
    }
    for (const std::wstring& path : superseded) ClearRecovery(path);
}

static bool SaveDocumentTo(const std::wstring& p) {
    // Plain Save on an opened .paint/.psd document redirects to Save as
    // project (command 102), so this only sees a .paint path the user
    // explicitly chose in Save As: write it with the .paint writer, which
    // refuses stacks it cannot represent without loss (hidden/blended/
    // faded layers and friends), rather than dropping those settings.
    if (IsPaintProjectPath(p))
        return pr::SavePaintProject(BuildLayerStack(g_layers, *g.image, g_guides),
                                    std::filesystem::path(p));
    if (IsPsdPath(p)) return false;   // no PSD writer; Save As picks another format
    if (IsProjectPath(p)) return SaveLayersProject(p, g_layers, *g.image, g_guides);
    if (g_layers.NeedsComposite()) {   // flattened export of the visible layers
        auto flat = g_layers.Composite(*g.image);
        return DetectFormat(p) == ImageFormat::Bmp ? SaveBmp(*flat, p) : SaveImageWic(*flat, p);
    }
    const ImageFormat dstFmt = DetectFormat(p);
    if (!DocDirty() && !g.filePath.empty() && dstFmt == DetectFormat(g.filePath) &&
        dstFmt != ImageFormat::Unknown) {
        if (_wcsicmp(g.filePath.c_str(), p.c_str()) == 0) return true;
        if (CopyFileW(g.filePath.c_str(), p.c_str(), FALSE) != 0) return true;
    }
    if (dstFmt == ImageFormat::Jpeg && !g_ll.src.empty() && IsJpegFile(g_ll.src)) {
        const int idx = MatchLosslessState();
        if (idx >= 0) {
            const EditRecipe& r = g_ll.states[static_cast<size_t>(idx)];
            const std::wstring tmp = p + L".prtmp";
            EditRecipe actual{};
            bool ok = false;
            if (r.IsIdentity()) {
                ok = CopyFileW(g_ll.src.c_str(), tmp.c_str(), FALSE) != 0;
                // raw pixels == requested view, so any EXIF rotation tag must not apply any more
                if (ok && JpegExifOrientation(tmp) > 1) ok = SetJpegExifOrientation(tmp, 1);
            } else if (ApplyRecipeToJpeg(g_ll.src, tmp, r, &actual)) {
                const JpegLosslessInfo out = InspectJpeg(tmp);
                const Size vs = r.ViewSize();
                ok = out.supported && out.width == vs.w && out.height == vs.h;
            }
            if (ok && MoveFileExW(tmp.c_str(), p.c_str(),
                                  MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED))
                return true;
            DeleteFileW(tmp.c_str());
        }
    }
    // Normal encode. A JPEG re-encode would otherwise lose the photo's EXIF (date, camera,
    // GPS...), XMP and ICC profile: read them from the original first (it may be the very
    // file being overwritten) and put them back afterwards.
    std::vector<std::uint8_t> keep;
    if (dstFmt == ImageFormat::Jpeg && !g.filePath.empty() && IsJpegFile(g.filePath))
        keep = ReadJpegMetadata(g.filePath);
    const bool saved = dstFmt == ImageFormat::Bmp ? SaveBmp(*g.image, p) : SaveImageWic(*g.image, p);
    if (saved && !keep.empty()) InjectJpegMetadata(p, keep);
    return saved;
}

static int g_armedSticker = -1;   // sticker waiting for a canvas click (-1 = none)

// "My stickers": PNGs kept in %LOCALAPPDATA%\PaintRebuild\stickers. Armed index >= kUserStickerArm is one of them.
constexpr int kUserStickerArm = 1000;
constexpr int kTextureStickerArm = 2000;   // armed index >= this = texture swatch (Paint 3D "Textures" stickers)
constexpr int kUserStickerMax = 40;
static std::vector<std::wstring> g_userStickers;

static std::wstring UserStickerDir() {
    wchar_t localAppData[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH) == 0) return {};
    std::wstring dir = std::wstring(localAppData) + L"\\PaintRebuild";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\stickers";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

// Thumbnail of one of "My stickers" for its menu row: whole picture, centred, over white.
static HBITMAP UserStickerThumb(int index, int px) {
    if (index < 0 || index >= static_cast<int>(g_userStickers.size())) return nullptr;
    const std::wstring& path = g_userStickers[static_cast<size_t>(index)];
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) return nullptr;
    // A deleted sticker's name can be used again, so the write time is part of the key.
    const std::wstring key = path + L"|" + std::to_wstring(info.ftLastWriteTime.dwHighDateTime) + L"." +
                             std::to_wstring(info.ftLastWriteTime.dwLowDateTime) + L"|" + std::to_wstring(px);
    static std::map<std::wstring, HBITMAP> cache;
    const auto found = cache.find(key);
    if (found != cache.end()) return found->second;
    std::unique_ptr<Image> pic = LoadImageWic(path);
    if (!pic || pic->width() < 1 || pic->height() < 1) return nullptr;
    pr::FlattenOnWhite(*pic);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = px;
    bi.bmiHeader.biHeight = -px;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap || !bits) return nullptr;
    auto* out = static_cast<std::uint32_t*>(bits);
    std::fill(out, out + static_cast<size_t>(px) * px, 0x00FFFFFFu);
    const int sw = pic->width(), sh = pic->height(), longer = std::max(sw, sh);
    const int dw = std::max(1, sw * px / longer), dh = std::max(1, sh * px / longer);
    const std::uint32_t* src = pic->Bitmap();
    for (int y = 0; y < dh; ++y)
        for (int x = 0; x < dw; ++x) {
            const int x0 = x * sw / dw, x1 = std::max(x0 + 1, (x + 1) * sw / dw);
            const int y0 = y * sh / dh, y1 = std::max(y0 + 1, (y + 1) * sh / dh);
            std::uint32_t sr = 0, sg = 0, sb = 0, n = 0;
            for (int yy = y0; yy < y1 && yy < sh; ++yy)
                for (int xx = x0; xx < x1 && xx < sw; ++xx) {
                    const std::uint32_t c = src[static_cast<size_t>(yy) * sw + xx];
                    sr += (c >> 16) & 0xFF; sg += (c >> 8) & 0xFF; sb += c & 0xFF; ++n;
                }
            if (!n) n = 1;
            out[static_cast<size_t>(y + (px - dh) / 2) * px + x + (px - dw) / 2] = (sr / n << 16) | (sg / n << 8) | (sb / n);
        }
    cache[key] = bitmap;
    return bitmap;
}

// Custom / recent colours: the 16 slots of the Edit colors dialog's "Custom colors" grid, kept in
// %LOCALAPPDATA%\PaintRebuild\colors.txt (one BBGGRR hex per line, newest first). A colour picked in the
// dialog or with the eyedropper moves to the front; colours the user adds in the dialog are kept too.
static COLORREF g_customColors[16];
static bool g_customColorsLoaded = false;

static std::wstring CustomColorsFile() {
    wchar_t localAppData[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH) == 0) return {};
    std::wstring dir = std::wstring(localAppData) + L"\\PaintRebuild";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\colors.txt";
}

static void LoadCustomColors() {
    if (g_customColorsLoaded) return;
    g_customColorsLoaded = true;
    for (COLORREF& c : g_customColors) c = RGB(255, 255, 255);
    const std::wstring path = CustomColorsFile();
    if (path.empty()) return;
    FILE* f = _wfopen(path.c_str(), L"r");
    if (!f) return;
    unsigned v = 0;
    for (int i = 0; i < 16 && fscanf(f, "%x", &v) == 1; ++i) g_customColors[i] = static_cast<COLORREF>(v);
    fclose(f);
}

static void SaveCustomColors() {
    const std::wstring path = CustomColorsFile();
    if (path.empty()) return;
    FILE* f = _wfopen(path.c_str(), L"w");
    if (!f) return;
    for (COLORREF c : g_customColors) fprintf(f, "%06X\n", static_cast<unsigned>(c & 0xFFFFFF));
    fclose(f);
}

// Swatch i of the Colors group: 0-19 are Paint's standard colours, 20-29 the custom
// colours picked in Edit colors. False for a custom slot that is still empty.
bool PaletteColor(int i, Color& out) {
    if (i < 20) { out = palette::Paint11Colors[i]; return true; }
    LoadCustomColors();
    int slot = 20;
    for (COLORREF c : g_customColors) {
        if (c == RGB(255, 255, 255)) continue;   // unused
        if (slot++ == i) { out = MakeColor(GetRValue(c), GetGValue(c), GetBValue(c), 255); return true; }
    }
    return false;
}

static void RememberColor(Color c) {
    LoadCustomColors();
    const COLORREF cr = RGB(Red(c), Green(c), Blue(c));
    int at = 15;   // reuse the slot of an existing identical colour, else drop the oldest
    for (int i = 0; i < 16; ++i) if (g_customColors[i] == cr) { at = i; break; }
    for (int i = at; i > 0; --i) g_customColors[i] = g_customColors[i - 1];
    g_customColors[0] = cr;
    SaveCustomColors();
}

static void RefreshUserStickers() {
    g_userStickers.clear();
    const std::wstring dir = UserStickerDir();
    if (dir.empty()) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*.png").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && static_cast<int>(g_userStickers.size()) < kUserStickerMax)
            g_userStickers.push_back(dir + L"\\" + fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(g_userStickers.begin(), g_userStickers.end());
}

static std::wstring UserStickerLabel(const std::wstring& path) {
    size_t a = path.find_last_of(L'\\');
    std::wstring n = a == std::wstring::npos ? path : path.substr(a + 1);
    if (n.size() > 4) n.resize(n.size() - 4);
    return n;
}

// Stores `src` (cropped to its non-transparent bounds) as the next user sticker.
static bool SaveUserSticker(const Image& src) {
    const std::wstring dir = UserStickerDir();
    if (dir.empty()) return false;
    int minX = src.width(), minY = src.height(), maxX = -1, maxY = -1;
    for (int y = 0; y < src.height(); ++y)
        for (int x = 0; x < src.width(); ++x)
            if ((src.GetPixel(Point{x, y}).argb >> 24) != 0) { minX = std::min(minX, x); maxX = std::max(maxX, x); minY = std::min(minY, y); maxY = std::max(maxY, y); }
    if (maxX < minX) return false;   // fully transparent: nothing to keep
    Image out(Size{maxX - minX + 1, maxY - minY + 1});
    for (int y = 0; y < out.height(); ++y)
        for (int x = 0; x < out.width(); ++x) out.SetPixel(Point{x, y}, src.GetPixel(Point{minX + x, minY + y}));
    for (int n = 1; n < 1000; ++n) {
        wchar_t name[64];
        swprintf(name, 64, L"\\My sticker %d.png", n);
        const std::wstring path = dir + name;
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return SaveImageWic(out, path);
    }
    return false;
}

static void PlaceStickerAt(int index, Point center) {
    static const int divisor[3] = {5, 3, 2};   // small / medium / large share of the shorter side
    const int side = std::max(48, std::min(384, std::min(g.image->width(), g.image->height()) / divisor[g_stickerSize]));
    if (index >= kTextureStickerArm) {
        auto tile = MakeTexture(index - kTextureStickerArm);
        if (!tile) return;
        auto swatch = std::make_unique<Image>(Size{side, side});
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) swatch->SetPixel(Point{x, y}, tile->GetPixel(Point{x % tile->width(), y % tile->height()}));
        StartFloatingPaste(std::move(swatch), Point{center.x - side / 2, center.y - side / 2});
        return;
    }
    if (index >= kUserStickerArm) {
        const int ui = index - kUserStickerArm;
        if (ui >= static_cast<int>(g_userStickers.size())) return;
        std::unique_ptr<Image> pic = LoadImageFile(g_userStickers[ui]);
        if (!pic || pic->width() <= 0 || pic->height() <= 0) return;
        const int longer = std::max(pic->width(), pic->height());
        const int w = std::max(1, pic->width() * side / longer), h = std::max(1, pic->height() * side / longer);
        auto scaled = std::make_unique<Image>(Size{w, h});
        for (int y = 0; y < h; ++y)   // nearest-neighbour keeps this dependency-free; stickers are small
            for (int x = 0; x < w; ++x) scaled->SetPixel(Point{x, y}, pic->GetPixel(Point{x * pic->width() / w, y * pic->height() / h}));
        StartFloatingPaste(std::move(scaled), Point{center.x - w / 2, center.y - h / 2});
        return;
    }
    if (auto st = RenderSticker(index, side, g_stickerOpacity / 100.0))
        StartFloatingPaste(std::move(st), Point{center.x - side / 2, center.y - side / 2});
}

// Advanced mode layer commands (the Layers dock's Blend and Options menus).
constexpr int kMaskShowAll = 520, kMaskFromSelection = 521, kMaskHideSelection = 522, kMaskPaint = 523,
              kMaskInvert = 524, kMaskApply = 525, kMaskDelete = 526, kStyleShadow = 527,
              kStyleOutline = 528, kStyleGlow = 529, kStyleSmall = 530, kStyleMedium = 531,
              kStyleLarge = 532, kStyleOutlineColor = 533, kStyleGlowColor = 534, kGroupBelow = 535,
              kGroupRemove = 536, kGroupShow = 537, kGroupOpacityBase = 538 /* ..541 */,
              kAdjustNewBase = 545 /* + LayerAdjust */, kBlendBase = 560 /* + LayerBlend */,
              kAdjustChangeBase = 580 /* + LayerAdjust */, kLayerOptionsEnd = 592;

static void AfterLayerSetting() {
    g_layersDirty = true;
    SetTitle();
    RefreshLayersPanel();
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

// The live image was swapped or rewritten, which the one-image history cannot undo.
static void AfterLiveImageChange() {
    g.stock.Clear();
    RebuildTool();
    UpdateThumbnailImage(g.image.get());
    AfterLayerSetting();
}

static void HandleLayerOption(int id) {
    const pr::Mask8 selection = (id == kMaskFromSelection || id == kMaskHideSelection)
                                    ? CurrentSelectionMask() : pr::Mask8{};
    if ((id == kMaskFromSelection || id == kMaskHideSelection) && selection.empty()) {
        MessageBoxW(g.hwnd, L"Select an area first.", L"Layer mask", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    FinishTextEditor(true);
    const int a = g_layers.Active();
    if (id >= kMaskShowAll && id <= kMaskDelete) {
        const bool wasDirty = DocDirty();
        bool changed = true;
        if (id == kMaskShowAll) g_layers.AddMask(nullptr, g.image);
        else if (id == kMaskFromSelection) g_layers.AddMask(&selection, g.image);
        else if (id == kMaskHideSelection) {
            pr::Mask8 outside = selection;
            for (auto& v : outside) v = static_cast<std::uint8_t>(255 - v);
            g_layers.AddMask(&outside, g.image);
        } else if (id == kMaskPaint)
            changed = g_layers.EditingMask() ? g_layers.EndMaskEdit(g.image) : g_layers.BeginMaskEdit(g.image);
        else if (id == kMaskInvert) changed = g_layers.InvertMask(g.image);
        else if (id == kMaskApply) changed = g_layers.ApplyMask(g.image);
        else changed = g_layers.DeleteMask(g.image);
        if (!changed) return;
        g_layersDirty = g_layersDirty || wasDirty;
        AfterLiveImageChange();
        return;
    }
    if (id >= kStyleShadow && id <= kStyleGlowColor) {
        pr::LayerStyle style = g_layers.Style(a);
        if (id == kStyleShadow) style.shadow = !style.shadow;
        else if (id == kStyleOutline) style.outline = !style.outline;
        else if (id == kStyleGlow) style.glow = !style.glow;
        else if (id == kStyleSmall) style.size = 4;
        else if (id == kStyleMedium) style.size = 8;
        else if (id == kStyleLarge) style.size = 16;
        else if (id == kStyleOutlineColor) { style.outlineColor = g.foreground.argb; style.outline = true; }
        else { style.glowColor = g.foreground.argb; style.glow = true; }
        g_layers.SetStyle(a, style);
    } else if (id == kGroupBelow) {
        if (!g_layers.GroupWithBelow()) return;
    } else if (id == kGroupRemove) {
        if (!g_layers.Ungroup()) return;
    } else if (id >= kGroupShow && id < kGroupOpacityBase + 4) {
        const pr::LayerGroup* group = g_layers.FindGroup(g_layers.Group(a));
        if (!group) return;
        if (id == kGroupShow) g_layers.SetGroupVisible(group->id, !group->visible);
        else g_layers.SetGroupOpacity(group->id, (id - kGroupOpacityBase + 1) * 25);
    } else if (id > kAdjustNewBase && id < kAdjustNewBase + pr::kLayerAdjustCount) {
        g_layers.AddAdjustment(static_cast<pr::LayerAdjust>(id - kAdjustNewBase), g.image);
        AfterLiveImageChange();
        return;
    } else if (id >= kBlendBase && id < kBlendBase + pr::kLayerBlendCount) {
        g_layers.SetBlend(a, static_cast<pr::LayerBlend>(id - kBlendBase));
    } else if (id > kAdjustChangeBase && id < kAdjustChangeBase + pr::kLayerAdjustCount) {
        g_layers.SetAdjust(a, static_cast<pr::LayerAdjust>(id - kAdjustChangeBase));
    } else {
        return;
    }
    AfterLayerSetting();
}

static std::wstring Wide(const char* text) { return std::wstring(text, text + std::strlen(text)); }

static void ShowLayerMenu(HMENU menu, const RECT& anchor) {
    POINT at{anchor.left, anchor.bottom};
    ClientToScreen(g.hwnd, &at);
    const int sel = PanelMenu(menu, at.x, at.y);
    DestroyMenu(menu);
    if (sel) HandleLayerOption(sel);
}

static void ShowBlendMenu(const RECT& anchor) {
    HMENU menu = CreatePopupMenu();
    for (int i = 0; i < pr::kLayerBlendCount; ++i) {
        const auto blend = static_cast<pr::LayerBlend>(i);
        AppendMenuW(menu, MF_STRING | (g_layers.Blend(g_layers.Active()) == blend ? MF_CHECKED : 0u),
                    static_cast<UINT_PTR>(kBlendBase + i), Wide(pr::LayerBlendName(blend)).c_str());
    }
    ShowLayerMenu(menu, anchor);
}

static void ShowLayerOptionsMenu(const RECT& anchor) {
    const int a = g_layers.Active();
    const pr::LayerAdjust adjust = g_layers.Adjust(a);
    const bool adjustment = adjust != pr::LayerAdjust::None;
    auto item = [](HMENU m, int id, const wchar_t* text, bool checked = false, bool enabled = true) {
        AppendMenuW(m, MF_STRING | (checked ? MF_CHECKED : 0u) | (enabled ? 0u : MF_GRAYED),
                    static_cast<UINT_PTR>(id), text);
    };
    auto submenu = [](HMENU m, HMENU sub, const wchar_t* text) {
        AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), text);
    };
    HMENU menu = CreatePopupMenu();

    HMENU mask = CreatePopupMenu();
    const bool has = g_layers.HasMask(a);
    item(mask, kMaskShowAll, L"New mask (shows everything)");
    item(mask, kMaskFromSelection, L"New mask showing the selection");
    item(mask, kMaskHideSelection, L"New mask hiding the selection");
    AppendMenuW(mask, MF_SEPARATOR, 0, nullptr);
    item(mask, kMaskPaint, L"Paint on the mask (black hides)", g_layers.EditingMask(), has && !adjustment);
    item(mask, kMaskInvert, L"Invert mask", false, has);
    item(mask, kMaskApply, L"Apply mask to the layer", false, has && !adjustment);
    item(mask, kMaskDelete, L"Delete mask", false, has && !adjustment);
    submenu(menu, mask, L"Mask");

    if (!adjustment) {
        const pr::LayerStyle& style = g_layers.Style(a);
        HMENU effects = CreatePopupMenu();
        item(effects, kStyleShadow, L"Drop shadow", style.shadow);
        item(effects, kStyleOutline, L"Outline", style.outline);
        item(effects, kStyleGlow, L"Glow", style.glow);
        AppendMenuW(effects, MF_SEPARATOR, 0, nullptr);
        item(effects, kStyleSmall, L"Small", style.size == 4);
        item(effects, kStyleMedium, L"Medium", style.size == 8);
        item(effects, kStyleLarge, L"Large", style.size == 16);
        AppendMenuW(effects, MF_SEPARATOR, 0, nullptr);
        item(effects, kStyleOutlineColor, L"Outline in the current colour");
        item(effects, kStyleGlowColor, L"Glow in the current colour");
        submenu(menu, effects, L"Shadow, outline, glow");
    }

    HMENU added = CreatePopupMenu();
    for (int i = 1; i < pr::kLayerAdjustCount; ++i)
        item(added, kAdjustNewBase + i, Wide(pr::LayerAdjustName(static_cast<pr::LayerAdjust>(i))).c_str());
    submenu(menu, added, L"New adjustment layer");
    if (adjustment) {
        HMENU change = CreatePopupMenu();
        for (int i = 1; i < pr::kLayerAdjustCount; ++i)
            item(change, kAdjustChangeBase + i,
                 Wide(pr::LayerAdjustName(static_cast<pr::LayerAdjust>(i))).c_str(),
                 adjust == static_cast<pr::LayerAdjust>(i));
        submenu(menu, change, L"Change this adjustment");
    }

    HMENU groups = CreatePopupMenu();
    const pr::LayerGroup* group = g_layers.FindGroup(g_layers.Group(a));
    item(groups, kGroupBelow, L"Group with the layer below", false, a > 0);
    item(groups, kGroupRemove, L"Ungroup", false, group != nullptr);
    item(groups, kGroupShow, L"Show the group", group && group->visible, group != nullptr);
    static const wchar_t* const kFade[4] = {L"Group opacity 25%", L"Group opacity 50%",
                                            L"Group opacity 75%", L"Group opacity 100%"};
    for (int i = 0; i < 4; ++i)
        item(groups, kGroupOpacityBase + i, kFade[i], group && group->opacity == (i + 1) * 25, group != nullptr);
    submenu(menu, groups, L"Group");
    ShowLayerMenu(menu, anchor);
}

// Opens the on-canvas text box at picture point p.
static void StartTextEditor(HWND hwnd, const pr::Point& p, const std::wstring& initial) {
    const RECT canvas = CanvasRect();
    const int px = canvas.left + p.x * g.zoom;
    const int py = canvas.top + p.y * g.zoom;
    const int canvasRight = static_cast<int>(canvas.right);
    const int canvasBottom = static_cast<int>(canvas.bottom);
    const int width = std::max(80, std::min(240 * g.zoom, canvasRight - px));
    const int height = std::max(24, std::min(28 * g.zoom, canvasBottom - py));
    g_textPos = p;
    g_textEdit = CreateWindowExW(
        0, L"Edit", initial.c_str(),
        WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_WANTRETURN | WS_BORDER | WS_TABSTOP |
            (g_textAlign == 1 ? ES_CENTER : g_textAlign == 2 ? ES_RIGHT : ES_LEFT),
        px, py, width, height, hwnd, reinterpret_cast<HMENU>(600), nullptr, nullptr);
    if (g_textFont) DeleteObject(g_textFont);
    g_textFont = CreateFontW(std::max(8, g_textFontSizePx * g.zoom), 0, 0, 0,
                             g_textBold ? FW_BOLD : FW_NORMAL,
                             g_textItalic ? TRUE : FALSE,
                             g_textUnderline ? TRUE : FALSE,
                             g_textStrikeOut ? TRUE : FALSE,
                             DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                             ANTIALIASED_QUALITY, FF_DONTCARE, g_textFontFamily.c_str());
    SendMessageW(g_textEdit, WM_SETFONT, reinterpret_cast<WPARAM>(g_textFont), TRUE);
    g_originalTextEditProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        g_textEdit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(TextEditProc)));
    SendMessageW(g_textEdit, EM_SETSEL, initial.size(), initial.size());   // typing continues after the old text
    SetFocus(g_textEdit);
}

// The topmost text layer whose text is under picture point p and has not been painted over since
// it was made (the pixels still equal what its record renders), or -1.
static int FindEditableTextLayer(const pr::Point& p) {
    for (int i = g_layers.Count() - 1; i >= 0; --i) {
        if (!g_layers.Visible(i) || g_layers.TextData(i).empty()) continue;
        pr::TextLayerData d;
        if (!pr::DecodeTextLayer(g_layers.TextData(i), d)) continue;
        const Image& pixels = g_layers.LayerImage(i, *g.image);
        const pr::Rect b = pr::ContentBounds(pixels);
        if (b.w == 0 || p.x < b.x - 3 || p.y < b.y - 3 || p.x >= b.x + b.w + 3 || p.y >= b.y + b.h + 3) continue;
        Image expected(pixels.size(), pr::MakeColor(0, 0, 0, 0));
        RenderTextLayerData(expected, d);
        bool same = true;
        for (int y = 0; same && y < pixels.height(); ++y)
            for (int x = 0; x < pixels.width(); ++x)
                if (pixels.GetPixel(pr::Point{x, y}).argb != expected.GetPixel(pr::Point{x, y}).argb) { same = false; break; }
        if (same) return i;
    }
    return -1;
}

// Layer structure edits. The undo history cannot span layers (its snapshots are of one image),
// so it is cleared; the document is flagged dirty through g_layersDirty instead.
static void HandleLayerCommand(WORD id) {
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    FinishTextEditor(true);
    if (id >= kLayerEyeBase && id < kLayerEyeBase + kLayerMax) {
        const int i = id - kLayerEyeBase;
        if (i < g_layers.Count()) { g_layers.SetVisible(i, !g_layers.Visible(i)); g_layersDirty = true; }
    } else {
        bool changed = true;
        if (id >= kLayerSelectBase && id < kLayerSelectBase + kLayerMax) {
            const int i = id - kLayerSelectBase;
            changed = i < g_layers.Count() && i != g_layers.Active();
            if (changed) g_layers.Select(i, g.image);
        } else if (id == kLayerAdd) g_layers.Add(g.image);
        else if (id == kLayerDuplicate) g_layers.Duplicate(g.image);
        else if (id == kLayerUp) changed = g_layers.MoveActive(1);
        else if (id == kLayerDown) changed = g_layers.MoveActive(-1);
        else if (id == kLayerMergeDown) changed = g_layers.MergeDown(g.image);
        else if (id == kLayerDelete) changed = g_layers.Delete(g.image);
        if (!changed) {
            if (id == kLayerMergeDown && g_layers.Active() > 0)
                MessageBoxW(g.hwnd, L"An adjustment layer has no pixels to merge into.", L"Layers",
                            MB_OK | MB_ICONINFORMATION);
            return;
        }
        g_layersDirty = g_layersDirty || g.stock.IsDirty();   // clearing history must not forget edits
        g.stock.Clear();
        if (!(id >= kLayerSelectBase && id < kLayerSelectBase + kLayerMax)) g_layersDirty = true;
        RebuildTool();
    }
    UpdateThumbnailImage(g.image.get());
    SetTitle();
    RefreshLayersPanel();
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

// Effects and Adjust act on the selection when there is one: the selected bounding box is
// processed on its own (so a blur does not bleed in from outside) and, for free-form / magic
// selections, only pixels inside the mask are written back. Inverted selections and no selection
// still apply to the whole image.
static std::function<void(Image&)> SelectionAwareEffect(std::function<void(Image&)> fn) {
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    Rect r{};
    if (g.tool && HasActiveSelection() && !SelectionIsInverted() &&
        (g.toolKind == PaintToolKind::Selection || g.toolKind == PaintToolKind::FreeFormSelection ||
         g.toolKind == PaintToolKind::MagicSelect))
        r = g.tool->SelectionRect();
    if (r.w <= 0 || r.h <= 0 || r.x < 0 || r.y < 0 || r.x + r.w > g.image->width() || r.y + r.h > g.image->height())
        return fn;
    std::vector<std::uint8_t> mask;   // empty = whole rectangle
    if (g.tool->HasMask()) {
        mask.assign(static_cast<std::size_t>(r.w) * r.h, 0);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) mask[static_cast<std::size_t>(y) * r.w + x] = static_cast<std::uint8_t>(g.tool->Coverage(Point{r.x + x, r.y + y}));
    }
    return [fn, r, mask](Image& image) {
        Image piece(Size{r.w, r.h});
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) piece.SetPixel(Point{x, y}, image.GetPixel(Point{r.x + x, r.y + y}));
        fn(piece);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x)
            {
                const int cover = mask.empty() ? 255 : mask[static_cast<std::size_t>(y) * r.w + x];
                if (cover)
                    image.SetPixel(Point{r.x + x, r.y + y},
                                   pr::MixByCoverage(image.GetPixel(Point{r.x + x, r.y + y}), piece.GetPixel(Point{x, y}), cover));
            }
    };
}

// ---- Record and replay steps ----
static std::wstring StepsFilePath() {
    std::wstring p = ModeFilePath();
    const auto slash = p.find_last_of(L'\\');
    return slash == std::wstring::npos ? L"" : p.substr(0, slash) + L"\\steps.txt";
}

static void SaveSteps() {
    const std::wstring path = StepsFilePath();
    if (path.empty()) return;
    const std::string text = pr::StepsToText(g_steps);
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(f);
}

static bool ReadStepsFile(const std::wstring& path, std::vector<pr::Step>& steps) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    std::string text(65536, '\0');
    DWORD got = 0;
    ReadFile(f, text.data(), static_cast<DWORD>(text.size()), &got, nullptr);
    CloseHandle(f);
    text.resize(got);
    std::vector<pr::Step> read;
    if (!pr::StepsFromText(text, read)) return false;
    steps = std::move(read);
    return true;
}

static void LoadSteps() {
    const std::wstring path = StepsFilePath();
    if (!path.empty()) ReadStepsFile(path, g_steps);
}

// Every stopped recording is also kept under recordings\ so an older one can be
// replayed later (the plan's "the step recorder keeps one recording only" gap).
static std::wstring RecordingsDirectory() {
    const std::wstring p = StepsFilePath();
    const auto slash = p.find_last_of(L'\\');
    return slash == std::wstring::npos ? L"" : p.substr(0, slash) + L"\\recordings";
}

// Newest first: the timestamped names sort chronologically.
static std::vector<std::wstring> ListRecordings() {
    std::vector<std::wstring> out;
    const std::wstring dir = RecordingsDirectory();
    if (dir.empty()) return out;
    WIN32_FIND_DATAW data{};
    HANDLE h = FindFirstFileW((dir + L"\\recording-*.txt").c_str(), &data);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            out.push_back(dir + L"\\" + data.cFileName);
    } while (FindNextFileW(h, &data));
    FindClose(h);
    std::sort(out.rbegin(), out.rend());
    return out;
}

static void ArchiveSteps() {
    if (g_steps.empty()) return;
    const std::wstring dir = RecordingsDirectory();
    if (dir.empty()) return;
    CreateDirectoryW(dir.c_str(), nullptr);
    // Do not duplicate the newest recording when nothing changed since it.
    const std::vector<std::wstring> existing = ListRecordings();
    if (!existing.empty()) {
        std::vector<pr::Step> last;
        if (ReadStepsFile(existing.front(), last) &&
            pr::StepsToText(last) == pr::StepsToText(g_steps)) return;
    }
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t name[80];
    swprintf(name, 80, L"\\recording-%04d%02d%02d-%02d%02d%02d.txt", now.wYear, now.wMonth,
             now.wDay, now.wHour, now.wMinute, now.wSecond);
    const std::wstring path = dir + name;
    const std::string text = pr::StepsToText(g_steps);
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(f);
}

// Lets the user choose one of the saved recordings; false when none is saved or
// the menu was cancelled. With one recording no menu is shown (old behaviour).
static bool PickRecording(std::vector<pr::Step>& chosen) {
    const std::vector<std::wstring> files = ListRecordings();
    if (files.empty()) return false;
    if (files.size() == 1) return ReadStepsFile(files[0], chosen);
    HMENU m = CreatePopupMenu();
    for (size_t i = 0; i < files.size() && i < 40; ++i) {
        std::vector<pr::Step> s;
        ReadStepsFile(files[i], s);
        // recording-YYYYMMDD-HHMMSS.txt -> "2026-12-10 14:33  (5 steps)"
        std::wstring name = files[i].substr(files[i].find_last_of(L'\\') + 1);
        name = name.substr(10, name.size() - 14);
        if (name.size() == 13) name = name.substr(0, 4) + L"-" + name.substr(4, 2) + L"-" + name.substr(6, 2) +
                                   L" " + name.substr(9, 2) + L":" + name.substr(11, 2);
        const std::wstring label = name + L"  (" + std::to_wstring(s.size()) + L" steps)";
        AppendMenuW(m, MF_STRING, i + 1, label.c_str());
    }
    POINT pt; GetCursorPos(&pt);
    const int sel = PanelMenu(m, pt.x, pt.y);
    DestroyMenu(m);
    if (sel <= 0) return false;
    return ReadStepsFile(files[sel - 1], chosen);
}

static bool RunEffectById(int id, Image& image) {
    const Feature* f = g_features.Find(id);
    if (!f || !f->apply) return false;
    f->apply(image);
    return true;
}

// Called before an edit: true when it is a whole-picture edit that should be recorded.
// An edit on a selection cannot be replayed on another picture, so it is only counted.
static bool RecordThis() {
    if (!g_recording) return false;
    if (HasActiveSelection()) { ++g_stepsSkipped; return false; }
    return true;
}

// `extra` is 1 when the edit has not been made yet (it will add one undo entry), else 0.
static void PushStep(const pr::Step& step, size_t extra = 0) {
    g_steps.push_back(step);
    g_stepDepth.push_back(g.stock.UndoCount() + extra);
    g_stepRedo.clear();
}

// Undo takes a recorded edit back, so it must leave the recording too; Redo puts it back.
static void StepsAfterUndo() {
    if (!g_recording) return;
    while (!g_steps.empty() && !g_stepDepth.empty() && g.stock.UndoCount() < g_stepDepth.back()) {
        g_stepRedo.emplace_back(g_steps.back(), g_stepDepth.back());
        g_steps.pop_back();
        g_stepDepth.pop_back();
    }
}

static void StepsAfterRedo() {
    if (!g_recording) return;
    while (!g_stepRedo.empty() && g.stock.UndoCount() >= g_stepRedo.back().second) {
        g_steps.push_back(g_stepRedo.back().first);
        g_stepDepth.push_back(g_stepRedo.back().second);
        g_stepRedo.pop_back();
    }
}

static pr::Step MakeStep(pr::StepKind kind, int a = 0, int b = 0, int c = 0) {
    pr::Step s;
    s.kind = kind;
    s.p[0] = a; s.p[1] = b; s.p[2] = c;
    return s;
}

static std::wstring DescribeRecorded(const pr::Step& s) {
    if (s.kind == pr::StepKind::Effect)
        if (const Feature* f = g_features.Find(s.p[0])) {
            std::wstring n = f->tooltip.empty() ? f->name : f->tooltip;
            n.erase(std::remove(n.begin(), n.end(), L'&'), n.end());
            return L"Effect: " + n;
        }
    return pr::DescribeStep(s);
}

static void DoStepsCommand(WORD id) {
    if (id == 120) {
        if (!g_recording) {
            g_steps.clear();
            g_stepDepth.clear();
            g_stepRedo.clear();
            g_stepsSkipped = 0;
            g_recording = true;
            SetTitle();
            return;
        }
        g_recording = false;
        SaveSteps();
        ArchiveSteps();
        SetTitle();
        wchar_t msg[300];
        swprintf(msg, 300, L"%d step%ls recorded.%ls", static_cast<int>(g_steps.size()), g_steps.size() == 1 ? L"" : L"s",
                 g_stepsSkipped ? L"\n\nEdits made on a selection are left out: a selection is not the same on another picture." : L"");
        MessageBoxW(g.hwnd, msg, L"Record steps", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (id == 122) {
        std::wstring list = g_steps.empty() ? L"No steps recorded yet.\n\nChoose File > Record steps, make whole-picture fixes (Auto fix, Levels, Curves, Hue, Straighten, Adjust, effects, flip, rotate, invert, resize), then Stop recording."
                                            : L"";
        int n = 0;
        for (const pr::Step& s : g_steps) list += std::to_wstring(++n) + L".  " + DescribeRecorded(s) + L"\n";
        const int saved = static_cast<int>(ListRecordings().size());
        if (saved > 1) list += L"\n" + std::to_wstring(saved) +
                               L" saved recordings: File > Replay recorded steps lets you pick one.";
        MessageBoxW(g.hwnd, list.c_str(), L"Recorded steps", MB_OK);
        return;
    }
    // 121: replay on the open picture (an older saved recording can be picked)
    if (g_recording || !g.image) return;
    std::vector<pr::Step> chosen;
    if (PickRecording(chosen)) {
        g_steps = std::move(chosen);
        SaveSteps();   // keep steps.txt in step with the batch window's copy
    }
    if (g_steps.empty()) return;
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    FinishTextEditor(true);
    if (g_layers.Multi()) {
        MessageBoxW(g.hwnd, L"Replay works on a picture with one layer. Merge the layers first.", L"Replay steps", MB_OK | MB_ICONINFORMATION);
        return;
    }
    auto work = std::make_unique<Image>(*g.image);
    if (!pr::ApplySteps(*work, g_steps, RunEffectById)) {
        MessageBoxW(g.hwnd, L"One of the recorded steps could not be run on this picture, so nothing was changed.", L"Replay steps", MB_OK | MB_ICONWARNING);
        return;
    }
    WholeImageOperation(OperationKind::Steps, [&](Image& image) { image.AssignPixels(*work); });
}

// Exports the undo history as an MP4 (Advanced): each state is one frame,
// oldest first. Frames are scaled down at once so a long history stays small.
static void ExportHistoryVideo() {
    if (!g.image) return;
    FinishTextEditor(true);
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    if (!g.stock.CanUndo()) {
        MessageBoxW(g.hwnd, L"There is no history to export yet: make some edits first.",
                    L"Export history as video", MB_OK | MB_ICONINFORMATION);
        return;
    }
    wchar_t path[MAX_PATH] = L"history.mp4";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g.hwnd;
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"MP4 video\0*.mp4\0All files\0*.*\0\0";
    ofn.lpstrDefExt = L"mp4";
    ofn.Flags = OFN_OVERWRITEPROMPT;
    if (!GetSaveFileNameW(&ofn)) return;

    const pr::Size video = VideoFrameSize(g.image->width(), g.image->height());
    constexpr int kMaxFrames = 40;
    const int total = static_cast<int>(g.stock.UndoCount()) + 1;
    const int every = std::max(1, (total + kMaxFrames - 1) / kMaxFrames);
    std::vector<std::unique_ptr<Image>> frames;
    CompositeCache cache;
    auto capture = [&](int index) {
        if (index % every != 0 && index != total - 1) return;
        const Image& state = g_layers.NeedsComposite() ? cache.Update(g_layers, *g.image) : *g.image;
        auto frame = std::make_unique<Image>(state);
        const double scale = std::min(
            1.0, std::min(video.w / static_cast<double>(std::max(1, frame->width())),
                         video.h / static_cast<double>(std::max(1, frame->height()))));
        frame->Resize(Size{std::max(1, static_cast<int>(std::lround(frame->width() * scale))),
                           std::max(1, static_cast<int>(std::lround(frame->height() * scale)))},
                      ResizeMode::Bilinear, ResizeDirection::Both);
        frames.push_back(std::move(frame));
    };
    capture(0);
    int index = 0;
    while (g.stock.CanUndo()) {
        g.stock.Undo(*g.image);
        ++index;
        capture(index);
    }
    while (g.stock.CanRedo()) g.stock.Redo(*g.image);
    SetTitle();
    InvalidateRect(g.hwnd, nullptr, TRUE);
    std::reverse(frames.begin(), frames.end());

    std::vector<const Image*> raw;
    raw.reserve(frames.size());
    for (const auto& f : frames) raw.push_back(f.get());
    std::wstring error;
    if (!EncodeMp4(path, raw, video.w, video.h, 8, error)) {
        MessageBoxW(g.hwnd, error.c_str(), L"Export history as video", MB_OK | MB_ICONWARNING);
        return;
    }
    wchar_t msg[400];
    swprintf(msg, 400, L"%d frames saved to\n%s", static_cast<int>(raw.size()), path);
    MessageBoxW(g.hwnd, msg, L"Export history as video", MB_OK | MB_ICONINFORMATION);
}

static const struct { int w, h; const wchar_t* name; } kCropRatios[] = {
    {1, 1, L"Square 1:1"}, {4, 3, L"4:3"}, {3, 4, L"3:4"}, {3, 2, L"3:2 (4x6 photo)"}, {2, 3, L"2:3"},
    {16, 9, L"16:9"}, {9, 16, L"9:16"}, {210, 297, L"A4 upright"}, {297, 210, L"A4 sideways"}};

// A centred selection of the chosen shape; the ratio stays locked for a new drag.
static void SelectCropRatio(int w, int h) {
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    const int iw = g.image->width(), ih = g.image->height();
    int sw = iw, sh = ih;
    if (static_cast<long long>(iw) * h > static_cast<long long>(ih) * w)
        sw = std::max(1, static_cast<int>(std::lround(ih * static_cast<double>(w) / h)));
    else
        sh = std::max(1, static_cast<int>(std::lround(iw * static_cast<double>(h) / w)));
    g_selAspectW = w;
    g_selAspectH = h;
    g.toolKind = PaintToolKind::Selection;
    auto tool = std::make_unique<SelectionTool>(*g.context);
    const Point from{(iw - sw) / 2, (ih - sh) / 2};
    tool->OnStylusDown(from);
    tool->OnStylusMove(Point{from.x + sw, from.y + sh});
    tool->OnStylusUp(Point{from.x + sw, from.y + sh});
    tool->SetAspectRatio(w, h);
    g.tool = std::move(tool);
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

static void SettleBeforePhotoEdit() {
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    FinishTextEditor(true);
}

// Slider window with live preview: restored exactly on Cancel, one undo step on OK.
static void RunPhotoSliders(const wchar_t* title, const std::vector<PhotoSlider>& sliders, OperationKind kind,
                            const std::function<std::function<void(Image&)>(const std::vector<int>&)>& make,
                            bool histogram, const std::function<pr::Step(const std::vector<int>&)>& stepOf) {
    const auto original = std::make_unique<Image>(*g.image);
    std::array<int, 256> bins{};
    if (histogram) bins = pr::LumaHistogram(*original);
    const auto preview = [&](const std::vector<int>& v, bool showOriginal) {
        g.image->AssignPixels(*original);
        if (!showOriginal) make(v)(*g.image);
        InvalidateRect(g.hwnd, nullptr, TRUE);
        UpdateWindow(g.hwnd);
    };
    std::vector<int> values;
    const bool ok = ShowPhotoDialog(g.hwnd, title, sliders, values, preview, histogram ? &bins : nullptr);
    g.image->AssignPixels(*original);
    bool changed = false;
    for (size_t i = 0; i < values.size(); ++i) changed = changed || values[i] != sliders[i].initial;
    if (ok && changed) {
        const bool record = RecordThis();
        g_nextOpLabel = PlainLabel(title);
        WholeImageOperation(kind, make(values));
        if (record) PushStep(stepOf(values));
    }
    else InvalidateRect(g.hwnd, nullptr, TRUE);
}

// Curves window with live preview: restored exactly on Cancel, one undo step on OK.
static void RunCurves() {
    const auto original = std::make_unique<Image>(*g.image);
    const std::array<int, 256> bins = pr::LumaHistogram(*original);
    const auto preview = [&](const pr::CurveSet& curves, bool showOriginal) {
        g.image->AssignPixels(*original);
        if (!showOriginal) SelectionAwareEffect([curves](Image& i) { pr::ApplyCurves(i, curves); })(*g.image);
        InvalidateRect(g.hwnd, nullptr, TRUE);
        UpdateWindow(g.hwnd);
    };
    pr::CurveSet curves;
    const bool ok = ShowCurvesDialog(g.hwnd, curves, preview, &bins);
    g.image->AssignPixels(*original);
    if (ok && !curves.IsIdentity()) {
        const bool record = RecordThis();
        g_nextOpLabel = L"Curves";
        WholeImageOperation(OperationKind::InvertColors,
                            SelectionAwareEffect([curves](Image& i) { pr::ApplyCurves(i, curves); }));
        if (record) {
            pr::Step s;
            s.kind = pr::StepKind::Curves;
            const auto ints = pr::CurveToInts(curves);
            for (size_t k = 0; k < ints.size(); ++k) s.p[k] = ints[k];
            PushStep(s);
        }
    } else {
        InvalidateRect(g.hwnd, nullptr, TRUE);
    }
}

static void StartPageFix() {
    SettleBeforePhotoEdit();
    if (g.tool) g.tool->OnCancel();
    if (!pr::DetectPageCorners(*g.image, g_pageQuad)) {
        // no page stands out: start just inside the edges
        const double w = g.image->width(), h = g.image->height();
        g_pageQuad.x = {w * 0.08, w * 0.92, w * 0.92, w * 0.08};
        g_pageQuad.y = {h * 0.08, h * 0.08, h * 0.92, h * 0.92};
    }
    g_pageImage = g.image.get();
    g_pageImageSize = g.image->size();
    g_pageDrag = -1;
    g_handMode = false;
    g_pageFix = true;
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

static bool DoPhotoCommand(WORD id) {
    if (id >= 440 && id <= 448) {
        SelectCropRatio(kCropRatios[id - 440].w, kCropRatios[id - 440].h);
        return true;
    }
    if (id == 496) {
        if (g_layers.HasMask(0) || g_layers.EditingMask()) return true;   // a frame on every layer is not offered
        SettleBeforePhotoEdit();
        if (g.tool) g.tool->OnCancel();
        const pr::Color frame = g.foreground;
        if (g_layers.Multi()) {
            // Layered picture: every layer grows and only the bottom ring shows the frame.
            // The undo history cannot span layers, so a finished border clears it (as
            // every other size change on layers does); the preview crops back exactly.
            const pr::Size before = g.image->size();
            int applied = 0;
            const auto preview = [&](const std::vector<int>& v, bool showOriginal) {
                pr::RemoveBorderFromLayers(g_layers, *g.image, applied, before);
                applied = 0;
                if (!showOriginal && v[0] > 0) {
                    pr::AddBorderToLayers(g_layers, *g.image, v[0], frame);
                    applied = v[0];
                }
                InvalidateRect(g.hwnd, nullptr, TRUE);
                UpdateWindow(g.hwnd);
            };
            std::vector<int> values;
            const bool ok = ShowPhotoDialog(g.hwnd, L"Border", {{L"Width (pixels)", 0, 200, 0, 1}},
                                           values, preview, nullptr);
            pr::RemoveBorderFromLayers(g_layers, *g.image, applied, before);
            if (ok && values[0] > 0) {
                pr::AddBorderToLayers(g_layers, *g.image, values[0], frame);
                g.stock.Clear();
                g_layersDirty = true;
                RebuildToolAfterLayerChange();
                SetTitle();
            }
            InvalidateRect(g.hwnd, nullptr, TRUE);
            return true;
        }
        RunPhotoSliders(L"Border", {{L"Width (pixels)", 0, 200, 0, 1}}, OperationKind::Resize,
                        [frame](const std::vector<int>& v) {
                            const int width = v[0];
                            return std::function<void(Image&)>([frame, width](Image& i) { pr::AddBorder(i, width, frame); });
                        }, false,
                        [frame](const std::vector<int>& v) {
                            pr::Step s = MakeStep(pr::StepKind::Border, v[0]);
                            s.p[1] = Red(frame); s.p[2] = Green(frame); s.p[3] = Blue(frame);
                            return s;
                        });
        return true;
    }
    if (id == 497) {
        if (g_layers.Multi() || g_layers.HasMask(0)) return true;   // a frame on every layer is not offered
        SettleBeforePhotoEdit();
        if (g.tool) g.tool->OnCancel();
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 1, L"Rounded rectangle");
        AppendMenuW(m, MF_STRING, 2, L"Oval");
        POINT pt; GetCursorPos(&pt);
        const int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (!sel) return true;
        const int shape = sel - 1;
        RunPhotoSliders(L"Frame mask",
                        {{L"Round corners (%)", 0, 100, 30, 1}, {L"Feather (pixels)", 0, 100, 0, 1}},
                        OperationKind::Resize,
                        [shape](const std::vector<int>& v) {
                            const int radius = v[0], feather = v[1];
                            return std::function<void(Image&)>([shape, radius, feather](Image& i) {
                                pr::ApplyFrameMask(i, shape, radius, feather);
                            });
                        }, false,
                        [shape](const std::vector<int>& v) {
                            return MakeStep(pr::StepKind::FrameMask, shape, v[0], v[1]);
                        });
        return true;
    }
    if (id == 498) {
        SettleBeforePhotoEdit();
        RunPhotoSliders(L"Lens", {{L"Strength", -100, 100, 50, 1}, {L"Radius (%)", 5, 100, 50, 1}},
                        OperationKind::InvertColors,
                        [](const std::vector<int>& v) {
                            const int strength = v[0], radius = v[1];
                            return std::function<void(Image&)>([strength, radius](Image& i) {
                                pr::ApplyLens(i, strength, radius);
                            });
                        }, false,
                        [](const std::vector<int>& v) {
                            return MakeStep(pr::StepKind::Lens, v[0], v[1]);
                        });
        return true;
    }
    if (id == 499) {
        SettleBeforePhotoEdit();
        RunPhotoSliders(L"Bump map",
                        {{L"Light angle", 0, 359, 45, 1}, {L"Strength", 0, 200, 100, 1},
                         {L"Depth", 0, 100, 50, 1}},
                        OperationKind::InvertColors,
                        [](const std::vector<int>& v) {
                            const int angle = v[0], strength = v[1], depth = v[2];
                            return std::function<void(Image&)>([angle, strength, depth](Image& i) {
                                pr::ApplyBumpMap(i, angle, strength, depth);
                            });
                        }, false,
                        [](const std::vector<int>& v) {
                            return MakeStep(pr::StepKind::BumpMap, v[0], v[1], v[2]);
                        });
        return true;
    }
    if (id == 426) {
        SettleBeforePhotoEdit();
        if (g.tool) g.tool->OnCancel();
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 1, L"Spine on the left");
        AppendMenuW(m, MF_STRING, 2, L"Spine on the right");
        AppendMenuW(m, MF_STRING, 3, L"Spine at the top");
        AppendMenuW(m, MF_STRING, 4, L"Spine at the bottom");
        POINT pt; GetCursorPos(&pt);
        const int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (!sel) return true;
        const int side = sel - 1;
        RunPhotoSliders(L"Uncurve page", {{L"Curve", 0, 100, 40, 1}}, OperationKind::Resize,
                        [side](const std::vector<int>& v) {
                            const int curve = v[0];
                            return std::function<void(Image&)>([side, curve](Image& i) {
                                pr::UncurvePage(i, curve, static_cast<pr::SpineSide>(side));
                            });
                        }, false,
                        [side](const std::vector<int>& v) {
                            pr::Step s = MakeStep(pr::StepKind::Uncurve, v[0]);
                            s.p[1] = side;
                            return s;
                        });
        return true;
    }
    if (id == 502) {   // Create group dropdown
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | (pr::GradientTool::Handles(g.toolKind) ? MF_CHECKED : 0), 487, L"Gradient");
        AppendMenuW(m, MF_STRING | (g_layers.Multi() ? 0 : MF_GRAYED), 495, L"Align...");
        AppendMenuW(m, MF_STRING | (!g_layers.HasMask(0) && !g_layers.EditingMask() ? 0 : MF_GRAYED),
                    496, L"Border...");
        AppendMenuW(m, MF_STRING | (!g_layers.Multi() && !g_layers.HasMask(0) ? 0 : MF_GRAYED),
                    497, L"Frame mask...");
        AppendMenuW(m, MF_STRING, 498, L"Lens...");
        AppendMenuW(m, MF_STRING, 499, L"Bump map...");
        POINT pt; GetCursorPos(&pt);
        const int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel) DoCommand(static_cast<WORD>(sel));
        return true;
    }
    if (id == 503) {   // Detail group dropdown
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 439, L"Sharpen...");
        AppendMenuW(m, MF_STRING, 449, L"Reduce noise...");
        POINT pt; GetCursorPos(&pt);
        const int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel) DoCommand(static_cast<WORD>(sel));
        return true;
    }
    if (id == 504) {   // Photo group dropdown (more)
        HMENU m = CreatePopupMenu();
        if (PageFixActive()) {
            AppendMenuW(m, MF_STRING, 436, L"Apply page");
            AppendMenuW(m, MF_STRING, 437, L"Cancel fix page");
        } else {
            AppendMenuW(m, MF_STRING, 434, L"Fix page...");
            AppendMenuW(m, MF_STRING, 435, L"Crop ratio");
        }
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 432, L"Hue / saturation...");
        AppendMenuW(m, MF_STRING, 433, L"Straighten...");
        AppendMenuW(m, MF_STRING, 426, L"Uncurve page...");
        POINT pt; GetCursorPos(&pt);
        const int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel) DoCommand(static_cast<WORD>(sel));
        return true;
    }
    if (id == 505) {   // Image group dropdown (more)
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 400, L"Invert colours");
        AppendMenuW(m, MF_STRING, 410, L"Adjust colours...");
        AppendMenuW(m, MF_STRING | (g_transparentCanvas ? MF_CHECKED : 0), 313, L"Transparent background");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 319, L"Canvas size...");
        AppendMenuW(m, MF_STRING, 9008, L"Effects...");
        POINT pt; GetCursorPos(&pt);
        const int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel) DoCommand(static_cast<WORD>(sel));
        return true;
    }
    if (id == 506) {   // Zoom dropdown (View tab)
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 328, L"Zoom 12.5%");
        AppendMenuW(m, MF_STRING, 327, L"Zoom 25%");
        AppendMenuW(m, MF_STRING, 326, L"Zoom 50%");
        AppendMenuW(m, MF_STRING, 300, L"Zoom 100%");
        AppendMenuW(m, MF_STRING, 301, L"Zoom 200%");
        AppendMenuW(m, MF_STRING, 302, L"Zoom 400%");
        AppendMenuW(m, MF_STRING, 303, L"Zoom 800%");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 311, L"Fit to window");
        AppendMenuW(m, MF_STRING | (g_statusBarVisible ? MF_CHECKED : 0), 312, L"Status bar");
        POINT pt; GetCursorPos(&pt);
        const int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel) DoCommand(static_cast<WORD>(sel));
        return true;
    }
    if (id < 430 || (id > 439 && id != 449)) return false;
    if (id == 435) {
        HMENU m = CreatePopupMenu();
        for (int i = 0; i < 9; ++i) AppendMenuW(m, MF_STRING, 440 + i, kCropRatios[i].name);
        POINT pt; GetCursorPos(&pt);
        const int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel) DoCommand(static_cast<WORD>(sel));
        return true;
    }
    if (id == 430) {
        SettleBeforePhotoEdit();
        const bool record = RecordThis();
        g_nextOpLabel = L"Auto fix";
        WholeImageOperation(OperationKind::InvertColors, SelectionAwareEffect([](Image& i) { pr::AutoFix(i); }));
        if (record) PushStep(MakeStep(pr::StepKind::AutoFix));
    } else if (id == 431) {
        SettleBeforePhotoEdit();
        RunPhotoSliders(L"Levels", {{L"Black", 0, 254, 0, 1}, {L"Midtones", 10, 300, 100, 100}, {L"White", 1, 255, 255, 1}},
                        OperationKind::InvertColors,
                        [](const std::vector<int>& v) {
                            return SelectionAwareEffect([v](Image& i) { pr::ApplyLevels(i, v[0], v[1], v[2]); });
                        }, true, [](const std::vector<int>& v) { return MakeStep(pr::StepKind::Levels, v[0], v[1], v[2]); });
    } else if (id == 438) {
        SettleBeforePhotoEdit();
        RunCurves();
    } else if (id == 439) {
        SettleBeforePhotoEdit();
        RunPhotoSliders(L"Sharpen", {{L"Amount", 0, 300, 0, 1}, {L"Radius", 3, 100, 10, 10}, {L"Threshold", 0, 50, 0, 1}},
                        OperationKind::InvertColors,
                        [](const std::vector<int>& v) {
                            return SelectionAwareEffect([v](Image& i) { pr::SharpenPhoto(i, v[0], v[1], v[2]); });
                        }, false, [](const std::vector<int>& v) { return MakeStep(pr::StepKind::Sharpen, v[0], v[1], v[2]); });
    } else if (id == 449) {
        SettleBeforePhotoEdit();
        RunPhotoSliders(L"Reduce noise", {{L"Strength", 0, 100, 0, 1}, {L"Keep detail", 0, 100, 50, 1}},
                        OperationKind::InvertColors,
                        [](const std::vector<int>& v) {
                            return SelectionAwareEffect([v](Image& i) { pr::ReduceNoise(i, v[0], v[1]); });
                        }, false, [](const std::vector<int>& v) { return MakeStep(pr::StepKind::NoiseReduce, v[0], v[1]); });
    } else if (id == 432) {
        SettleBeforePhotoEdit();
        RunPhotoSliders(L"Hue and saturation",
                        {{L"Hue", -180, 180, 0, 1}, {L"Saturation", -100, 100, 0, 1}, {L"Lightness", -100, 100, 0, 1}},
                        OperationKind::InvertColors,
                        [](const std::vector<int>& v) {
                            return SelectionAwareEffect([v](Image& i) { pr::AdjustHueSaturation(i, v[0], v[1], v[2]); });
                        }, false, [](const std::vector<int>& v) { return MakeStep(pr::StepKind::HueSat, v[0], v[1], v[2]); });
    } else if (id == 433) {
        SettleBeforePhotoEdit();
        if (g.tool) g.tool->OnCancel();
        RunPhotoSliders(L"Straighten", {{L"Angle", -150, 150, 0, 10}}, OperationKind::Rotate,
                        [](const std::vector<int>& v) {
                            const double degrees = v[0] / 10.0;
                            return std::function<void(Image&)>([degrees](Image& i) { pr::Straighten(i, degrees); });
                        }, false, [](const std::vector<int>& v) { return MakeStep(pr::StepKind::Straighten, v[0]); });
    }
    return true;   // 434, 436 and 437 are handled by the page-fix block in DoCommand
}

void DoCommand(WORD id) {
    if (g_pageFix || id == 434) {
        const bool active = PageFixActive();
        if (id == 436) {
            if (!active) return;
            if (!pr::QuadIsUsable(g_pageQuad)) {
                MessageBoxW(g.hwnd, L"The corner dots cross each other. Put one dot on each corner of the page.",
                            L"Fix page", MB_OK | MB_ICONINFORMATION);
                return;
            }
            g_pageFix = false;
            const pr::Quad quad = g_pageQuad;
            WholeImageOperation(OperationKind::Crop, [quad](Image& i) { pr::FlattenPage(i, quad); });
            return;
        }
        g_pageFix = false;   // any other command leaves the mode without changing the picture
        g_pageDrag = -1;
        InvalidateRect(g.hwnd, nullptr, TRUE);
        if (id == 437 || (id == 434 && active)) return;
        if (id == 434) { StartPageFix(); return; }
    }
    if (DoPhotoCommand(id)) return;
    if (id >= 120 && id <= 122) { if (g_mode == EditorMode::Advanced) DoStepsCommand(id); return; }
    if (id == 123) { if (g_mode == EditorMode::Advanced && !g_recording) ExportHistoryVideo(); return; }
    if (id == 325) {
        g_handMode = !g_handMode;
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if ((id >= 700 && id <= 711) || (id >= 800 && id <= 821) || id == 206) g_handMode = false;   // picking a tool
    if ((id >= 700 && id <= 711) || (id >= 800 && id <= 820) || id == 206) g_maskDrawKind = PaintToolKind::MagicSelect;
    // Command wiring audit (2026-12-04, code inspection — the sessions 186-190
    // panels/menus were previously only visually verified in the real app):
    // every menu id (68, incl. the View menu's kCmd* entries) and every ribbon
    // button id (64) resolves to a handler here or below: 320/321/322 via the
    // kCmd* checks, 9206 via the 9203-9206 thickness range, 9400+ fonts,
    // 9450+ font sizes, 9540+ stickers, 9600+/9620+ My stickers, 9700+ user
    // stickers and 9750+ textures via their id ranges, and the rest via
    // `case` labels. No dead menu/panel entry was found.
    if (g.tool) g.tool->Commit();   // any command settles an editable shape first
    if (id == kCmdViewMode) { ToggleViewMode(); return; }
    if (id == 479) {
        if (g_mode != EditorMode::Advanced) return;
        HMENU m = CreatePopupMenu();
        const wchar_t* names[] = {L"Clone stamp (Ctrl+click to pick the source)", L"Spot heal (paint over a blemish)",
                                  L"Red-eye (click the eye)", L"Blur brush", L"Sharpen brush", L"Lighten brush",
                                  L"Darken brush"};
        for (int i = 0; i < 7; ++i) {
            const auto kind = static_cast<PaintToolKind>(static_cast<int>(PaintToolKind::CloneStamp) + i);
            AppendMenuW(m, MF_STRING | (g.toolKind == kind ? MF_CHECKED : 0), 480 + i, names[i]);
        }
        POINT pt; GetCursorPos(&pt);
        const int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel) DoCommand(static_cast<WORD>(sel));
        return;
    }
    if (id >= 480 && id <= 486) {
        if (g_mode != EditorMode::Advanced) return;
        if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
        FinishTextEditor(true);
        g_handMode = false;
        g.toolKind = static_cast<PaintToolKind>(static_cast<int>(PaintToolKind::CloneStamp) + id - 480);
        RebuildTool();
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 493) {
        if (g_mode != EditorMode::Advanced) return;
        g_snapOn = !g_snapOn;
        if (g_snapOn) g_rulerVisible = true;   // guides are made from the rulers
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 494) {
        g_guides.Clear();
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 495) {
        if (g_mode != EditorMode::Advanced || !g_layers.Multi()) return;
        HMENU m = CreatePopupMenu();
        const wchar_t* names[] = {L"Left edge", L"Centre across", L"Right edge", L"Top edge", L"Centre down", L"Bottom edge"};
        for (int i = 0; i < 6; ++i) AppendMenuW(m, MF_STRING, 960 + i, names[i]);
        POINT pt; GetCursorPos(&pt);
        const int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel) DoCommand(static_cast<WORD>(sel));
        return;
    }
    if (id >= 960 && id <= 965) {
        if (g_mode != EditorMode::Advanced || !g_layers.Multi()) return;
        const auto mode = static_cast<pr::AlignMode>(id - 960);
        pr::Image probe(*g.image);
        if (!pr::AlignContent(probe, mode)) return;   // nothing to move
        WholeImageOperation(OperationKind::Align, [&](Image& image) { pr::AlignContent(image, mode); });
        g_layersDirty = true;
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 487) {
        if (g_mode != EditorMode::Advanced) return;
        HMENU m = CreatePopupMenu();
        const wchar_t* names[] = {L"Linear gradient", L"Radial gradient", L"Reflected gradient"};
        for (int i = 0; i < 3; ++i) {
            const auto kind = static_cast<PaintToolKind>(static_cast<int>(PaintToolKind::GradientLinear) + i);
            AppendMenuW(m, MF_STRING | (g.toolKind == kind ? MF_CHECKED : 0), 488 + i, names[i]);
        }
        POINT pt; GetCursorPos(&pt);
        const int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel) DoCommand(static_cast<WORD>(sel));
        return;
    }
    if (id >= 488 && id <= 490) {
        if (g_mode != EditorMode::Advanced) return;
        if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
        FinishTextEditor(true);
        g_gradientLimit = CurrentSelectionMask();   // a selection limits the gradient; none = whole layer
        g_handMode = false;
        g.toolKind = static_cast<PaintToolKind>(static_cast<int>(PaintToolKind::GradientLinear) + id - 488);
        RebuildTool();
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id >= 460 && id <= 478) {
        if (g_mode == EditorMode::Advanced) DoSelectionRefine(static_cast<int>(id));
        return;
    }
    if (id == kCmdAdvancedMode) { ToggleEditorMode(); return; }
    if (id == kCmdDarkTheme) { ToggleTheme(); return; }
    if (id == kCmdSystemTheme) { ToggleSystemTheme(); return; }
    if (const Feature* feature = g_features.Find(id)) {
        if (g_features.IsAvailable(id, g_mode) && feature->apply) {
            const bool record = RecordThis();
            g_nextOpLabel = PlainLabel(feature->name);
            WholeImageOperation(OperationKind::InvertColors, SelectionAwareEffect(feature->apply));
            if (record) PushStep(MakeStep(pr::StepKind::Effect, id));
        }
        return;
    }
    if (id >= kRecentFileCmdBase && id < kRecentFileCmdBase + kMaxRecentFiles) {
        const int idx = static_cast<int>(id) - kRecentFileCmdBase;
        if (idx >= 0 && idx < static_cast<int>(g_recentFiles.size())) {
            OpenInTab(g_recentFiles[idx]);
        }
        return;
    }
    if (id >= 600 && id <= 619) {
        g_shapeKind = static_cast<ShapeKind>(id - 600);
        g.toolKind = PaintToolKind::AutoShape;
        RebuildTool();
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 307) {
        g_rulerVisible = !g_rulerVisible;
        if (HMENU m = g_mainMenu)
            CheckMenuItem(m, 307, MF_BYCOMMAND | (g_rulerVisible ? MF_CHECKED : MF_UNCHECKED));
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 308 || id == 324) {   // show / hide the ribbon, or hide it automatically
        if (id == 324) {
            g_ribbonAutoHide = !g_ribbonAutoHide;
            g_commandBarVisible = !g_ribbonAutoHide;
            SaveEditorMode();
        } else {
            if (g_ribbonAutoHide) { g_ribbonAutoHide = false; SaveEditorMode(); }
            g_commandBarVisible = !g_commandBarVisible;
        }
        if (HMENU m = g_mainMenu) {
            CheckMenuItem(m, 308, MF_BYCOMMAND | (g_commandBarVisible ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(m, 324, MF_BYCOMMAND | (g_ribbonAutoHide ? MF_CHECKED : MF_UNCHECKED));
        }
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 312) {
        g_statusBarVisible = !g_statusBarVisible;
        if (HMENU m = g_mainMenu)
            CheckMenuItem(m, 312, MF_BYCOMMAND | (g_statusBarVisible ? MF_CHECKED : MF_UNCHECKED));
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 313) {
        g_transparentCanvas = !g_transparentCanvas;
        if (HMENU m = g_mainMenu)
            CheckMenuItem(m, 313, MF_BYCOMMAND | (g_transparentCanvas ? MF_CHECKED : MF_UNCHECKED));
        // Convert current background pixels to transparent/opaque for immediate feedback.
        const Color bg = g.background;
        WholeImageOperation(OperationKind::FillRectangle, [&](Image& image) {
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x) {
                    const Color c = image.GetPixel(Point{x, y});
                    if (g_transparentCanvas) {
                        if (Red(c) == Red(bg) && Green(c) == Green(bg) && Blue(c) == Blue(bg) && Alpha(c) == 255)
                            image.SetPixel(Point{x, y}, MakeColor(Red(bg), Green(bg), Blue(bg), 0));
                    } else {
                        if (Alpha(c) == 0)
                            image.SetPixel(Point{x, y}, MakeColor(Red(bg), Green(bg), Blue(bg), 255));
                    }
                }
        });
        return;
    }
    if (id >= 314 && id <= 318) {
        switch (id) {
            case 314: g_selAspectW = 0; g_selAspectH = 0; break;
            case 315: g_selAspectW = 1; g_selAspectH = 1; break;
            case 316: g_selAspectW = 4; g_selAspectH = 3; break;
            case 317: g_selAspectW = 16; g_selAspectH = 9; break;
            case 318: g_selAspectW = 3; g_selAspectH = 2; break;
        }
        if (auto* sel = dynamic_cast<SelectionTool*>(g.tool.get()))
            sel->SetAspectRatio(g_selAspectW, g_selAspectH);
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 9001) {
        int curT = 1; g.attributes.GetValue(1, curT);
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | (curT == 0 ? MF_CHECKED : 0), 9201, L"No outline");
        AppendMenuW(m, MF_OWNERDRAW | (curT > 0 && g_outlineStyle == ShapeBrushStyle::Color ? MF_CHECKED : 0),
                    9202, reinterpret_cast<LPCWSTR>(&kMenuOutline));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (curT == 1 ? MF_CHECKED : 0), 9203, L"1px");
        AppendMenuW(m, MF_STRING | (curT == 3 ? MF_CHECKED : 0), 9204, L"3px");
        AppendMenuW(m, MF_STRING | (curT == 5 ? MF_CHECKED : 0), 9205, L"5px");
        AppendMenuW(m, MF_STRING | (curT == 8 ? MF_CHECKED : 0), 9206, L"8px");
        // REA: ImageToolbarViewModel SetShapeOutline* styles (ev_ffbc7e54...).
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        static const wchar_t* outlineStyles[] = {L"Crayon", L"Marker", L"Oil brush",
                                                  L"Natural pencil", L"Watercolour"};
        for (int i = 0; i < 5; ++i)
            AppendMenuW(m, MF_STRING | (g_outlineStyle == static_cast<ShapeBrushStyle>(i + 2) ? MF_CHECKED : 0),
                        9231 + i, outlineStyles[i]);
        POINT pt; GetCursorPos(&pt);
        int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel == 9201 || sel == 9202 || (sel >= 9203 && sel <= 9206) ||
            (sel >= 9231 && sel <= 9235)) {
            int t = sel == 9201 ? 0 : (curT > 0 ? curT : 1);
            if (sel >= 9203 && sel <= 9206) t = sel == 9203 ? 1 : sel == 9204 ? 3 : sel == 9205 ? 5 : 8;
            if (sel == 9202) g_outlineStyle = ShapeBrushStyle::Color;
            if (sel >= 9231 && sel <= 9235)
                g_outlineStyle = static_cast<ShapeBrushStyle>(sel - 9229);
            g.attributes.SetValue(1, t); if (g.tool) g.tool->SetThickness(static_cast<unsigned>(t));
            RebuildTool();
            InvalidateRect(g.hwnd, nullptr, TRUE);
        }
        return;
    }
    if (id == 9002) {
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | (!g_shapeFilled ? MF_CHECKED : 0), 9211, L"No fill");
        AppendMenuW(m, MF_OWNERDRAW | (g_shapeFilled && g_fillStyle == ShapeBrushStyle::Color ? MF_CHECKED : 0),
                    9212, reinterpret_cast<LPCWSTR>(&kMenuFill));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        static const wchar_t* fillStyles[] = {L"Crayon", L"Marker", L"Oil brush",
                                              L"Natural pencil", L"Watercolour"};
        for (int i = 0; i < 5; ++i)
            AppendMenuW(m, MF_STRING | (g_shapeFilled && g_fillStyle == static_cast<ShapeBrushStyle>(i + 2) ? MF_CHECKED : 0),
                        9241 + i, fillStyles[i]);
        POINT pt; GetCursorPos(&pt);
        int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel == 9211) { g_shapeFilled = false; RebuildTool(); InvalidateRect(g.hwnd, nullptr, TRUE); }
        if (sel == 9212 || (sel >= 9241 && sel <= 9245)) {
            g_shapeFilled = true;
            if (sel == 9212) g_fillStyle = ShapeBrushStyle::Color;
            else g_fillStyle = static_cast<ShapeBrushStyle>(sel - 9239);
            RebuildTool();
            InvalidateRect(g.hwnd, nullptr, TRUE);
        }
        return;
    }
    if (id == 9008) {   // Image > Effects as an icon panel
        POINT pt; GetCursorPos(&pt);
        const int sel = PanelMenu(g_effectsMenu, pt.x, pt.y);
        if (sel) DoCommand(static_cast<WORD>(sel));
        return;
    }
    if (id == 9004) {
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | (g.toolKind == PaintToolKind::Selection ? MF_CHECKED : 0), 800, L"Rectangular selection");
        AppendMenuW(m, MF_STRING | (g.toolKind == PaintToolKind::FreeFormSelection ? MF_CHECKED : 0), 801, L"Free-form selection");
        AppendMenuW(m, MF_STRING | (g.toolKind == PaintToolKind::MagicSelect ? MF_CHECKED : 0), 818, L"Magic select (Shift add, Ctrl subtract)");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        {
            // Magic select refine brushes + background autofill. The refine
            // mode lives on the tool; the menu re-reads it every time it opens.
            const auto* ms = dynamic_cast<MagicSelectTool*>(g.tool.get());
            const bool refineAdd = ms && ms->GetRefineMode() == MagicSelectTool::RefineMode::Add;
            const bool refineRemove = ms && ms->GetRefineMode() == MagicSelectTool::RefineMode::Remove;
            AppendMenuW(m, MF_STRING | (refineAdd ? MF_CHECKED : 0), 819,
                        L"Refine selection: Add brush (Shift while armed)");
            AppendMenuW(m, MF_STRING | (refineRemove ? MF_CHECKED : 0), 820,
                        L"Refine selection: Remove brush (Ctrl while armed)");
            AppendMenuW(m, MF_STRING | (g_magicAutofill ? MF_CHECKED : 0), 821,
                        L"Fill background when lifting selection");
        }
        if (g_mode == EditorMode::Advanced) AppendSelectionRefineMenu(m);
        HMENU aspect = CreatePopupMenu();
        AppendMenuW(aspect, MF_STRING | (g_selAspectW == 0 ? MF_CHECKED : 0), 314, L"Free form");
        AppendMenuW(aspect, MF_STRING | (g_selAspectW == 1 && g_selAspectH == 1 ? MF_CHECKED : 0), 315, L"1:1 (Square)");
        AppendMenuW(aspect, MF_STRING | (g_selAspectW == 4 && g_selAspectH == 3 ? MF_CHECKED : 0), 316, L"4:3");
        AppendMenuW(aspect, MF_STRING | (g_selAspectW == 16 && g_selAspectH == 9 ? MF_CHECKED : 0), 317, L"16:9");
        AppendMenuW(aspect, MF_STRING | (g_selAspectW == 3 && g_selAspectH == 2 ? MF_CHECKED : 0), 318, L"3:2");
        AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(aspect), L"Aspect ratio");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (g_transparentSelection ? MF_CHECKED : 0), 209, L"Transparent selection");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        // REA: PaintUI.SelectionCommandBarViewModel exposes Cut/Copy/Paste,
        // SelectAll and ClearSelection commands (ev_ffbc7e54...).
        const int cutFlags = HasActiveSelection() ? MF_OWNERDRAW
                                                  : (MF_OWNERDRAW | MF_DISABLED | MF_GRAYED);
        AppendMenuW(m, cutFlags, 202, reinterpret_cast<LPCWSTR>(&kMenuCut));
        AppendMenuW(m, cutFlags, 203, reinterpret_cast<LPCWSTR>(&kMenuCopy));
        AppendMenuW(m, MF_OWNERDRAW, 204, reinterpret_cast<LPCWSTR>(&kMenuPaste));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 206, L"Select all\tCtrl+A");
        AppendMenuW(m, MF_STRING, 208, L"Invert selection");
        AppendMenuW(m, MF_STRING, 210, L"Delete\tDel");
        AppendMenuW(m, MF_STRING, 205, L"Clear image");
        POINT pt; GetCursorPos(&pt);
        int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        DestroyMenu(aspect);
        if (sel) DoCommand(static_cast<WORD>(sel));
        return;
    }
    if (id == 9300) {
        static const wchar_t* fonts[] = {
            L"Segoe UI", L"Arial", L"Calibri", L"Consolas", L"Times New Roman",
            L"Georgia", L"Tahoma", L"Verdana", L"Courier New", L"Comic Sans MS"};
        HMENU m = CreatePopupMenu();
        for (int i = 0; i < static_cast<int>(std::size(fonts)); ++i)
            AppendMenuW(m, MF_STRING | (g_textFontFamily == fonts[i] ? MF_CHECKED : 0),
                        9400 + i, fonts[i]);
        POINT pt; GetCursorPos(&pt);
        int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel >= 9400 && sel < 9400 + static_cast<int>(std::size(fonts))) {
            g_textFontFamily = fonts[sel - 9400];
            ApplyTextFormatToEditor();
            InvalidateRect(g.hwnd, nullptr, TRUE);
        }
        return;
    }
    if (id == 9310) {
        static const int sizes[] = {8, 10, 12, 14, 16, 18, 20, 24, 28, 32, 36, 48, 72};
        HMENU m = CreatePopupMenu();
        for (int i = 0; i < static_cast<int>(std::size(sizes)); ++i) {
            const std::wstring label = std::to_wstring(sizes[i]) + L"px";
            AppendMenuW(m, MF_STRING | (g_textFontSizePx == sizes[i] ? MF_CHECKED : 0),
                        9450 + i, label.c_str());
        }
        POINT pt; GetCursorPos(&pt);
        int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel >= 9450 && sel < 9450 + static_cast<int>(std::size(sizes))) {
            g_textFontSizePx = sizes[sel - 9450];
            ApplyTextFormatToEditor();
            InvalidateRect(g.hwnd, nullptr, TRUE);
        }
        return;
    }
    if (id == 9005) {
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_OWNERDRAW, 401, reinterpret_cast<LPCWSTR>(&kMenuFlipH));
        AppendMenuW(m, MF_OWNERDRAW, 402, reinterpret_cast<LPCWSTR>(&kMenuFlipV));
        POINT pt; GetCursorPos(&pt);
        int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel) DoCommand(static_cast<WORD>(sel));
        return;
    }
    if (id == 9006) {
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_OWNERDRAW, 403, reinterpret_cast<LPCWSTR>(&kMenuRotRight));
        AppendMenuW(m, MF_OWNERDRAW, 9221, reinterpret_cast<LPCWSTR>(&kMenuRotLeft));
        AppendMenuW(m, MF_OWNERDRAW, 9222, reinterpret_cast<LPCWSTR>(&kMenuRot180));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_OWNERDRAW, 406, reinterpret_cast<LPCWSTR>(&kMenuRotCustom));
        POINT pt; GetCursorPos(&pt);
        int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel == 9221) {
            if (TransformSelection([](Image& i) { i.RotateWithFill(4.7123889803846899, g.background); })) return;
            if (!TryLosslessJpegTransform(270, false, false, OperationKind::Rotate))
                WholeImageOperation(OperationKind::Rotate, [](Image& i) { i.Rotate(4.7123889803846899); });
        } else if (sel == 9222) {
            if (TransformSelection([](Image& i) { i.RotateWithFill(3.1415926535897932, g.background); })) return;
            if (!TryLosslessJpegTransform(180, false, false, OperationKind::Rotate))
                WholeImageOperation(OperationKind::Rotate, [](Image& i) { i.Rotate(3.1415926535897932); });
        }
        else if (sel) DoCommand(static_cast<WORD>(sel));
        return;
    }
    if (id == 9003) {
        int curT = 1; g.attributes.GetValue(1, curT);
        HMENU m = CreatePopupMenu();
        static const MenuIconItem* sizeItems[] = {&kMenuSize1, &kMenuSize3,
                                                  &kMenuSize5, &kMenuSize8};
        const int sizes[] = {1, 3, 5, 8};
        for (int i = 0; i < 4; ++i)
            AppendMenuW(m, MF_OWNERDRAW | (curT == sizes[i] ? MF_CHECKED : 0),
                        9100 + sizes[i], reinterpret_cast<LPCWSTR>(sizeItems[i]));
        POINT pt; GetCursorPos(&pt);
        int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel >= 9101) { g.attributes.SetValue(1, sel - 9100); if (g.tool) g.tool->SetThickness(static_cast<unsigned>(sel - 9100)); InvalidateRect(g.hwnd, nullptr, TRUE); }
        return;
    }
    if (id == 9007) {
        double curTol = 0.0; g.attributes.GetValue(2, curTol);
        HMENU m = CreatePopupMenu();
        const int vals[] = {0, 32, 64, 96, 128, 160, 192, 224, 255};
        for (int v : vals) {
            wchar_t buf[32]; swprintf(buf, 32, L"%d", v);
            AppendMenuW(m, MF_STRING | (static_cast<int>(curTol) == v ? MF_CHECKED : 0), 9400 + v, buf);
        }
        POINT pt; GetCursorPos(&pt);
        int sel = PanelMenu(m, pt.x, pt.y);
        DestroyMenu(m);
        if (sel >= 9400) { double t = static_cast<double>(sel - 9400); g.attributes.SetValue(2, t); if (g.tool) g.tool->SetTolerance(t); InvalidateRect(g.hwnd, nullptr, TRUE); }
        return;
    }
    if (id == kLayerToggle) {
        // In Advanced mode the layers list is docked on the right; the ribbon
        // button is already showing it, so the floating popup stays closed
        // (no duplicated panel).
        if (DockedPanelsVisible(g_mode)) return;
        ToggleLayersPanel(g.hwnd);
        return;
    }
    if (id >= kMaskShowAll && id < kLayerOptionsEnd) {
        if (DockedPanelsVisible(g_mode)) HandleLayerOption(id);
        return;
    }
    if ((id >= kLayerAdd && id <= kLayerMergeDown) ||
        (id >= kLayerSelectBase && id < kLayerSelectBase + kLayerMax) ||
        (id >= kLayerEyeBase && id < kLayerEyeBase + kLayerMax)) {
        HandleLayerCommand(id);
        return;
    }
    if (id == 830) {
        // Stickers dropdown: icon grid of the built-in stickers + text rows (Paint 3D style).
        RefreshUserStickers();
        POINT pt; GetCursorPos(&pt);
        for (const auto& b : BuildCommandLayout().buttons) {   // anchor: just under the Stickers button
            if (b.command != 830) continue;
            POINT bl{b.rect.left, b.rect.bottom};
            ClientToScreen(g.hwnd, &bl);
            pt = bl;
            break;
        }
        POINT anchor{pt};
        SetStickerGridOpacity(g_stickerOpacity);
        int sel = ShowStickerGrid(g.hwnd, pt, static_cast<int>(g_userStickers.size()), g_stickerSize, &anchor);
        if (StickerGridOpacity() != g_stickerOpacity) { g_stickerOpacity = StickerGridOpacity(); SaveEditorMode(); }
        if (sel == kStickerGridTextures || sel == kStickerGridMine) {
            HMENU sub = CreatePopupMenu();
            if (sel == kStickerGridTextures) {
                for (int i = 0; i < kTextureCount; ++i) AppendMenuW(sub, MF_STRING, 9750 + i, TextureName(i));
            } else {
                for (size_t i = 0; i < g_userStickers.size(); ++i)
                    AppendMenuW(sub, MF_STRING, 9700 + static_cast<UINT>(i), UserStickerLabel(g_userStickers[i]).c_str());
            }
            SetForegroundWindow(g.hwnd);
            sel = PanelMenu(sub, anchor.x, anchor.y);
            DestroyMenu(sub);
        }
        if (sel >= 9520 && sel <= 9522) { g_stickerSize = sel - 9520; SaveEditorMode(); }
        else if ((sel >= 9540 && sel < 9540 + kStickerCount) || sel == 9690 || sel == 9691 ||
                 (sel >= 9700 && sel < 9700 + kUserStickerMax) || (sel >= 9750 && sel < 9750 + kTextureCount))
            DoCommand(static_cast<WORD>(sel));
        return;
    }
    if (id >= 9750 && id < 9750 + kTextureCount) {       // texture swatch: arm like a sticker
        g_armedSticker = kTextureStickerArm + (id - 9750);
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id >= 9700 && id < 9700 + kUserStickerMax) {     // my sticker: arm like the built-in ones
        if (g_userStickers.empty()) RefreshUserStickers();
        if (id - 9700 < static_cast<int>(g_userStickers.size())) g_armedSticker = kUserStickerArm + (id - 9700);
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 9690) {                                    // keep the selection as a reusable sticker
        if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
        Rect r{};
        const auto piece = HasActiveSelection() ? SelectedPixels(r) : nullptr;
        if (!piece) {
            MessageBoxW(g.hwnd, L"Select an area first, then choose Create sticker from selection.", L"PaintRebuild", MB_OK);
            return;
        }
        MessageBoxW(g.hwnd, SaveUserSticker(*piece) ? L"Sticker saved to My stickers (Stickers menu)." : L"The sticker could not be saved.",
                    L"PaintRebuild", MB_OK);
        return;
    }
    if (id == 9691) {
        wchar_t path[MAX_PATH] = {};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = g.hwnd;
        ofn.lpstrFile = path;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrFilter = L"Paint images\0*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.tif\0All files\0*.*\0\0";
        ofn.Flags = OFN_FILEMUSTEXIST;
        if (!GetOpenFileNameW(&ofn)) return;
        std::unique_ptr<Image> loaded = LoadImageFile(path);
        if (!loaded || !SaveUserSticker(*loaded)) MessageBoxW(g.hwnd, L"The sticker could not be added.", L"PaintRebuild", MB_OK);
        return;
    }
    if (id >= 9540 && id < 9540 + kStickerCount) {      // dropdown pick: arm, the next canvas click places it
        g_armedSticker = id - 9540;
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id >= 9500 && id < 9500 + kStickerCount) {      // place at the middle of the visible canvas
        const RECT vp = ViewportRect();
        const RECT cv = CanvasRect();
        const int cx = (std::max<LONG>(vp.left, cv.left) + std::min<LONG>(vp.right, cv.right)) / 2;
        const int cy = (std::max<LONG>(vp.top, cv.top) + std::min<LONG>(vp.bottom, cv.bottom)) / 2;
        PlaceStickerAt(id - 9500, ToImagePoint(cx, cy));
        return;
    }
    if (id == 9900) {
        // In Advanced mode the history list is docked on the right; the
        // ribbon button is already showing it, so there is no popup to open.
        if (DockedPanelsVisible(g_mode)) return;
        // History popup: every edit of the document; picking one jumps there.
        if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
        const auto hist = HistoryEntries();
        const std::vector<std::wstring>& entries = hist.first;
        const int current = hist.second;
        POINT pt; GetCursorPos(&pt);
        for (const auto& b : BuildCommandLayout().buttons) {
            if (b.command != 9900) continue;
            POINT bl{b.rect.left, b.rect.bottom};
            ClientToScreen(g.hwnd, &bl);
            pt = bl;
            break;
        }
        const int sel = ShowHistoryPopup(g.hwnd, pt, entries, current);
        if (sel >= 0 && sel != current) {
            if (g.tool) g.tool->OnCancel();
            g.stock.JumpTo(*g.image, static_cast<size_t>(sel));
            SetTitle();
            InvalidateRect(g.hwnd, nullptr, TRUE);
        }
        return;
    }
    if (id == 807) {
        // Brushes dropdown: icon grid in rows (Paint 3D style) + texture / stamp rows.
        int currentId = 0;
        switch (g.toolKind) {
            case PaintToolKind::Brush: currentId = 701; break;
            case PaintToolKind::Airbrush: currentId = 702; break;
            case PaintToolKind::Calligraphic: currentId = 703; break;
            case PaintToolKind::CalligraphyBrush: currentId = 711; break;
            case PaintToolKind::OilBrush: currentId = 704; break;
            case PaintToolKind::Watercolor: currentId = 705; break;
            case PaintToolKind::Marker: currentId = 706; break;
            case PaintToolKind::Crayon: currentId = 707; break;
            case PaintToolKind::NaturalPencil: currentId = 708; break;
            case PaintToolKind::SprayCan: currentId = 709; break;
            case PaintToolKind::PixelPen: currentId = 710; break;
            default: break;
        }
        POINT pt; GetCursorPos(&pt);   // fallback when the button is not in the current layout
        for (const auto& b : BuildCommandLayout().buttons) {   // anchor: just under the Brushes button
            if (b.command != 807) continue;
            POINT bl{b.rect.left, b.rect.bottom};
            ClientToScreen(g.hwnd, &bl);
            pt = bl;
            break;
        }
        POINT anchor{pt};
        int sel = ShowBrushGrid(g.hwnd, pt, currentId, &anchor);
        if (sel == kBrushGridTextureBrush || sel == kBrushGridTextureFill) {
            HMENU sub = CreatePopupMenu();
            for (int i = 0; i < kTextureCount; ++i) {
                const bool checked = sel == kBrushGridTextureBrush && g.toolKind == PaintToolKind::TextureBrush && g_stampTexture == i;
                AppendMenuW(sub, MF_STRING | (checked ? MF_CHECKED : 0),
                            (sel == kBrushGridTextureBrush ? 9600 : 9620) + i, TextureName(i));
            }
            SetForegroundWindow(g.hwnd);
            sel = PanelMenu(sub, anchor.x, anchor.y);
            DestroyMenu(sub);
        }
        if (sel >= 700) DoCommand(static_cast<WORD>(sel));
        return;
    }
    if (id >= 9620 && id < 9620 + kTextureCount) {       // flood fill that repeats a texture tile
        g_fillTexture = MakeTexture(id - 9620);
        g.toolKind = PaintToolKind::FloodFill;
        RebuildTool();
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id >= 9600 && id < 9600 + kTextureCount) {
        g_stampImage = MakeTexture(id - 9600);
        g_stampTexture = id - 9600;
        g.toolKind = PaintToolKind::TextureBrush;
        RebuildTool();
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 9610) {
        wchar_t path[MAX_PATH] = {};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = g.hwnd;
        ofn.lpstrFile = path;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrFilter = L"Paint images\0*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.tif\0All files\0*.*\0\0";
        ofn.Flags = OFN_FILEMUSTEXIST;
        if (!GetOpenFileNameW(&ofn)) return;
        std::unique_ptr<Image> loaded = LoadImageFile(path);
        if (!loaded) { MessageBoxW(g.hwnd, L"The image could not be opened.", L"PaintRebuild", MB_OK); return; }
        g_stampImage = std::shared_ptr<const Image>(std::move(loaded));
        g_stampTexture = -1;
        g.toolKind = PaintToolKind::PictureStamp;
        RebuildTool();
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 9611) {
        if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
        Rect r{};
        std::shared_ptr<Image> stamp = HasActiveSelection() ? SelectedPixels(r) : nullptr;
        if (!stamp) {
            MessageBoxW(g.hwnd, L"Select an area first, then choose Picture stamp from selection.", L"PaintRebuild", MB_OK);
            return;
        }
        g_stampImage = stamp;
        g_stampTexture = -1;
        g.toolKind = PaintToolKind::PictureStamp;
        RebuildTool();
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 818) {
        g.toolKind = PaintToolKind::MagicSelect;
        RebuildTool();
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 819 || id == 820) {
        // Refine brushes: toggle Add (819) / Remove (820). Picking one arms
        // it; picking the armed one again turns refining off. Switches to
        // Magic select if another tool is active.
        if (g.toolKind != PaintToolKind::MagicSelect) {
            g.toolKind = PaintToolKind::MagicSelect;
            RebuildTool();
        }
        if (auto* ms = dynamic_cast<MagicSelectTool*>(g.tool.get())) {
            const auto want = id == 819 ? MagicSelectTool::RefineMode::Add
                                        : MagicSelectTool::RefineMode::Remove;
            ms->SetRefineMode(ms->GetRefineMode() == want ? MagicSelectTool::RefineMode::Off
                                                          : want);
        }
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id == 821) {
        g_magicAutofill = !g_magicAutofill;
        if (auto* ms = dynamic_cast<MagicSelectTool*>(g.tool.get()))
            ms->SetAutofill(g_magicAutofill);
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id >= 800 && id <= 817) {
        g.toolKind = kTools[id - 800];
        g_fillTexture = nullptr;   // choosing the Fill tool directly means a plain colour fill
        RebuildTool();
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    if (id >= 700 && id <= 711) {
        static const PaintToolKind brushTools[] = {
            PaintToolKind::Pencil, PaintToolKind::Brush, PaintToolKind::Airbrush,
            PaintToolKind::Calligraphic, PaintToolKind::OilBrush, PaintToolKind::Watercolor,
            PaintToolKind::Marker, PaintToolKind::Crayon, PaintToolKind::NaturalPencil,
            PaintToolKind::SprayCan, PaintToolKind::PixelPen, PaintToolKind::CalligraphyBrush};
        g.toolKind = brushTools[id - 700];
        RebuildTool();
        InvalidateRect(g.hwnd, nullptr, TRUE);
        return;
    }
    switch (id) {
        case 100:
            NewDocTab();
            break;
        case 101:
            SelectFile(false);
            break;
        case 102:
            if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
            if (!g.filePath.empty() && (IsPaintProjectPath(g.filePath) || IsPsdPath(g.filePath))) {
                // Plain Save never overwrites a .paint or .psd document:
                // ask where to put the project instead.
                SelectFile(true, true);
                break;
            }
            if (!g.filePath.empty()) {
                if (!DocDirty()) {
                    SetTitle();
                    break;
                }
                const bool written = SaveDocumentTo(g.filePath);
                if (written) {
                    ResetLosslessContext(g.filePath, g.image.get());
                    g.stock.MarkSaved(); g_layersDirty = false;
                    RefreshRecovery();
                    SetTitle();
                    AddRecentFile(g.filePath);
                } else {
                    MessageBoxW(g.hwnd, L"The image could not be saved.", L"PaintRebuild", MB_OK);
                }
            } else {
                SelectFile(true);
            }
            break;
        case 110: OpenAdjacentFile(1); break;
        case 111: OpenAdjacentFile(-1); break;
        case 112: {
            wchar_t path[MAX_PATH] = {};
            OPENFILENAMEW ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = g.hwnd;
            ofn.lpstrFile = path;
            ofn.nMaxFile = MAX_PATH;
            ofn.lpstrFilter = L"Paint images\0*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.tif\0All files\0*.*\0\0";
            ofn.Flags = OFN_FILEMUSTEXIST;
            if (GetOpenFileNameW(&ofn)) {
                auto pasted = LoadImageFile(path);
                const RECT view = ViewportRect();
                if (pasted) StartFloatingPaste(std::move(pasted), ToImagePoint(view.left, view.top));
                else MessageBoxW(g.hwnd, L"The image could not be opened.", L"PaintRebuild", MB_OK);
            }
            break;
        }
        case 113: {
            if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
            Rect r{};
            std::unique_ptr<Image> toSave = SelectedPixels(r);
            if (!toSave) toSave = std::make_unique<Image>(*g.image);
            wchar_t path[MAX_PATH] = {};
            OPENFILENAMEW ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = g.hwnd;
            ofn.lpstrFile = path;
            ofn.nMaxFile = MAX_PATH;
            ofn.lpstrFilter = L"PNG\0*.png\0BMP\0*.bmp\0JPEG\0*.jpg\0All files\0*.*\0\0";
            ofn.Flags = OFN_OVERWRITEPROMPT;
            ofn.lpstrDefExt = L"png";
            if (GetSaveFileNameW(&ofn)) {
                const std::wstring p(path);
                bool written = (DetectFormat(p) == ImageFormat::Bmp) ? SaveBmp(*toSave, p) : SaveImageWic(*toSave, p);
                if (!written) MessageBoxW(g.hwnd, L"The image could not be saved.", L"PaintRebuild", MB_OK);
            }
            break;
        }
        case 114:
            g_recentFiles.clear();
            SaveRecentFiles();
            UpdateRecentFilesMenu();
            break;
        case 115:
            if (!g.filePath.empty()) {
                std::wstring args = L"/select,\"" + g.filePath + L"\"";
                ShellExecuteW(g.hwnd, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
            }
            break;
        case 103: SelectFile(true); break;
        case 117: {
            if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
            const std::wstring file = PrepareShareFile();
            if (file.empty() || !ShareFile(g.hwnd, file))
                MessageBoxW(g.hwnd, L"Windows sharing could not be opened.", L"PaintRebuild", MB_OK);
            break;
        }
        case 118: {   // Advanced: export a copy with chosen format, quality and size; the open document is untouched
            if (g_mode != EditorMode::Advanced || !g.image) break;
            if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
            FinishTextEditor(true);
            auto flat = FlattenedCopy();
            static pr::ExportOptions options;
            if (!ShowExportDialog(g.hwnd, *flat, options)) break;
            wchar_t path[MAX_PATH] = {};
            std::wstring base = g.filePath.empty() ? L"Untitled" : g.filePath.substr(g.filePath.find_last_of(L'\\') + 1);
            if (const size_t dot = base.rfind(L'.'); dot != std::wstring::npos && dot > 0) base.resize(dot);
            wcsncpy_s(path, (base + pr::ExportExtension(options.format)).c_str(), MAX_PATH - 1);
            OPENFILENAMEW ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = g.hwnd;
            ofn.lpstrFile = path;
            ofn.nMaxFile = MAX_PATH;
            ofn.lpstrFilter = L"All files\0*.*\0\0";
            ofn.Flags = OFN_OVERWRITEPROMPT;
            if (!GetSaveFileNameW(&ofn)) break;
            std::wstring out(path);
            const pr::ImageFormat wanted = pr::DetectFormat(out);
            if (wanted != options.format) out += pr::ExportExtension(options.format);   // the file always matches what was previewed
            auto scaled = pr::ScaleForExport(*flat, options.scalePercent);
            if (pr::ExportNeedsOpaque(options.format)) pr::FlattenOnWhite(*scaled);
            const bool ok = options.format == pr::ImageFormat::Bmp ? pr::SaveBmp(*scaled, out)
                                                                    : pr::SaveImageWicQuality(*scaled, out, options.quality);
            if (!ok) MessageBoxW(g.hwnd, L"The picture could not be exported.", L"Export", MB_OK | MB_ICONWARNING);
            break;
        }
        case 119:   // Advanced: many pictures to a folder
            if (g_mode != EditorMode::Advanced) break;
            if (g_steps.empty()) LoadSteps();
            ShowBatchDialog(g.hwnd, g.filePath, static_cast<int>(g_steps.size()),
                            [](Image& image) { return pr::ApplySteps(image, g_steps, RunEffectById); });
            break;
        case 116:
            if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
            SelectFile(true, true);
            break;
        case 104: SendMessageW(g.hwnd, WM_CLOSE, 0, 0); break;
        case 105: { auto f = FlattenedCopy(); SetAsWallpaper(f.get(), WallpaperMode::Fill); break; }
        case 106: { auto f = FlattenedCopy(); SetAsWallpaper(f.get(), WallpaperMode::Tile); break; }
        case 124: { auto f = FlattenedCopy(); SetAsWallpaper(f.get(), WallpaperMode::Centre); break; }
        case 107: { auto f = FlattenedCopy(); PrintImage(g.hwnd, *f); break; }
        case 108: TogglePrintPreview(g.hwnd, g.image.get()); break;
        case 109: ShowPageSetupDialog(g.hwnd, g_pageSetup); break;
        case 309: ToggleFullScreen(g.hwnd); break;
        case 310: ToggleThumbnail(g.hwnd, g.image.get()); break;
        case 200:
            if (g_selDrag.floatingPending && !g_selDrag.active) { CancelFloatingSelection(); break; }
            if (g.stock.Undo(*g.image)) { StepsAfterUndo(); SetTitle(); InvalidateRect(g.hwnd, nullptr, TRUE); }
            break;
        case 201:
            if (g_selDrag.floatingPending && !g_selDrag.active) { CommitFloatingSelection(); }
            if (g.stock.Redo(*g.image)) { StepsAfterRedo(); SetTitle(); InvalidateRect(g.hwnd, nullptr, TRUE); }
            break;
        case 202:
        case 203: {
            // Like the source, Cut/Copy require an active selection; Copy
            // merged (207) is the command for the whole flattened image.
            if (g_selDrag.floatingPending && !g_selDrag.active && g_selDrag.content) {
                const Image& object = *g_selDrag.content;
                const Rect bounds{0, 0, object.width(), object.height()};
                const bool copied = CopyImageToClipboard(g.hwnd, object, bounds);
                if (!copied) g.clipboard.Copy(object, bounds);
                if (id == 202 && (copied || g.clipboard.HasContent())) RemoveFloatingContent();
                break;
            }
            Rect r{};
            const auto selected = SelectedPixels(r);
            if (!selected) break;
            const Rect all{0, 0, r.w, r.h};
            const bool copied = CopyImageToClipboard(g.hwnd, *selected, all);
            if (!copied) g.clipboard.Copy(*selected, all);  // headless fallback
            if (id == 202 && (copied || g.clipboard.HasContent())) {
                const Color hole = HoleColor();
                WholeImageOperation(OperationKind::Erase, [&](Image& image) { EraseSelected(image, hole); });
            }
            break;
        }
        case 207: {
            // REA: ImageToolbarViewModel.CopyMerged — copy the whole flattened
            // image, ignoring any active selection (our document is one layer).
            const Rect all{0, 0, g.image->width(), g.image->height()};
            auto flat = FlattenedCopy();
            if (!CopyImageToClipboard(g.hwnd, *flat, all)) g.clipboard.Copy(*flat, all);
            break;
        }
        case 204: {
            auto pasted = PasteImageFromClipboard();
            if (!pasted && g.clipboard.HasContent())
                pasted = std::make_unique<Image>(g.clipboard.Content());
            // Paste into the part of the picture on screen, not always at its
            // top-left corner, which may be scrolled out of view.
            const RECT view = ViewportRect();
            if (pasted) StartFloatingPaste(std::move(pasted), ToImagePoint(view.left, view.top));
            break;
        }
        case 209:
            g_transparentSelection = !g_transparentSelection;
            InvalidateRect(g.hwnd, nullptr, TRUE);
            break;
        case 9320:
            g_textBold = !g_textBold; ApplyTextFormatToEditor();
            InvalidateRect(g.hwnd, nullptr, TRUE); break;
        case 9321:
            g_textItalic = !g_textItalic; ApplyTextFormatToEditor();
            InvalidateRect(g.hwnd, nullptr, TRUE); break;
        case 9322:
            g_textUnderline = !g_textUnderline; ApplyTextFormatToEditor();
            InvalidateRect(g.hwnd, nullptr, TRUE); break;
        case 9323:
            g_textStrikeOut = !g_textStrikeOut; ApplyTextFormatToEditor();
            InvalidateRect(g.hwnd, nullptr, TRUE); break;
        case 9324:
            g_textOpaqueBackground = !g_textOpaqueBackground;
            InvalidateRect(g.hwnd, nullptr, TRUE); break;
        case 9325:
            FinishTextEditor(true);
            SetFocus(g.hwnd);
            InvalidateRect(g.hwnd, nullptr, TRUE);
            break;
        case 9341:
            if (g_mode == EditorMode::Advanced) g_textAsLayer = !g_textAsLayer;
            InvalidateRect(g.hwnd, nullptr, TRUE);
            return;
        case 9340:
            g_textEffect = (g_textEffect + 1) % 4;
            InvalidateRect(g.hwnd, nullptr, TRUE); break;
        case 9330: case 9331: case 9332:
            g_textAlign = id - 9330;
            ApplyTextFormatToEditor();
            InvalidateRect(g.hwnd, nullptr, TRUE);
            break;
        case 205:
            WholeImageOperation(OperationKind::Clear, [&](Image& image) {
                image.Clear(g_transparentCanvas ? MakeColor(0, 0, 0, 0) : g.background);
            });
            break;
        case 206: {
            // A moved object settles first, otherwise the next drag would still move only it.
            if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
            // Select All must drive a SelectionTool, not whatever tool is active.
            g.toolKind = PaintToolKind::Selection;
            g.tool = std::make_unique<SelectionTool>(*g.context);
            g.tool->OnStylusDown(Point{0, 0});
            g.tool->OnStylusMove(Point{g.image->width(), g.image->height()});
            g.tool->OnStylusUp(Point{g.image->width(), g.image->height()});
            InvalidateRect(g.hwnd, nullptr, TRUE);
            break;
        }
        case 208: {
            // REA: InvertSelection selects the image minus the current region.
            if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
            if (g.toolKind == PaintToolKind::FreeFormSelection && g.tool && g.tool->HasMask()) {
                // The outline cannot express "everything but the shape": carry it over as a pixel mask.
                const int w = g.image->width(), h = g.image->height();
                std::vector<std::uint8_t> mask(static_cast<std::size_t>(w) * h);
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                        mask[static_cast<std::size_t>(y) * w + x] = g.tool->InSelection(Point{x, y}) ? 0 : 1;
                for (auto& v : mask) v = v ? 255 : 0;
                UseSelectionMask(mask, PaintToolKind::FreeFormSelection);
                InvalidateRect(g.hwnd, nullptr, TRUE);
                break;
            }
            const bool magicMask = g.toolKind == PaintToolKind::MagicSelect && g.tool && g.tool->HasMask();
            if (g.toolKind != PaintToolKind::Selection && !magicMask) {
                g.toolKind = PaintToolKind::Selection;
                RebuildTool();
            }
            if (g.tool) g.tool->InvertSelection();
            InvalidateRect(g.hwnd, nullptr, TRUE);
            break;
        }
        case 210: {
            if (HasActiveSelection())
                WholeImageOperation(OperationKind::Erase, [](Image& image) { EraseSelected(image, HoleColor()); });
            break;
        }
        case 326: g.zoom = pr::Zoom(0.5); InvalidateRect(g.hwnd, nullptr, TRUE); break;
        case 327: g.zoom = pr::Zoom(0.25); InvalidateRect(g.hwnd, nullptr, TRUE); break;
        case 328: g.zoom = pr::Zoom(0.125); InvalidateRect(g.hwnd, nullptr, TRUE); break; // 12.5%
        case 300: g.zoom = 1; InvalidateRect(g.hwnd, nullptr, TRUE); break;
        case 301: g.zoom = 2; InvalidateRect(g.hwnd, nullptr, TRUE); break;
        case 302: g.zoom = 4; InvalidateRect(g.hwnd, nullptr, TRUE); break;
        case 303: g.zoom = 8; InvalidateRect(g.hwnd, nullptr, TRUE); break;
        case 304:
            g.showGrid = !g.showGrid;
            if (HMENU m = g_mainMenu)
                CheckMenuItem(m, 304, MF_BYCOMMAND | (g.showGrid ? MF_CHECKED : MF_UNCHECKED));
            InvalidateRect(g.hwnd, nullptr, TRUE);
            break;
        case 311: {
            const RECT vp = ViewportRect();
            g.zoom = pr::ZoomToFit(g.image->width(), g.image->height(), vp.right - vp.left, vp.bottom - vp.top);
            g_scrollX = g_scrollY = 0;
            InvalidateRect(g.hwnd, nullptr, TRUE);
            break;
        }
        case 400: {
            Rect r = g.tool ? g.tool->SelectionRect() : Rect{};
            if (r.w > 0 && r.h > 0 && !SelectionIsInverted()) {
                const bool hasMask = g.tool && g.tool->HasMask();
                if (g_recording) ++g_stepsSkipped;
                WholeImageOperation(OperationKind::InvertColors, [&](Image& image) {
                    for (int y = r.y; y < r.y + r.h; ++y)
                        for (int x = r.x; x < r.x + r.w; ++x) {
                            const int cover = hasMask ? g.tool->Coverage(Point{x, y}) : 255;
                            if (cover == 0) continue;
                            Color c = image.GetPixel(Point{x, y});
                            image.SetPixel(Point{x, y}, pr::MixByCoverage(c, MakeColor(255 - Red(c), 255 - Green(c), 255 - Blue(c), Alpha(c)), cover));
                        }
                });
            } else {
                const bool record = RecordThis();
                WholeImageOperation(OperationKind::InvertColors, [](Image& i) { i.InvertColors(); });
                if (record) PushStep(MakeStep(pr::StepKind::Invert));
            }
            break;
        }
        case 401:
            if (TransformSelection([](Image& i) { i.HorizontalFlip(); })) { if (g_recording) ++g_stepsSkipped; break; }
            if (g_recording) PushStep(MakeStep(pr::StepKind::FlipH), 1);
            if (!TryLosslessJpegTransform(0, true, false, OperationKind::FlipHorizontal))
                WholeImageOperation(OperationKind::FlipHorizontal, [](Image& i) { i.HorizontalFlip(); });
            break;
        case 410: {
            // Adjust: live preview on the canvas, restored exactly on Cancel, one undo step on OK.
            if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
            FinishTextEditor(true);
            const auto original = std::make_unique<Image>(*g.image);
            ImageAdjust adj;
            const auto preview = [&](const ImageAdjust& a) {
                g.image->AssignPixels(*original);
                g.image->Adjust(a);
                InvalidateRect(g.hwnd, nullptr, FALSE);
                UpdateWindow(g.hwnd);
            };
            const bool ok = ShowAdjustDialog(g.hwnd, adj, preview);
            g.image->AssignPixels(*original);   // back to the untouched pixels either way
            if (ok && !adj.IsIdentity()) {
                const bool record = RecordThis();
                g_nextOpLabel = L"Adjust";
                WholeImageOperation(OperationKind::InvertColors, SelectionAwareEffect([adj](Image& i) { i.Adjust(adj); }));
                if (record) {
                    pr::Step s = MakeStep(pr::StepKind::Adjust, adj.brightness, adj.contrast, adj.saturation);
                    s.p[3] = adj.temperature; s.p[4] = adj.tint; s.p[5] = adj.vignette; s.p[6] = adj.filter; s.p[7] = adj.filterStrength;
                    PushStep(s);
                }
            } else {
                InvalidateRect(g.hwnd, nullptr, TRUE);
            }
            break;
        }
        case 402:
            if (TransformSelection([](Image& i) { i.VerticalFlip(); })) { if (g_recording) ++g_stepsSkipped; break; }
            if (g_recording) PushStep(MakeStep(pr::StepKind::FlipV), 1);
            if (!TryLosslessJpegTransform(0, false, true, OperationKind::FlipVertical))
                WholeImageOperation(OperationKind::FlipVertical, [](Image& i) { i.VerticalFlip(); });
            break;
        case 403:
            if (TransformSelection([](Image& i) { i.RotateWithFill(1.5707963267948966, g.background); })) { if (g_recording) ++g_stepsSkipped; break; }
            if (g_recording) PushStep(MakeStep(pr::StepKind::Rotate, 1), 1);
            if (!TryLosslessJpegTransform(90, false, false, OperationKind::Rotate))
                WholeImageOperation(OperationKind::Rotate, [](Image& i) { i.Rotate(1.5707963267948966); });
            break;
        case 404: {
            int width = g.image->width();
            int height = g.image->height();
            if (ShowAttributesDialog(g.hwnd, width, height, g_dpiX, g_dpiY, g_displayUnit) &&
                width > 0 && height > 0 &&
                (width != g.image->width() || height != g.image->height())) {
                WholeImageOperation(OperationKind::Resize, [&](Image& image) {
                    image.Resize(Size{width, height}, ResizeMode::Nearest, ResizeDirection::Both);
                });
                if (g_recording) PushStep(MakeStep(pr::StepKind::ResizePixels, width, height));
            }
            break;
        }
        case 319: {
            int width = g.image->width();
            int height = g.image->height();
            int dpiX = g_dpiX, dpiY = g_dpiY, unit = g_displayUnit;
            if (ShowAttributesDialog(g.hwnd, width, height, dpiX, dpiY, unit) &&
                width > 0 && height > 0 &&
                (width != g.image->width() || height != g.image->height())) {
                const Color fill = g_transparentCanvas ? MakeColor(0, 0, 0, 0) : g.background;
                WholeImageOperation(OperationKind::Resize, [&](Image& image) {
                    image.ResizeCanvas(Size{width, height}, fill);
                });
            }
            break;
        }
        case 407: {
            if (SelectionIsInverted()) break;
            Rect r = g.tool ? g.tool->SelectionRect() : Rect{};
            if (r.w > 0 && r.h > 0) {
                if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
                const bool didLossless = TryRecipeCrop(r);
                if (!didLossless) {
                    WholeImageOperation(OperationKind::Crop, [&](Image& image) { image.Crop(r); });
                }
                if (g_recording) {
                    pr::Step s = MakeStep(pr::StepKind::Crop, r.x, r.y, r.w);
                    s.p[3] = r.h;
                    PushStep(s);
                }
            }
            break;
        }
        case 405: {
            StretchSkewOptions options;
            if (!ShowStretchSkewDialog(g.hwnd, options)) break;
            int width = g.image->width() * std::max(1, options.horizontalPercent) / 100;
            int height = g.image->height() * std::max(1, options.verticalPercent) / 100;
            if (width < 1) width = 1;
            if (height < 1) height = 1;
            if (g_recording) {
                if (options.horizontalPercent == options.verticalPercent && !options.skewHorizontal && !options.skewVertical)
                    PushStep(MakeStep(pr::StepKind::ResizePercent, options.horizontalPercent), 1);
                else
                    ++g_stepsSkipped;
            }
            WholeImageOperation(OperationKind::Resize, [&](Image& image) {
                image.Resize(Size{width, height}, ResizeMode::Bilinear, ResizeDirection::Both);
                if (options.skewHorizontal != 0) image.HorizontalSkew(options.skewHorizontal);
                if (options.skewVertical != 0) image.VerticalSkew(options.skewVertical);
            });
            break;
        }
        case 406: {
            // REA: PaintUI.RotateCustomDialogViewModel.RotationAngle — accept an
            // arbitrary signed angle plus optional flips instead of presets.
            RotateCustomOptions options;
            if (!ShowRotateCustomDialog(g.hwnd, options)) break;
            const double radians = ToRadian(options.angleDegrees);
            if (TransformSelection([&](Image& image) {
                    if (options.flipHorizontal) image.HorizontalFlip();
                    if (options.flipVertical) image.VerticalFlip();
                    if (std::abs(options.angleDegrees) > 0.0001) image.RotateWithFill(radians, g.background);
                })) break;
            WholeImageOperation(OperationKind::Rotate, [&](Image& image) {
                if (options.flipHorizontal) image.HorizontalFlip();
                if (options.flipVertical) image.VerticalFlip();
                if (std::abs(options.angleDegrees) > 0.0001) image.Rotate(radians);
            });
            break;
        }
        case 501: {
            // Edits the active colour slot (Color 1 or Color 2); the dialog's custom grid holds the recent colours.
            LoadCustomColors();
            Color& target = (g_activeColorSlot == 2) ? g.background : g.foreground;
            CHOOSECOLORW color{};
            color.lStructSize = sizeof(color);
            color.hwndOwner = g.hwnd;
            color.rgbResult = RGB(Red(target), Green(target), Blue(target));
            color.lpCustColors = g_customColors;
            color.Flags = CC_RGBINIT | CC_FULLOPEN;
            const bool accepted = ChooseColorW(&color) != 0;
            SaveCustomColors();   // colours added with "Add to Custom Colors" persist even on Cancel
            if (accepted) {
                target = MakeColor(GetRValue(color.rgbResult), GetGValue(color.rgbResult),
                                   GetBValue(color.rgbResult), 255);
                RememberColor(target);
                RebuildTool();
                InvalidateRect(g.hwnd, nullptr, TRUE);
            }
            break;
        }
        case 500:
            MessageBoxW(g.hwnd, L"PaintRebuild — a clean-room Paint workflow rebuild in C++/Win32.",
                        L"About", MB_OK);
            break;
        default: break;
    }
}

// ---- View mode: enter / exit / input ----------------------------------------
static void EnterViewMode() {
    if (g_viewMode || !g.image) return;
    FinishTextEditor(true);
    if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
    g_viewMode = true;
    g_viewFit = true;
    g_viewPanX = g_viewPanY = 0;
    g_viewDragging = false;
    g_viewEnteredFullscreen = !IsFullScreen();
    if (g_viewEnteredFullscreen) ToggleFullScreen(g.hwnd);
    if (g_hwndTip) SendMessageW(g_hwndTip, TTM_TRACKACTIVATE, FALSE, 0);
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

static void ExitViewMode() {
    if (!g_viewMode) return;
    g_viewMode = false;
    g_viewDragging = false;
    if (GetCapture() == g.hwnd) ReleaseCapture();
    FreeViewCache();
    if (g_viewEnteredFullscreen && IsFullScreen()) ToggleFullScreen(g.hwnd);
    g_viewEnteredFullscreen = false;
    SetTitle();
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

static void ToggleViewMode() {
    if (g_viewMode) ExitViewMode(); else EnterViewMode();
}

static void ViewBrowse(int delta) {
    if (OpenAdjacentFile(delta)) {
        g_viewFit = true;
        g_viewPanX = g_viewPanY = 0;
    }
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

static void ViewZoom(double factor) {
    RECT client; GetClientRect(g.hwnd, &client);
    if (g_viewFit) g_viewScale = ViewFitScale(client);
    g_viewFit = false;
    g_viewScale = std::max(0.02, std::min(32.0, g_viewScale * factor));
    g_viewPanX = static_cast<int>(g_viewPanX * factor);
    g_viewPanY = static_cast<int>(g_viewPanY * factor);
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

// Returns true when the message was consumed by view mode.
static bool ViewModeMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result) {
    result = 0;
    switch (message) {
        case WM_LBUTTONDBLCLK:
            ExitViewMode();
            return true;
        case WM_LBUTTONDOWN:
            g_viewDragging = true;
            g_viewDragLast = POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            SetCapture(hwnd);
            return true;
        case WM_MOUSEMOVE:
            if (g_viewDragging) {
                const POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                g_viewPanX += p.x - g_viewDragLast.x;
                g_viewPanY += p.y - g_viewDragLast.y;
                g_viewDragLast = p;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return true;
        case WM_LBUTTONUP:
            if (g_viewDragging) { g_viewDragging = false; ReleaseCapture(); }
            return true;
        case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_MBUTTONDOWN: case WM_MBUTTONUP:
            return true;
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (GetKeyState(VK_CONTROL) & 0x8000) ViewZoom(delta > 0 ? 1.25 : 0.8);
            else ViewBrowse(delta > 0 ? -1 : 1);
            return true;
        }
        case WM_KEYDOWN: {
            RECT client; GetClientRect(hwnd, &client);
            const bool larger = !g_viewFit && (g.image->width() * g_viewScale > client.right ||
                                               g.image->height() * g_viewScale > client.bottom);
            switch (wParam) {
                case VK_ESCAPE: case VK_RETURN: case 'E': ExitViewMode(); return true;
                case VK_SPACE: case VK_NEXT: ViewBrowse(1); return true;
                case VK_BACK: case VK_PRIOR: ViewBrowse(-1); return true;
                case VK_RIGHT: if (larger) g_viewPanX -= 60; else { ViewBrowse(1); return true; } break;
                case VK_LEFT:  if (larger) g_viewPanX += 60; else { ViewBrowse(-1); return true; } break;
                case VK_DOWN:  if (larger) g_viewPanY -= 60; else { ViewBrowse(1); return true; } break;
                case VK_UP:    if (larger) g_viewPanY += 60; else { ViewBrowse(-1); return true; } break;
                case VK_ADD: case VK_OEM_PLUS: ViewZoom(1.25); return true;
                case VK_SUBTRACT: case VK_OEM_MINUS: ViewZoom(0.8); return true;
                case 'R': if (GetKeyState(VK_CONTROL) & 0x8000) g_rulerVisible = !g_rulerVisible; break;
                case '1': g_viewFit = false; g_viewScale = 1.0; g_viewPanX = g_viewPanY = 0; break;
                case 'F': g_viewFit = true; g_viewPanX = g_viewPanY = 0; break;
                case 'U': g_viewUpscale = !g_viewUpscale; g_viewFit = true; break;
                case 'I': g_viewInfo = !g_viewInfo; break;
                default: return true;
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return true;
        }
        case WM_SETCURSOR:
            SetCursor(LoadCursor(nullptr, IDC_ARROW));
            result = TRUE;
            return true;
        default:
            return false;
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (g_viewMode) {
        LRESULT vr = 0;
        if (ViewModeMessage(hwnd, message, wParam, lParam, vr)) return vr;
    }
    switch (message) {
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT && (g_panning || g_handMode)) {
                POINT cp; GetCursorPos(&cp); ScreenToClient(hwnd, &cp);
                if (g_panning || HitRect(ViewportRect(), cp.x, cp.y)) {
                    SetCursor(LoadCursor(nullptr, g_panning ? IDC_SIZEALL : IDC_HAND));
                    return TRUE;
                }
            }
            if (g_armedSticker >= 0 && LOWORD(lParam) == HTCLIENT) {
                POINT cp; GetCursorPos(&cp); ScreenToClient(hwnd, &cp);
                if (HitRect(ViewportRect(), cp.x, cp.y)) { SetCursor(LoadCursor(nullptr, IDC_CROSS)); return TRUE; }
            }
            if (LOWORD(lParam) == HTCLIENT) {
                POINT cp; GetCursorPos(&cp); ScreenToClient(hwnd, &cp);
                if (g_selRotate.active || (HitRect(ViewportRect(), cp.x, cp.y) && HitRotateHandle(cp.x, cp.y))) {
                    SetCursor(LoadCursor(nullptr, IDC_HAND)); return TRUE;
                }
            }
            return DefWindowProc(hwnd, message, wParam, lParam);
        case WM_LBUTTONDBLCLK: {
            // Double-click on the canvas area: switch to full-screen view mode.
            // The first click of the pair may already have drawn; undo that.
            const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const RECT vp = ViewportRect();
            if (PageFixActive() && HitRect(vp, pt.x, pt.y)) return 0;
            if (!g_textEdit && HitRect(vp, pt.x, pt.y)) {
                if (g.image && g.image->revision() != g_revBeforeDown) DoCommand(200);
                EnterViewMode();
                return 0;
            }
            return 0;
        }

        case kTextRevertMessage:
            FinishTextEditor(false);
            return 0;
        case WM_DRAWITEM: {
            auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
            if (item && item->CtlType == ODT_MENU && item->itemData) {
                auto* menuItem = reinterpret_cast<const MenuIconItem*>(item->itemData);
                RECT rc = item->rcItem;
                const bool selected = (item->itemState & ODS_SELECTED) != 0;
                HBRUSH br = CreateSolidBrush(selected ? ui_theme::ActiveTokens().kBtnChecked
                                                      : ui_theme::ActiveTokens().kSurface);
                FillRect(item->hDC, &rc, br);
                DeleteObject(br);
                if (Image* icon = GetIconAtSize(menuItem->icon, 16))
                    DrawToolIcon(item->hDC, *icon, rc.left + 4, rc.top + 2, 16);
                SetBkMode(item->hDC, TRANSPARENT);
                SetTextColor(item->hDC, ui_theme::ActiveTokens().kTextPrimary);
                RECT tr{rc.left + 26, rc.top, rc.right - 4, rc.bottom};
                DrawTextW(item->hDC, menuItem->label, -1, &tr,
                          DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_EXPANDTABS);
            }
            return TRUE;
        }
        case WM_CREATE: {
            g.hwnd = hwnd;
            LoadRecentFiles();
            RegisterBuiltInFeatures();
            LoadEditorMode();
            INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_WIN95_CLASSES};
            InitCommonControlsEx(&icc);
            g_hwndTip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                                        WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
                                        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                        hwnd, nullptr, reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(hwnd, GWLP_HINSTANCE)), nullptr);
            // Apply Windows 11 Paint-matching #F3F3F3 caption bar via DWM when available.
            if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {
                using DwmSetFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
                if (auto fn = reinterpret_cast<DwmSetFn>(GetProcAddress(dwm, "DwmSetWindowAttribute"))) {
                    const COLORREF cap = ui_theme::ActiveTokens().kSurface;
                    const COLORREF txt = ui_theme::ActiveTokens().kTextPrimary;
                    fn(hwnd, 35 /*DWMWA_CAPTION_COLOR*/, &cap, sizeof(cap));
                    fn(hwnd, 36 /*DWMWA_TEXT_COLOR*/, &txt, sizeof(txt));
                    // Windows 11 Fluent window chrome: rounded corners and Mica.
                    const DWORD corner = 2;   // DWMWCP_ROUND
                    const DWORD backdrop = 2; // DWMSBT_MAINWINDOW (Mica)
                    fn(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));
                    fn(hwnd, 38 /*DWMWA_SYSTEMBACKDROP_TYPE*/, &backdrop, sizeof(backdrop));
                }
                FreeLibrary(dwm);
            }
            HMENU menu = CreateMenu();
            HMENU file = BuildFileMenu();
            HMENU edit = CreatePopupMenu();
            const int undoFlags = g.stock.CanUndo() ? MF_STRING : (MF_STRING | MF_DISABLED | MF_GRAYED);
            const int redoFlags = g.stock.CanRedo() ? MF_STRING : (MF_STRING | MF_DISABLED | MF_GRAYED);
            const int selFlags = HasActiveSelection() ? MF_STRING : (MF_STRING | MF_DISABLED | MF_GRAYED);
            AppendMenuW(edit, undoFlags, 200, L"&Undo\tCtrl+Z");
            AppendMenuW(edit, redoFlags, 201, L"&Redo\tCtrl+Y");
            AppendMenuW(edit, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(edit, selFlags, 202, L"Cu&t\tCtrl+X");
            AppendMenuW(edit, selFlags, 203, L"&Copy\tCtrl+C");
            AppendMenuW(edit, MF_STRING, 207, L"Copy &merged");
            AppendMenuW(edit, MF_STRING, 204, L"&Paste\tCtrl+V");
            AppendMenuW(edit, MF_STRING, 112, L"Paste &from...");
            AppendMenuW(edit, MF_STRING, 113, L"Copy &to...");
            AppendMenuW(edit, MF_STRING, 205, L"Clear &Image");
            AppendMenuW(edit, MF_STRING, 206, L"Select &All\tCtrl+A");
            AppendMenuW(edit, MF_STRING, 208, L"Invert &selection");
            HMENU view = CreatePopupMenu();
            AppendMenuW(view, MF_STRING, 327, L"Zoom 25%");
    AppendMenuW(view, MF_STRING, 326, L"Zoom &50%");
    AppendMenuW(view, MF_STRING, 300, L"Zoom &100%");
            AppendMenuW(view, MF_STRING, 301, L"Zoom &200%");
            AppendMenuW(view, MF_STRING, 302, L"Zoom &400%");
            AppendMenuW(view, MF_STRING, 303, L"Zoom &800%");
            AppendMenuW(view, MF_STRING, 311, L"&Fit to window");
            AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(view, MF_STRING, 304, L"Show &Grid");
            AppendMenuW(view, MF_STRING, 307, L"Show &Ruler");
            AppendMenuW(view, MF_STRING | MF_CHECKED, 308, L"Show &Command bar");
            AppendMenuW(view, MF_STRING | (g_ribbonAutoHide ? MF_CHECKED : 0), 324, L"Automatically &hide command bar");
            AppendMenuW(view, MF_STRING | MF_CHECKED, 312, L"Show &Status bar");
            AppendMenuW(view, MF_STRING, 309, L"&Full screen");
            AppendMenuW(view, MF_STRING, 310, L"&Thumbnail");
            AppendMenuW(view, MF_STRING, kLayerToggle, L"&Layers panel");
            AppendMenuW(view, MF_STRING, kCmdViewMode, L"&View mode (double-click)");
            AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(view, MF_STRING | (g_mode == EditorMode::Advanced ? MF_CHECKED : 0), kCmdAdvancedMode, L"&Advanced mode");
            AppendMenuW(view, MF_STRING | (ui_theme::CurrentTheme() == ui_theme::Theme::Dark ? MF_CHECKED : 0), kCmdDarkTheme, L"&Dark theme");
            AppendMenuW(view, MF_STRING | (g_themeFollowsSystem ? MF_CHECKED : 0), kCmdSystemTheme, L"Use s&ystem theme");
            HMENU imageMenu = CreatePopupMenu();
            AppendMenuW(imageMenu, MF_STRING, 400, L"&Invert Colors");
            AppendMenuW(imageMenu, MF_STRING, 410, L"&Adjust (Brightness, Contrast, Saturation...)...");
            g_effectsMenu = CreatePopupMenu();
            RebuildEffectsMenu();
            AppendMenuW(imageMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(g_effectsMenu), L"&Effects");
            AppendMenuW(imageMenu, MF_STRING, 401, L"Flip &Horizontal");
            AppendMenuW(imageMenu, MF_STRING, 402, L"Flip &Vertical");
            AppendMenuW(imageMenu, MF_STRING, 403, L"Rotate &90°");
            AppendMenuW(imageMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(imageMenu, MF_STRING, 313, L"Transparent &canvas");
            AppendMenuW(imageMenu, MF_STRING, 404, L"Image &Properties...");
            AppendMenuW(imageMenu, MF_STRING, 319, L"Canvas si&ze...");
            AppendMenuW(imageMenu, MF_STRING, 405, L"&Resize and skew...");
            AppendMenuW(imageMenu, MF_STRING, 406, L"Flip / &Rotate...");
            HMENU help = CreatePopupMenu();
            AppendMenuW(help, MF_STRING, 500, L"&About PaintRebuild...");
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(file), L"&File");
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(edit), L"&Edit");
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(view), L"&View");
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(imageMenu), L"&Image");
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(help), L"&Help");
            // Keep the menu tree for our Fluent custom menu bar; hide the
            // classic Win32 menu strip so the ribbon owns the top of the client.
            g_mainMenu = menu;
            SetMenu(hwnd, nullptr);
            NewDocument(800, 600);
            SetTitle();
            OfferRecovery(hwnd);
            DragAcceptFiles(hwnd, TRUE);
            SetTimer(hwnd, 7001, 60000, nullptr);  // autorecovery heartbeat
            return 0;
        }
        case WM_DROPFILES: {
            HDROP drop = reinterpret_cast<HDROP>(wParam);
            wchar_t path[MAX_PATH] = {};
            const UINT count = DragQueryFileW(drop, 0xFFFFFFFFu, nullptr, 0);
            bool failed = false;
            for (UINT i = 0; i < count; ++i)
                if (DragQueryFileW(drop, i, path, MAX_PATH) == 0 || !OpenInTab(path)) failed = true;
            if (failed) MessageBoxW(hwnd, L"A dropped file could not be opened.", L"PaintRebuild", MB_OK);
            DragFinish(drop);
            return 0;
        }
        case WM_TIMER:
            if (wParam == 7001) RefreshRecovery();
            return 0;
        case WM_PAINT:
            Paint(hwnd);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_COMMAND:
            if (HIWORD(wParam) == EN_KILLFOCUS && LOWORD(wParam) == 600) {
                FinishTextEditor(true);
                return 0;
            }
            if (LOWORD(wParam) == 600 && HIWORD(wParam) != 0) return 0;   // other text-box notifications (typing) are not a command
            DoCommand(LOWORD(wParam));
            return 0;
        case WM_LBUTTONDOWN: {
            if (g.image) g_revBeforeDown = g.image->revision();
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            if (!PageFixActive() && (g_handMode || (GetKeyState(VK_SPACE) & 0x8000)) && HitRect(ViewportRect(), x, y)) {
                g_panning = true;
                g_panLast = POINT{x, y};
                SetCapture(hwnd);
                SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
                return 0;
            }
            if (HandleStatusBarClick(x, y)) return 0;
            if (HandleRibbonTabClick(x, y)) return 0;
            if (HandleDocTabClick(x, y)) return 0;
            if (HandleCommandBarClick(x, y, false)) return 0;
            if (HandleAdvancedDocksClick(x, y)) return 0;
            if (HandleLeftPanelClick(x, y)) return 0;
            if (GuidesAvailable() && !PageFixActive()) {
                const RECT top = TopRulerRect(), left = LeftRulerRect();
                const bool onTop = HitRect(top, x, y), onLeft = HitRect(left, x, y);
                if (onTop || onLeft) {
                    const RECT canvas = CanvasRect();
                    // Near an existing marker: move that guide. Otherwise make a new one
                    // (from the top ruler a horizontal line, from the left ruler a vertical one).
                    std::vector<int>& same = onTop ? g_guides.vertical : g_guides.horizontal;
                    int grab = -1;
                    for (int i = 0; i < static_cast<int>(same.size()); ++i) {
                        const int at = onTop ? canvas.left + same[i] * g.zoom + (1 * g.zoom) / 2
                                             : canvas.top + same[i] * g.zoom + (1 * g.zoom) / 2;
                        if (std::abs((onTop ? x : y) - at) <= 5) grab = i;
                    }
                    g_guideDrag.active = true;
                    g_guideDrag.vertical = grab >= 0 ? onTop : onLeft;
                    g_guideDrag.index = grab;
                    const pr::Point p = ToImagePoint(x, y);
                    g_guideDrag.position = g_guideDrag.vertical ? p.x : p.y;
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
            }
            if (PageFixActive()) {
                g_pageDrag = HitRect(ViewportRect(), x, y) ? HitPageCorner(x, y) : -1;
                if (g_pageDrag >= 0) SetCapture(hwnd);
                return 0;
            }
            {
                const RECT canvas = CanvasRect();
                const ResizeEdge edge = CanvasResizeHit(x, y, canvas);
                if (edge != ResizeEdge::None) {
                    g.resizeEdge = (edge == ResizeEdge::Right) ? 1 : (edge == ResizeEdge::Bottom) ? 2 : 3;
                    g_resizeOrigW = g.image->width(); g_resizeOrigH = g.image->height();
                    g_resizeStartX = x; g_resizeStartY = y;
                    g.drawing = true; SetCapture(hwnd);
                    return 0;
                }
            }
            if (g_armedSticker < 0 && HitRect(ViewportRect(), x, y) && HitShapeRotateHandle(x, y)) {
                BeginShapeRotate(x, y);
                SetCapture(hwnd);
                return 0;
            }
            if (g_armedSticker < 0 && HitRect(ViewportRect(), x, y) && HitRotateHandle(x, y)) {
                if (BeginSelectionRotate(x, y)) SetCapture(hwnd);
                return 0;
            }
            const pr::Point p = ToToolPoint(x, y);
            if (p.x < 0 || p.y < 0 || p.x >= g.image->width() || p.y >= g.image->height())
                return 0;
            if (g_armedSticker >= 0) {                       // armed sticker: this click places it
                const int idx = g_armedSticker;
                g_armedSticker = -1;
                PlaceStickerAt(idx, p);
                return 0;
            }
            if (g.toolKind == PaintToolKind::CloneStamp) {
                if (wParam & MK_CONTROL) {
                    g_clone.SetSource(p);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (!g_clone.hasSource) {
                    MessageBoxW(hwnd, L"Ctrl+click the spot to copy from first.", L"Clone stamp",
                                MB_OK | MB_ICONINFORMATION);
                    return 0;
                }
            }
            // Shift / Ctrl clicks keep adding to and subtracting from a magic selection,
            // and an armed refine brush paints into the mask instead of lifting it.
            const bool magicRefine = g.toolKind == PaintToolKind::MagicSelect && g.tool &&
                dynamic_cast<MagicSelectTool*>(g.tool.get())->RefineEnabled() &&
                g.tool->HasMask();
            const pr::SelectOp op = magicRefine ? pr::SelectOp::New : SelectOpForClick();
            g_activeOp = pr::SelectOp::New;
            if (op != pr::SelectOp::New) {
                if (g_selDrag.floatingPending) CommitFloatingSelection();
                g_combineBase = CurrentSelectionMask();
                if (!g_combineBase.empty()) g_activeOp = op;
            }
            const bool magicEdit = (g.toolKind == PaintToolKind::MagicSelect &&
                                   (wParam & (MK_SHIFT | MK_CONTROL)) != 0) || magicRefine ||
                                   g_activeOp != pr::SelectOp::New;
            if (IsMovableSelectionTool() && !magicEdit && HasActiveSelection() && !SelectionIsInverted()) {
                const Rect sel = g.tool->SelectionRect();
                const int handle = HitSelectionHandle(x, y);
                if (handle != 0) {
                    // Resizing the outline reselects canvas pixels, so settle a floating object first.
                    if (g_selDrag.floatingPending) CommitFloatingSelection();
                    g_selHandle.active = true;
                    g_selHandle.handle = handle;
                    g_selHandle.original = sel;
                    g_selHandle.startX = x;
                    g_selHandle.startY = y;
                    SetCapture(hwnd);
                    return 0;
                }
                if (HitsSelectedContent(p) && (g_selDrag.floatingPending || LiftSelection(sel))) {
                    g_selDrag.active = true;
                    g_selDrag.start = p;
                    g.drawing = true;
                    SetCapture(hwnd);
                    SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
                    return 0;
                }
            }
            if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
            if (g.toolKind == PaintToolKind::Text) {
                FinishTextEditor(true);
                const int hit = g_mode == EditorMode::Advanced ? FindEditableTextLayer(p) : -1;
                if (hit >= 0) {
                    pr::TextLayerData d;
                    pr::DecodeTextLayer(g_layers.TextData(hit), d);
                    if (hit != g_layers.Active()) { g_layers.Select(hit, g.image); RebuildTool(); }
                    g_textFontFamily = d.font; g_textFontSizePx = d.heightPx; g_textAlign = d.align;
                    g_textBold = d.bold; g_textItalic = d.italic; g_textUnderline = d.underline;
                    g_textStrikeOut = d.strikeOut; g_textEffect = d.effect; g_textOpaqueBackground = d.opaqueBackground;
                    g.foreground = pr::Color{d.color};
                    g_editTextLayer = hit;
                    StartTextEditor(hwnd, pr::Point{d.x, d.y}, d.text);
                    InvalidateRect(hwnd, nullptr, TRUE);
                    return 0;
                }
                StartTextEditor(hwnd, p, L"");
                return 0;
            }
            if (!magicRefine) ResumeDrawingTool();
            if (auto* ms = dynamic_cast<MagicSelectTool*>(g.tool.get())) {
                if (ms->RefineEnabled() && ms->HasMask()) {
                    // Refine phase: Shift = Add brush, Ctrl = Remove brush,
                    // a plain press keeps the armed refine mode.
                    if (GetKeyState(VK_CONTROL) & 0x8000)
                        ms->SetRefineMode(MagicSelectTool::RefineMode::Remove);
                    else if (GetKeyState(VK_SHIFT) & 0x8000)
                        ms->SetRefineMode(MagicSelectTool::RefineMode::Add);
                } else if (g_activeOp != pr::SelectOp::New) {
                    ms->SetMode(MagicSelectTool::Mode::Replace);   // combined on mouse up
                } else {
                    ms->SetMode((GetKeyState(VK_CONTROL) & 0x8000) ? MagicSelectTool::Mode::Subtract
                                : (GetKeyState(VK_SHIFT) & 0x8000) ? MagicSelectTool::Mode::Add
                                                                   : MagicSelectTool::Mode::Replace);
                }
            }
            if (g.context) g.context->eraseToClear = Alpha(HoleColor()) == 0;
            if (g.tool) { g.tool->SetViewScale(g.zoom.factor); g.tool->OnStylusDown(p); }
            if (g.toolKind == PaintToolKind::Zoom) {
                g.zoom = g.zoom >= 8 ? pr::Zoom(1) : pr::ZoomedIn(g.zoom);
            }
            if (g.toolKind == PaintToolKind::PickColor && g.context) {
                g.foreground = g.context->foreground;
                RememberColor(g.foreground);
                RebuildTool();
            }
            g.drawing = true;
            SetCapture(hwnd);
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_MOUSEMOVE: {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            if (g_dragControl == 1) { ApplySizeSliderY(y); return 0; }
            if (g_dragControl == 2) { ApplyOpacitySliderY(y); return 0; }
            if (g_dragControl == 4) { ApplyToleranceSliderY(y); return 0; }
            if (g_dragControl == 5) { ApplyLayerOpacitySliderX(x); return 0; }  // docked layer opacity
            if (g_dragControl == 3) { ApplyZoomSliderX(x); return 0; }
            if (g_panning) {
                g_scrollX -= x - g_panLast.x;
                g_scrollY -= y - g_panLast.y;
                g_panLast = POINT{x, y};
                ClampScroll();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (g_shapeRotate.active) {
                ApplyShapeRotate(x, y, (wParam & MK_SHIFT) != 0);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (g_selRotate.active) {
                ApplySelectionRotate(x, y, (wParam & MK_SHIFT) != 0);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (g_guideDrag.active) {
                const pr::Point p = ToImagePoint(x, y);
                const RECT vp = ViewportRect();
                // Past the ruler the guide would be dropped, so show it there as removed
                const bool outside = g_guideDrag.vertical ? (x < vp.left - 12 || x > vp.right)
                                                          : (y < vp.top - 12 || y > vp.bottom);
                g_guideDrag.position = outside ? -1 : (g_guideDrag.vertical ? p.x : p.y);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (g_selHandle.active) {
                ApplySelectionHandleDrag(x, y);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (g_selDrag.active) {
                const pr::Point p = ToImagePoint(x, y);
                const int dx = p.x - g_selDrag.start.x, dy = p.y - g_selDrag.start.y;
                if (dx != 0 || dy != 0) g_selDrag.freshLift = false;
                if (!g_selDrag.freshLift) ApplySelectionDragPreview(dx, dy);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (g.drawing && g.resizeEdge != 0) {
                SetCursor(LoadCursor(nullptr, g.resizeEdge == 1 ? IDC_SIZEWE : g.resizeEdge == 2 ? IDC_SIZENS : IDC_SIZENWSE));
                return 0;
            }
            if (pr::RetouchTool::Handles(g.toolKind)) {
                g_retouchMouse = POINT{x, y};
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            UpdateHover(x, y);
            if (UpdateDocTabHover(x, y)) InvalidateRect(hwnd, nullptr, FALSE);
            int newHoverMenu = -1;
            RECT menuClient{};
            GetClientRect(hwnd, &menuClient);
            if (y < kRibbonChromeHeight) {
                for (int ti = 0; ti < 6; ++ti)
                    if (HitRect(TabRect(ti), x, y)) newHoverMenu = ti;
            }
            if (newHoverMenu != g_hoverMenu) {
                g_hoverMenu = newHoverMenu;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            if (PageFixActive()) {
                if (g_pageDrag >= 0) {
                    MovePageCorner(g_pageDrag, x, y);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                SetCursor(LoadCursor(nullptr, g_pageDrag >= 0 || HitPageCorner(x, y) >= 0 ? IDC_SIZEALL : IDC_ARROW));
                return 0;
            }
            const RECT canvas = CanvasRect();
            const pr::Point p = ToImagePoint(x, y);
            const ResizeEdge hovEdge = CanvasResizeHit(x, y, canvas);
            if (hovEdge != ResizeEdge::None) {
                SetCursor(LoadCursor(nullptr, hovEdge == ResizeEdge::Right ? IDC_SIZEWE : hovEdge == ResizeEdge::Bottom ? IDC_SIZENS : IDC_SIZENWSE));
            } else if (IsMovableSelectionTool() && (wParam & (MK_SHIFT | MK_CONTROL)) == 0 &&
                       HasActiveSelection() && !SelectionIsInverted() && HitsSelectedContent(p)) {
                SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
            } else if (HitRect(canvas, x, y)) {
                SetCursor(LoadCursor(nullptr, g.toolKind == PaintToolKind::Text ? IDC_IBEAM : IDC_CROSS));
            } else {
                SetCursor(LoadCursor(nullptr, IDC_ARROW));
            }
            if (p.x != g.cursorX || p.y != g.cursorY) {
                g.cursorX = p.x;
                g.cursorY = p.y;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            if (g.drawing && g.tool) {
                g.tool->OnStylusMove(ToToolPoint(x, y));
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            g_hoverCmd = 0;
            g_hoverMenu = -1;
            if (g_hwndTip) SendMessageW(g_hwndTip, TTM_TRACKACTIVATE, FALSE, 0);
            g_hoverShapeIdx = -1;
            g_hoverPaletteIdx = -1;
            g_hoverColor1 = g_hoverColor2 = g_hoverEditColors = false;
            g_hoverStatusPart = 0;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (g_ribbonMaxScroll > 0) {   // wheel over a wide ribbon scrolls it sideways
                POINT rp{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &rp);
                if (rp.y >= CommandBarTop() && rp.y < CommandBarTop() + kCommandBarHeight) {
                    g_ribbonScroll = std::max(0, std::min(g_ribbonMaxScroll, g_ribbonScroll + (delta > 0 ? -ui_theme::Px(120) : ui_theme::Px(120))));
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
            }
            // Advanced mode: the wheel over a right-dock section scrolls that
            // section (layers / history / effects); elsewhere it pans/zooms
            // the canvas exactly as before.
            if (DockedPanelsVisible(g_mode)) {
                POINT screen{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &screen);
                const AdvancedDockGeom dg = AdvancedDockLayout();
                const int step = delta > 0 ? -3 : 3;
                if (HitRect(dg.layersBox, screen.x, screen.y)) {
                    g_layerDockTop += step;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (HitRect(dg.historyBox, screen.x, screen.y)) {
                    g_historyDockTop += step;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (HitRect(dg.effectsBox, screen.x, screen.y)) {
                    g_effectDockTop += step;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
            }
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                POINT screen{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &screen);
                const RECT canvas = CanvasRect();
                const int imgX = (screen.x - canvas.left) / g.zoom;
                const int imgY = (screen.y - canvas.top) / g.zoom;
                const pr::Zoom oldZoom = g.zoom;
                if (delta > 0) g.zoom = pr::ZoomedIn(g.zoom);
                else if (delta < 0) g.zoom = pr::ZoomedOut(g.zoom);
                if (g.zoom != oldZoom) {
                    const RECT vp = ViewportRect();
                    g_scrollX = imgX * g.zoom - (screen.x - vp.left);
                    g_scrollY = imgY * g.zoom - (screen.y - vp.top);
                }
                ClampScroll();
                InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }
            if (GetKeyState(VK_SHIFT) & 0x8000) g_scrollX -= delta / 3;
            else g_scrollY -= delta / 3;
            ClampScroll();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MBUTTONDOWN: {   // middle drag pans with any tool
            const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (!HitRect(ViewportRect(), x, y) || GetCapture() == hwnd) return 0;
            g_panning = true;
            g_panLast = POINT{x, y};
            SetCapture(hwnd);
            SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
            return 0;
        }
        case WM_MBUTTONUP:
            if (g_panning) { g_panning = false; ReleaseCapture(); }
            return 0;
        case WM_LBUTTONUP: {
            if (g_panning) { g_panning = false; ReleaseCapture(); return 0; }
            if (g_pageDrag >= 0) { g_pageDrag = -1; ReleaseCapture(); return 0; }
            // Auto-hide: work below the open ribbon closes it, once this release is handled.
            if (g_ribbonAutoHide && g_commandBarVisible && GET_Y_LPARAM(lParam) >= CommandBarTop() + kCommandBarHeight)
                PostMessageW(hwnd, kHideRibbonMessage, 0, 0);
            if (g_shapeRotate.active) {
                g_shapeRotate.active = false;
                ReleaseCapture();
                SetTitle();
                InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }
            if (g_dragControl != 0) {
                g_dragControl = 0;
                ReleaseCapture();
                return 0;
            }
            if (g_selRotate.active) {
                g_selRotate.active = false;
                if (g_selDrag.freshLift) DropFreshLift();
                ReleaseCapture();
                SetTitle();
                InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }
            if (g_guideDrag.active) {
                std::vector<int>& list = g_guideDrag.vertical ? g_guides.vertical : g_guides.horizontal;
                pr::PlaceGuide(list, g_guideDrag.index, g_guideDrag.position,
                               g_guideDrag.vertical ? g.image->width() : g.image->height());
                g_guideDrag = GuideDrag{};
                ReleaseCapture();
                InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }
            if (g_selHandle.active) {
                g_selHandle.active = false;
                ReleaseCapture();
                InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }
            if (g_selDrag.active) {
                const pr::Point p = ToImagePoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                const int dx = p.x - g_selDrag.start.x;
                const int dy = p.y - g_selDrag.start.y;
                if (dx != 0 || dy != 0) {
                    // The object stays floating (movable, rotatable) until a click elsewhere commits it.
                    const Point at = ClampFloatPos(Point{g_selDrag.src.x + dx, g_selDrag.src.y + dy});
                    g_selDrag.src.x = at.x;
                    g_selDrag.src.y = at.y;
                    g_selDrag.freshLift = false;
                    ComposeFloat(at);
                } else if (g_selDrag.freshLift) {
                    DropFreshLift();
                } else {
                    ComposeFloat(Point{g_selDrag.src.x, g_selDrag.src.y});
                }
                g_selDrag.active = false;
                g.drawing = false;
                ReleaseCapture();
                SetTitle();
                InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }
            if (g.drawing && g.resizeEdge != 0) {
                const int dx = (GET_X_LPARAM(lParam) - g_resizeStartX) / g.zoom;
                const int dy = (GET_Y_LPARAM(lParam) - g_resizeStartY) / g.zoom;
                int nw = g_resizeOrigW, nh = g_resizeOrigH;
                if (g.resizeEdge == 1 || g.resizeEdge == 3) nw = std::max(1, g_resizeOrigW + dx);
                if (g.resizeEdge == 2 || g.resizeEdge == 3) nh = std::max(1, g_resizeOrigH + dy);
                if (nw != g.image->width() || nh != g.image->height()) {
                    const Color fill = g_transparentCanvas ? MakeColor(0, 0, 0, 0) : g.background;
                    WholeImageOperation(OperationKind::Resize, [&](Image& image) {
                        image.ResizeCanvas(Size{nw, nh}, fill);
                    });
                }
                g.resizeEdge = 0; g.drawing = false; ReleaseCapture();
                InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }
            if (g.drawing && g.tool) {
                const pr::Point p = ToToolPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                g.tool->OnStylusUp(p);
                FinishCombine();
                g.drawing = g.tool->IsDrawing();
                ReleaseCapture();
                SetTitle();
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            return 0;
        }
        case WM_RBUTTONDOWN: {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            if (y < CommandBarTop() + kCommandBarHeight) {
                if (HandleCommandBarClick(x, y, true)) return 0;
            }
            if (PageFixActive()) return 0;
            const RECT canvas = CanvasRect();
            if (x >= canvas.left && x <= canvas.right && y >= canvas.top && y <= canvas.bottom) {
                const pr::Point p = ToImagePoint(x, y);
                if (g.toolKind == PaintToolKind::Zoom) {
                    g.zoom = pr::ZoomedOut(g.zoom);
                    ClampScroll();
                    InvalidateRect(hwnd, nullptr, TRUE);
                    return 0;
                }
                if (g.toolKind == PaintToolKind::PickColor && p.x >= 0 && p.y >= 0 &&
                    p.x < g.image->width() && p.y < g.image->height()) {
                    g.background = g.image->GetPixel(p);
                    RebuildTool();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (g.toolKind == PaintToolKind::PickColor && p.x >= 0 && p.y >= 0 && p.x < g.image->width() && p.y < g.image->height()) {
                    g.background = g.image->GetPixel(p); RebuildTool(); InvalidateRect(hwnd, nullptr, TRUE); return 0;
                }
                HMENU menu = CreatePopupMenu();
                const bool hasSelection = HasActiveSelection();
                // REA: CanvasContextMenuViewModel exposes enabled/visible state
                // for Cut/Copy/Crop/CopyMerged/etc. (ev_376dbe9e...).
                AppendMenuW(menu, MF_STRING | (hasSelection && !SelectionIsInverted() ? 0 : MF_GRAYED),
                            202, L"Cut");
                AppendMenuW(menu, MF_STRING | (hasSelection && !SelectionIsInverted() ? 0 : MF_GRAYED),
                            203, L"Copy");
                AppendMenuW(menu, MF_STRING, 204, L"Paste");
                AppendMenuW(menu, MF_STRING, 207, L"Copy merged");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING | (g.stock.CanUndo() ? 0 : MF_GRAYED), 200, L"Undo");
                AppendMenuW(menu, MF_STRING | (g.stock.CanRedo() ? 0 : MF_GRAYED), 201, L"Redo");
                AppendMenuW(menu, MF_STRING, 206, L"Select All");
                AppendMenuW(menu, MF_STRING | (hasSelection ? 0 : MF_GRAYED), 208,
                            L"Invert selection");
                AppendMenuW(menu, MF_STRING | (hasSelection ? 0 : MF_GRAYED), 210, L"Delete");
                AppendMenuW(menu, MF_STRING, 205, L"Clear Image");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING | (hasSelection && !SelectionIsInverted() ? 0 : MF_GRAYED),
                            407, L"Crop");
                AppendMenuW(menu, MF_STRING, 400, L"Invert colors");
                AppendMenuW(menu, MF_STRING, 405, L"Stretch / Skew...");
                AppendMenuW(menu, MF_STRING, 406, L"Flip / Rotate...");
                POINT screen{x, y};
                ClientToScreen(hwnd, &screen);
                const int picked = PanelMenu(menu, screen.x, screen.y);
                DestroyMenu(menu);
                if (picked) PostMessageW(hwnd, WM_COMMAND, static_cast<WPARAM>(picked), 0);
            }
            return 0;
        }
        case WM_KEYDOWN: {
            if (PageFixActive() && (wParam == VK_RETURN || wParam == VK_ESCAPE)) {
                DoCommand(wParam == VK_RETURN ? 436 : 437);
                return 0;
            }
            const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (ctrl) {
                switch (wParam) {
                    // Ctrl+Shift+Z is Redo in GIMP / Photoshop / Paint.NET, Ctrl+Z stays Undo.
                    case 'Z': DoCommand((GetKeyState(VK_SHIFT) & 0x8000) ? 201 : 200); return 0;
                    case 'Y': DoCommand(201); return 0;
                    case 'X': DoCommand((GetKeyState(VK_SHIFT) & 0x8000) ? 407 : 202); return 0;
                    case 'C': DoCommand(203); return 0;
                    case 'V': DoCommand(204); return 0;
                    case 'A': DoCommand(206); return 0;
                    case 'D':
                        if (g_selDrag.floatingPending && !g_selDrag.active) CommitFloatingSelection();
                        if (g.tool) { g.tool->OnCancel(); g.drawing = false; InvalidateRect(hwnd, nullptr, TRUE); }
                        return 0;
                    case 'G': DoCommand(304); return 0;
                    case 'R': DoCommand(307); return 0;
                    case 'I': DoCommand(400); return 0;
                    case 'N': DoCommand(100); return 0;
                    case VK_TAB: SwitchDocRelative((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1); return 0;
                    case VK_F4: CloseDocTab(g_activeDoc); return 0;
                    case 'O': DoCommand(101); return 0;
                    case 'E': DoCommand(404); return 0;
                    case 'L': DoCommand(311); return 0;
                    case 'W': DoCommand(405); return 0;
                    case 'P': DoCommand(107); return 0;
                    case 'S':
                        DoCommand((GetKeyState(VK_SHIFT) & 0x8000) ? 103 : 102);
                        return 0;
                    case VK_OEM_PLUS: case VK_ADD: g.zoom = pr::ZoomedIn(g.zoom); InvalidateRect(hwnd, nullptr, TRUE); return 0;
                    case VK_OEM_MINUS: case VK_SUBTRACT: g.zoom = pr::ZoomedOut(g.zoom); InvalidateRect(hwnd, nullptr, TRUE); return 0;
                    case '0': g.zoom = 1; InvalidateRect(hwnd, nullptr, TRUE); return 0;
                    default: break;
                }
            } else if (!g_textEdit && (wParam == VK_OEM_4 || wParam == VK_OEM_6)) {
                // [ and ] step the brush thickness, as in Photoshop / GIMP / Paint.NET.
                int t = 1;
                g.attributes.GetValue(1, t);
                t = std::max(1, std::min(40, t + (wParam == VK_OEM_6 ? 1 : -1)));
                g.attributes.SetValue(1, t);
                if (g.tool) g.tool->SetThickness(static_cast<unsigned>(t));
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            } else if (!g_textEdit && wParam == 'H') {
                DoCommand(325);
                return 0;
            } else if (!g_textEdit && wParam == VK_PRIOR) {
                OpenAdjacentFile(-1);
                return 0;
            } else if (!g_textEdit && wParam == VK_NEXT) {
                OpenAdjacentFile(1);
                return 0;
            } else if (wParam == VK_F11) {
                ToggleFullScreen(hwnd);
                return 0;
            } else if (wParam == VK_ESCAPE && g_armedSticker >= 0) {
                g_armedSticker = -1; InvalidateRect(hwnd, nullptr, TRUE);
            } else if (wParam == VK_ESCAPE && g_textEdit) {
                FinishTextEditor(false);
            } else if (wParam == VK_ESCAPE && IsFullScreen()) {
                ToggleFullScreen(hwnd);
            } else if (wParam == VK_ESCAPE && g.tool) {
                g_selHandle.active = false;
                if (g_selRotate.active) { g_selRotate.active = false; ReleaseCapture(); }
                if (g_selDrag.floatingPending) {
                    CancelFloatingSelection();
                } else {
                    g.tool->OnCancel();
                    g.drawing = false;
                    InvalidateRect(hwnd, nullptr, TRUE);
                }
            } else if (wParam == VK_DELETE && g_selDrag.floatingPending && !g_selDrag.active) {
                RemoveFloatingContent();
            } else if (wParam == VK_DELETE) {
                if (HasActiveSelection()) {
                    WholeImageOperation(OperationKind::Erase, [](Image& image) { EraseSelected(image, HoleColor()); });
                } else {
                    DoCommand(205);
                }
            } else if (g.tool) {
                g.tool->OnKeyDown(static_cast<unsigned>(wParam));
                g.drawing = g.tool->IsDrawing();
                SetTitle();
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = 640;
            mmi->ptMinTrackSize.y = 420;
            return 0;
        }
        case WM_HSCROLL:
        case WM_VSCROLL: {
            SCROLLINFO si{sizeof(SCROLLINFO), SIF_ALL, 0,0,0,0,0};
            const int bar = (message == WM_HSCROLL) ? SB_HORZ : SB_VERT;
            GetScrollInfo(hwnd, bar, &si);
            int pos = si.nPos;
            switch (LOWORD(wParam)) {
                case SB_LINELEFT: pos -= 20; break;
                case SB_LINERIGHT: pos += 20; break;
                case SB_PAGELEFT: pos -= static_cast<int>(si.nPage); break;
                case SB_PAGERIGHT: pos += static_cast<int>(si.nPage); break;
                case SB_THUMBTRACK: case SB_THUMBPOSITION: pos = si.nTrackPos; break;
                default: break;
            }
            if (bar == SB_HORZ) g_scrollX = pos; else g_scrollY = pos;
            ClampScroll();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_SETTINGCHANGE:
            if (g_themeFollowsSystem && lParam && lstrcmpW(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0)
                ApplyTheme(SystemTheme());
            return DefWindowProcW(hwnd, message, wParam, lParam);
        case kHideRibbonMessage:
            if (g_ribbonAutoHide) g_commandBarVisible = false;
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        case WM_SIZE:
            ClampScroll();
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        case WM_CLOSE:
            if (g.tool) g.tool->Commit();
            if (!PromptSaveAllTabs()) return 0;
            ClearOwnRecovery({});
            KillTimer(hwnd, 7001);
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            StopPrefetch();
            if (g_canvasCache.dib) DeleteObject(g_canvasCache.dib);
            g_canvasCache.dib = nullptr;
            if (g_scaledView.dib) DeleteObject(g_scaledView.dib);
            g_scaledView.dib = nullptr;
            if (g_hwndTip) DestroyWindow(g_hwndTip);
            PostQuitMessage(0);
            return 0;
        case WM_CTLCOLOREDIT:
            if (reinterpret_cast<HWND>(lParam) == g_textEdit && g_textOpaqueBackground) {
                static HBRUSH brush = nullptr;
                static COLORREF lastColor = 0xFFFFFFFFu;
                const COLORREF bg = RGB(Red(g.background), Green(g.background), Blue(g.background));
                if (!brush || lastColor != bg) {
                    if (brush) DeleteObject(brush);
                    brush = CreateSolidBrush(bg);
                    lastColor = bg;
                }
                SetBkColor(reinterpret_cast<HDC>(wParam), bg);
                SetTextColor(reinterpret_cast<HDC>(wParam),
                             RGB(Red(g.foreground), Green(g.foreground), Blue(g.foreground)));
                return reinterpret_cast<LRESULT>(brush);
            }
            return DefWindowProcW(hwnd, message, wParam, lParam);
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

}  // namespace

const pr::LayerDoc& LayersPanelDoc() { return g_layers; }
const pr::Image& LayersPanelLiveImage() { return *g.image; }

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR cmdLine, int show) {
    // Per-monitor DPI awareness on Windows 10 1703+, with a Vista+ fallback,
    // so the Fluent chrome stays crisp on scaled displays.
    if (HMODULE user32 = LoadLibraryW(L"user32.dll")) {
        using SetDpiContextFn = BOOL(WINAPI*)(void*);
        using SetDpiAwareFn = BOOL(WINAPI*)();
        if (auto fn = reinterpret_cast<SetDpiContextFn>(
                GetProcAddress(user32, "SetProcessDpiAwarenessContext"))) {
            fn(reinterpret_cast<void*>(static_cast<INT_PTR>(-4)));  // PER_MONITOR_AWARE_V2
        } else if (auto legacy = reinterpret_cast<SetDpiAwareFn>(
                       GetProcAddress(user32, "SetProcessDPIAware"))) {
            legacy();
        }
        FreeLibrary(user32);
    }
    CoInitialize(nullptr);
    ui_theme::InitScale();
    AaStartup();
    ui_theme::g_fonts.init();
    g.attributes.Add(1, 1);    // thickness
    g.attributes.Add(2, 0.0);  // tolerance (REA attribute IDs are GAP values)
    WNDCLASSW wc{};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.lpszClassName = L"PaintRebuildWindow";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
    // Open at ~90% of the work area so the (scaled) ribbon is not squeezed.
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int kInitialWindowW = std::max(1100, std::min(1900, static_cast<int>((work.right - work.left) * 0.92)));
    const int kInitialWindowH = std::max(700, std::min(1100, static_cast<int>((work.bottom - work.top) * 0.92)));
    HWND hwnd = CreateWindowExW(0, L"PaintRebuildWindow", L"Untitled - PaintRebuild",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_HSCROLL | WS_VSCROLL,
                                CW_USEDEFAULT, CW_USEDEFAULT, kInitialWindowW, kInitialWindowH,
                                nullptr, nullptr, instance, nullptr);
    if (!hwnd) {
        ui_theme::g_fonts.cleanup();
        CoUninitialize();
        return 1;
    }
    if (cmdLine && *cmdLine) {
        std::wstring arg(cmdLine);
        while (!arg.empty() && (arg.front() == L' ' || arg.front() == L'"')) arg.erase(arg.begin());
        while (!arg.empty() && (arg.back() == L' ' || arg.back() == L'"')) arg.pop_back();
        if (!arg.empty()) OpenInTab(arg);
    }
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    ui_theme::g_fonts.cleanup();
    CoUninitialize();
    return static_cast<int>(message.wParam);
}

