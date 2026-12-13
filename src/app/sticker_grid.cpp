#include "sticker_grid.h"

#include <algorithm>
#include <commctrl.h>
#include <memory>
#include <string>
#include <vector>

#include "../core/image.h"
#include "stickers.h"
#include "ui_theme.h"

#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "comctl32.lib")

namespace pr {
namespace {

// Paint 3D-style categories, in display order. Planet / Rainbow are not in the
// original four lists, so they join Nature. Indices are the sticker ids (0..31).
struct Section { const wchar_t* label; int items[12]; int count; };
constexpr Section kSections[] = {
    {L"Faces", {0, 16, 17}, 3},
    {L"Nature", {27, 10, 15, 23, 24, 5, 6, 7, 22, 18, 20}, 11},
    {L"Objects", {19, 25, 26, 21, 28, 29, 30, 31}, 8},
    {L"Symbols", {1, 2, 3, 4, 8, 9, 11, 12, 13, 14}, 10},
};

int g_opacity = 100;   // persists across openings; the caller reads/writes it via the accessors

const wchar_t kChevron[] = {0x203A, 0};
const wchar_t kCheck[] = {0x2713, 0};

struct Row { int id; std::wstring label; bool submenu; bool checked; };

// One visual row of the sticker grid: either a category header or up to `cols` stickers.
struct GridRow {
    bool header = false;
    const wchar_t* label = nullptr;
    int cells[4] = {-1, -1, -1, -1};
    int count = 0;
    int top = 0;   // y offset from the grid top (below the title)
    int h = 0;
};

struct State {
    std::vector<Row> rows;
    std::vector<HBITMAP> previews;   // premultiplied DIBs, one per built-in sticker
    std::vector<GridRow> grid;
    int posRow[kStickerCount] = {};  // sticker index -> grid row
    int posCol[kStickerCount] = {};  // sticker index -> column within the row
    int hover = -1;                  // 0..kStickerCount-1 cell, 100+ row
    int result = 0;
    bool done = false;
    POINT anchor{};
    int pad = 0, cell = 0, head = 0, rowH = 0, cols = 4, preview = 0;
    int width = 0, height = 0;
    int opacity = 100;               // slider value while the popup is open
    HWND slider = nullptr;           // opacity trackbar (child window)
    int sliderY = 0, sliderH = 0;    // strip below the text rows
    int labelW = 0, pctW = 0;        // widths of the "Opacity" label and the "%" readout
};
State g_s;

HBITMAP MakePreview(int index, int side) {
    auto img = RenderSticker(index, side);
    if (!img) return nullptr;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = side;
    bi.bmiHeader.biHeight = -side;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) return bmp;
    auto* px = static_cast<std::uint32_t*>(bits);
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            const Color c = img->GetPixel(Point{x, y});
            const unsigned a = Alpha(c);
            px[y * side + x] = (a << 24) | ((Red(c) * a / 255) << 16) | ((Green(c) * a / 255) << 8) | (Blue(c) * a / 255);
        }
    }
    return bmp;
}

void BuildGrid() {
    g_s.grid.clear();
    const int headH = ui_theme::Px(20);
    int top = 0;
    for (const Section& s : kSections) {
        GridRow hrow;
        hrow.header = true; hrow.label = s.label; hrow.top = top; hrow.h = headH;
        g_s.grid.push_back(hrow);
        top += headH;
        for (int base = 0; base < s.count; base += g_s.cols) {
            GridRow row;
            row.top = top; row.h = g_s.cell;
            row.count = std::min(g_s.cols, s.count - base);
            for (int c = 0; c < row.count; ++c) {
                const int idx = s.items[base + c];
                row.cells[c] = idx;
                g_s.posRow[idx] = static_cast<int>(g_s.grid.size());
                g_s.posCol[idx] = c;
            }
            g_s.grid.push_back(row);
            top += g_s.cell;
        }
    }
}

RECT CellRect(int i) {
    const GridRow& row = g_s.grid[g_s.posRow[i]];
    const int col = g_s.posCol[i];
    const int x = g_s.pad + col * g_s.cell, y = g_s.head + row.top;
    return RECT{x, y, x + g_s.cell, y + g_s.cell};
}
int GridHeight() {
    return g_s.grid.empty() ? 0 : g_s.grid.back().top + g_s.grid.back().h;
}
int GridBottom() { return g_s.head + GridHeight() + g_s.pad; }
int SliderTop() { return GridBottom() + static_cast<int>(g_s.rows.size()) * g_s.rowH; }
RECT RowRect(int i) {
    const int y = GridBottom() + i * g_s.rowH;
    return RECT{g_s.pad / 2, y, g_s.width - g_s.pad / 2, y + g_s.rowH};
}

int HitTest(int x, int y) {
    for (int i = 0; i < kStickerCount; ++i) {
        const RECT r = CellRect(i);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i;
    }
    for (int i = 0; i < static_cast<int>(g_s.rows.size()); ++i) {
        const RECT r = RowRect(i);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return 100 + i;
    }
    return -1;
}

void Fill(HDC hdc, const RECT& r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FillRect(hdc, &r, b);
    DeleteObject(b);
}

void Paint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    Fill(hdc, client, ui_theme::ActiveTokens().kSurfaceTop);
    HBRUSH border = CreateSolidBrush(ui_theme::ActiveTokens().kCardBorder);
    FrameRect(hdc, &client, border);
    DeleteObject(border);
    SetBkMode(hdc, TRANSPARENT);

    SelectObject(hdc, ui_theme::g_fonts.hTitleFont);
    SetTextColor(hdc, ui_theme::ActiveTokens().kBtnCheckedBorder);
    const wchar_t* title = (g_s.hover >= 0 && g_s.hover < kStickerCount) ? StickerName(g_s.hover) : L"Stickers";
    RECT cap{g_s.pad, 0, g_s.width - g_s.pad, g_s.head};
    DrawTextW(hdc, title, -1, &cap, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    HDC mem = CreateCompatibleDC(hdc);
    for (int i = 0; i < kStickerCount; ++i) {
        RECT r = CellRect(i);
        InflateRect(&r, -ui_theme::Px(2), -ui_theme::Px(2));
        if (g_s.hover == i) Fill(hdc, r, ui_theme::ActiveTokens().kBtnHover);
        if (i < static_cast<int>(g_s.previews.size()) && g_s.previews[i]) {
            HGDIOBJ old = SelectObject(mem, g_s.previews[i]);
            BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            AlphaBlend(hdc, r.left + (r.right - r.left - g_s.preview) / 2, r.top + (r.bottom - r.top - g_s.preview) / 2,
                       g_s.preview, g_s.preview, mem, 0, 0, g_s.preview, g_s.preview, bf);
            SelectObject(mem, old);
        }
    }
    DeleteDC(mem);

    SelectObject(hdc, ui_theme::g_fonts.hRibbonFont);
    SetTextColor(hdc, ui_theme::ActiveTokens().kGroupText);
    for (const GridRow& row : g_s.grid) {
        if (!row.header) continue;
        RECT t{g_s.pad, g_s.head + row.top, g_s.width - g_s.pad, g_s.head + row.top + row.h};
        DrawTextW(hdc, row.label, -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    HPEN sep = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
    HGDIOBJ oldPen = SelectObject(hdc, sep);
    MoveToEx(hdc, g_s.pad, GridBottom() - g_s.pad / 2, nullptr);
    LineTo(hdc, g_s.width - g_s.pad, GridBottom() - g_s.pad / 2);
    SelectObject(hdc, oldPen);
    DeleteObject(sep);

    SelectObject(hdc, ui_theme::g_fonts.hRibbonFont);
    SetTextColor(hdc, ui_theme::ActiveTokens().kTextPrimary);
    for (int i = 0; i < static_cast<int>(g_s.rows.size()); ++i) {
        RECT r = RowRect(i);
        if (g_s.hover == 100 + i) Fill(hdc, r, ui_theme::ActiveTokens().kBtnHover);
        RECT t = r;
        t.left += ui_theme::Px(8);
        if (g_s.rows[i].checked) {
            RECT c = t;
            DrawTextW(hdc, kCheck, -1, &c, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        t.left += ui_theme::Px(18);
        DrawTextW(hdc, g_s.rows[i].label.c_str(), -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        if (g_s.rows[i].submenu) {
            RECT a = r;
            a.right -= ui_theme::Px(8);
            DrawTextW(hdc, kChevron, -1, &a, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
    }

    // Opacity slider strip: label on the left, "%" readout on the right, trackbar between them.
    if (g_s.slider) {
        SelectObject(hdc, ui_theme::g_fonts.hRibbonFont);
        SetTextColor(hdc, ui_theme::ActiveTokens().kTextPrimary);
        RECT lab{g_s.pad, g_s.sliderY, g_s.pad + g_s.labelW, g_s.sliderY + g_s.sliderH};
        DrawTextW(hdc, L"Opacity", -1, &lab, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        wchar_t pct[8];
        swprintf(pct, 8, L"%d%%", g_s.opacity);
        RECT pr{g_s.width - g_s.pad - g_s.pctW, g_s.sliderY, g_s.width - g_s.pad, g_s.sliderY + g_s.sliderH};
        DrawTextW(hdc, pct, -1, &pr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: Paint(hwnd); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_MOUSEMOVE: {
            const int h = HitTest(static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
            if (h != g_s.hover) { g_s.hover = h; InvalidateRect(hwnd, nullptr, FALSE); }
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&t);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (g_s.hover != -1) { g_s.hover = -1; InvalidateRect(hwnd, nullptr, FALSE); }
            return 0;
        case WM_HSCROLL:   // opacity trackbar
            if (g_s.slider && reinterpret_cast<HWND>(lParam) == g_s.slider) {
                g_s.opacity = static_cast<int>(SendMessageW(g_s.slider, TBM_GETPOS, 0, 0));
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP: {
            const int h = HitTest(static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
            if (h >= 0 && h < kStickerCount) {
                g_s.result = 9540 + h;
            } else if (h >= 100) {
                g_s.result = g_s.rows[h - 100].id;
                const RECT r = RowRect(h - 100);
                POINT p{r.right, r.top};
                ClientToScreen(hwnd, &p);
                g_s.anchor = p;
            } else {
                return 0;
            }
            g_s.done = true;
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) g_s.done = true;
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) g_s.done = true;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

int ShowStickerGrid(HWND owner, POINT screenPt, int userStickerCount, int currentSize, POINT* rowAnchor) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"PaintRebuildStickerGrid";
        wc.style = CS_DROPSHADOW;
        RegisterClassW(&wc);
        registered = true;
    }
    g_s = State{};
    g_s.opacity = g_opacity;
    g_s.pad = ui_theme::Px(8);
    g_s.cell = ui_theme::Px(52);
    g_s.preview = ui_theme::Px(40);
    g_s.head = ui_theme::Px(30);
    g_s.rowH = ui_theme::Px(28);
    g_s.width = g_s.pad * 2 + g_s.cols * g_s.cell;
    g_s.sliderH = ui_theme::Px(28);
    g_s.labelW = ui_theme::Px(56);
    g_s.pctW = ui_theme::Px(36);
    BuildGrid();
    g_s.rows.push_back({kStickerGridTextures, L"Textures", true, false});
    if (userStickerCount > 0) g_s.rows.push_back({kStickerGridMine, L"My stickers", true, false});
    g_s.rows.push_back({9690, L"Create sticker from selection", false, false});
    g_s.rows.push_back({9691, L"Add sticker from file...", false, false});
    static const wchar_t* const sizeNames[3] = {L"Small size", L"Medium size", L"Large size"};
    for (int i = 0; i < 3; ++i) g_s.rows.push_back({9520 + i, sizeNames[i], false, currentSize == i});
    g_s.height = SliderTop() + g_s.sliderH + g_s.pad / 2;
    g_s.sliderY = SliderTop();
    for (int i = 0; i < kStickerCount; ++i) g_s.previews.push_back(MakePreview(i, g_s.preview));

    const HMONITOR mon = MonitorFromPoint(screenPt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    int x = static_cast<int>(std::min<LONG>(screenPt.x, mi.rcWork.right - g_s.width));
    int y = static_cast<int>(std::min<LONG>(screenPt.y, mi.rcWork.bottom - g_s.height));
    x = static_cast<int>(std::max<LONG>(x, mi.rcWork.left));
    y = static_cast<int>(std::max<LONG>(y, mi.rcWork.top));

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"PaintRebuildStickerGrid", L"", WS_POPUP | WS_CLIPCHILDREN,
                                x, y, g_s.width, g_s.height, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (hwnd) {
        INITCOMMONCONTROLSEX icc{};
        icc.dwSize = sizeof(icc);
        icc.dwICC = ICC_BAR_CLASSES;
        InitCommonControlsEx(&icc);
        g_s.slider = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                                     g_s.pad + g_s.labelW, g_s.sliderY,
                                     g_s.width - g_s.pad * 2 - g_s.labelW - g_s.pctW, g_s.sliderH,
                                     hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (g_s.slider) {
            SendMessageW(g_s.slider, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
            SendMessageW(g_s.slider, TBM_SETPOS, TRUE, g_s.opacity);
        }
        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        MSG msg;
        while (!g_s.done && GetMessageW(&msg, nullptr, 0, 0)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        DestroyWindow(hwnd);
        g_s.slider = nullptr;
    }
    for (HBITMAP b : g_s.previews) if (b) DeleteObject(b);
    g_opacity = g_s.opacity;   // keep the slider value for the next opening / the caller
    if (rowAnchor) *rowAnchor = g_s.anchor;
    return g_s.result;
}

void SetStickerGridOpacity(int percent) { g_opacity = std::max(0, std::min(100, percent)); }
int StickerGridOpacity() { return g_opacity; }

}  // namespace pr
