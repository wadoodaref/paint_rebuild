// Paint 11 Light Theme tokens:
// - Accent blue (#005FB8) and primary/secondary ink (#373737, #555555) are
//   extracted directly from reference/paint-11.2609.441.0/ui-assets/*.svg.
// - Surface/hover/divider neutrals follow the shared Windows 11 / Fluent Light
//   tokens. The measured Windows-app neutrals, ruler ink, status hover and
//   two-step canvas shadow are aligned with the sibling WordRebuild v2
//   `word_theme.h` (owner permission, Session 41); tokens are re-declared here,
//   no sibling code or assets are linked or shipped.
#pragma once

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace pr {
namespace ui_theme {

// Command/ribbon surfaces.
constexpr COLORREF kSurface          = RGB(243, 243, 243);  // #F3F3F3
constexpr COLORREF kSurfaceTop       = RGB(249, 249, 249);  // Fluent gradient top
constexpr COLORREF kDivider          = RGB(218, 216, 214);  // #DAD8D6 (group divider)
constexpr COLORREF kCardBorder       = RGB(225, 225, 225);  // #E1E1E1 (sibling card outline)
constexpr COLORREF kGroupText        = RGB(85, 85, 85);     // #555555 (from Paint 11 SVGs)
constexpr COLORREF kTextPrimary      = RGB(55, 55, 55);     // #373737 (from Paint 11 SVGs)
constexpr COLORREF kBtnHover         = RGB(225, 223, 221);  // #E1DFDD
constexpr COLORREF kBtnActive        = RGB(200, 198, 196);  // #C8C6C4
constexpr COLORREF kBtnChecked       = RGB(205, 228, 255);  // #CDE4FF (sibling checked fill)
constexpr COLORREF kBtnCheckedBorder = RGB(0, 95, 184);     // #005FB8 (from Paint 11 SVGs)
constexpr COLORREF kDisabledText     = RGB(150, 150, 150);

// Title / tab row (sibling Word 16 measured values; Paint keeps #F3F3F3 caption).
constexpr COLORREF kTitleBg          = RGB(240, 240, 240); // #F0F0F0
constexpr COLORREF kTitleText        = RGB(36, 36, 36);    // #242424

// Color swatch outlines and slider chrome.
constexpr COLORREF kSwatchOutline    = RGB(180, 180, 180);
constexpr COLORREF kSliderTrack      = RGB(205, 205, 205);
constexpr COLORREF kSliderFill       = RGB(0, 95, 184);     // #005FB8 (from Paint 11 SVGs)

// Workspace and status bar.
constexpr COLORREF kWorkspaceBg      = RGB(232, 232, 232);  // #E8E8E8 (sibling workspace)
constexpr COLORREF kStatusBg         = RGB(245, 245, 245);  // #F5F5F5
constexpr COLORREF kStatusTop        = RGB(250, 250, 250);  // Fluent gradient top
constexpr COLORREF kStatusText       = RGB(36, 36, 36);     // #242424 (sibling status ink)
constexpr COLORREF kStatusHover      = RGB(225, 225, 225);  // sibling status hover
constexpr COLORREF kRulerFace        = RGB(240, 240, 240);  // #F0F0F0 (sibling ruler)
constexpr COLORREF kRulerTick        = RGB(128, 128, 128);  // sibling ruler tick
constexpr COLORREF kRulerText        = RGB(90, 90, 90);     // sibling ruler number

// Two-step page/canvas shadow (sibling Word 16 workspace tokens).
constexpr COLORREF kShadowDark       = RGB(180, 180, 180);  // #B4B4B4
constexpr COLORREF kShadowLight      = RGB(210, 210, 210);  // #D2D2D2

// Theme selection. The k* constants above ARE the light set and stay
// byte-identical for compatibility. A ThemeTokens struct holds one full set
// per theme; ActiveTokens() returns the set for the current theme, so UI code
// reads ui_theme::ActiveTokens().kFoo and never forks per theme.
//
// Dark values were Fluent estimates until 2026-12-18 (Session 263), when
// they were measured from the installed Paint 11 on DR-WADOOD-HP15 by
// screenshots (see kDarkTokens below). Remaining estimates are marked there.
enum class Theme { Light, Dark };

struct ThemeTokens {
    COLORREF kSurface;
    COLORREF kSurfaceTop;
    COLORREF kDivider;
    COLORREF kCardBorder;
    COLORREF kGroupText;
    COLORREF kTextPrimary;
    COLORREF kBtnHover;
    COLORREF kBtnActive;
    COLORREF kBtnChecked;
    COLORREF kBtnCheckedBorder;
    COLORREF kDisabledText;
    COLORREF kTitleBg;
    COLORREF kTitleText;
    COLORREF kSwatchOutline;
    COLORREF kSliderTrack;
    COLORREF kSliderFill;
    COLORREF kWorkspaceBg;
    COLORREF kStatusBg;
    COLORREF kStatusTop;
    COLORREF kStatusText;
    COLORREF kStatusHover;
    COLORREF kRulerFace;
    COLORREF kRulerTick;
    COLORREF kRulerText;
    COLORREF kShadowDark;
    COLORREF kShadowLight;
};

// Light set mirrors the k* constants above, field for field.
inline constexpr ThemeTokens kLightTokens = {
    kSurface, kSurfaceTop, kDivider, kCardBorder, kGroupText, kTextPrimary,
    kBtnHover, kBtnActive, kBtnChecked, kBtnCheckedBorder, kDisabledText,
    kTitleBg, kTitleText, kSwatchOutline, kSliderTrack, kSliderFill,
    kWorkspaceBg, kStatusBg, kStatusTop, kStatusText, kStatusHover,
    kRulerFace, kRulerTick, kRulerText, kShadowDark, kShadowLight,
};

// Dark set: MEASURED from Paint 11.2609.441.0 on DR-WADOOD-HP15
// (2026-12-18, Session 263: system set to dark apps, Paint screenshot at
// 1536x864, mode colours sampled per region; accent #4CC2FF, surface
// #272727, app/title/workspace/status #202020, divider #3A3A3A, group text
// #CECECE, slider track #9A9A9A, text #FFFFFF). Fields marked estimate were
// not captured (hover/pressed states, ruler ticks, shadows, swatch outline,
// disabled text) and keep the earlier Fluent estimates. A first capture the
// same evening had a warm cast on every surface (values ~#291D1A workspace)
// and was discarded; the neutral capture above matched Fluent dark exactly.
inline constexpr ThemeTokens kDarkTokens = {
    RGB(32, 32, 32),    // kSurface        #202020 (measured: app/title/workspace/status bg)
    RGB(39, 39, 39),    // kSurfaceTop     #272727 (measured: command-bar surface)
    RGB(58, 58, 58),    // kDivider        #3A3A3A (measured: group separator column)
    RGB(51, 51, 51),    // kCardBorder     #333333 (estimate)
    RGB(206, 206, 206), // kGroupText      #CECECE (measured: group label core)
    RGB(255, 255, 255), // kTextPrimary    #FFFFFF (measured)
    RGB(58, 58, 58),    // kBtnHover       #3A3A3A (estimate: hover not captured)
    RGB(74, 74, 74),    // kBtnActive      #4A4A4A (estimate)
    RGB(15, 59, 102),   // kBtnChecked     #0F3B66 (estimate: Paint checked toggles use surface fill + accent border, but list selection fills read better tinted)
    RGB(76, 194, 255),  // kBtnCheckedBorder #4CC2FF (measured: checked border + slider fill)
    RGB(119, 119, 119), // kDisabledText   #777777 (estimate)
    RGB(32, 32, 32),    // kTitleBg        #202020 (measured)
    RGB(255, 255, 255), // kTitleText      #FFFFFF (measured)
    RGB(102, 102, 102), // kSwatchOutline  #666666 (estimate)
    RGB(154, 154, 154), // kSliderTrack    #9A9A9A (measured: zoom slider track)
    RGB(76, 194, 255),  // kSliderFill     #4CC2FF (measured)
    RGB(32, 32, 32),    // kWorkspaceBg    #202020 (measured)
    RGB(32, 32, 32),    // kStatusBg       #202020 (measured)
    RGB(39, 39, 39),    // kStatusTop      #272727 (measured family)
    RGB(255, 255, 255), // kStatusText     #FFFFFF (measured core)
    RGB(58, 58, 58),    // kStatusHover    #3A3A3A (estimate)
    RGB(32, 32, 32),    // kRulerFace      #202020 (inferred from workspace/status)
    RGB(136, 136, 136), // kRulerTick      #888888 (estimate)
    RGB(187, 187, 187), // kRulerText      #BBBBBB (estimate)
    RGB(0, 0, 0),       // kShadowDark     #000000 (estimate)
    RGB(26, 26, 26),    // kShadowLight    #1A1A1A (estimate)
};

// NOTE: the accessor is named ActiveTokens(), not Theme(), because a function
// named Theme cannot share a namespace with `enum class Theme` in C++.
inline Theme g_activeTheme = Theme::Light;
inline const ThemeTokens& ActiveTokens() {
    return g_activeTheme == Theme::Dark ? kDarkTokens : kLightTokens;
}
inline void SetTheme(Theme theme) { g_activeTheme = theme; }
inline Theme CurrentTheme() { return g_activeTheme; }

// Gives a dialog control the dark Win32 visual style (DarkMode_Explorer) so
// combo boxes, buttons and trackbars stop painting light faces in dark theme.
// uxtheme is loaded at run time (no extra link library); light theme is untouched.
inline void ApplyControlTheme(HWND control) {
    if (!control || g_activeTheme != Theme::Dark) return;
    using SetWindowThemeFn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);
    static SetWindowThemeFn fn = [] {
        HMODULE ux = LoadLibraryW(L"uxtheme.dll");
        return ux ? reinterpret_cast<SetWindowThemeFn>(GetProcAddress(ux, "SetWindowTheme")) : nullptr;
    }();
    if (!fn) return;
    // Combo boxes use the CFD dark theme; buttons, trackbars and scroll bars use Explorer.
    wchar_t cls[32] = {};
    GetClassNameW(control, cls, 32);
    const bool combo = _wcsicmp(cls, L"ComboBox") == 0;
    // Themed radio buttons draw their own (black) label; the classic style honours the dialog's text colour.
    const LONG_PTR style = GetWindowLongPtrW(control, GWL_STYLE);
    const bool radio = _wcsicmp(cls, L"Button") == 0 && ((style & BS_TYPEMASK) == BS_RADIOBUTTON || (style & BS_TYPEMASK) == BS_AUTORADIOBUTTON);
    if (radio) { fn(control, L"", L""); return; }
    fn(control, combo ? L"DarkMode_CFD" : L"DarkMode_Explorer", nullptr);
}

// Dark caption bar and text on a dialog window (same DWM attributes the main
// window sets), so modal dialogs do not show a light title bar in dark theme.
inline void ApplyDialogChrome(HWND hwnd) {
    if (!hwnd) return;
    using DwmSetFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static DwmSetFn fn = [] {
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        return dwm ? reinterpret_cast<DwmSetFn>(GetProcAddress(dwm, "DwmSetWindowAttribute")) : nullptr;
    }();
    if (!fn) return;
    const COLORREF cap = ActiveTokens().kSurface;
    const COLORREF txt = ActiveTokens().kTextPrimary;
    const BOOL dark = g_activeTheme == Theme::Dark ? TRUE : FALSE;
    fn(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    fn(hwnd, 35 /*DWMWA_CAPTION_COLOR*/, &cap, sizeof(cap));
    fn(hwnd, 36 /*DWMWA_TEXT_COLOR*/, &txt, sizeof(txt));
}
// Shared brush for dialog backgrounds (WM_ERASEBKGND / WM_CTLCOLOR*), so
// modal dialogs paint with the active theme instead of COLOR_BTNFACE.
// Recreated when the theme colour changes; dialogs are modal, so no theme
// switch can happen while one is open.
inline HBRUSH ThemeBrush() {
    static HBRUSH brush = nullptr;
    static COLORREF color = CLR_INVALID;
    const COLORREF now = ActiveTokens().kSurface;
    if (!brush || color != now) {
        if (brush) DeleteObject(brush);
        brush = CreateSolidBrush(now);
        color = now;
    }
    return brush;
}

// mode.txt persistence: theme is one char, 'D' dark / 'L' light. Any other
// char (including a missing 3rd byte in old 2-byte files) loads as Light.
inline char EncodeThemeChar(Theme theme) { return theme == Theme::Dark ? 'D' : 'L'; }
inline Theme DecodeThemeChar(char c) { return c == 'D' ? Theme::Dark : Theme::Light; }

// UI size scale. Fonts / colours are unchanged; only SIZES grow. Derived from
// the system DPI (125% -> 1.25) with a floor so the chrome never looks tiny.
inline double g_scale = 1.0;
inline int Px(int v) { return static_cast<int>(std::lround(v * g_scale)); }
inline void InitScale() {
    UINT dpi = 96;
    if (HMODULE u = GetModuleHandleW(L"user32.dll")) {
        using Fn = UINT(WINAPI*)();
        if (auto fn = reinterpret_cast<Fn>(GetProcAddress(u, "GetDpiForSystem"))) dpi = fn();
    }
    g_scale = std::max(1.15, std::min(1.6, dpi / 96.0));
}

// Segoe UI / ClearType font set for a Windows-app ribbon. Re-declared from the
// sibling WordRebuild v2 font manager (no code copied); fonts are initialized
// once in wWinMain and released at process exit.
struct UiFonts {
    HFONT hTitleFont = nullptr;
    HFONT hBoldFont = nullptr;
    HFONT hRibbonFont = nullptr;
    HFONT hGroupFont = nullptr;
    HFONT hStatusFont = nullptr;
    HFONT hRulerFont = nullptr;

    void init() {
        if (hRibbonFont) return;
        auto make = [](int height, int weight) {
            return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        };
        hTitleFont  = make(-Px(13), FW_SEMIBOLD);
        hBoldFont   = make(-Px(12), FW_BOLD);
        hRibbonFont = make(-Px(12), FW_NORMAL);
        hGroupFont  = make(-Px(11), FW_NORMAL);
        hStatusFont = make(-Px(12), FW_NORMAL);
        hRulerFont  = make(-Px(10), FW_NORMAL);
    }

    void cleanup() {
        for (HFONT f : {hTitleFont, hBoldFont, hRibbonFont, hGroupFont, hStatusFont, hRulerFont})
            if (f) DeleteObject(f);
        hTitleFont = hBoldFont = hRibbonFont = hGroupFont = hStatusFont = hRulerFont = nullptr;
    }
};

inline UiFonts g_fonts;

}  // namespace ui_theme
}  // namespace pr
