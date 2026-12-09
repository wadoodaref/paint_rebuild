// File > Export...: pick format, JPEG quality and size with a live preview and file size.
#pragma once

#include <windows.h>

#include "../core/export_options.h"

// `flat` is the picture as it would be saved (all visible layers). Returns false on Cancel.
bool ShowExportDialog(HWND owner, const pr::Image& flat, pr::ExportOptions& options);
