// Opens the Windows share sheet for one file.
#pragma once

#include <string>

// False when the sheet cannot be shown (old Windows, or a MinGW build).
bool ShareFile(void* hwnd, const std::wstring& path);
