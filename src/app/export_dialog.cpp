#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "export_dialog.h"
#include "ui_theme.h"

#include <commctrl.h>

#include <algorithm>
#include <cstdio>
#include <string>

namespace {

enum : int { kIdFormat = 10, kIdQuality = 11, kIdScale = 12, kIdInfo = 13, kIdExport = IDOK, kIdCancel = IDCANCEL,
             kIdQualityText = 14, kIdScaleText = 15 };
const pr::ImageFormat kFormats[] = {pr::ImageFormat::Png, pr::ImageFormat::Jpeg, pr::ImageFormat::Bmp,
                                    pr::ImageFormat::Gif, pr::ImageFormat::Tiff};
const wchar_t* const kFormatNames[] = {L"PNG (lossless)", L"JPEG (smaller, lossy)", L"BMP (uncompressed)", L"GIF (256 colours)", L"TIFF"};
constexpr UINT_PTR kTimer = 1;
constexpr RECT kPreview{12, 12, 432, 332};

struct State {
    const pr::Image* flat = nullptr;
    pr::ExportOptions options;
    bool accepted = false, done = false;
    std::unique_ptr<pr::Image> preview;   // what the chosen settings really produce
    long long bytes = 0;
    int pw = 0, ph = 0;
};
State g;

void ReadControls(HWND hwnd) {
    g.options.format = kFormats[std::max(0, std::min(4, static_cast<int>(SendDlgItemMessageW(hwnd, kIdFormat, CB_GETCURSEL, 0, 0))))];
    g.options.quality = static_cast<int>(SendDlgItemMessageW(hwnd, kIdQuality, TBM_GETPOS, 0, 0));
    g.options.scalePercent = static_cast<int>(SendDlgItemMessageW(hwnd, kIdScale, TBM_GETPOS, 0, 0));
}

std::wstring TempPath(pr::ImageFormat f) {
    wchar_t dir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, dir);
    return std::wstring(dir) + L"pr_export_preview" + pr::ExportExtension(f);
}

void Recompute(HWND hwnd) {
    ReadControls(hwnd);
    EnableWindow(GetDlgItem(hwnd, kIdQuality), g.options.format == pr::ImageFormat::Jpeg);
    auto scaled = pr::ScaleForExport(*g.flat, g.options.scalePercent);
    if (pr::ExportNeedsOpaque(g.options.format)) pr::FlattenOnWhite(*scaled);
    const std::wstring tmp = TempPath(g.options.format);
    g.preview.reset();
    g.bytes = 0;
    if (pr::SaveImageWicQuality(*scaled, tmp, g.options.quality)) {
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if (GetFileAttributesExW(tmp.c_str(), GetFileExInfoStandard, &info))
            g.bytes = (static_cast<long long>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
        g.preview = pr::LoadImageWic(tmp);
        DeleteFileW(tmp.c_str());
    }
    g.pw = scaled->width();
    g.ph = scaled->height();
    wchar_t text[200];
    const double kb = g.bytes / 1024.0;
    if (kb >= 1024.0) swprintf(text, 200, L"%d x %d pixels\r\nAbout %.2f MB", g.pw, g.ph, kb / 1024.0);
    else swprintf(text, 200, L"%d x %d pixels\r\nAbout %.0f KB", g.pw, g.ph, kb);
    SetDlgItemTextW(hwnd, kIdInfo, text);
    swprintf(text, 200, L"%d", g.options.quality);
    SetDlgItemTextW(hwnd, kIdQualityText, text);
    swprintf(text, 200, L"%d%%", g.options.scalePercent);
    SetDlgItemTextW(hwnd, kIdScaleText, text);
    InvalidateRect(hwnd, &kPreview, FALSE);
}

void PaintPreview(HDC hdc) {
    HBRUSH back = CreateSolidBrush(RGB(60, 60, 60));
    RECT r = kPreview;
    FillRect(hdc, &r, back);
    DeleteObject(back);
    if (!g.preview) return;
    const int w = g.preview->width(), h = g.preview->height();
    const int boxW = r.right - r.left, boxH = r.bottom - r.top;
    // Shown at 100% when it fits, otherwise shrunk to fit (the size line says the real size).
    double scale = std::min(1.0, std::min(static_cast<double>(boxW) / w, static_cast<double>(boxH) / h));
    const int dw = std::max(1, static_cast<int>(w * scale)), dh = std::max(1, static_cast<int>(h * scale));
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(hdc, HALFTONE);
    SetBrushOrgEx(hdc, 0, 0, nullptr);
    StretchDIBits(hdc, r.left + (boxW - dw) / 2, r.top + (boxH - dh) / 2, dw, dh, 0, 0, w, h,
                  g.preview->Bitmap(), &bi, DIB_RGB_COLORS, SRCCOPY);
}

HWND Make(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int id, int x, int y, int w, int h) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
    static HFONT font = CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    pr::ui_theme::ApplyControlTheme(c);
    return c;
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            Make(hwnd, L"STATIC", L"Format", 0, 0, 446, 12, 200, 16);
            HWND combo = Make(hwnd, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, kIdFormat, 446, 30, 200, 200);
            for (const wchar_t* n : kFormatNames) SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(n));
            int sel = 0;
            for (int i = 0; i < 5; ++i) if (kFormats[i] == g.options.format) sel = i;
            SendMessageW(combo, CB_SETCURSEL, sel, 0);
            Make(hwnd, L"STATIC", L"JPEG quality", 0, 0, 446, 72, 120, 16);
            Make(hwnd, L"STATIC", L"", SS_RIGHT, kIdQualityText, 596, 72, 50, 16);
            HWND q = Make(hwnd, L"msctls_trackbar32", L"", TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP, kIdQuality, 440, 90, 212, 32);
            SendMessageW(q, TBM_SETRANGE, TRUE, MAKELONG(1, 100));
            SendMessageW(q, TBM_SETPOS, TRUE, g.options.quality);
            Make(hwnd, L"STATIC", L"Size", 0, 0, 446, 136, 120, 16);
            Make(hwnd, L"STATIC", L"", SS_RIGHT, kIdScaleText, 596, 136, 50, 16);
            HWND s = Make(hwnd, L"msctls_trackbar32", L"", TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP, kIdScale, 440, 154, 212, 32);
            SendMessageW(s, TBM_SETRANGE, TRUE, MAKELONG(5, 100));
            SendMessageW(s, TBM_SETPOS, TRUE, std::max(5, g.options.scalePercent));
            Make(hwnd, L"STATIC", L"", 0, kIdInfo, 446, 204, 200, 40);
            Make(hwnd, L"BUTTON", L"Export...", BS_DEFPUSHBUTTON | WS_TABSTOP, kIdExport, 446, 300, 96, 30);
            Make(hwnd, L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, kIdCancel, 550, 300, 96, 30);
            Recompute(hwnd);
            return 0;
        }
        case WM_HSCROLL:
            SetTimer(hwnd, kTimer, 150, nullptr);   // wait for the slider to settle, then re-encode
            return 0;
        case WM_TIMER:
            if (wParam == kTimer) { KillTimer(hwnd, kTimer); Recompute(hwnd); }
            return 0;
        case WM_COMMAND:
            if (LOWORD(wParam) == kIdFormat && HIWORD(wParam) == CBN_SELCHANGE) { Recompute(hwnd); return 0; }
            if (LOWORD(wParam) == kIdExport) { ReadControls(hwnd); g.accepted = true; g.done = true; return 0; }
            if (LOWORD(wParam) == kIdCancel) { g.done = true; return 0; }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            PaintPreview(hdc);
            EndPaint(hwnd, &ps);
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
        case WM_CLOSE: g.done = true; return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

bool ShowExportDialog(HWND owner, const pr::Image& flat, pr::ExportOptions& options) {
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"PaintRebuildExport";
        RegisterClassW(&wc);
        registered = true;
    }
    g = State{};
    g.flat = &flat;
    g.options = options;
    RECT rc{0, 0, 664, 350};
    AdjustWindowRect(&rc, WS_CAPTION | WS_SYSMENU, FALSE);
    RECT o{};
    GetWindowRect(owner, &o);
    const int w = rc.right - rc.left, h = rc.bottom - rc.top;
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"PaintRebuildExport", L"Export", WS_CAPTION | WS_SYSMENU | WS_POPUP,
                                o.left + std::max(0, static_cast<int>((o.right - o.left - w) / 2)),
                                o.top + std::max(0, static_cast<int>((o.bottom - o.top - h) / 2)), w, h, owner, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) return false;
    pr::ui_theme::ApplyDialogChrome(hwnd);
    EnableWindow(owner, FALSE);
    ShowWindow(hwnd, SW_SHOW);
    MSG msg;
    while (!g.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner, TRUE);
    DestroyWindow(hwnd);
    SetForegroundWindow(owner);
    if (g.accepted) options = g.options;
    g.preview.reset();
    return g.accepted;
}
