#include "icon_menu.h"

#include <algorithm>
#include <string>
#include <vector>

#include "icons.h"
#include "ui_theme.h"

namespace pr {
namespace {

struct Entry {
    UINT id = 0;
    std::wstring label, shortcut;
    const char* icon = nullptr;
    HBITMAP thumb = nullptr;
    bool separator = false, checked = false, disabled = false;
    HMENU sub = nullptr;
};

struct State {
    std::vector<Entry> items;
    int hover = -1, result = -1, top = 0, width = 0, height = 0, pad = 0, rowH = 0, sepH = 0;
    int contentH = 0;
    bool done = false;
    POINT anchor{};
    HFONT font = nullptr;
};
State* g_m = nullptr;

int RowTop(const State& s, int i) {
    int y = s.pad - s.top;
    for (int k = 0; k < i; ++k) y += s.items[k].separator ? s.sepH : s.rowH;
    return y;
}
int HitTest(const State& s, int x, int y) {
    if (x < 0 || x >= s.width) return -1;
    for (int i = 0; i < static_cast<int>(s.items.size()); ++i) {
        if (s.items[i].separator) continue;
        const int t = RowTop(s, i);
        if (y >= t && y < t + s.rowH) return i;
    }
    return -1;
}

void Collect(HMENU menu, const IconMenuResolver& r, std::vector<Entry>& out) {
    const int n = GetMenuItemCount(menu);
    for (int i = 0; i < n; ++i) {
        wchar_t text[256] = {};
        MENUITEMINFOW mi{};
        mi.cbSize = sizeof(mi);
        mi.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_SUBMENU | MIIM_STRING | MIIM_DATA;
        mi.dwTypeData = text;
        mi.cch = 255;
        if (!GetMenuItemInfoW(menu, i, TRUE, &mi)) continue;
        Entry e;
        if (mi.fType & MFT_SEPARATOR) { e.separator = true; out.push_back(e); continue; }
        e.id = mi.wID;
        e.sub = mi.hSubMenu;
        e.checked = (mi.fState & MFS_CHECKED) != 0;
        e.disabled = (mi.fState & (MFS_DISABLED | MFS_GRAYED)) != 0;
        std::wstring label;
        if ((mi.fType & MFT_OWNERDRAW) && r.decodeOwnerDraw) {
            const wchar_t* l = L""; const char* ic = nullptr;
            if (r.decodeOwnerDraw(mi.dwItemData, &l, &ic)) { label = l; e.icon = ic; }
        } else {
            label = text;
        }
        const size_t tab = label.find(L'\t');
        if (tab != std::wstring::npos) { e.shortcut = label.substr(tab + 1); label.resize(tab); }
        std::wstring clean;   // drop mnemonic ampersands ("&&" stays one)
        for (size_t k = 0; k < label.size(); ++k) {
            if (label[k] == L'&') { if (k + 1 < label.size() && label[k + 1] == L'&') { clean += L'&'; ++k; } continue; }
            clean += label[k];
        }
        e.label = clean;
        if (r.thumbForId && !e.sub) e.thumb = r.thumbForId(e.id, ui_theme::Px(24));
        // A sub-menu row has no command of its own: it borrows its first entry's icon.
        if (!e.icon && r.iconForId) e.icon = r.iconForId(e.sub ? GetMenuItemID(e.sub, 0) : e.id);
        out.push_back(e);
    }
}

void Paint(HWND hwnd) {
    State& s = *g_m;
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    HBRUSH bg = CreateSolidBrush(ui_theme::ActiveTokens().kSurfaceTop);
    FillRect(hdc, &client, bg);
    DeleteObject(bg);
    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, s.font);
    const int isz = ui_theme::Px(24);
    for (int i = 0; i < static_cast<int>(s.items.size()); ++i) {
        const Entry& e = s.items[i];
        const int t = RowTop(s, i);
        if (e.separator) {
            HPEN p = CreatePen(PS_SOLID, 1, ui_theme::ActiveTokens().kDivider);
            HGDIOBJ old = SelectObject(hdc, p);
            MoveToEx(hdc, s.pad * 2, t + s.sepH / 2, nullptr);
            LineTo(hdc, s.width - s.pad * 2, t + s.sepH / 2);
            SelectObject(hdc, old);
            DeleteObject(p);
            continue;
        }
        if (t + s.rowH <= 0 || t >= s.height) continue;
        RECT r{s.pad, t + ui_theme::Px(1), s.width - s.pad, t + s.rowH - ui_theme::Px(1)};
        const bool hot = s.hover == i && !e.disabled;
        if (hot || e.checked) {   // button look: filled rounded plate, accent edge when checked
            HBRUSH f = CreateSolidBrush(e.checked ? ui_theme::ActiveTokens().kBtnChecked : ui_theme::ActiveTokens().kBtnHover);
            HPEN p = CreatePen(PS_SOLID, 1, e.checked ? ui_theme::ActiveTokens().kBtnCheckedBorder : ui_theme::ActiveTokens().kBtnActive);
            HGDIOBJ of = SelectObject(hdc, f), op = SelectObject(hdc, p);
            RoundRect(hdc, r.left, r.top, r.right, r.bottom, ui_theme::Px(8), ui_theme::Px(8));
            SelectObject(hdc, of); SelectObject(hdc, op);
            DeleteObject(f); DeleteObject(p);
        }
        if (e.thumb) {
            HDC mem = CreateCompatibleDC(hdc);
            HGDIOBJ ob = SelectObject(mem, e.thumb);
            BitBlt(hdc, r.left + ui_theme::Px(8), r.top + (r.bottom - r.top - isz) / 2, isz, isz, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteDC(mem);
        } else if (e.icon) DrawIconAtSize(hdc, e.icon, r.left + ui_theme::Px(8), r.top + (r.bottom - r.top - isz) / 2, isz);
        SetTextColor(hdc, e.disabled ? ui_theme::ActiveTokens().kDisabledText : ui_theme::ActiveTokens().kTextPrimary);
        RECT tr{r.left + ui_theme::Px(8) + isz + ui_theme::Px(10), r.top, r.right - ui_theme::Px(8), r.bottom};
        if (e.sub) {
            RECT a = tr;
            DrawTextW(hdc, L"›", -1, &a, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            tr.right -= ui_theme::Px(16);
        } else if (!e.shortcut.empty()) {
            SetTextColor(hdc, ui_theme::ActiveTokens().kGroupText);
            RECT a = tr;
            DrawTextW(hdc, e.shortcut.c_str(), -1, &a, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            SetTextColor(hdc, e.disabled ? ui_theme::ActiveTokens().kDisabledText : ui_theme::ActiveTokens().kTextPrimary);
            SIZE sz{};
            GetTextExtentPoint32W(hdc, e.shortcut.c_str(), static_cast<int>(e.shortcut.size()), &sz);
            tr.right -= sz.cx + ui_theme::Px(12);
        }
        // File paths (recent files) are shortened in the middle so the file name stays readable.
        const UINT cut = e.label.find(L":\\") != std::wstring::npos || e.label.find(L"\\\\") != std::wstring::npos
                             ? DT_PATH_ELLIPSIS
                             : DT_END_ELLIPSIS;
        DrawTextW(hdc, e.label.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | cut);
    }
    HBRUSH border = CreateSolidBrush(ui_theme::ActiveTokens().kCardBorder);
    FrameRect(hdc, &client, border);
    DeleteObject(border);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    State* s = g_m;
    switch (msg) {
        case WM_PAINT: Paint(hwnd); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_MOUSEMOVE: {
            const int h = HitTest(*s, static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
            if (h != s->hover) { s->hover = h; InvalidateRect(hwnd, nullptr, FALSE); }
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&t);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (s->hover != -1) { s->hover = -1; InvalidateRect(hwnd, nullptr, FALSE); }
            return 0;
        case WM_MOUSEWHEEL: {
            const int maxTop = std::max(0, s->contentH - s->height);
            s->top = std::max(0, std::min(maxTop, s->top + (GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? -s->rowH : s->rowH)));
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONUP: {
            const int h = HitTest(*s, static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
            if (h >= 0 && !s->items[h].disabled) {
                s->result = h;
                POINT p{s->width, RowTop(*s, h)};
                ClientToScreen(hwnd, &p);
                s->anchor = p;
                s->done = true;
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) s->done = true;
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) s->done = true;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

int ShowIconMenu(HWND owner, POINT screenPt, HMENU menu, const IconMenuResolver& resolver) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"PaintRebuildIconMenu";
        wc.style = CS_DROPSHADOW;
        RegisterClassW(&wc);
        registered = true;
    }
    State s;
    Collect(menu, resolver, s.items);
    if (s.items.empty()) return 0;
    s.font = ui_theme::g_fonts.hRibbonFont;
    s.pad = ui_theme::Px(6);
    s.rowH = ui_theme::Px(38);
    s.sepH = ui_theme::Px(9);

    HDC dc = GetDC(nullptr);
    HGDIOBJ of = SelectObject(dc, s.font);
    int maxText = 0;
    for (const Entry& e : s.items) {
        SIZE a{}, b{};
        GetTextExtentPoint32W(dc, e.label.c_str(), static_cast<int>(e.label.size()), &a);
        GetTextExtentPoint32W(dc, e.shortcut.c_str(), static_cast<int>(e.shortcut.size()), &b);
        maxText = std::max<int>(maxText, a.cx + (b.cx ? b.cx + ui_theme::Px(24) : 0));
    }
    SelectObject(dc, of);
    ReleaseDC(nullptr, dc);
    s.width = std::min(ui_theme::Px(440),
                       std::max(ui_theme::Px(200), s.pad * 2 + ui_theme::Px(8 + 24 + 10 + 24) + maxText));

    const HMONITOR mon = MonitorFromPoint(screenPt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    auto measure = [&]() {
        s.contentH = s.pad * 2;
        for (const Entry& e : s.items) s.contentH += e.separator ? s.sepH : s.rowH;
    };
    measure();
    if (s.contentH > mi.rcWork.bottom - mi.rcWork.top - ui_theme::Px(8)) {   // long list: tighter rows
        s.rowH = ui_theme::Px(30);
        s.sepH = ui_theme::Px(7);
        measure();
    }
    s.height = std::min<int>(s.contentH, mi.rcWork.bottom - mi.rcWork.top - ui_theme::Px(8));
    int x = static_cast<int>(std::min<LONG>(screenPt.x, mi.rcWork.right - s.width));
    int y = static_cast<int>(std::min<LONG>(screenPt.y, mi.rcWork.bottom - s.height));
    x = static_cast<int>(std::max<LONG>(x, mi.rcWork.left));
    y = static_cast<int>(std::max<LONG>(y, mi.rcWork.top));

    State* prev = g_m;
    g_m = &s;
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"PaintRebuildIconMenu", L"", WS_POPUP,
                                x, y, s.width, s.height, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) { g_m = prev; return 0; }
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    MSG msg;
    while (!s.done && GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    DestroyWindow(hwnd);
    g_m = prev;
    if (s.result < 0) return 0;
    const Entry& chosen = s.items[s.result];
    if (chosen.sub) {   // open the sub-menu panel beside the clicked row
        POINT p = s.anchor;
        return ShowIconMenu(owner, p, chosen.sub, resolver);
    }
    return static_cast<int>(chosen.id);
}

}  // namespace pr
