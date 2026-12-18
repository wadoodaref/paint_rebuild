#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <cmath>
#include <algorithm>

#include "dialogs_win.h"
#include "ui_theme.h"

namespace {

enum class DialogKind { StretchSkew, FlipRotate, Attributes, RotateCustom, BrightnessContrast, Adjust };

struct DialogState {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    DialogKind kind = DialogKind::Attributes;
    bool accepted = false;
    bool running = false;
    int values[4] = {100, 100, 0, 0};
    double angleDegrees = 0.0;
    int dpiX = 96, dpiY = 96;
    int unitIndex = 0;  // 0 px, 1 inch, 2 cm
    int adj[7] = {0, 0, 0, 0, 0, 0, 100};   // Adjust: brightness, contrast, saturation, temperature, tint, vignette, filter strength
    int filterIdx = 0;
    const std::function<void(const pr::ImageAdjust&)>* preview = nullptr;
};

const wchar_t* const kAdjustNames[7] = {L"Brightness", L"Contrast", L"Saturation",
                                        L"Temperature", L"Tint", L"Vignette", L"Filter strength"};
int AdjustLow(int i) { return i >= 5 ? 0 : -100; }


DialogState g_dialog;

pr::ImageAdjust CurrentAdjust() {
    pr::ImageAdjust a;
    a.brightness = g_dialog.adj[0]; a.contrast = g_dialog.adj[1]; a.saturation = g_dialog.adj[2];
    a.temperature = g_dialog.adj[3]; a.tint = g_dialog.adj[4]; a.vignette = g_dialog.adj[5];
    a.filter = g_dialog.filterIdx; a.filterStrength = g_dialog.adj[6];
    return a;
}

void SetAdjustRow(HWND hwnd, int i) {
    SCROLLINFO si{sizeof(si), SIF_POS, 0, 0, 0, g_dialog.adj[i], 0};
    SetScrollInfo(GetDlgItem(hwnd, 40 + i), SB_CTL, &si, TRUE);
    wchar_t t[16];
    swprintf(t, 16, L"%d", g_dialog.adj[i]);
    SetDlgItemTextW(hwnd, 50 + i, t);
}

// Unit 0 = pixels, 1 = inches, 2 = centimetres (REA unit index convention).
double UnitFactor(int unit) {
    if (unit == 1) return 1.0;
    if (unit == 2) return 2.54;
    return 0.0;
}

double PixelsToUnit(int px, int dpi, int unit) {
    const double factor = UnitFactor(unit);
    if (factor == 0.0) return static_cast<double>(px);
    return px * factor / std::max(1, dpi);
}

int UnitToPixels(double value, int dpi, int unit) {
    const double factor = UnitFactor(unit);
    if (factor == 0.0) return static_cast<int>(std::lround(value));
    return static_cast<int>(std::lround(value * std::max(1, dpi) / factor));
}

HWND AddControl(HWND parent, const wchar_t* classname, const wchar_t* text,
                DWORD style, int id, int x, int y, int w, int h) {
    static HFONT font = CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                    0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    HWND control = CreateWindowExW(0, classname, text,
                                   WS_CHILD | WS_VISIBLE | style, x, y, w, h,
                                   parent, reinterpret_cast<HMENU>(static_cast<intptr_t>(id)),
                                   nullptr, nullptr);
    if (control && font) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    pr::ui_theme::ApplyControlTheme(control);
    return control;
}

void AddLabel(HWND parent, const wchar_t* text, int x, int y, int w) {
    AddControl(parent, L"Static", text, 0, 0, x, y, w, 18);
}

LRESULT CALLBACK DialogProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE: {
            const DialogKind kind = g_dialog.kind;
            if (kind == DialogKind::StretchSkew) {
                AddLabel(hwnd, L"Stretch", 16, 16, 80);
                AddLabel(hwnd, L"Skew", 16, 96, 80);
                AddLabel(hwnd, L"Horizontal %", 16, 40, 110);
                AddLabel(hwnd, L"Vertical %", 200, 40, 100);
                AddLabel(hwnd, L"Horizontal degrees", 16, 120, 140);
                AddLabel(hwnd, L"Vertical degrees", 200, 120, 130);
                AddControl(hwnd, L"Edit", L"100", WS_BORDER | WS_TABSTOP, 10, 130, 38, 60, 20);
                AddControl(hwnd, L"Edit", L"100", WS_BORDER | WS_TABSTOP, 11, 306, 38, 60, 20);
                AddControl(hwnd, L"Edit", L"0", WS_BORDER | WS_TABSTOP, 12, 160, 118, 60, 20);
                AddControl(hwnd, L"Edit", L"0", WS_BORDER | WS_TABSTOP, 13, 340, 118, 60, 20);
            } else if (kind == DialogKind::FlipRotate) {
                AddControl(hwnd, L"Button", L"Flip horizontal", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP,
                           20, 20, 16, 180, 20);
                AddControl(hwnd, L"Button", L"Flip vertical", BS_AUTORADIOBUTTON | WS_TABSTOP,
                           21, 20, 44, 180, 20);
                AddControl(hwnd, L"Button", L"Rotate 90 degrees", BS_AUTORADIOBUTTON | WS_TABSTOP,
                           22, 20, 68, 180, 20);
                AddControl(hwnd, L"Button", L"Rotate 180 degrees", BS_AUTORADIOBUTTON | WS_TABSTOP,
                           23, 20, 92, 180, 20);
                AddControl(hwnd, L"Button", L"Rotate 270 degrees", BS_AUTORADIOBUTTON | WS_TABSTOP,
                           24, 20, 116, 180, 20);
                CheckDlgButton(hwnd, 22, BST_CHECKED);
            } else if (kind == DialogKind::RotateCustom) {
                AddLabel(hwnd, L"Angle (degrees)", 16, 20, 130);
                wchar_t buffer[32];
                swprintf(buffer, 32, L"%d", static_cast<int>(g_dialog.angleDegrees));
                AddControl(hwnd, L"Edit", buffer, WS_BORDER | WS_TABSTOP, 10, 150, 18, 90, 22);
                AddLabel(hwnd, L"(positive = clockwise)", 16, 52, 240);
                AddControl(hwnd, L"Button", L"Flip horizontally", BS_AUTOCHECKBOX | WS_TABSTOP,
                           20, 16, 84, 180, 20);
                AddControl(hwnd, L"Button", L"Flip vertically", BS_AUTOCHECKBOX | WS_TABSTOP,
                           21, 16, 108, 180, 20);
                if (g_dialog.values[2]) CheckDlgButton(hwnd, 20, BST_CHECKED);
                if (g_dialog.values[3]) CheckDlgButton(hwnd, 21, BST_CHECKED);
            } else if (kind == DialogKind::Adjust) {
                AddLabel(hwnd, L"Filter", 16, 18, 100);
                HWND combo = AddControl(hwnd, L"ComboBox", nullptr, CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL,
                                        70, 120, 14, 200, 240);
                if (combo) {
                    for (int f = 0; f <= pr::kFilterCount; ++f)
                        SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(pr::FilterName(f)));
                    SendMessageW(combo, CB_SETCURSEL, g_dialog.filterIdx, 0);
                }
                for (int i = 0; i < 7; ++i) {
                    const int y = 52 + i * 30;
                    AddLabel(hwnd, kAdjustNames[i], 16, y + 2, 100);
                    AddControl(hwnd, L"ScrollBar", nullptr, SBS_HORZ | WS_TABSTOP, 40 + i, 120, y, 200, 18);
                    AddControl(hwnd, L"Static", L"0", SS_RIGHT, 50 + i, 330, y + 2, 40, 18);
                    SCROLLINFO si{sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS, AdjustLow(i), 100, 1,
                                  g_dialog.adj[i], 0};
                    SetScrollInfo(GetDlgItem(hwnd, 40 + i), SB_CTL, &si, TRUE);
                    SetAdjustRow(hwnd, i);
                }
                AddControl(hwnd, L"Button", L"Reset", BS_PUSHBUTTON | WS_TABSTOP, 60, 16, 276, 80, 24);
            } else if (kind == DialogKind::BrightnessContrast) {
                AddLabel(hwnd, L"Brightness (-100 to 100)", 16, 24, 170);
                AddLabel(hwnd, L"Contrast (-100 to 100)", 16, 64, 170);
                wchar_t buffer[32];
                swprintf(buffer, 32, L"%d", g_dialog.values[0]);
                AddControl(hwnd, L"Edit", buffer, WS_BORDER | WS_TABSTOP, 10, 200, 22, 80, 22);
                swprintf(buffer, 32, L"%d", g_dialog.values[1]);
                AddControl(hwnd, L"Edit", buffer, WS_BORDER | WS_TABSTOP, 11, 200, 62, 80, 22);
            } else {
                AddLabel(hwnd, L"Width:", 16, 24, 110);
                AddLabel(hwnd, L"Height:", 16, 56, 110);
                AddLabel(hwnd, L"Unit:", 16, 88, 110);
                AddLabel(hwnd, L"Horizontal resolution (DPI)", 16, 120, 210);
                AddLabel(hwnd, L"Vertical resolution (DPI)", 16, 152, 210);
                wchar_t buffer[64];
                swprintf(buffer, 64, L"%.2f",
                         PixelsToUnit(g_dialog.values[0], g_dialog.dpiX, g_dialog.unitIndex));
                AddControl(hwnd, L"Edit", buffer, WS_BORDER | WS_TABSTOP, 10, 140, 22, 80, 20);
                swprintf(buffer, 64, L"%.2f",
                         PixelsToUnit(g_dialog.values[1], g_dialog.dpiY, g_dialog.unitIndex));
                AddControl(hwnd, L"Edit", buffer, WS_BORDER | WS_TABSTOP, 11, 140, 54, 80, 20);
                HWND combo = AddControl(hwnd, L"ComboBox", nullptr,
                                        CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL,
                                        30, 140, 86, 120, 100);
                if (combo) {
                    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Pixels"));
                    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Inches"));
                    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Centimeters"));
                    SendMessageW(combo, CB_SETCURSEL, g_dialog.unitIndex, 0);
                }
                swprintf(buffer, 64, L"%d", g_dialog.dpiX);
                AddControl(hwnd, L"Edit", buffer, WS_BORDER | WS_TABSTOP, 12, 240, 118, 60, 20);
                swprintf(buffer, 64, L"%d", g_dialog.dpiY);
                AddControl(hwnd, L"Edit", buffer, WS_BORDER | WS_TABSTOP, 13, 240, 150, 60, 20);
            }
            const int buttonY = kind == DialogKind::Attributes ? 200 : kind == DialogKind::Adjust ? 276 : 160;
            AddControl(hwnd, L"Button", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK,
                       (kind == DialogKind::FlipRotate ? 40 : kind == DialogKind::Adjust ? 210 : 120), buttonY, 80, 24);
            AddControl(hwnd, L"Button", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, IDCANCEL,
                       (kind == DialogKind::FlipRotate ? 140 : kind == DialogKind::Adjust ? 300 : 220), buttonY, 80, 24);
            return 0;
        }
        case WM_HSCROLL: {
            if (g_dialog.kind != DialogKind::Adjust) break;
            const HWND bar = reinterpret_cast<HWND>(lParam);
            const int i = GetDlgCtrlID(bar) - 40;
            if (i < 0 || i >= 7) break;
            SCROLLINFO si{sizeof(si), SIF_ALL, 0, 0, 0, 0, 0};
            GetScrollInfo(bar, SB_CTL, &si);
            int pos = g_dialog.adj[i];
            const int lo = AdjustLow(i);
            switch (LOWORD(wParam)) {
                case SB_LINELEFT: pos -= 1; break;
                case SB_LINERIGHT: pos += 1; break;
                case SB_PAGELEFT: pos -= 10; break;
                case SB_PAGERIGHT: pos += 10; break;
                case SB_THUMBTRACK: case SB_THUMBPOSITION: pos = si.nTrackPos; break;
                case SB_LEFT: pos = lo; break;
                case SB_RIGHT: pos = 100; break;
                default: return 0;
            }
            g_dialog.adj[i] = std::max(lo, std::min(100, pos));
            SetAdjustRow(hwnd, i);
            if (g_dialog.preview) (*g_dialog.preview)(CurrentAdjust());
            return 0;
        }
        case WM_COMMAND: {
            const WORD id = LOWORD(wParam);
            const WORD code = HIWORD(wParam);
            if (id == 70 && code == CBN_SELCHANGE && g_dialog.kind == DialogKind::Adjust) {
                g_dialog.filterIdx = static_cast<int>(SendDlgItemMessageW(hwnd, 70, CB_GETCURSEL, 0, 0));
                if (g_dialog.preview) (*g_dialog.preview)(CurrentAdjust());
                return 0;
            }
            if (id == 60 && g_dialog.kind == DialogKind::Adjust) {
                for (int i = 0; i < 7; ++i) { g_dialog.adj[i] = i == 6 ? 100 : 0; SetAdjustRow(hwnd, i); }
                g_dialog.filterIdx = 0;
                SendDlgItemMessageW(hwnd, 70, CB_SETCURSEL, 0, 0);
                if (g_dialog.preview) (*g_dialog.preview)(CurrentAdjust());
                return 0;
            }
            if (id == 30 && code == CBN_SELCHANGE && g_dialog.kind == DialogKind::Attributes) {
                const int next = static_cast<int>(
                    SendDlgItemMessageW(hwnd, 30, CB_GETCURSEL, 0, 0));
                wchar_t text[64] = {};
                GetDlgItemTextW(hwnd, 10, text, 64);
                const double w = UnitToPixels(std::wcstod(text, nullptr), g_dialog.dpiX,
                                              g_dialog.unitIndex);
                GetDlgItemTextW(hwnd, 11, text, 64);
                const double h = UnitToPixels(std::wcstod(text, nullptr), g_dialog.dpiY,
                                              g_dialog.unitIndex);
                g_dialog.unitIndex = next;
                swprintf(text, 64, L"%.2f", PixelsToUnit(static_cast<int>(w), g_dialog.dpiX, next));
                SetDlgItemTextW(hwnd, 10, text);
                swprintf(text, 64, L"%.2f", PixelsToUnit(static_cast<int>(h), g_dialog.dpiY, next));
                SetDlgItemTextW(hwnd, 11, text);
                return 0;
            }
            if (id == IDOK) {
                if (g_dialog.kind == DialogKind::Adjust) {
                    // values already live in g_dialog.adj
                } else if (g_dialog.kind == DialogKind::FlipRotate) {
                    g_dialog.values[0] = 2;
                    for (int i = 0; i < 5; ++i) {
                        if (IsDlgButtonChecked(hwnd, 20 + i) == BST_CHECKED) {
                            g_dialog.values[0] = i;
                            break;
                        }
                    }
                } else if (g_dialog.kind == DialogKind::RotateCustom) {
                    BOOL translated = FALSE;
                    const int angle = GetDlgItemInt(hwnd, 10, &translated, TRUE);
                    g_dialog.angleDegrees = translated ? angle : 0;
                    g_dialog.values[2] = IsDlgButtonChecked(hwnd, 20) == BST_CHECKED ? 1 : 0;
                    g_dialog.values[3] = IsDlgButtonChecked(hwnd, 21) == BST_CHECKED ? 1 : 0;
                } else if (g_dialog.kind == DialogKind::Attributes) {
                    wchar_t text[64] = {};
                    GetDlgItemTextW(hwnd, 10, text, 64);
                    const double w = std::wcstod(text, nullptr);
                    GetDlgItemTextW(hwnd, 11, text, 64);
                    const double h = std::wcstod(text, nullptr);
                    BOOL ok = FALSE;
                    g_dialog.dpiX = static_cast<int>(GetDlgItemInt(hwnd, 12, &ok, TRUE));
                    g_dialog.dpiY = static_cast<int>(GetDlgItemInt(hwnd, 13, &ok, TRUE));
                    g_dialog.unitIndex = static_cast<int>(
                        SendDlgItemMessageW(hwnd, 30, CB_GETCURSEL, 0, 0));
                    g_dialog.values[0] = UnitToPixels(w, g_dialog.dpiX, g_dialog.unitIndex);
                    g_dialog.values[1] = UnitToPixels(h, g_dialog.dpiY, g_dialog.unitIndex);
                } else {
                    for (int i = 0; i < 4; ++i) {
                        BOOL translated = FALSE;
                        g_dialog.values[i] = GetDlgItemInt(hwnd, 10 + i, &translated, TRUE);
                        if (!translated) g_dialog.values[i] = 0;
                    }
                }
                g_dialog.accepted = true;
            }
            if (id == IDOK || id == IDCANCEL) {
                g_dialog.running = false;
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
            g_dialog.running = false;
            DestroyWindow(hwnd);
            return 0;
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    return 0;
}

bool RunModal(HWND owner, DialogKind kind, const wchar_t* title, int width, int height) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = DialogProc;
        wc.hInstance = GetModuleHandle(nullptr);
        wc.lpszClassName = L"PaintRebuildDialog";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        RegisterClassW(&wc);
        registered = true;
    }

    // Keep the values the caller just wrote into DialogState; resetting the
    // whole struct here used to lose dimensions, DPI and unit selections.
    g_dialog.kind = kind;
    g_dialog.owner = owner;
    g_dialog.hwnd = nullptr;
    g_dialog.accepted = false;
    g_dialog.running = true;

    // Size the frame so the controls (which end below the OK button) are never clipped.
    const int buttonY = kind == DialogKind::Attributes ? 200 : kind == DialogKind::Adjust ? 276 : 160;
    RECT frame{0, 0, width, buttonY + 24 + 14};
    AdjustWindowRectEx(&frame, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    width = std::max(width, static_cast<int>(frame.right - frame.left));
    height = std::max(height, static_cast<int>(frame.bottom - frame.top));

    RECT ownerRect{};
    if (owner && GetWindowRect(owner, &ownerRect)) {
        const int x = ownerRect.left + (ownerRect.right - ownerRect.left - width) / 2;
        const int y = ownerRect.top + (ownerRect.bottom - ownerRect.top - height) / 2;
        g_dialog.hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"PaintRebuildDialog", title,
                                        WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, width, height,
                                        owner, nullptr, GetModuleHandle(nullptr), nullptr);
    } else {
        g_dialog.hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"PaintRebuildDialog", title,
                                        WS_POPUP | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT,
                                        CW_USEDEFAULT, width, height, nullptr, nullptr,
                                        GetModuleHandle(nullptr), nullptr);
    }
    if (!g_dialog.hwnd) return false;
    pr::ui_theme::ApplyDialogChrome(g_dialog.hwnd);

    EnableWindow(owner, FALSE);
    ShowWindow(g_dialog.hwnd, SW_SHOW);
    SetForegroundWindow(g_dialog.hwnd);
    MSG message;
    while (g_dialog.running && GetMessageW(&message, nullptr, 0, 0)) {
        if (!IsDialogMessageW(g_dialog.hwnd, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    return g_dialog.accepted;
}

}  // namespace

bool ShowStretchSkewDialog(HWND owner, StretchSkewOptions& options) {
    g_dialog.values[0] = options.horizontalPercent;
    g_dialog.values[1] = options.verticalPercent;
    g_dialog.values[2] = options.skewHorizontal;
    g_dialog.values[3] = options.skewVertical;
    if (!RunModal(owner, DialogKind::StretchSkew, L"Stretch and Skew", 420, 220)) return false;
    options.horizontalPercent = g_dialog.values[0];
    options.verticalPercent = g_dialog.values[1];
    options.skewHorizontal = g_dialog.values[2];
    options.skewVertical = g_dialog.values[3];
    return true;
}

bool ShowFlipRotateDialog(HWND owner, FlipRotateOptions& options) {
    g_dialog.values[0] = static_cast<int>(options.choice);
    if (!RunModal(owner, DialogKind::FlipRotate, L"Flip and Rotate", 260, 220)) return false;
    const int choice = g_dialog.values[0];
    options.choice = (choice >= 0 && choice <= 4) ? static_cast<FlipRotateChoice>(choice)
                                                  : FlipRotateChoice::Rotate90;
    return true;
}

bool ShowAttributesDialog(HWND owner, int& width, int& height,
                          int& dpiX, int& dpiY, int& unitIndex) {
    g_dialog.values[0] = width;
    g_dialog.values[1] = height;
    g_dialog.dpiX = std::max(1, dpiX);
    g_dialog.dpiY = std::max(1, dpiY);
    g_dialog.unitIndex = std::max(0, std::min(2, unitIndex));
    if (!RunModal(owner, DialogKind::Attributes, L"Image Properties", 340, 250)) return false;
    width = g_dialog.values[0];
    height = g_dialog.values[1];
    dpiX = g_dialog.dpiX;
    dpiY = g_dialog.dpiY;
    unitIndex = g_dialog.unitIndex;
    return true;
}

bool ShowRotateCustomDialog(HWND owner, RotateCustomOptions& options) {
    g_dialog.angleDegrees = options.angleDegrees;
    g_dialog.values[2] = options.flipHorizontal ? 1 : 0;
    g_dialog.values[3] = options.flipVertical ? 1 : 0;
    if (!RunModal(owner, DialogKind::RotateCustom, L"Rotate and Flip", 320, 210)) return false;
    options.angleDegrees = g_dialog.angleDegrees;
    options.flipHorizontal = g_dialog.values[2] != 0;
    options.flipVertical = g_dialog.values[3] != 0;
    return true;
}

bool ShowBrightnessContrastDialog(HWND owner, BrightnessContrastOptions& options) {
    g_dialog.values[0] = options.brightness;
    g_dialog.values[1] = options.contrast;
    if (!RunModal(owner, DialogKind::BrightnessContrast, L"Brightness / Contrast", 320, 220))
        return false;
    options.brightness = std::max(-100, std::min(100, g_dialog.values[0]));
    options.contrast = std::max(-100, std::min(100, g_dialog.values[1]));
    return true;
}

bool ShowAdjustDialog(HWND owner, pr::ImageAdjust& adjust,
                      const std::function<void(const pr::ImageAdjust&)>& preview) {
    g_dialog.adj[0] = adjust.brightness; g_dialog.adj[1] = adjust.contrast;
    g_dialog.adj[2] = adjust.saturation; g_dialog.adj[3] = adjust.temperature;
    g_dialog.adj[4] = adjust.tint; g_dialog.adj[5] = adjust.vignette;
    g_dialog.adj[6] = adjust.filterStrength; g_dialog.filterIdx = adjust.filter;
    g_dialog.preview = &preview;
    const bool ok = RunModal(owner, DialogKind::Adjust, L"Adjust", 400, 370);
    g_dialog.preview = nullptr;
    if (!ok) return false;
    adjust = CurrentAdjust();
    return true;
}
