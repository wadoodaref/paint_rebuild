#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "layers_panel.h"
#include "ui_theme.h"

#include <algorithm>
#include <string>
#include <vector>

namespace {
HWND g_panel = nullptr;
HWND g_owner = nullptr;
constexpr int kRowH = 58, kToolbarH = 34, kThumbW = 64, kThumbH = 42, kEyeW = 30, kPad = 6;
const wchar_t* const kBtnLabel[6] = {L"+ Add", L"Copy", L"Up", L"Down", L"Merge", L"Delete"};
const int kBtnCmd[6] = {kLayerAdd, kLayerDuplicate, kLayerUp, kLayerDown, kLayerMergeDown, kLayerDelete};

int RowTop(int displayIndex) { return displayIndex * kRowH; }

// Row 0 on screen is the TOP layer (last index in the document).
int LayerAtRow(int row, int count) { return count - 1 - row; }

void DrawThumb(HDC hdc, const pr::Image& img, int x, int y) {
    std::vector<std::uint32_t> px(static_cast<size_t>(kThumbW) * kThumbH);
    const int sw = std::max(1, img.width()), sh = std::max(1, img.height());
    const double scale = std::min(static_cast<double>(kThumbW) / sw, static_cast<double>(kThumbH) / sh);
    const int tw = std::max(1, static_cast<int>(sw * scale)), th = std::max(1, static_cast<int>(sh * scale));
    const int ox = (kThumbW - tw) / 2, oy = (kThumbH - th) / 2;
    for (int j = 0; j < kThumbH; ++j)
        for (int i = 0; i < kThumbW; ++i) {
            std::uint32_t out = 0x00EDEDEDu;
            if (i >= ox && i < ox + tw && j >= oy && j < oy + th) {
                const int sx = std::min(sw - 1, static_cast<int>((i - ox) / scale));
                const int sy = std::min(sh - 1, static_cast<int>((j - oy) / scale));
                const std::uint32_t p = img.Bitmap()[static_cast<size_t>(sy) * sw + sx];
                const std::uint32_t a = p >> 24;
                const std::uint32_t chk = (((i / 6) + (j / 6)) & 1) ? 0xFFu : 0xCCu;
                auto mix = [&](int sh2) {
                    return ((((p >> sh2) & 0xFF) * a + chk * (255 - a)) + 127) / 255;
                };
                out = (mix(16) << 16) | (mix(8) << 8) | mix(0);
            }
            px[static_cast<size_t>(j) * kThumbW + i] = out;
        }
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = kThumbW;
    bi.bmiHeader.biHeight = -kThumbH;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(hdc, x, y, kThumbW, kThumbH, 0, 0, 0, kThumbH, px.data(), &bi, DIB_RGB_COLORS);
}

void Paint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT cr;
    GetClientRect(hwnd, &cr);
    HBRUSH bg = CreateSolidBrush(pr::ui_theme::ActiveTokens().kSurface);
    FillRect(dc, &cr, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);
    HFONT font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HGDIOBJ oldFont = SelectObject(dc, font);

    const pr::LayerDoc& doc = LayersPanelDoc();
    const pr::Image& live = LayersPanelLiveImage();
    const int n = doc.Count();
    for (int row = 0; row < n; ++row) {
        const int li = LayerAtRow(row, n);
        const int top = RowTop(row);
        RECT rr{0, top, cr.right, top + kRowH};
        if (li == doc.Active()) {
            HBRUSH hb = CreateSolidBrush(pr::ui_theme::ActiveTokens().kBtnChecked);
            FillRect(dc, &rr, hb);
            DeleteObject(hb);
        }
        HPEN sep = CreatePen(PS_SOLID, 1, pr::ui_theme::ActiveTokens().kDivider);
        HGDIOBJ op = SelectObject(dc, sep);
        MoveToEx(dc, 0, rr.bottom - 1, nullptr);
        LineTo(dc, cr.right, rr.bottom - 1);
        SelectObject(dc, op);
        DeleteObject(sep);
        // eye: Segoe Fluent / MDL2 glyph (visible = eye, hidden = eye with slash)
        const bool vis = doc.Visible(li);
        SetTextColor(dc, vis ? pr::ui_theme::ActiveTokens().kTextPrimary : pr::ui_theme::ActiveTokens().kDisabledText);
        RECT er{kPad, top, kPad + kEyeW, top + kRowH};
        HFONT icons = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                  DEFAULT_PITCH | FF_DONTCARE, L"Segoe Fluent Icons");
        HGDIOBJ prevFont = SelectObject(dc, icons);
        const wchar_t glyph[2] = {static_cast<wchar_t>(vis ? 0xE7B3 : 0xED1A), 0};
        DrawTextW(dc, glyph, 1, &er, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, prevFont);
        DeleteObject(icons);
        DrawThumb(dc, doc.LayerImage(li, live), kPad + kEyeW + 4, top + (kRowH - kThumbH) / 2);
        RECT nr{kPad + kEyeW + kThumbW + 14, top, cr.right - kPad, top + kRowH};
        SetTextColor(dc, pr::ui_theme::ActiveTokens().kTextPrimary);
        const std::string& name = doc.Name(li);
        const std::wstring wname(name.begin(), name.end());
        DrawTextW(dc, wname.c_str(), -1, &nr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    // toolbar
    const int ty = cr.bottom - kToolbarH;
    HBRUSH tb = CreateSolidBrush(pr::ui_theme::ActiveTokens().kBtnHover);
    RECT tr{0, ty, cr.right, cr.bottom};
    FillRect(dc, &tr, tb);
    DeleteObject(tb);
    const int bw = cr.right / 6;
    for (int b = 0; b < 6; ++b) {
        const bool enabled = !((b == 5 || b == 4) && (n < 2 || (b == 4 && doc.Active() == 0))) &&
                             !(b == 2 && doc.Active() >= n - 1) && !(b == 3 && doc.Active() == 0);
        RECT br{b * bw + 2, ty + 3, (b + 1) * bw - 2, cr.bottom - 3};
        HBRUSH bb = CreateSolidBrush(pr::ui_theme::ActiveTokens().kSurfaceTop);
        FillRect(dc, &br, bb);
        DeleteObject(bb);
        HBRUSH edge = CreateSolidBrush(pr::ui_theme::ActiveTokens().kCardBorder);
        FrameRect(dc, &br, edge);
        DeleteObject(edge);
        SetTextColor(dc, enabled ? pr::ui_theme::ActiveTokens().kTextPrimary : pr::ui_theme::ActiveTokens().kDisabledText);
        DrawTextW(dc, kBtnLabel[b], -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    SelectObject(dc, oldFont);
    DeleteObject(font);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK PanelProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: Paint(hwnd); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_LBUTTONDOWN: {
            RECT cr;
            GetClientRect(hwnd, &cr);
            const int x = static_cast<short>(LOWORD(lp)), y = static_cast<short>(HIWORD(lp));
            const pr::LayerDoc& doc = LayersPanelDoc();
            const int n = doc.Count();
            if (y >= cr.bottom - kToolbarH) {
                const int b = std::min(5, x / std::max(1, static_cast<int>(cr.right) / 6));
                PostMessageW(g_owner, WM_COMMAND, MAKEWPARAM(kBtnCmd[b], 0), 0);
                return 0;
            }
            const int row = y / kRowH;
            if (row >= 0 && row < n) {
                const int li = LayerAtRow(row, n);
                if (li < kLayerMax) {
                    const bool eye = x < kPad + kEyeW;
                    PostMessageW(g_owner, WM_COMMAND,
                                 MAKEWPARAM((eye ? kLayerEyeBase : kLayerSelectBase) + li, 0), 0);
                }
            }
            return 0;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (hwnd == g_panel) g_panel = nullptr;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
}  // namespace

bool IsLayersPanelVisible() { return g_panel != nullptr; }

void RefreshLayersPanel() {
    if (g_panel) InvalidateRect(g_panel, nullptr, FALSE);
}

void ToggleLayersPanel(HWND owner) {
    if (g_panel) {
        DestroyWindow(g_panel);
        g_panel = nullptr;
        return;
    }
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = PanelProc;
        wc.hInstance = GetModuleHandle(nullptr);
        wc.lpszClassName = L"PaintRebuildLayers";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        registered = true;
    }
    g_owner = owner;
    RECT ow;
    GetWindowRect(owner, &ow);
    const int w = 280, h = 420;
    g_panel = CreateWindowExW(WS_EX_TOOLWINDOW, L"PaintRebuildLayers", L"Layers",
                              WS_POPUP | WS_CAPTION | WS_SYSMENU,
                              std::max(0, static_cast<int>(ow.right) - w - 24),
                              static_cast<int>(ow.top) + 120, w, h, owner, nullptr,
                              GetModuleHandle(nullptr), nullptr);
    if (g_panel) ShowWindow(g_panel, SW_SHOWNOACTIVATE);
}
