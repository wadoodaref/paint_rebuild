// PaintRebuild plugin ABI (version 1).
//
// A plugin is a DLL in the app's `plugins` folder that exports the two
// functions below. The host loads it at startup and adds one entry to the
// Effects menu for it; running the entry is one undo step and is recorded
// like any other effect.
//
// Pixels are 32-bit 0xAARRGGBB (one per pixel, rows top-down, no padding).
// The plugin edits them in place. Keep alpha unless removing the background
// is the point of the plugin.
//
// This header is plain C so plugins can be written in C or C++ and built with
// any Windows compiler. See docs/PLUGINS.md for a full example.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PR_PLUGIN_ABI 1

typedef struct PrPluginInfo {
    int abi;              // must be PR_PLUGIN_ABI
    const wchar_t* name;   // menu text, e.g. L"Sample: grey"
    const wchar_t* tooltip;
} PrPluginInfo;

// Exported as "pr_plugin_info": the plugin describes itself here.
typedef const PrPluginInfo* (*PrPluginInfoFn)(void);

// Exported as "pr_plugin_apply": returns non-zero when it changed the pixels.
// The host copies the picture first, so a failed plugin changes nothing.
typedef int (*PrPluginApplyFn)(uint32_t* pixels, int width, int height);

#ifdef __cplusplus
}
#endif
