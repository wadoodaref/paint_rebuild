#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>

#include <algorithm>
#include <cmath>
#include <cwchar>

#include "print_win.h"
#include "ui_theme.h"

namespace {

HWND g_preview = nullptr;
pr::Image* g_previewImage = nullptr;
void DrawImageToDC(HDC hdc, const pr::Image& image, int x, int y, int w, int h) {
    if (image.width() <= 0 || image.height() <= 0 || w <= 0 || h <= 0) return;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = image.width();
    info.bmiHeader.biHeight = -image.height();  // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    StretchDIBits(hdc, x, y, w, h, 0, 0, image.width(), image.height(), image.Bitmap(), &info,
                  DIB_RGB_COLORS, SRCCOPY);
}

LRESULT CALLBACK PreviewProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT client;
            GetClientRect(hwnd, &client);
            {
                HBRUSH ws = CreateSolidBrush(pr::ui_theme::ActiveTokens().kWorkspaceBg);
                FillRect(hdc, &client, ws);
                DeleteObject(ws);
            }
            const int margin = 24;
            const RECT page{margin, margin, client.right - margin, client.bottom - margin};
            FillRect(hdc, const_cast<RECT*>(&page),
                     static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
            Rectangle(hdc, page.left, page.top, page.right, page.bottom);
            if (g_previewImage) {
                const int pw = page.right - page.left - 40;
                const int ph = page.bottom - page.top - 40;
                const double scale = std::min(static_cast<double>(pw) / g_previewImage->width(),
                                              static_cast<double>(ph) / g_previewImage->height());
                const int w = std::max(1, static_cast<int>(g_previewImage->width() * scale));
                const int h = std::max(1, static_cast<int>(g_previewImage->height() * scale));
                DrawImageToDC(hdc, *g_previewImage, page.left + 20, page.top + 20, w, h);
            }
            static HFONT pfont = CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                             0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            HGDIOBJ oldFont = SelectObject(hdc, pfont);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, pr::ui_theme::ActiveTokens().kTextPrimary);
            const wchar_t* label = L"Page 1 of 1";
            TextOutW(hdc, (client.right - 70) / 2, client.bottom - 20, label,
                     static_cast<int>(wcslen(label)));
            SelectObject(hdc, oldFont);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                g_preview = nullptr;
                g_previewImage = nullptr;
                DestroyWindow(hwnd);
                return 0;
            }
            return 0;
        case WM_CLOSE:
            g_preview = nullptr;
            g_previewImage = nullptr;
            DestroyWindow(hwnd);
            return 0;
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

}  // namespace

PageSetup g_pageSetup;

// MinGW names the margin rectangle rtMargin; the Windows SDK calls it rcMargin.
// PAGESETUPDLGW exposes RECT rtMargin in both the Windows SDK and MinGW-w64.
// (The earlier MinGW/MSVC branches were inverted and broke the MSVC build.)
#define PR_MARGIN_RECT rtMargin

bool ShowPageSetupDialog(HWND owner, PageSetup& setup) {
    PAGESETUPDLGW dlg{};
    dlg.lStructSize = sizeof(dlg);
    dlg.hwndOwner = owner;
    dlg.Flags = PSD_MARGINS;
    dlg.PR_MARGIN_RECT.left = setup.marginLeft;
    dlg.PR_MARGIN_RECT.top = setup.marginTop;
    dlg.PR_MARGIN_RECT.right = setup.marginRight;
    dlg.PR_MARGIN_RECT.bottom = setup.marginBottom;
    if (!PageSetupDlgW(&dlg)) return false;
    setup.marginLeft = std::max(0, static_cast<int>(dlg.PR_MARGIN_RECT.left));
    setup.marginTop = std::max(0, static_cast<int>(dlg.PR_MARGIN_RECT.top));
    setup.marginRight = std::max(0, static_cast<int>(dlg.PR_MARGIN_RECT.right));
    setup.marginBottom = std::max(0, static_cast<int>(dlg.PR_MARGIN_RECT.bottom));
    if (dlg.hDevMode) {
        DEVMODEW* dm = static_cast<DEVMODEW*>(GlobalLock(dlg.hDevMode));
        if (dm) {
            setup.landscape = dm->dmOrientation == DMORIENT_LANDSCAPE;
            GlobalUnlock(dlg.hDevMode);
        }
        GlobalFree(dlg.hDevMode);
    }
    if (dlg.hDevNames) GlobalFree(dlg.hDevNames);
    return true;
}

bool PrintImage(HWND owner, const pr::Image& image) {
    PRINTDLGW print{};
    print.lStructSize = sizeof(print);
    print.hwndOwner = owner;
    print.Flags = PD_RETURNDC;
    if (!PrintDlgW(&print) || !print.hDC) return false;
    const HDC hdc = print.hDC;
    const int pageW = GetDeviceCaps(hdc, HORZRES);
    const int pageH = GetDeviceCaps(hdc, VERTRES);
    const int dpiX = std::max(1, GetDeviceCaps(hdc, LOGPIXELSX));
    const int dpiY = std::max(1, GetDeviceCaps(hdc, LOGPIXELSY));
    auto inchesToPixels = [](int thousandths, int dpi) {
        return std::max(1, (thousandths * dpi + 500) / 1000);
    };
    const int marginL = inchesToPixels(g_pageSetup.marginLeft, dpiX);
    const int marginR = inchesToPixels(g_pageSetup.marginRight, dpiX);
    const int marginT = inchesToPixels(g_pageSetup.marginTop, dpiY);
    const int marginB = inchesToPixels(g_pageSetup.marginBottom, dpiY);
    const int availW = std::max(1, pageW - marginL - marginR);
    const int availH = std::max(1, pageH - marginT - marginB);
    const double scale = std::min(static_cast<double>(availW) / image.width(),
                                  static_cast<double>(availH) / image.height());
    const int w = std::max(1, static_cast<int>(image.width() * scale));
    const int h = std::max(1, static_cast<int>(image.height() * scale));

    DOCINFOW doc{};
    doc.lpszDocName = L"PaintRebuild";
    if (StartDocW(hdc, &doc) <= 0) {
        if (print.hDevMode) GlobalFree(print.hDevMode);
        if (print.hDevNames) GlobalFree(print.hDevNames);
        DeleteDC(hdc);
        return false;
    }
    StartPage(hdc);
    DrawImageToDC(hdc, image, marginL + (availW - w) / 2,
                  marginT + (availH - h) / 2, w, h);
    EndPage(hdc);
    EndDoc(hdc);
    if (print.hDevMode) GlobalFree(print.hDevMode);
    if (print.hDevNames) GlobalFree(print.hDevNames);
    DeleteDC(hdc);
    return true;
}

void TogglePrintPreview(HWND owner, pr::Image* image) {
    if (g_preview) {
        DestroyWindow(g_preview);
        g_preview = nullptr;
        g_previewImage = nullptr;
        return;
    }
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = PreviewProc;
        wc.hInstance = GetModuleHandle(nullptr);
        wc.lpszClassName = L"PaintRebuildPrintPreview";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        RegisterClassW(&wc);
        registered = true;
    }
    RECT ownerRect;
    GetWindowRect(owner, &ownerRect);
    g_previewImage = image;
    g_preview = CreateWindowExW(WS_EX_TOOLWINDOW, L"PaintRebuildPrintPreview", L"Print Preview",
                                WS_OVERLAPPEDWINDOW, ownerRect.left + 40, ownerRect.top + 40,
                                640, 520, owner, nullptr, GetModuleHandle(nullptr), nullptr);
    if (g_preview) ShowWindow(g_preview, SW_SHOW);
}

void UpdatePrintPreviewImage(pr::Image* image) {
    g_previewImage = image;
    if (g_preview) InvalidateRect(g_preview, nullptr, TRUE);
}

bool IsPrintPreviewVisible() { return g_preview != nullptr; }
