#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "curves_dialog.h"
#include "ui_theme.h"

namespace {

constexpr int kGraph = 256, kPad = 24, kClientW = kGraph + 2 * kPad;
constexpr int kTabBase = 50, kPreset = 60, kOriginal = 61, kReset = 62, kReadout = 63;
constexpr int kGrab = 8;

struct State {
    pr::CurveSet curves;
    int channel = 0;
    int drag = -1;              // index of the point being dragged
    int hover = -1;
    const std::function<void(const pr::CurveSet&, bool)>* preview = nullptr;
    const std::array<int, 256>* histogram = nullptr;
    bool accepted = false, running = false;
    int graphTop = 0;
};
State g_state;

std::vector<pr::CurvePoint>& Cur() { return g_state.curves.channel[g_state.channel]; }

RECT GraphRect() {
    return RECT{kPad, g_state.graphTop, kPad + kGraph, g_state.graphTop + kGraph};
}

COLORREF ChannelColor(int c) {
    switch (c) {
        case 1: return RGB(210, 40, 40);
        case 2: return RGB(40, 150, 40);
        case 3: return RGB(40, 80, 220);
        default: return pr::ui_theme::ActiveTokens().kTextPrimary;
    }
}

void Preview(HWND hwnd) {
    if (g_state.preview)
        (*g_state.preview)(g_state.curves, IsDlgButtonChecked(hwnd, kOriginal) == BST_CHECKED);
}

HWND Add(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int id, int x, int y, int w, int h) {
    static HFONT font = CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                    CLEARTYPE_QUALITY, 0, L"Segoe UI");
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, parent,
                             reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), nullptr, nullptr);
    if (c) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    pr::ui_theme::ApplyControlTheme(c);
    return c;
}

POINT ToScreen(const pr::CurvePoint& p) {
    const RECT g = GraphRect();
    return POINT{g.left + p.x, g.bottom - 1 - p.y};
}

int FindPoint(int mx, int my) {
    int best = -1;
    long bestD = static_cast<long>(kGrab) * kGrab + 1;
    auto& pts = Cur();
    for (int i = 0; i < static_cast<int>(pts.size()); ++i) {
        const POINT s = ToScreen(pts[i]);
        const long d = (s.x - mx) * (s.x - mx) + (s.y - my) * (s.y - my);
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

void SetReadout(HWND hwnd, int i) {
    wchar_t t[80];
    if (i >= 0 && i < static_cast<int>(Cur().size()))
        swprintf(t, 80, L"Point: in %d  →  out %d", Cur()[i].x, Cur()[i].y);
    else
        swprintf(t, 80, L"Click the line to add a point.");
    SetDlgItemTextW(hwnd, kReadout, t);
}

void Draw(HDC dc) {
    const RECT g = GraphRect();
    {   // graph background follows the theme (was always white)
        HBRUSH bg = CreateSolidBrush(pr::ui_theme::ActiveTokens().kSurfaceTop);
        FillRect(dc, &g, bg);
        DeleteObject(bg);
    }
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(DC_PEN));
    SetDCPenColor(dc, pr::ui_theme::ActiveTokens().kDivider);
    for (int k = 1; k < 4; ++k) {
        const int o = k * kGraph / 4;
        MoveToEx(dc, g.left + o, g.top, nullptr);
        LineTo(dc, g.left + o, g.bottom);
        MoveToEx(dc, g.left, g.top + o, nullptr);
        LineTo(dc, g.right, g.top + o);
    }
    if (g_state.histogram) {
        double peak = 1;
        for (int v : *g_state.histogram) peak = std::max(peak, std::sqrt(static_cast<double>(v)));
        SetDCPenColor(dc, pr::ui_theme::ActiveTokens().kBtnActive);
        for (int x = 0; x < kGraph; ++x) {
            const int h = static_cast<int>(std::sqrt(static_cast<double>((*g_state.histogram)[x])) / peak * (kGraph - 8));
            MoveToEx(dc, g.left + x, g.bottom - 1, nullptr);
            LineTo(dc, g.left + x, g.bottom - 1 - h);
        }
    }
    SetDCPenColor(dc, pr::ui_theme::ActiveTokens().kSwatchOutline);   // the "no change" diagonal
    MoveToEx(dc, g.left, g.bottom - 1, nullptr);
    LineTo(dc, g.right, g.top);

    std::uint8_t lut[256];
    pr::BuildCurveLut(Cur(), lut);
    HPEN pen = CreatePen(PS_SOLID, 2, ChannelColor(g_state.channel));
    SelectObject(dc, pen);
    for (int x = 0; x < 256; ++x) {
        const int y = g.bottom - 1 - lut[x];
        if (x == 0) MoveToEx(dc, g.left, y, nullptr);
        else LineTo(dc, g.left + x, y);
    }
    SelectObject(dc, GetStockObject(DC_PEN));
    DeleteObject(pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(DC_BRUSH));
    SetDCPenColor(dc, RGB(0, 0, 0));
    for (int i = 0; i < static_cast<int>(Cur().size()); ++i) {
        const POINT s = ToScreen(Cur()[i]);
        const bool active = i == g_state.drag || i == g_state.hover;
        SetDCBrushColor(dc, active ? ChannelColor(g_state.channel) : RGB(255, 255, 255));
        Rectangle(dc, s.x - 4, s.y - 4, s.x + 5, s.y + 5);
    }
    SelectObject(dc, oldBrush);
    SetDCPenColor(dc, pr::ui_theme::ActiveTokens().kGroupText);
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, g.left - 1, g.top - 1, g.right + 1, g.bottom + 1);
    SelectObject(dc, oldPen);
}

void Remove(HWND hwnd, int i) {
    if (i <= 0 || i >= static_cast<int>(Cur().size()) - 1) return;   // the two ends stay
    Cur().erase(Cur().begin() + i);
    g_state.hover = g_state.drag = -1;
    SetReadout(hwnd, -1);
    InvalidateRect(hwnd, nullptr, FALSE);
    Preview(hwnd);
}

void MoveDragged(HWND hwnd, int mx, int my) {
    auto& pts = Cur();
    const int i = g_state.drag;
    if (i < 0 || i >= static_cast<int>(pts.size())) return;
    const RECT g = GraphRect();
    const int y = std::max(0, std::min(255, static_cast<int>(g.bottom) - 1 - my));
    int x = pts[i].x;
    if (i > 0 && i + 1 < static_cast<int>(pts.size()))
        x = std::max(pts[i - 1].x + 1, std::min(pts[i + 1].x - 1, mx - static_cast<int>(g.left)));
    if (x == pts[i].x && y == pts[i].y) return;
    pts[i].x = x;
    pts[i].y = y;
    SetReadout(hwnd, i);
    InvalidateRect(hwnd, nullptr, FALSE);
    Preview(hwnd);
}

LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE: {
            static const wchar_t* const names[4] = {L"All colours", L"Red", L"Green", L"Blue"};
            const int widths[4] = {92, 56, 62, 56};
            int x = kPad;
            for (int c = 0; c < 4; ++c) {
                Add(hwnd, L"Button", names[c], BS_AUTORADIOBUTTON | WS_TABSTOP | (c == 0 ? WS_GROUP : 0),
                    kTabBase + c, x, 10, widths[c], 20);
                x += widths[c];
            }
            CheckRadioButton(hwnd, kTabBase, kTabBase + 3, kTabBase);
            int y = g_state.graphTop + kGraph + 8;
            Add(hwnd, L"Static", L"", 0, kReadout, kPad, y, kGraph, 18);
            SetReadout(hwnd, -1);
            y += 20;
            Add(hwnd, L"Static", L"Drag a point to bend the line. Right-click a point to remove it.", 0, 0, kPad, y, kGraph, 32);
            y += 38;
            Add(hwnd, L"Static", L"Quick fix:", 0, 0, kPad, y + 3, 62, 18);
            HWND combo = Add(hwnd, L"ComboBox", nullptr, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, kPreset,
                             kPad + 66, y, kGraph - 66, 240);
            SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Choose..."));
            for (const pr::CurvePreset& p : pr::CurvePresets()) {
                wchar_t name[48];
                MultiByteToWideChar(CP_UTF8, 0, p.name, -1, name, 48);
                SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
            }
            SendMessageW(combo, CB_SETCURSEL, 0, 0);
            y += 32;
            Add(hwnd, L"Button", L"Show original", BS_AUTOCHECKBOX | WS_TABSTOP, kOriginal, kPad, y, 120, 20);
            Add(hwnd, L"Button", L"Reset", BS_PUSHBUTTON | WS_TABSTOP, kReset, kPad + kGraph - 80, y - 2, 80, 24);
            y += 34;
            Add(hwnd, L"Button", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK, kPad + kGraph - 170, y, 80, 24);
            Add(hwnd, L"Button", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, IDCANCEL, kPad + kGraph - 80, y, 80, 24);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            Draw(dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            const int mx = static_cast<short>(LOWORD(lParam)), my = static_cast<short>(HIWORD(lParam));
            const RECT g = GraphRect();
            if (mx < g.left - kGrab || mx > g.right + kGrab || my < g.top - kGrab || my > g.bottom + kGrab) return 0;
            int i = FindPoint(mx, my);
            if (i < 0 && static_cast<int>(Cur().size()) < pr::kCurveMaxInner + 2) {
                const int x = mx - static_cast<int>(g.left);
                auto& pts = Cur();
                if (x > 0 && x < 255) {
                    size_t at = 1;
                    while (at < pts.size() && pts[at].x < x) ++at;
                    if (at < pts.size() && pts[at].x != x) {   // a free column
                        pts.insert(pts.begin() + at, pr::CurvePoint{x, std::max(0, std::min(255, static_cast<int>(g.bottom) - 1 - my))});
                        i = static_cast<int>(at);
                        Preview(hwnd);
                    }
                }
            }
            if (i >= 0) {
                g_state.drag = i;
                SetCapture(hwnd);
                SetReadout(hwnd, i);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            const int mx = static_cast<short>(LOWORD(lParam)), my = static_cast<short>(HIWORD(lParam));
            if (g_state.drag >= 0) {
                MoveDragged(hwnd, mx, my);
            } else {
                const int h = FindPoint(mx, my);
                if (h != g_state.hover) {
                    g_state.hover = h;
                    SetReadout(hwnd, h);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (g_state.drag >= 0) {
                g_state.drag = -1;
                ReleaseCapture();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_RBUTTONDOWN:
            Remove(hwnd, FindPoint(static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))));
            return 0;
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            if (id >= kTabBase && id < kTabBase + 4) {
                g_state.channel = id - kTabBase;
                g_state.hover = g_state.drag = -1;
                SetReadout(hwnd, -1);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (id == kOriginal) { Preview(hwnd); return 0; }
            if (id == kPreset && HIWORD(wParam) == CBN_SELCHANGE) {
                const int sel = static_cast<int>(SendMessageW(reinterpret_cast<HWND>(lParam), CB_GETCURSEL, 0, 0));
                if (sel >= 1 && sel <= static_cast<int>(pr::CurvePresets().size()))
                    g_state.curves = pr::CurvePresets()[sel - 1].curves;
                SendMessageW(reinterpret_cast<HWND>(lParam), CB_SETCURSEL, 0, 0);
                g_state.hover = g_state.drag = -1;
                CheckDlgButton(hwnd, kOriginal, BST_UNCHECKED);
                InvalidateRect(hwnd, nullptr, FALSE);
                Preview(hwnd);
                return 0;
            }
            if (id == kReset) {
                g_state.curves.Reset();
                g_state.hover = g_state.drag = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
                Preview(hwnd);
                return 0;
            }
            if (id == IDOK || id == IDCANCEL) {
                g_state.accepted = id == IDOK;
                g_state.running = false;
                DestroyWindow(hwnd);
            }
            return 0;
        }
        case WM_ERASEBKGND: {
            RECT rc;
            GetClientRect(hwnd, &rc);
            FillRect(reinterpret_cast<HDC>(wParam), &rc, pr::ui_theme::ThemeBrush());
            return 1;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT: {
            const HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, pr::ui_theme::ActiveTokens().kTextPrimary);
            SetBkMode(dc, TRANSPARENT);
            return reinterpret_cast<LRESULT>(pr::ui_theme::ThemeBrush());
        }
        case WM_CLOSE:
            g_state.running = false;
            DestroyWindow(hwnd);
            return 0;
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

}  // namespace

bool ShowCurvesDialog(HWND owner, pr::CurveSet& result,
                      const std::function<void(const pr::CurveSet&, bool)>& preview,
                      const std::array<int, 256>* histogram) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandle(nullptr);
        wc.lpszClassName = L"PaintRebuildCurves";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        RegisterClassW(&wc);
        registered = true;
    }
    g_state = State{};
    g_state.preview = &preview;
    g_state.histogram = histogram;
    g_state.running = true;
    g_state.graphTop = 40;
    result.Reset();

    RECT frame{0, 0, kClientW, g_state.graphTop + kGraph + 8 + 20 + 38 + 32 + 34 + 24 + 14};
    AdjustWindowRectEx(&frame, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    const int w = frame.right - frame.left, h = frame.bottom - frame.top;
    RECT o{};
    GetWindowRect(owner, &o);   // lower right of the editor so the picture stays in view
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"PaintRebuildCurves", L"Curves",
                                WS_POPUP | WS_CAPTION | WS_SYSMENU, std::max<int>(o.left, o.right - w - 24),
                                std::max<int>(o.top, o.bottom - h - 48), w, h, owner, nullptr,
                                GetModuleHandle(nullptr), nullptr);
    if (!hwnd) return false;
    pr::ui_theme::ApplyDialogChrome(hwnd);
    EnableWindow(owner, FALSE);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    MSG message;
    while (g_state.running && GetMessageW(&message, nullptr, 0, 0)) {
        if (!IsDialogMessageW(hwnd, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    result = g_state.curves;
    return g_state.accepted;
}
