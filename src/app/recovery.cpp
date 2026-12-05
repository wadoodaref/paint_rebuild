#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <iterator>
#include <string>
#include <vector>

#include "recovery.h"

namespace {

void EnsureDirectory(const std::wstring& path) {
    // %LOCALAPPDATA%\PaintRebuild\AutoRecover — create both parents if needed.
    const std::size_t first = path.find(L'\\');
    if (first != std::wstring::npos) {
        const std::wstring parent = path.substr(0, first);
        CreateDirectoryW(parent.c_str(), nullptr);
    }
    const std::size_t second = path.find(L'\\', first + 1);
    if (second != std::wstring::npos)
        CreateDirectoryW(path.substr(0, second).c_str(), nullptr);
    CreateDirectoryW(path.c_str(), nullptr);
}

std::wstring Timestamp() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t buffer[64];
    swprintf(buffer, 64, L"%04d%02d%02d_%02d%02d%02d", now.wYear, now.wMonth, now.wDay,
             now.wHour, now.wMinute, now.wSecond);
    return buffer;
}

constexpr wchar_t kPrefix[] = L"AutoRecovery ";

std::wstring OwnPrefix() { return kPrefix + std::wstring(L"p") + std::to_wstring(GetCurrentProcessId()) + L" "; }

// Process id embedded in a snapshot name; 0 for files written by older versions.
DWORD OwnerOf(const std::wstring& name) {
    const std::size_t at = std::size(kPrefix) - 1;
    if (name.size() <= at || name[at] != L'p') return 0;
    return static_cast<DWORD>(std::wcstoul(name.c_str() + at + 1, nullptr, 10));
}

std::wstring FileName(const std::wstring& path) {
    const std::size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

// Whether `pid` is another running copy of this program.
bool IsLiveInstance(DWORD pid) {
    if (pid == 0 || pid == GetCurrentProcessId()) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    wchar_t other[MAX_PATH] = {}, self[MAX_PATH] = {};
    DWORD length = MAX_PATH, code = 0;
    const bool live = GetExitCodeProcess(process, &code) && code == STILL_ACTIVE &&
                      QueryFullProcessImageNameW(process, 0, other, &length) &&
                      GetModuleFileNameW(nullptr, self, MAX_PATH) &&
                      _wcsicmp(FileName(other).c_str(), FileName(self).c_str()) == 0;
    CloseHandle(process);
    return live;
}

std::wstring ReadOriginal(const std::wstring& infoPath) {
    HANDLE file = CreateFileW(infoPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::wstring();
    wchar_t buffer[2048] = {};
    DWORD read = 0;
    ReadFile(file, buffer, sizeof(buffer) - sizeof(wchar_t), &read, nullptr);
    CloseHandle(file);
    const std::wstring text(buffer, read / sizeof(wchar_t));
    const std::wstring tag = L"Original: ";
    const std::size_t at = text.find(tag);
    if (at == std::wstring::npos) return std::wstring();
    const std::size_t from = at + tag.size();
    const std::wstring value = text.substr(from, text.find(L'\n', from) - from);
    return value == L"(untitled)" ? std::wstring() : value;
}

bool EndsWith(const std::wstring& s, const wchar_t* tail) {
    const std::size_t n = std::wcslen(tail);
    return s.size() >= n && _wcsicmp(s.c_str() + s.size() - n, tail) == 0;
}

// Names of every file in the recovery directory that starts with `prefix`.
std::vector<std::wstring> RecoveryFiles(const std::wstring& prefix) {
    std::vector<std::wstring> files;
    const std::wstring directory = RecoveryDirectory();
    if (directory.empty()) return files;
    WIN32_FIND_DATAW data{};
    HANDLE handle = FindFirstFileW((directory + L"\\" + prefix + L"*").c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE) return files;
    do {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
            files.push_back(directory + L"\\" + data.cFileName);
    } while (FindNextFileW(handle, &data));
    FindClose(handle);
    std::sort(files.begin(), files.end());
    return files;
}

}  // namespace

std::wstring RecoveryDirectory() {
    wchar_t localAppData[MAX_PATH] = {};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return std::wstring();
    return std::wstring(localAppData) + L"\\PaintRebuild\\AutoRecover";
}

std::wstring NewRecoveryPath(int generation, int index) {
    const std::wstring directory = RecoveryDirectory();
    if (directory.empty()) return std::wstring();
    EnsureDirectory(directory);
    wchar_t suffix[48];
    swprintf(suffix, 48, L"-%04d-%02d.prproj", generation % 10000, index);
    return directory + L"\\" + OwnPrefix() + Timestamp() + suffix;
}

bool WriteRecoveryInfo(const std::wstring& snapshotPath, const std::wstring& originalPath) {
    HANDLE file = CreateFileW((snapshotPath + L".info").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    const std::wstring text = L"PaintRebuild autorecovery\nOriginal: " +
                              (originalPath.empty() ? std::wstring(L"(untitled)") : originalPath) +
                              L"\nSaved: " + Timestamp() + L"\n";
    DWORD written = 0;
    const BOOL ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size() * sizeof(wchar_t)),
                              &written, nullptr);
    CloseHandle(file);
    return ok != FALSE;
}

std::vector<RecoveryEntry> ListRecovery(std::vector<std::wstring>* superseded) {
    std::vector<RecoveryEntry> entries;
    std::vector<std::wstring> legacy;
    for (const std::wstring& path : RecoveryFiles(kPrefix)) {
        if (!EndsWith(path, L".prproj") && !EndsWith(path, L".bmp")) continue;
        const DWORD owner = OwnerOf(FileName(path));
        if (owner == 0) legacy.push_back(path);
        else if (!IsLiveInstance(owner)) entries.push_back({path, ReadOriginal(path + L".info")});
    }
    if (!legacy.empty()) {   // sorted by timestamp, so the last one is the newest
        entries.push_back({legacy.back(), ReadOriginal(legacy.back() + L".info")});
        legacy.pop_back();
        if (superseded) *superseded = legacy;
    }
    return entries;
}

void ClearRecovery(const std::wstring& snapshotPath) {
    if (snapshotPath.empty()) return;
    DeleteFileW(snapshotPath.c_str());
    DeleteFileW((snapshotPath + L".info").c_str());
}

void ClearOwnRecovery(const std::vector<std::wstring>& keep) {
    for (const std::wstring& path : RecoveryFiles(OwnPrefix())) {
        const bool kept = std::any_of(keep.begin(), keep.end(), [&](const std::wstring& k) {
            return _wcsicmp(path.c_str(), k.c_str()) == 0 || _wcsicmp(path.c_str(), (k + L".info").c_str()) == 0;
        });
        if (!kept) DeleteFileW(path.c_str());
    }
}

bool IsNewerThanSnapshot(const std::wstring& file, const std::wstring& snapshotPath) {
    WIN32_FILE_ATTRIBUTE_DATA a{}, b{};
    if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &a) ||
        !GetFileAttributesExW(snapshotPath.c_str(), GetFileExInfoStandard, &b)) return false;
    return CompareFileTime(&a.ftLastWriteTime, &b.ftLastWriteTime) > 0;
}
