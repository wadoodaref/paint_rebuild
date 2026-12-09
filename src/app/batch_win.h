// File > Batch convert / resize...: many pictures to a folder, nothing overwritten.
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "../core/batch.h"

struct BatchReport {
    int written = 0;     // new files made (re-encoded or copied)
    int copied = 0;      // of those, copied byte for byte (JPEG in, JPEG out, same size, no mark)
    int failed = 0;
    std::vector<std::wstring> failures;
};

// Runs the job. `progress(index, ok)` runs after each file; return false to stop.
BatchReport RunBatchJob(const std::vector<std::wstring>& files, const std::wstring& folder,
                        const pr::BatchOptions& options,
                        const std::function<bool(int index, bool ok)>& progress = nullptr,
                        const std::function<bool(pr::Image&)>& prepare = nullptr);   // runs on each picture first when options.applySteps

// The dialog. `startWith` (may be empty) is put in the list; options are remembered between calls.
// `stepCount` recorded steps can be applied first (`prepare` does it); 0 greys the option out.
void ShowBatchDialog(HWND owner, const std::wstring& startWith, int stepCount = 0,
                     const std::function<bool(pr::Image&)>& prepare = nullptr);
