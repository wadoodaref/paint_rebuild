// Autorecovery, modelled on RestartRecovery.dll (REA ev_d587df81...):
// periodically snapshot every dirty document (all tabs, all layers) as a project file plus a
// small .info sidecar, offer them again on startup, and drop them once the work is saved.
// Snapshot names carry the process id, so two running copies never delete each other's files.
#pragma once

#include <string>
#include <vector>

struct RecoveryEntry {
    std::wstring path;          // .prproj snapshot (.bmp from older versions)
    std::wstring originalPath;  // empty for an untitled document
};

std::wstring RecoveryDirectory();
// A fresh file name in the recovery directory (created if needed); `generation` and `index`
// keep names unique within one process.
std::wstring NewRecoveryPath(int generation, int index);
bool WriteRecoveryInfo(const std::wstring& snapshotPath, const std::wstring& originalPath);
// Snapshots left behind by copies that are no longer running. Of the single-image .bmp files
// written by older versions only the newest is listed; the others are returned in `superseded`.
std::vector<RecoveryEntry> ListRecovery(std::vector<std::wstring>* superseded = nullptr);
void ClearRecovery(const std::wstring& snapshotPath);
// Deletes this process's snapshots except those named in `keep`.
void ClearOwnRecovery(const std::vector<std::wstring>& keep);
// True when `file` was written later than the snapshot (so the snapshot must not overwrite it).
bool IsNewerThanSnapshot(const std::wstring& file, const std::wstring& snapshotPath);
