// Plugin host: loads the DLLs in the app's `plugins` folder (see plugins\pr_plugin.h)
// and adds each one to the Effects menu through the feature registry.
#pragma once

#include "../core/feature_registry.h"
#include "../core/image.h"

// Loads every plugin DLL once. Safe to call again (it only loads once).
void LoadPlugins();

// Adds one Advanced "Effects" feature per loaded plugin (ids 9800..9899,
// in menu-name order). Call after LoadPlugins().
void RegisterPluginFeatures(pr::FeatureRegistry& registry);
