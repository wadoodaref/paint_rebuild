// Portable launcher: the only file in the portable folder's root. Starts
// app\PaintRebuild.exe with the same arguments, so dropped files still open.
#include <windows.h>

#include <string>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR args, int show) {
    std::wstring self(32768, L'\0');
    self.resize(GetModuleFileNameW(nullptr, &self[0], static_cast<DWORD>(self.size())));
    const std::wstring target = self.substr(0, self.find_last_of(L'\\') + 1) + L"app\\PaintRebuild.exe";
    std::wstring command = L"\"" + target + L"\" " + args;

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = static_cast<WORD>(show);
    PROCESS_INFORMATION pi{};
    // The working folder is inherited, so relative file arguments keep their meaning.
    if (!CreateProcessW(target.c_str(), &command[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        MessageBoxW(nullptr, L"app\\PaintRebuild.exe is missing. Keep the app folder next to this file.",
                    L"PaintRebuild", MB_OK | MB_ICONERROR);
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
