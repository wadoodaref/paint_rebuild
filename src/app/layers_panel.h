// Layers panel (source module: the Layers group / side panel of Paint). A small owned tool
// window listing the layers top to bottom with a visibility eye, a thumbnail and the name.
// It never touches the document itself: every action is posted to the main window as a
// WM_COMMAND so the shell performs it (undo handling, repaint, dirty flag).
#pragma once

#include <windows.h>

#include "../core/image.h"
#include "../core/layer_doc.h"

enum LayerCmd : int {
    kLayerAdd = 840,
    kLayerDelete = 841,
    kLayerDuplicate = 842,
    kLayerUp = 843,
    kLayerDown = 844,
    kLayerMergeDown = 845,
    kLayerToggle = 846,        // toggle the panel window itself
    kLayerSelectBase = 850,    // + layer index (0..63)
    kLayerEyeBase = 920,       // + layer index (0..63)
    kLayerMax = 64,
};

void ToggleLayersPanel(HWND owner);
bool IsLayersPanelVisible();
void RefreshLayersPanel();
// Implemented by the shell: read access for painting the list.
const pr::LayerDoc& LayersPanelDoc();
const pr::Image& LayersPanelLiveImage();
