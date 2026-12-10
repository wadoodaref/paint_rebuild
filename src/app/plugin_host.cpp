#include "plugin_host.h"

#include <windows.h>

#include <algorithm>
#include <string>
#include <vector>

#include "../../plugins/pr_plugin.h"

namespace {

struct LoadedPlugin {
    HMODULE module = nullptr;
    std::wstring name;
    std::wstring tooltip;
    PrPluginApplyFn apply = nullptr;
};

std::vector<LoadedPlugin> g_plugins;
bool g_loaded = false;

std::wstring ExeDirectory() {
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return std::wstring();
    std::wstring exe(path);
    const std::size_t slash = exe.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : exe.substr(0, slash);
}

void ApplyPlugin(std::size_t index, pr::Image& image) {
    if (index >= g_plugins.size() || !g_plugins[index].apply) return;
    // Work on a copy: a plugin that fails (returns 0) changes nothing.
    pr::Image work(image);
    if (!g_plugins[index].apply(work.Bitmap(), work.width(), work.height())) return;
    work.RefreshTransparency();
    image.AssignPixels(work);
}

}  // namespace

void LoadPlugins() {
    if (g_loaded) return;
    g_loaded = true;
    const std::wstring dir = ExeDirectory();
    if (dir.empty()) return;
    const std::wstring folder = dir + L"\\plugins";
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW((folder + L"\\*.dll").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::wstring path = folder + L"\\" + data.cFileName;
        HMODULE module = LoadLibraryW(path.c_str());
        if (!module) continue;
        auto info = reinterpret_cast<PrPluginInfoFn>(
            reinterpret_cast<void*>(GetProcAddress(module, "pr_plugin_info")));
        auto apply = reinterpret_cast<PrPluginApplyFn>(
            reinterpret_cast<void*>(GetProcAddress(module, "pr_plugin_apply")));
        const PrPluginInfo* pi = info ? info() : nullptr;
        if (!pi || pi->abi != PR_PLUGIN_ABI || !pi->name || !apply) {
            FreeLibrary(module);
            continue;
        }
        LoadedPlugin plugin;
        plugin.module = module;
        plugin.name = pi->name;
        plugin.tooltip = pi->tooltip ? pi->tooltip : pi->name;
        plugin.apply = apply;
        g_plugins.push_back(std::move(plugin));
    } while (FindNextFileW(find, &data));
    FindClose(find);
    std::sort(g_plugins.begin(), g_plugins.end(),
              [](const LoadedPlugin& a, const LoadedPlugin& b) { return a.name < b.name; });
}

void RegisterPluginFeatures(pr::FeatureRegistry& registry) {
    for (std::size_t i = 0; i < g_plugins.size(); ++i) {
        pr::Feature f;
        f.id = 9800 + static_cast<int>(i);
        f.name = g_plugins[i].name;
        f.tooltip = g_plugins[i].tooltip;
        f.category = L"Effects";
        f.minMode = pr::EditorMode::Advanced;
        f.apply = [i](pr::Image& image) { ApplyPlugin(i, image); };
        registry.Register(std::move(f));
    }
}
