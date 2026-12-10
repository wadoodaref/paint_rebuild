# Plugins

PaintRebuild loads plugin DLLs from the `plugins` folder next to the program
(`app\plugins` in the portable build) and adds one entry per plugin to the
**Effects** menu and the Effects dock (Advanced mode).

## Writing a plugin

Include `plugins\pr_plugin.h` and export two C functions:

```cpp
#include "pr_plugin.h"

static const PrPluginInfo kInfo = {PR_PLUGIN_ABI, L"Sample: &grey", L"Sample plugin: grey picture"};

extern "C" __declspec(dllexport) const PrPluginInfo* pr_plugin_info(void) { return &kInfo; }

extern "C" __declspec(dllexport) int pr_plugin_apply(uint32_t* pixels, int width, int height) {
    // Edit pixels (0xAARRGGBB, rows top-down) in place; return non-zero when changed.
    return 1;
}
```

Rules the host relies on:

- `pr_plugin_info()->abi` must equal `PR_PLUGIN_ABI` (1); other values are skipped.
- `pr_plugin_apply` gets a **copy** of the picture: returning 0 (or crashing the
  call) leaves the document unchanged. Return non-zero only when you edited it.
- Keep alpha unless removing the background is the point; the host refreshes the
  transparency flag afterwards.
- Runs as one undo step and is recorded by the step recorder like any effect.

## Build

`build.ps1` builds the sample `plugins\sample_grey.cpp` into
`build\plugins\sample_grey.dll`; the portable build copies it into
`app\plugins`. To build your own: `cl /LD /EHsc /std:c++17 /O2 my_plugin.cpp /Fe:plugins\my_plugin.dll`
(MSVC) or `g++ -std=c++17 -O2 -shared my_plugin.cpp -o plugins\my_plugin.dll`.

## Limits

- One entry per DLL; the DLL stays loaded for the life of the app.
- Command ids are 9800 + index (menu-name order), so at most 100 plugins.
- No plugin settings dialog; a plugin that needs options should open its own
  window or use fixed sensible defaults.
