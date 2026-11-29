// GDI printing and print preview (PaintUI CanvasPrintPreview analog).
#pragma once

#include <windows.h>

#include "../core/image.h"

// REA: BasePaint TracePrintSetup — page margins/orientation used by printing.
struct PageSetup {
    int marginLeft = 750;    // thousandths of an inch (0.75")
    int marginTop = 750;
    int marginRight = 750;
    int marginBottom = 750;
    bool landscape = false;
};

extern PageSetup g_pageSetup;
bool ShowPageSetupDialog(HWND owner, PageSetup& setup);
bool PrintImage(HWND owner, const pr::Image& image);
void TogglePrintPreview(HWND owner, pr::Image* image);
void UpdatePrintPreviewImage(pr::Image* image);
bool IsPrintPreviewVisible();
