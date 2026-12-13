#include "brush_grid.h"

#include <algorithm>
#include <string>
#include <vector>

#include "icons.h"
#include "ui_theme.h"

namespace pr {
namespace {

struct Cell { int id; const char* icon; const wchar_t* label; };
const Cell kBrushes[11] = {
    {701, "brush_32.png", L"Brush"},
    {711, "calligraphy_32.png", L"Calligraphy brush"},
    {703, "p3d_calligraphy.png", L"Calligraphy pen"},
    {702, "airbrush_32.png", L"Airbrush"},
    {704, "p3d_oil.png", L"Oil brush"},
    {705, "p3d_watercolor.png", L"Watercolour"},
    {706, "p3d_marker.png", L"Marker"},
    {707, "p3d_crayon.png", L"Crayon"},
    {708, "p3d_pencil.png", L"Natural pencil"},
    {709, "p3d_spray.png", L"Spray can"},
    {710, "p3d_pixelpen.png", L"Pixel pen"},
};
const wchar_t kChevron[] = {0x203A, 0};   // single right-pointing angle quotation mark
struct Row { int id; const wchar_t* label; bool submenu; };
const Row kRows[4] = {
    {kBrushGridTextureBrush, L"Texture brush", true},
    {kBrushGridTextureFill, L"Fill with texture", true},
    {9610, L"Picture stamp from file...", false},
    {9611, L"Picture stamp from selection", false},
};

struct State {
    int current = 0;
    int hover = -1;      // 0-10 brush cell, 100+ text row
    int result = 0;
    bool done = false;
    POINT anchor{};
    int pad = 0, cell = 0, head = 0, rowH = 0, cols = 6;   // layout in device pixels
    int width = 0, height = 0;
};
State g_s;

RECT CellRect(int i) {
    const int col = i % g_s.cols, row = i / g_s.cols;
    const int x = g_s.pad + col * g_s.cell, y = g_s.head + row * g_s.cell;
    return RECT{x, y, x + g_s.cell, y + g_s.cell};
}
int GridBottom() { return g_s.head + 2 * g_s.cell + g_s.pad; }
RECT RowRect(int i) {
    const int y = GridBottom() + i * g_s.rowH;
    return RECT{g_s.pad / 2, y, g_s.width - g_s.pad / 2, y + g_s.rowH};
}

int HitTest(int x, int y) {
    for (int i = 0; i < 11; ++i) {
        const RECT r = CellRect(i);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i;
    }
    for (int i = 0; i < 4; ++i) {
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

    // Caption: the hovered brush's name, else the selected one (like Paint 3D's panel title).
    const wchar_t* title = L"Brushes";
    const int shown = g_s.hover >= 0 && g_s.hover < 11 ? g_s.hover : -1;
    for (int i = 0; i < 11; ++i)
        if (shown == i || (shown < 0 && kBrushes[i].id == g_s.current)) title = kBrushes[i].label;
    SelectObject(hdc, ui_theme::g_fonts.hTitleFont);
    SetTextColor(hdc, ui_theme::ActiveTokens().kBtnCheckedBorder);
    RECT cap{g_s.pad, 0, g_s.width - g_s.pad, g_s.head};
    DrawTextW(hdc, title, -1, &cap, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    for (int i = 0; i < 11; ++i) {
        RECT r = CellRect(i);
        InflateRect(&r, -ui_theme::Px(2), -ui_theme::Px(2));
        const bool selected = kBrushes[i].id == g_s.current;
        if (selected || g_s.hover == i) {
            Fill(hdc, r, selected ? ui_theme::ActiveTokens().kBtnChecked : ui_theme::ActiveTokens().kBtnHover);
            if (selected) {
                HBRUSH edge = CreateSolidBrush(ui_theme::ActiveTokens().kBtnCheckedBorder);
                FrameRect(hdc, &r, edge);
                DeleteObject(edge);
            }
        }
        const int isz = ui_theme::Px(32);
        DrawIconAtSize(hdc, kBrushes[i].icon, r.left + (r.right - r.left - isz) / 2,
                       r.top + (r.bottom - r.top - isz) / 2, isz);
    }

    HPEN sep = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
    HGDIOBJ oldPen = SelectObject(hdc, sep);
    MoveToEx(hdc, g_s.pad, GridBottom() - g_s.pad / 2, nullptr);
    LineTo(hdc, g_s.width - g_s.pad, GridBottom() - g_s.pad / 2);
    SelectObject(hdc, oldPen);
    DeleteObject(sep);

    SelectObject(hdc, ui_theme::g_fonts.hRibbonFont);
    SetTextColor(hdc, ui_theme::ActiveTokens().kTextPrimary);
    for (int i = 0; i < 4; ++i) {
        RECT r = RowRect(i);
        if (g_s.hover == 100 + i) Fill(hdc, r, ui_theme::ActiveTokens().kBtnHover);
        RECT t = r;
        t.left += ui_theme::Px(8);
        DrawTextW(hdc, kRows[i].label, -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        if (kRows[i].submenu) {
            RECT a = r;
            a.right -= ui_theme::Px(8);
            DrawTextW(hdc, kChevron, -1, &a, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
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
        case WM_LBUTTONUP: {
            const int h = HitTest(static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
            if (h >= 0 && h < 11) {
                g_s.result = kBrushes[h].id;
            } else if (h >= 100) {
                g_s.result = kRows[h - 100].id;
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

int ShowBrushGrid(HWND owner, POINT screenPt, int currentId, POINT* rowAnchor) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"PaintRebuildBrushGrid";
        wc.style = CS_DROPSHADOW;
        RegisterClassW(&wc);
        registered = true;
    }
    g_s = State{};
    g_s.current = currentId;
    g_s.pad = ui_theme::Px(8);
    g_s.cell = ui_theme::Px(48);
    g_s.head = ui_theme::Px(30);
    g_s.rowH = ui_theme::Px(28);
    g_s.width = g_s.pad * 2 + g_s.cols * g_s.cell;
    g_s.height = GridBottom() + 4 * g_s.rowH + g_s.pad / 2;

    // Keep the popup on the monitor.
    const HMONITOR mon = MonitorFromPoint(screenPt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    int x = static_cast<int>(std::min<LONG>(screenPt.x, mi.rcWork.right - g_s.width));
    int y = static_cast<int>(std::min<LONG>(screenPt.y, mi.rcWork.bottom - g_s.height));
    x = static_cast<int>(std::max<LONG>(x, mi.rcWork.left));
    y = static_cast<int>(std::max<LONG>(y, mi.rcWork.top));

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"PaintRebuildBrushGrid", L"", WS_POPUP,
                                x, y, g_s.width, g_s.height, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) return 0;
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    MSG msg;
    while (!g_s.done && GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    DestroyWindow(hwnd);
    if (rowAnchor) *rowAnchor = g_s.anchor;
    return g_s.result;
}

}  // namespace pr
