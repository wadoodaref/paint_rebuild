#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cwchar>

#include "photo_dialog.h"
#include "ui_theme.h"

namespace {

constexpr int kWidth = 380, kRow = 30, kHistogramHeight = 90;
constexpr int kBar = 40, kValue = 60, kOriginal = 80, kReset = 81;

struct State {
    const std::vector<PhotoSlider>* sliders = nullptr;
    std::vector<int> values;
    const std::function<void(const std::vector<int>&, bool)>* preview = nullptr;
    const std::array<int, 256>* histogram = nullptr;
    bool accepted = false, running = false;
};
State g_state;

void ShowRow(HWND hwnd, int i) {
    const PhotoSlider& s = (*g_state.sliders)[i];
    SCROLLINFO si{sizeof(si), SIF_POS, 0, 0, 0, g_state.values[i], 0};
    SetScrollInfo(GetDlgItem(hwnd, kBar + i), SB_CTL, &si, TRUE);
    wchar_t text[24];
    if (s.divisor == 100) swprintf(text, 24, L"%.2f", g_state.values[i] / 100.0);
    else if (s.divisor == 10) swprintf(text, 24, L"%.1f", g_state.values[i] / 10.0);
    else swprintf(text, 24, L"%d", g_state.values[i]);
    SetDlgItemTextW(hwnd, kValue + i, text);
}

void Preview(HWND hwnd) {
    if (g_state.preview)
        (*g_state.preview)(g_state.values, IsDlgButtonChecked(hwnd, kOriginal) == BST_CHECKED);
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

int Top() { return g_state.histogram ? kHistogramHeight + 24 : 16; }

void DrawHistogram(HDC dc) {
    if (!g_state.histogram) return;
    const RECT box{16, 12, kWidth - 16, 12 + kHistogramHeight};
    const auto& tokens = pr::ui_theme::ActiveTokens();
    const bool dark = pr::ui_theme::CurrentTheme() == pr::ui_theme::Theme::Dark;
    HBRUSH bg = CreateSolidBrush(dark ? tokens.kSurfaceTop : RGB(255, 255, 255));
    FillRect(dc, &box, bg);
    DeleteObject(bg);
    // square-root height so a big flat background does not hide everything else
    double peak = 1;
    for (int v : *g_state.histogram) peak = std::max(peak, std::sqrt(static_cast<double>(v)));
    const int width = box.right - box.left;
    HGDIOBJ old = SelectObject(dc, GetStockObject(DC_PEN));
    SetDCPenColor(dc, dark ? tokens.kBtnCheckedBorder : RGB(80, 80, 80));
    for (int x = 0; x < width; ++x) {
        const int h = static_cast<int>(std::sqrt(static_cast<double>((*g_state.histogram)[x * 256 / width])) /
                                       peak * (kHistogramHeight - 4));
        MoveToEx(dc, box.left + x, box.bottom - 1, nullptr);
        LineTo(dc, box.left + x, box.bottom - 1 - h);
    }
    SelectObject(dc, old);
}

LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE: {
            const int count = static_cast<int>(g_state.sliders->size());
            for (int i = 0; i < count; ++i) {
                const PhotoSlider& s = (*g_state.sliders)[i];
                const int y = Top() + i * kRow;
                Add(hwnd, L"Static", s.name, 0, 0, 16, y + 2, 90, 18);
                Add(hwnd, L"ScrollBar", nullptr, SBS_HORZ | WS_TABSTOP, kBar + i, 112, y, 200, 18);
                Add(hwnd, L"Static", L"", SS_RIGHT, kValue + i, 318, y + 2, 46, 18);
                SCROLLINFO si{sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS, s.low, s.high, 1, g_state.values[i], 0};
                SetScrollInfo(GetDlgItem(hwnd, kBar + i), SB_CTL, &si, TRUE);
                ShowRow(hwnd, i);
            }
            const int y = Top() + count * kRow + 4;
            Add(hwnd, L"Button", L"Show original", BS_AUTOCHECKBOX | WS_TABSTOP, kOriginal, 16, y, 120, 20);
            Add(hwnd, L"Button", L"Reset", BS_PUSHBUTTON | WS_TABSTOP, kReset, 16, y + 30, 80, 24);
            Add(hwnd, L"Button", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK, 196, y + 30, 80, 24);
            Add(hwnd, L"Button", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, IDCANCEL, 284, y + 30, 80, 24);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            DrawHistogram(BeginPaint(hwnd, &ps));
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_PRINTCLIENT:
            DrawHistogram(reinterpret_cast<HDC>(wParam));
            return 0;
        case WM_HSCROLL: {
            const HWND bar = reinterpret_cast<HWND>(lParam);
            const int i = GetDlgCtrlID(bar) - kBar;
            if (i < 0 || i >= static_cast<int>(g_state.sliders->size())) return 0;
            const PhotoSlider& s = (*g_state.sliders)[i];
            SCROLLINFO si{sizeof(si), SIF_ALL, 0, 0, 0, 0, 0};
            GetScrollInfo(bar, SB_CTL, &si);
            int pos = g_state.values[i];
            switch (LOWORD(wParam)) {
                case SB_LINELEFT: pos -= 1; break;
                case SB_LINERIGHT: pos += 1; break;
                case SB_PAGELEFT: pos -= 10; break;
                case SB_PAGERIGHT: pos += 10; break;
                case SB_THUMBTRACK: case SB_THUMBPOSITION: pos = si.nTrackPos; break;
                case SB_LEFT: pos = s.low; break;
                case SB_RIGHT: pos = s.high; break;
                default: return 0;
            }
            g_state.values[i] = std::max(s.low, std::min(s.high, pos));
            ShowRow(hwnd, i);
            Preview(hwnd);
            return 0;
        }
        case WM_COMMAND:
            if (LOWORD(wParam) == kOriginal) { Preview(hwnd); return 0; }
            if (LOWORD(wParam) == kReset) {
                for (size_t i = 0; i < g_state.sliders->size(); ++i) {
                    g_state.values[i] = (*g_state.sliders)[i].initial;
                    ShowRow(hwnd, static_cast<int>(i));
                }
                Preview(hwnd);
                return 0;
            }
            if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
                g_state.accepted = LOWORD(wParam) == IDOK;
                g_state.running = false;
                DestroyWindow(hwnd);
            }
            return 0;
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

bool ShowPhotoDialog(HWND owner, const wchar_t* title, const std::vector<PhotoSlider>& sliders,
                     std::vector<int>& values,
                     const std::function<void(const std::vector<int>&, bool)>& preview,
                     const std::array<int, 256>* histogram) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandle(nullptr);
        wc.lpszClassName = L"PaintRebuildPhoto";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        RegisterClassW(&wc);
        registered = true;
    }
    values.clear();
    for (const PhotoSlider& s : sliders) values.push_back(s.initial);
    g_state = State{&sliders, values, &preview, histogram, false, true};

    RECT frame{0, 0, kWidth, Top() + static_cast<int>(sliders.size()) * kRow + 4 + 66};
    AdjustWindowRectEx(&frame, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    const int w = frame.right - frame.left, h = frame.bottom - frame.top;
    // Lower right of the editor, so the picture being previewed stays in view.
    RECT o{};
    GetWindowRect(owner, &o);
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"PaintRebuildPhoto", title,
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
    values = g_state.values;
    return g_state.accepted;
}
