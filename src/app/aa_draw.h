// Anti-aliased 2D primitives for the Win32 shell (GDI+; no Qt, no extra
// runtime: gdiplus.dll ships with Windows). Plain GDI Ellipse() is not
// anti-aliased and looks jagged, so every circle in the chrome goes through here.
#pragma once

#include <windows.h>

#ifndef CLR_NONE
#define CLR_NONE 0xFFFFFFFFL
#endif

namespace pr {

// Fill and/or outline an ellipse inside the box [l,t,r,b). Pass fill/pen = CLR_NONE
// to skip that part. penWidth is in pixels (the stroke is kept inside the box).
void AaEllipse(HDC hdc, int l, int t, int r, int b, COLORREF fill, COLORREF pen, float penWidth = 1.0f);

// Filled/outlined rounded rectangle (radius in pixels).
void AaRoundRect(HDC hdc, int l, int t, int r, int b, int radius, COLORREF fill, COLORREF pen,
                 float penWidth = 1.0f);

// Smooth (bicubic) draw of a premultiplied top-down BGRA bitmap: the source
// window [sl,st,sr,sb) of a w x h bitmap is scaled into the box dx,dy,dw,dh.
void AaDrawBitmap(HDC hdc, const void* pixels, int w, int h, int sl, int st, int sr, int sb,
                  int dx, int dy, int dw, int dh);

// Optional: call once at startup / shutdown (lazy init otherwise).
void AaStartup();
void AaShutdown();

}  // namespace pr
