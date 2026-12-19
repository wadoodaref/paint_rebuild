#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "batch_win.h"
#include "ui_theme.h"

#include <shobjidl.h>

#include <algorithm>
#include <cwchar>

#include "text_render.h"
#include "../core/paint_import.h"
#include "../core/psd.h"

namespace {

using namespace pr;

bool Exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

bool IsPictureName(const std::wstring& name) {
    const size_t dot = name.rfind(L'.');
    if (dot == std::wstring::npos) return false;
    std::wstring e = name.substr(dot + 1);
    for (wchar_t& c : e) c = static_cast<wchar_t>(towlower(c));
    return e == L"png" || e == L"jpg" || e == L"jpeg" || e == L"bmp" || e == L"gif" || e == L"tif" || e == L"tiff";
}

// The watermark as a small picture: white text with a dark shadow, cropped to its ink.
std::unique_ptr<Image> RenderMark(const std::wstring& text, int heightPx) {
    const int h = std::max(8, heightPx);
    const int w = static_cast<int>(text.size()) * h * 2 + 40;
    auto canvas = Image::Create(Size{w, h * 3}, MakeColor(0, 0, 0, 0));
    TextFormat f;
    f.heightPx = h;
    f.bold = true;
    f.effect = TextFormat::Effect::Shadow;
    f.effectColor = MakeColor(0, 0, 0, 255);
    RenderTextIntoImage(*canvas, Point{10, h / 2}, text, MakeColor(255, 255, 255, 255), f);
    const Rect ink = OpaqueBounds(*canvas);
    if (ink.w <= 0 || ink.h <= 0) return nullptr;
    canvas->Crop(ink);
    return canvas;
}

BatchOptions g_options;
std::wstring g_folder;
std::vector<std::wstring> g_files;

enum : int {
    kList = 10, kAddFiles, kAddFolder, kClear, kCount, kOut, kBrowse, kFormat, kQuality, kResize, kPercent,
    kMaxW, kMaxH, kMark, kPlace, kMarkSize, kOpacity, kSuffix, kStatus, kStart = IDOK, kClose = IDCANCEL
};
bool g_running = false, g_cancel = false, g_open = false;
int g_stepCount = 0;
std::function<bool(pr::Image&)> g_prepare;
constexpr int kSteps = 29;

HWND Add(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int id, int x, int y, int w, int h,
         DWORD exStyle = 0) {
    static HFONT font = CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                                    L"Segoe UI");
    HWND c = CreateWindowExW(exStyle, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, parent,
                             reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), nullptr, nullptr);
    if (c) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    pr::ui_theme::ApplyControlTheme(c);
    return c;
}
void Label(HWND p, const wchar_t* t, int x, int y, int w) { Add(p, L"Static", t, 0, 0, x, y + 3, w, 18); }
HWND Edit(HWND p, const wchar_t* t, int id, int x, int y, int w, DWORD extra = 0) {
    return Add(p, L"Edit", t, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL | extra, id, x, y, w, 22, WS_EX_CLIENTEDGE & 0);
}
HWND Combo(HWND p, int id, int x, int y, int w, std::initializer_list<const wchar_t*> items, int sel) {
    HWND c = Add(p, L"ComboBox", nullptr, CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, id, x, y, w, 200);
    for (const wchar_t* s : items) SendMessageW(c, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));
    SendMessageW(c, CB_SETCURSEL, sel, 0);
    return c;
}
int Number(HWND h, int id, int fallback, int lo, int hi) {
    BOOL ok = FALSE;
    const int v = static_cast<int>(GetDlgItemInt(h, id, &ok, FALSE));
    return std::max(lo, std::min(hi, ok ? v : fallback));
}
std::wstring Text(HWND h, int id) {
    wchar_t t[1024] = {};
    GetDlgItemTextW(h, id, t, 1024);
    return t;
}

void ShowCount(HWND hwnd) {
    wchar_t t[64];
    swprintf(t, 64, L"%d picture%ls", static_cast<int>(g_files.size()), g_files.size() == 1 ? L"" : L"s");
    SetDlgItemTextW(hwnd, kCount, t);
}
void AddFile(HWND hwnd, const std::wstring& path) {
    if (std::find(g_files.begin(), g_files.end(), path) != g_files.end()) return;
    g_files.push_back(path);
    SendDlgItemMessageW(hwnd, kList, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(path.c_str()));
}

void PickFiles(HWND hwnd) {
    std::vector<wchar_t> buffer(65536, 0);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFile = buffer.data();
    ofn.nMaxFile = static_cast<DWORD>(buffer.size());
    ofn.lpstrFilter = L"Pictures\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff\0All files\0*.*\0\0";
    ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return;
    const std::wstring first = buffer.data();
    const wchar_t* next = buffer.data() + first.size() + 1;
    if (!*next) { AddFile(hwnd, first); }
    else for (; *next; next += wcslen(next) + 1) AddFile(hwnd, first + L"\\" + next);
    ShowCount(hwnd);
}

bool PickFolder(HWND hwnd, std::wstring& folder) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) return false;
    DWORD flags = 0;
    dlg->GetOptions(&flags);
    dlg->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    bool ok = false;
    if (SUCCEEDED(dlg->Show(hwnd))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) { folder = path; ok = true; CoTaskMemFree(path); }
            item->Release();
        }
    }
    dlg->Release();
    return ok;
}

void AddFolder(HWND hwnd) {
    std::wstring folder;
    if (!PickFolder(hwnd, folder)) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((folder + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && IsPictureName(fd.cFileName)) AddFile(hwnd, folder + L"\\" + fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    ShowCount(hwnd);
}

void ReadOptions(HWND hwnd) {
    static const ImageFormat kFormats[] = {ImageFormat::Unknown, ImageFormat::Png, ImageFormat::Jpeg, ImageFormat::Bmp,
                                           ImageFormat::Gif, ImageFormat::Tiff};
    const int f = static_cast<int>(SendDlgItemMessageW(hwnd, kFormat, CB_GETCURSEL, 0, 0));
    g_options.format = kFormats[std::max(0, std::min(5, f))];
    g_options.quality = Number(hwnd, kQuality, 90, 1, 100);
    const int r = static_cast<int>(SendDlgItemMessageW(hwnd, kResize, CB_GETCURSEL, 0, 0));
    g_options.resize = r == 1 ? BatchResize::Percent : r == 2 ? BatchResize::Fit : BatchResize::None;
    g_options.percent = Number(hwnd, kPercent, 50, 1, 100);
    g_options.maxW = Number(hwnd, kMaxW, 1920, 1, 100000);
    g_options.maxH = Number(hwnd, kMaxH, 1080, 1, 100000);
    g_options.watermark = Text(hwnd, kMark);
    const int p = static_cast<int>(SendDlgItemMessageW(hwnd, kPlace, CB_GETCURSEL, 0, 0));
    static const MarkPlace kPlaces[] = {MarkPlace::BottomRight, MarkPlace::BottomLeft, MarkPlace::TopRight,
                                        MarkPlace::TopLeft, MarkPlace::Center};
    g_options.place = kPlaces[std::max(0, std::min(4, p))];
    g_options.markSizePercent = Number(hwnd, kMarkSize, 4, 1, 40);
    g_options.markOpacity = Number(hwnd, kOpacity, 60, 1, 100);
    g_options.suffix = Text(hwnd, kSuffix);
    g_options.applySteps = g_stepCount > 0 && IsDlgButtonChecked(hwnd, kSteps) == BST_CHECKED;
    g_folder = Text(hwnd, kOut);
}

void EnableRows(HWND hwnd) {
    const int f = static_cast<int>(SendDlgItemMessageW(hwnd, kFormat, CB_GETCURSEL, 0, 0));
    const int r = static_cast<int>(SendDlgItemMessageW(hwnd, kResize, CB_GETCURSEL, 0, 0));
    EnableWindow(GetDlgItem(hwnd, kQuality), f == 0 || f == 2);
    EnableWindow(GetDlgItem(hwnd, kPercent), r == 1);
    EnableWindow(GetDlgItem(hwnd, kMaxW), r == 2);
    EnableWindow(GetDlgItem(hwnd, kMaxH), r == 2);
}

void Start(HWND hwnd) {
    ReadOptions(hwnd);
    if (g_files.empty()) { SetDlgItemTextW(hwnd, kStatus, L"Add some pictures first."); return; }
    if (g_folder.empty()) { SetDlgItemTextW(hwnd, kStatus, L"Choose the folder to save into."); return; }
    CreateDirectoryW(g_folder.c_str(), nullptr);
    if (GetFileAttributesW(g_folder.c_str()) == INVALID_FILE_ATTRIBUTES) {
        SetDlgItemTextW(hwnd, kStatus, L"That folder cannot be used.");
        return;
    }
    g_running = true;
    g_cancel = false;
    SetDlgItemTextW(hwnd, kStart, L"Working...");
    EnableWindow(GetDlgItem(hwnd, kStart), FALSE);
    SetDlgItemTextW(hwnd, kClose, L"Stop");
    const int total = static_cast<int>(g_files.size());
    const BatchReport report = RunBatchJob(g_files, g_folder, g_options, [&](int index, bool ok) {
        wchar_t line[1100];
        swprintf(line, 1100, L"%ls  %ls", ok ? L"OK    " : L"FAILED", g_files[index].c_str());
        SendDlgItemMessageW(hwnd, kList, LB_DELETESTRING, index, 0);
        SendDlgItemMessageW(hwnd, kList, LB_INSERTSTRING, index, reinterpret_cast<LPARAM>(line));
        wchar_t status[100];
        swprintf(status, 100, L"%d of %d", index + 1, total);
        SetDlgItemTextW(hwnd, kStatus, status);
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (!IsDialogMessageW(hwnd, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
        }
        return !g_cancel && g_open;
    }, g_prepare);
    g_running = false;
    if (!g_open) return;   // window was closed while working
    wchar_t done[300];
    swprintf(done, 300, L"%d saved (%d copied unchanged), %d failed%ls", report.written, report.copied, report.failed,
             g_cancel ? L" - stopped" : L".");
    SetDlgItemTextW(hwnd, kStatus, done);
    SetDlgItemTextW(hwnd, kStart, L"Start");
    EnableWindow(GetDlgItem(hwnd, kStart), TRUE);
    SetDlgItemTextW(hwnd, kClose, L"Close");
}

LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE: {
            Label(hwnd, L"Pictures", 16, 12, 60);
            Add(hwnd, L"Button", L"Add pictures...", BS_PUSHBUTTON | WS_TABSTOP, kAddFiles, 90, 12, 110, 24);
            Add(hwnd, L"Button", L"Add folder...", BS_PUSHBUTTON | WS_TABSTOP, kAddFolder, 206, 12, 100, 24);
            Add(hwnd, L"Button", L"Clear", BS_PUSHBUTTON | WS_TABSTOP, kClear, 312, 12, 60, 24);
            Add(hwnd, L"Static", L"", SS_RIGHT, kCount, 420, 15, 124, 18);
            Add(hwnd, L"ListBox", nullptr, WS_BORDER | WS_VSCROLL | WS_HSCROLL | LBS_NOINTEGRALHEIGHT, kList, 16, 44, 528, 120);
            Label(hwnd, L"Save into", 16, 176, 60);
            Edit(hwnd, g_folder.c_str(), kOut, 90, 176, 366);
            Add(hwnd, L"Button", L"Browse...", BS_PUSHBUTTON | WS_TABSTOP, kBrowse, 462, 175, 82, 24);
            Label(hwnd, L"Format", 16, 212, 60);
            const int fsel = g_options.format == ImageFormat::Png ? 1 : g_options.format == ImageFormat::Jpeg ? 2 :
                             g_options.format == ImageFormat::Bmp ? 3 : g_options.format == ImageFormat::Gif ? 4 :
                             g_options.format == ImageFormat::Tiff ? 5 : 0;
            Combo(hwnd, kFormat, 90, 212, 180, {L"Keep each picture's format", L"PNG", L"JPEG", L"BMP", L"GIF", L"TIFF"}, fsel);
            Label(hwnd, L"JPEG quality", 290, 212, 80);
            Edit(hwnd, std::to_wstring(g_options.quality).c_str(), kQuality, 372, 212, 50, ES_NUMBER);
            Label(hwnd, L"Size", 16, 246, 60);
            Combo(hwnd, kResize, 90, 246, 180, {L"Keep size", L"Percent of the original", L"Fit inside a box"},
                  g_options.resize == BatchResize::Percent ? 1 : g_options.resize == BatchResize::Fit ? 2 : 0);
            Edit(hwnd, std::to_wstring(g_options.percent).c_str(), kPercent, 290, 246, 50, ES_NUMBER);
            Label(hwnd, L"%", 344, 246, 14);
            Edit(hwnd, std::to_wstring(g_options.maxW).c_str(), kMaxW, 376, 246, 60, ES_NUMBER);
            Label(hwnd, L"x", 442, 246, 12);
            Edit(hwnd, std::to_wstring(g_options.maxH).c_str(), kMaxH, 458, 246, 60, ES_NUMBER);
            Label(hwnd, L"Watermark", 16, 280, 70);
            Edit(hwnd, g_options.watermark.c_str(), kMark, 90, 280, 180);
            int psel = 0;
            switch (g_options.place) {
                case MarkPlace::BottomLeft: psel = 1; break;
                case MarkPlace::TopRight: psel = 2; break;
                case MarkPlace::TopLeft: psel = 3; break;
                case MarkPlace::Center: psel = 4; break;
                default: break;
            }
            Combo(hwnd, kPlace, 280, 280, 110, {L"Bottom right", L"Bottom left", L"Top right", L"Top left", L"Centre"}, psel);
            Label(hwnd, L"Size %", 398, 280, 40);
            Edit(hwnd, std::to_wstring(g_options.markSizePercent).c_str(), kMarkSize, 440, 280, 36, ES_NUMBER);
            Label(hwnd, L"Solid %", 16, 314, 70);
            Edit(hwnd, std::to_wstring(g_options.markOpacity).c_str(), kOpacity, 90, 314, 50, ES_NUMBER);
            Label(hwnd, L"Add to name", 170, 314, 80);
            Edit(hwnd, g_options.suffix.c_str(), kSuffix, 256, 314, 120);
            {
                wchar_t label[100];
                swprintf(label, 100, L"Apply my %d recorded step%ls first", g_stepCount, g_stepCount == 1 ? L"" : L"s");
                HWND box = Add(hwnd, L"Button", g_stepCount > 0 ? label : L"Apply recorded steps first (none recorded)",
                               BS_AUTOCHECKBOX | WS_TABSTOP, kSteps, 16, 344, 400, 20);
                EnableWindow(box, g_stepCount > 0);
                if (g_options.applySteps && g_stepCount > 0) CheckDlgButton(hwnd, kSteps, BST_CHECKED);
            }
            Add(hwnd, L"Static", L"Nothing is overwritten: a taken name gets (2), (3) ...", 0, 0, 16, 372, 400, 18);
            Add(hwnd, L"Static", L"", 0, kStatus, 16, 400, 360, 18);
            Add(hwnd, L"Button", L"Start", BS_DEFPUSHBUTTON | WS_TABSTOP, kStart, 384, 396, 76, 26);
            Add(hwnd, L"Button", L"Close", BS_PUSHBUTTON | WS_TABSTOP, kClose, 468, 396, 76, 26);
            for (const std::wstring& f : g_files) SendDlgItemMessageW(hwnd, kList, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(f.c_str()));
            ShowCount(hwnd);
            EnableRows(hwnd);
            return 0;
        }
        case WM_COMMAND: {
            const int id = LOWORD(wParam), code = HIWORD(wParam);
            if (g_running) {
                if (id == kClose) g_cancel = true;
                return 0;
            }
            if (id == kAddFiles) { PickFiles(hwnd); if (g_folder.empty() && !g_files.empty()) {
                    g_folder = g_files[0].substr(0, g_files[0].find_last_of(L'\\')) + L"\\Batch output";
                    SetDlgItemTextW(hwnd, kOut, g_folder.c_str()); } return 0; }
            if (id == kAddFolder) { AddFolder(hwnd); return 0; }
            if (id == kClear) { g_files.clear(); SendDlgItemMessageW(hwnd, kList, LB_RESETCONTENT, 0, 0); ShowCount(hwnd); return 0; }
            if (id == kBrowse) { std::wstring f; if (PickFolder(hwnd, f)) SetDlgItemTextW(hwnd, kOut, f.c_str()); return 0; }
            if ((id == kFormat || id == kResize) && code == CBN_SELCHANGE) { EnableRows(hwnd); return 0; }
            if (id == kStart) { Start(hwnd); return 0; }
            if (id == kClose) { ReadOptions(hwnd); g_open = false; DestroyWindow(hwnd); return 0; }
            return 0;
        }
        case WM_ERASEBKGND: {
            RECT rc;
            GetClientRect(hwnd, &rc);
            FillRect(reinterpret_cast<HDC>(wParam), &rc, ui_theme::ThemeBrush());
            return 1;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT: {
            const HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, ui_theme::ActiveTokens().kTextPrimary);
            SetBkMode(dc, TRANSPARENT);
            return reinterpret_cast<LRESULT>(ui_theme::ThemeBrush());
        }
        case WM_CLOSE:
            if (g_running) { g_cancel = true; return 0; }
            ReadOptions(hwnd);
            g_open = false;
            DestroyWindow(hwnd);
            return 0;
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

}  // namespace

BatchReport RunBatchJob(const std::vector<std::wstring>& files, const std::wstring& folder, const BatchOptions& o,
                        const std::function<bool(int, bool)>& progress,
                        const std::function<bool(Image&)>& prepare) {
    BatchReport report;
    for (size_t i = 0; i < files.size(); ++i) {
        const std::wstring& src = files[i];
        bool ok = false;
        const ImageFormat in = DetectFormat(src);
        const ImageFormat out = BatchOutputFormat(in, o);
        std::unique_ptr<Image> img;
        if (in == ImageFormat::Bmp) img = LoadBmp(src);
        else if (in == ImageFormat::Psd || in == ImageFormat::Psb) img = LoadPsd(src);
        else if (in == ImageFormat::Paint) {
            if (auto stack = LoadPaintProject(std::filesystem::path(src))) img = stack->Flatten();
        } else img = LoadImageWic(src);
        if (img && o.applySteps && prepare && !prepare(*img)) img.reset();   // steps that cannot run = failed file
        if (img) {
            const Size target = BatchSize(img->size(), o);
            const std::wstring dest = BatchOutputPath(folder, src, out, o, Exists);
            if (BatchIsCopyOnly(in, img->size(), o)) {
                ok = CopyFileW(src.c_str(), dest.c_str(), TRUE) != FALSE;
                if (ok) ++report.copied;
            } else {
                auto work = ScaleToSize(*img, target);
                if (!o.watermark.empty()) {
                    const int heightPx = std::max(10, std::min(work->width(), work->height()) * o.markSizePercent / 100);
                    if (auto mark = RenderMark(o.watermark, heightPx)) {
                        const int margin = std::max(6, heightPx / 2);
                        StampMark(*work, *mark, MarkPosition(work->size(), mark->size(), o.place, margin), o.markOpacity);
                    }
                }
                if (ExportNeedsOpaque(out)) FlattenOnWhite(*work);
                ok = out == ImageFormat::Bmp ? SaveBmp(*work, dest) : SaveImageWicQuality(*work, dest, o.quality);
            }
            if (ok) ++report.written;
        }
        if (!ok) { ++report.failed; report.failures.push_back(src); }
        if (progress && !progress(static_cast<int>(i), ok)) break;
    }
    return report;
}

void ShowBatchDialog(HWND owner, const std::wstring& startWith, int stepCount,
                     const std::function<bool(pr::Image&)>& prepare) {
    g_stepCount = stepCount;
    g_prepare = prepare;
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandle(nullptr);
        wc.lpszClassName = L"PaintRebuildBatch";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        RegisterClassW(&wc);
        registered = true;
    }
    g_files.clear();
    if (!startWith.empty()) {
        g_files.push_back(startWith);
        if (g_folder.empty()) g_folder = startWith.substr(0, startWith.find_last_of(L'\\')) + L"\\Batch output";
    }
    RECT frame{0, 0, 560, 436};
    AdjustWindowRectEx(&frame, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    const int w = frame.right - frame.left, h = frame.bottom - frame.top;
    RECT o{};
    GetWindowRect(owner, &o);
    g_open = true;
    g_running = false;
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"PaintRebuildBatch", L"Batch convert / resize",
                                WS_POPUP | WS_CAPTION | WS_SYSMENU, o.left + (o.right - o.left - w) / 2,
                                o.top + (o.bottom - o.top - h) / 2, w, h, owner, nullptr, GetModuleHandle(nullptr), nullptr);
    if (!hwnd) { g_open = false; return; }
    pr::ui_theme::ApplyDialogChrome(hwnd);
    EnableWindow(owner, FALSE);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    MSG message;
    while (g_open && GetMessageW(&message, nullptr, 0, 0)) {
        if (!IsDialogMessageW(hwnd, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
}
