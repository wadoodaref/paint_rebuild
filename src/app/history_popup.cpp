#include "history_popup.h"

#include <algorithm>

#include "ui_theme.h"

namespace pr {
namespace {

struct State {
    const std::vector<std::wstring>* entries = nullptr;
    int current = 0;
    int hover = -1;
    int result = -1;
    int top = 0;          // first visible row
    int visible = 12;     // rows shown at once
    bool done = false;
    int width = 0, height = 0, head = 0, rowH = 0, pad = 0;
};
State g_h;

int Count() { return static_cast<int>(g_h.entries->size()); }

RECT RowRect(int slot) {
    const int y = g_h.head + slot * g_h.rowH;
    return RECT{g_h.pad / 2, y, g_h.width - g_h.pad / 2, y + g_h.rowH};
}

int HitTest(int x, int y) {
    for (int slot = 0; slot < g_h.visible; ++slot) {
        const int idx = g_h.top + slot;
        if (idx >= Count()) break;
        const RECT r = RowRect(slot);
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return idx;
    }
    return -1;
}

void Paint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    HBRUSH bg = CreateSolidBrush(ui_theme::ActiveTokens().kSurfaceTop);
    FillRect(hdc, &client, bg);
    DeleteObject(bg);
    HBRUSH border = CreateSolidBrush(ui_theme::ActiveTokens().kCardBorder);
    FrameRect(hdc, &client, border);
    DeleteObject(border);
    SetBkMode(hdc, TRANSPARENT);

    SelectObject(hdc, ui_theme::g_fonts.hTitleFont);
    SetTextColor(hdc, ui_theme::ActiveTokens().kBtnCheckedBorder);
    RECT cap{g_h.pad, 0, g_h.width - g_h.pad, g_h.head};
    DrawTextW(hdc, L"History", -1, &cap, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, ui_theme::g_fonts.hRibbonFont);
    for (int slot = 0; slot < g_h.visible; ++slot) {
        const int idx = g_h.top + slot;
        if (idx >= Count()) break;
        RECT r = RowRect(slot);
        const bool isCurrent = idx == g_h.current;
        if (isCurrent || g_h.hover == idx) {
            HBRUSH fill = CreateSolidBrush(isCurrent ? ui_theme::ActiveTokens().kBtnChecked : ui_theme::ActiveTokens().kBtnHover);
            FillRect(hdc, &r, fill);
            DeleteObject(fill);
        }
        SetTextColor(hdc, idx > g_h.current ? ui_theme::ActiveTokens().kDisabledText : ui_theme::ActiveTokens().kTextPrimary);   // undone = dimmed
        RECT t = r;
        t.left += ui_theme::Px(8);
        t.right -= ui_theme::Px(8);
        DrawTextW(hdc, (*g_h.entries)[idx].c_str(), -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    if (Count() > g_h.visible) {   // slim scroll thumb
        const int trackH = g_h.visible * g_h.rowH;
        const int thumbH = std::max(ui_theme::Px(16), trackH * g_h.visible / Count());
        const int thumbY = g_h.head + (trackH - thumbH) * g_h.top / std::max(1, Count() - g_h.visible);
        RECT th{g_h.width - ui_theme::Px(5), thumbY, g_h.width - ui_theme::Px(2), thumbY + thumbH};
        HBRUSH tb = CreateSolidBrush(ui_theme::ActiveTokens().kSliderTrack);
        FillRect(hdc, &th, tb);
        DeleteObject(tb);
    }
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: Paint(hwnd); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_MOUSEMOVE: {
            const int h = HitTest(static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
            if (h != g_h.hover) { g_h.hover = h; InvalidateRect(hwnd, nullptr, FALSE); }
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&t);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (g_h.hover != -1) { g_h.hover = -1; InvalidateRect(hwnd, nullptr, FALSE); }
            return 0;
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? -3 : 3;
            g_h.top = std::max(0, std::min(std::max(0, Count() - g_h.visible), g_h.top + delta));
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONUP: {
            const int h = HitTest(static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
            if (h >= 0) { g_h.result = h; g_h.done = true; }
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) g_h.done = true;
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) g_h.done = true;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

int ShowHistoryPopup(HWND owner, POINT screenPt, const std::vector<std::wstring>& entries, int current) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"PaintRebuildHistory";
        wc.style = CS_DROPSHADOW;
        RegisterClassW(&wc);
        registered = true;
    }
    g_h = State{};
    g_h.entries = &entries;
    g_h.current = current;
    g_h.pad = ui_theme::Px(8);
    g_h.head = ui_theme::Px(30);
    g_h.rowH = ui_theme::Px(26);
    g_h.visible = std::max(1, std::min(12, Count()));
    g_h.width = ui_theme::Px(260);
    g_h.height = g_h.head + g_h.visible * g_h.rowH + g_h.pad / 2;
    // Open scrolled so the current entry is visible.
    g_h.top = std::max(0, std::min(std::max(0, Count() - g_h.visible), current - g_h.visible + 2));

    const HMONITOR mon = MonitorFromPoint(screenPt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    int x = static_cast<int>(std::min<LONG>(screenPt.x, mi.rcWork.right - g_h.width));
    int y = static_cast<int>(std::min<LONG>(screenPt.y, mi.rcWork.bottom - g_h.height));
    x = static_cast<int>(std::max<LONG>(x, mi.rcWork.left));
    y = static_cast<int>(std::max<LONG>(y, mi.rcWork.top));

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"PaintRebuildHistory", L"", WS_POPUP,
                                x, y, g_h.width, g_h.height, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) return -1;
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    MSG msg;
    while (!g_h.done && GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    DestroyWindow(hwnd);
    return g_h.result;
}

}  // namespace pr
