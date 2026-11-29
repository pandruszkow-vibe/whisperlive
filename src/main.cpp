// WhisperLive — always-on-top live transcript of a microphone, using whisper.cpp.
// Single EXE: Win32 + WASAPI + statically linked whisper.cpp. Author: Opus 5.5
#include <windows.h>
#include <objbase.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "capture.h"
#include "icon.h"
#include "transcriber.h"

namespace {

constexpr wchar_t kAppName[] = L"WhisperLive";
constexpr wchar_t kRegKey[] = L"Software\\WhisperLive";
constexpr UINT WM_APP_TRAY = WM_APP + 1;
constexpr UINT WM_APP_UPDATE = WM_APP + 2;
constexpr UINT WM_APP_CAPTURE = WM_APP + 3;
constexpr UINT WM_APP_FIRSTRUN = WM_APP + 4;
constexpr UINT_PTR kTimerLevel = 1;
constexpr UINT_PTR kTimerTestExit = 2;
constexpr UINT_PTR kTimerDevice = 3;  // follows the system default mic / retries a lost device

enum : UINT {
    ID_LOAD_MODEL = 100,
    ID_TRANSLATE,
    ID_FAST,
    ID_TOGGLE_WINDOW,
    ID_COPY,
    ID_SAVE,
    ID_CLEAR,
    ID_EXIT,
    ID_FONT_BIGGER,
    ID_FONT_SMALLER,
    ID_TRANSPARENT,
    ID_DEV_DEFAULT = 200,
    ID_DEV_BASE = 201,  // 201..299 devices
    ID_LANG_BASE = 300,  // 300..399 languages
    ID_OPACITY_BASE = 400,
};

struct Lang {
    const char* code;
    const wchar_t* name;
};
const Lang kLangs[] = {
    {"auto", L"Auto-detect"}, {"en", L"English"},    {"pl", L"Polish"},     {"de", L"German"},
    {"fr", L"French"},        {"es", L"Spanish"},    {"it", L"Italian"},    {"pt", L"Portuguese"},
    {"nl", L"Dutch"},         {"uk", L"Ukrainian"},  {"ru", L"Russian"},    {"cs", L"Czech"},
    {"sv", L"Swedish"},       {"tr", L"Turkish"},    {"ar", L"Arabic"},     {"hi", L"Hindi"},
    {"ja", L"Japanese"},      {"ko", L"Korean"},     {"zh", L"Chinese"},
};
const int kOpacities[] = {100, 90, 80, 70, 60, 50};

// ---------------------------------------------------------------- settings
struct Settings {
    std::wstring modelPath;
    std::wstring deviceId;  // empty = system default
    std::string language = "auto";
    bool translate = false;
    bool fast = false;
    int fontPt = 18;
    int opacity = 90;
    bool transparentBg = false;  // subtitle mode: only the outlined text is visible
    bool visible = true;
    bool hasRect = false;
    RECT rect{};
};

std::wstring RegStr(HKEY k, const wchar_t* name, const std::wstring& def) {
    wchar_t buf[2048];
    DWORD size = sizeof(buf), type = 0;
    if (RegQueryValueExW(k, name, nullptr, &type, reinterpret_cast<BYTE*>(buf), &size) == ERROR_SUCCESS &&
        type == REG_SZ) {
        buf[std::min<size_t>(size / sizeof(wchar_t), 2047)] = 0;
        return buf;
    }
    return def;
}
DWORD RegDword(HKEY k, const wchar_t* name, DWORD def) {
    DWORD v = 0, size = sizeof(v), type = 0;
    if (RegQueryValueExW(k, name, nullptr, &type, reinterpret_cast<BYTE*>(&v), &size) == ERROR_SUCCESS &&
        type == REG_DWORD)
        return v;
    return def;
}
void RegPutStr(HKEY k, const wchar_t* name, const std::wstring& v) {
    RegSetValueExW(k, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(v.c_str()), DWORD((v.size() + 1) * sizeof(wchar_t)));
}
void RegPutDword(HKEY k, const wchar_t* name, DWORD v) {
    RegSetValueExW(k, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&v), sizeof(v));
}

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

Settings LoadSettings() {
    Settings s;
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return s;
    s.modelPath = RegStr(k, L"ModelPath", L"");
    s.deviceId = RegStr(k, L"DeviceId", L"");
    s.language = Narrow(RegStr(k, L"Language", L"auto"));
    if (std::none_of(std::begin(kLangs), std::end(kLangs), [&](const Lang& l) { return s.language == l.code; }))
        s.language = "auto";
    s.translate = RegDword(k, L"Translate", 0) != 0;
    s.fast = RegDword(k, L"Fast", 0) != 0;
    s.fontPt = std::clamp<int>(int(RegDword(k, L"FontPt", 18)), 8, 96);
    s.opacity = std::clamp<int>(int(RegDword(k, L"Opacity", 90)), 30, 100);
    s.visible = RegDword(k, L"Visible", 1) != 0;
    s.transparentBg = RegDword(k, L"TransparentBg", 0) != 0;
    if (RegDword(k, L"HasRect", 0)) {
        s.hasRect = true;
        s.rect.left = LONG(RegDword(k, L"Left", 0));
        s.rect.top = LONG(RegDword(k, L"Top", 0));
        s.rect.right = LONG(RegDword(k, L"Right", 0));
        s.rect.bottom = LONG(RegDword(k, L"Bottom", 0));
    }
    RegCloseKey(k);
    return s;
}

void SaveSettings(const Settings& s) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegKey, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return;
    RegPutStr(k, L"ModelPath", s.modelPath);
    RegPutStr(k, L"DeviceId", s.deviceId);
    RegPutStr(k, L"Language", Widen(s.language));
    RegPutDword(k, L"Translate", s.translate);
    RegPutDword(k, L"Fast", s.fast);
    RegPutDword(k, L"FontPt", DWORD(s.fontPt));
    RegPutDword(k, L"Opacity", DWORD(s.opacity));
    RegPutDword(k, L"Visible", s.visible);
    RegPutDword(k, L"TransparentBg", s.transparentBg);
    RegPutDword(k, L"HasRect", s.hasRect);
    RegPutDword(k, L"Left", DWORD(s.rect.left));
    RegPutDword(k, L"Top", DWORD(s.rect.top));
    RegPutDword(k, L"Right", DWORD(s.rect.right));
    RegPutDword(k, L"Bottom", DWORD(s.rect.bottom));
    RegCloseKey(k);
}

// ---------------------------------------------------------------- app state
struct App {
    HINSTANCE inst = nullptr;
    HWND hwnd = nullptr;
    Settings cfg;
    std::unique_ptr<Transcriber> tr;
    AudioCapture capture;
    std::vector<CaptureDevice> menuDevices;  // devices as listed in the last menu

    // capture status (written by capture thread, read by UI)
    CRITICAL_SECTION capLock;
    bool capRunning = false;
    std::wstring capMsg = L"Microphone not started";

    HICON iconIdle = nullptr, iconLive = nullptr, iconBusy = nullptr, iconBig = nullptr;
    HICON trayShown = nullptr;
    NOTIFYICONDATAW nid{};
    UINT msgTaskbarCreated = 0;

    HFONT fontText = nullptr, fontStatus = nullptr;
    UINT dpi = 96;
    float levelShown = 0;
    bool revealed = false;    // transparent mode: background shown while the mouse is over the window
    bool inSizeMove = false;

    // test hooks
    std::wstring testOut;
    std::wstring overrideDevice;  // e.g. wav:C:\file.wav
};
App g;

int Scale(int v) { return MulDiv(v, int(g.dpi), 96); }

void RebuildFonts() {
    if (g.fontText) DeleteObject(g.fontText);
    if (g.fontStatus) DeleteObject(g.fontStatus);
    // Candara (ships with Windows Vista and later); GDI substitutes a similar face if it is missing.
    // Greyscale anti-aliasing: ClearType colour fringes look wrong against a black outline.
    g.fontText = CreateFontW(-MulDiv(g.cfg.fontPt, int(g.dpi), 72), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                             DEFAULT_PITCH | FF_SWISS, L"Candara");
    g.fontStatus = CreateFontW(-MulDiv(9, int(g.dpi), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS,
                               L"Segoe UI");
}

// Background colour-key for transparent mode. Near-black, so anti-aliased edges of the black
// outline blend into black rather than into a visible fringe colour.
constexpr COLORREF kKey = RGB(0, 0, 1);

// Keyed pixels are click-through, so in transparent mode the background is revealed while
// the pointer is over the window (entered via the text), letting the user move/resize it.
bool KeyedNow() { return g.cfg.transparentBg && !g.revealed; }

void ApplyOpacity() {
    SetLayeredWindowAttributes(g.hwnd, kKey, BYTE(g.cfg.opacity * 255 / 100), LWA_ALPHA | (KeyedNow() ? LWA_COLORKEY : 0));
}

void SetRevealed(bool r) {
    if (g.revealed == r) return;
    g.revealed = r;
    ApplyOpacity();
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

// Draws text with a black outline by stamping it at offsets around a circle, then the fill.
// Keeps GDI's anti-aliasing (a path-based StrokeAndFillPath outline would be aliased).
void DrawOutlined(HDC dc, const std::wstring& text, RECT r, UINT fmt, COLORREF fill, int radius, bool outline = true) {
    if (text.empty()) return;
    if (outline && radius > 0) {
        SetTextColor(dc, RGB(0, 0, 0));
        const int steps = radius <= 2 ? 8 : 16;
        for (int ring = radius; ring > 0; ring -= std::max(1, radius / 2)) {
            for (int i = 0; i < steps; ++i) {
                double a = 2 * 3.14159265358979 * i / steps;
                int dx = int(std::lround(std::cos(a) * ring)), dy = int(std::lround(std::sin(a) * ring));
                RECT o{r.left + dx, r.top + dy, r.right + dx, r.bottom + dy};
                DrawTextW(dc, text.c_str(), int(text.size()), &o, fmt);
            }
        }
    }
    SetTextColor(dc, fill);
    DrawTextW(dc, text.c_str(), int(text.size()), &r, fmt);
}

// ---------------------------------------------------------------- tray
void UpdateTray() {
    Transcriber::View v = g.tr->Snapshot(0);
    EnterCriticalSection(&g.capLock);
    bool running = g.capRunning;
    std::wstring capMsg = g.capMsg;
    LeaveCriticalSection(&g.capLock);

    HICON want = v.loading ? g.iconBusy : (v.modelReady && running ? g.iconLive : g.iconIdle);
    std::wstring tip = std::wstring(kAppName) + L" — " +
                       (v.loading ? L"loading model" : v.modelReady ? v.modelName : L"no model loaded") + L"\n" + capMsg;
    if (tip.size() > 127) tip.resize(127);
    if (want == g.trayShown && wcscmp(g.nid.szTip, tip.c_str()) == 0) return;
    g.trayShown = want;
    g.nid.hIcon = want;
    wcsncpy(g.nid.szTip, tip.c_str(), 127);
    g.nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP;
    Shell_NotifyIconW(NIM_MODIFY, &g.nid);
}

void AddTray() {
    g.nid = {};
    g.nid.cbSize = sizeof(g.nid);
    g.nid.hWnd = g.hwnd;
    g.nid.uID = 1;
    g.nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP;
    g.nid.uCallbackMessage = WM_APP_TRAY;
    g.nid.hIcon = g.iconIdle;
    g.trayShown = g.iconIdle;
    wcscpy(g.nid.szTip, kAppName);
    Shell_NotifyIconW(NIM_ADD, &g.nid);
    g.nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &g.nid);
}

// ---------------------------------------------------------------- actions
void StartCapture() {
    g.capture.Stop();
    g.tr->ResetAudio();
    std::wstring id = g.overrideDevice.empty() ? g.cfg.deviceId : g.overrideDevice;
    g.capture.Start(
        id, [](const float* s, size_t n) { g.tr->Push(s, n); },
        [](bool running, const std::wstring& msg) {
            EnterCriticalSection(&g.capLock);
            g.capRunning = running;
            g.capMsg = msg;
            LeaveCriticalSection(&g.capLock);
            PostMessageW(g.hwnd, WM_APP_CAPTURE, 0, 0);
        });
}

void PushOptions() {
    Transcriber::Options o;
    o.language = g.cfg.language;
    o.translate = g.cfg.translate;
    o.fast = g.cfg.fast;
    g.tr->SetOptions(o);
}

void LoadModelDialog() {
    wchar_t file[MAX_PATH * 4] = L"";
    if (!g.cfg.modelPath.empty()) wcsncpy(file, g.cfg.modelPath.c_str(), MAX_PATH * 4 - 1);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g.hwnd;
    ofn.lpstrFilter = L"Whisper ggml models (*.bin)\0*.bin\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH * 4;
    ofn.lpstrTitle = L"Choose a whisper.cpp model (ggml-*.bin)";
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&ofn)) return;
    g.cfg.modelPath = file;
    SaveSettings(g.cfg);
    g.tr->LoadModel(g.cfg.modelPath);
}

void CopyTranscript() {
    std::wstring t = g.tr->FullTranscript();
    if (!OpenClipboard(g.hwnd)) return;
    EmptyClipboard();
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * sizeof(wchar_t));
    if (h) {
        memcpy(GlobalLock(h), t.c_str(), (t.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(h);
        if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
    }
    CloseClipboard();
}

bool WriteUtf8File(const std::wstring& path, const std::wstring& text) {
    std::string s = Narrow(text);
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD w = 0;
    BOOL ok = WriteFile(f, s.data(), DWORD(s.size()), &w, nullptr);
    CloseHandle(f);
    return ok && w == s.size();
}

void SaveTranscriptDialog() {
    wchar_t file[MAX_PATH * 4] = L"transcript.txt";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g.hwnd;
    ofn.lpstrFilter = L"Text files (*.txt)\0*.txt\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH * 4;
    ofn.lpstrDefExt = L"txt";
    ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetSaveFileNameW(&ofn)) return;
    if (!WriteUtf8File(file, g.tr->FullTranscript()))
        MessageBoxW(g.hwnd, L"Could not write the file.", kAppName, MB_ICONERROR);
}

void SetVisible(bool v) {
    g.cfg.visible = v;
    ShowWindow(g.hwnd, v ? SW_SHOWNOACTIVATE : SW_HIDE);
    if (v) SetTimer(g.hwnd, kTimerLevel, 100, nullptr);
    else KillTimer(g.hwnd, kTimerLevel);
    SaveSettings(g.cfg);
}

void ShowMenu(POINT pt) {
    Transcriber::View v = g.tr->Snapshot(0);
    HMENU m = CreatePopupMenu();

    std::wstring head = v.loading ? L"Loading model…" : v.modelReady ? L"Model: " + v.modelName : L"No model loaded";
    AppendMenuW(m, MF_STRING | MF_GRAYED, 0, head.c_str());
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);

    HMENU dev = CreatePopupMenu();
    g.menuDevices = EnumerateCaptureDevices();
    bool any = false;
    AppendMenuW(dev, MF_STRING | (g.cfg.deviceId.empty() ? MF_CHECKED : 0), ID_DEV_DEFAULT, L"System default");
    AppendMenuW(dev, MF_SEPARATOR, 0, nullptr);
    for (size_t i = 0; i < g.menuDevices.size() && i < 98; ++i) {
        const auto& d = g.menuDevices[i];
        bool sel = d.id == g.cfg.deviceId;
        any |= sel;
        std::wstring label = d.name + (d.isDefault ? L"  (default)" : L"");
        AppendMenuW(dev, MF_STRING | (sel ? MF_CHECKED : 0), ID_DEV_BASE + UINT(i), label.c_str());
    }
    if (g.menuDevices.empty()) AppendMenuW(dev, MF_STRING | MF_GRAYED, 0, L"(no capture devices found)");
    if (!g.cfg.deviceId.empty() && !any) AppendMenuW(dev, MF_STRING | MF_GRAYED | MF_CHECKED, 0, L"(saved device not present)");
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(dev), L"Microphone");

    AppendMenuW(m, MF_STRING, ID_LOAD_MODEL, L"Load model…");

    HMENU lang = CreatePopupMenu();
    for (size_t i = 0; i < std::size(kLangs); ++i)
        AppendMenuW(lang, MF_STRING | (g.cfg.language == kLangs[i].code ? MF_CHECKED : 0), ID_LANG_BASE + UINT(i),
                    kLangs[i].name);
    UINT multiFlag = (v.modelReady && !v.multilingual) ? MF_GRAYED : 0;
    AppendMenuW(m, MF_POPUP | multiFlag, reinterpret_cast<UINT_PTR>(lang),
                multiFlag ? L"Language (English-only model)" : L"Language");
    AppendMenuW(m, MF_STRING | multiFlag | (g.cfg.translate ? MF_CHECKED : 0), ID_TRANSLATE, L"Translate to English");
    AppendMenuW(m, MF_STRING | (g.cfg.fast ? MF_CHECKED : 0), ID_FAST, L"Fast mode (lower latency, less accurate)");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);

    HMENU op = CreatePopupMenu();
    for (size_t i = 0; i < std::size(kOpacities); ++i) {
        std::wstring t = std::to_wstring(kOpacities[i]) + L"%";
        AppendMenuW(op, MF_STRING | (g.cfg.opacity == kOpacities[i] ? MF_CHECKED : 0), ID_OPACITY_BASE + UINT(i), t.c_str());
    }
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(op), L"Opacity");
    AppendMenuW(m, MF_STRING | (g.cfg.transparentBg ? MF_CHECKED : 0), ID_TRANSPARENT, L"Transparent background (subtitle style)");
    AppendMenuW(m, MF_STRING, ID_FONT_BIGGER, L"Larger text\tCtrl+Wheel");
    AppendMenuW(m, MF_STRING, ID_FONT_SMALLER, L"Smaller text");
    AppendMenuW(m, MF_STRING, ID_TOGGLE_WINDOW, IsWindowVisible(g.hwnd) ? L"Hide window\tEsc" : L"Show window");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_COPY, L"Copy transcript\tCtrl+C");
    AppendMenuW(m, MF_STRING, ID_SAVE, L"Save transcript…\tCtrl+S");
    AppendMenuW(m, MF_STRING, ID_CLEAR, L"Clear transcript");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_EXIT, L"Exit");

    SetForegroundWindow(g.hwnd);
    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, g.hwnd, nullptr);
    PostMessageW(g.hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);  // destroys submenus too
    if (cmd) SendMessageW(g.hwnd, WM_COMMAND, cmd, 0);
}

void OnCommand(UINT id) {
    if (id == ID_DEV_DEFAULT || (id >= ID_DEV_BASE && id < ID_DEV_BASE + 99)) {
        std::wstring nid;
        if (id != ID_DEV_DEFAULT) {
            size_t i = id - ID_DEV_BASE;
            if (i >= g.menuDevices.size()) return;
            nid = g.menuDevices[i].id;
        }
        g.cfg.deviceId = nid;
        g.overrideDevice.clear();
        SaveSettings(g.cfg);
        StartCapture();
        return;
    }
    if (id >= ID_LANG_BASE && id < ID_LANG_BASE + std::size(kLangs)) {
        g.cfg.language = kLangs[id - ID_LANG_BASE].code;
        SaveSettings(g.cfg);
        PushOptions();
        return;
    }
    if (id >= ID_OPACITY_BASE && id < ID_OPACITY_BASE + std::size(kOpacities)) {
        g.cfg.opacity = kOpacities[id - ID_OPACITY_BASE];
        ApplyOpacity();
        SaveSettings(g.cfg);
        return;
    }
    switch (id) {
        case ID_LOAD_MODEL: LoadModelDialog(); break;
        case ID_TRANSLATE: g.cfg.translate = !g.cfg.translate; SaveSettings(g.cfg); PushOptions(); break;
        case ID_FAST: g.cfg.fast = !g.cfg.fast; SaveSettings(g.cfg); PushOptions(); break;
        case ID_TOGGLE_WINDOW: SetVisible(!IsWindowVisible(g.hwnd)); break;
        case ID_COPY: CopyTranscript(); break;
        case ID_SAVE: SaveTranscriptDialog(); break;
        case ID_CLEAR: g.tr->ClearTranscript(); break;
        case ID_TRANSPARENT:
            g.cfg.transparentBg = !g.cfg.transparentBg;
            g.revealed = false;
            ApplyOpacity();
            SaveSettings(g.cfg);
            InvalidateRect(g.hwnd, nullptr, FALSE);
            break;
        case ID_FONT_BIGGER:
        case ID_FONT_SMALLER:
            g.cfg.fontPt = std::clamp(g.cfg.fontPt + (id == ID_FONT_BIGGER ? 2 : -2), 8, 96);
            RebuildFonts();
            SaveSettings(g.cfg);
            InvalidateRect(g.hwnd, nullptr, FALSE);
            break;
        case ID_EXIT: DestroyWindow(g.hwnd); break;
    }
}

// ---------------------------------------------------------------- painting
void DrawLevelBar(HDC dc, int w, bool capRunning) {
    RECT strip{0, 0, w, Scale(3)};
    HBRUSH bg = CreateSolidBrush(KeyedNow() ? kKey : RGB(18, 18, 22));
    FillRect(dc, &strip, bg);
    DeleteObject(bg);
    float db = 20.0f * std::log10(g.levelShown + 1e-9f);
    float frac = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
    RECT bar{0, 0, LONG(w * frac), Scale(3)};
    HBRUSH barBrush = CreateSolidBrush(capRunning ? (frac > 0.92f ? RGB(230, 80, 60) : RGB(70, 190, 110)) : RGB(90, 90, 90));
    FillRect(dc, &bar, barBrush);
    DeleteObject(barBrush);
}

void Paint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right, h = rc.bottom;
    if (w <= 0 || h <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }
    if (ps.rcPaint.top >= 0 && ps.rcPaint.bottom <= Scale(3)) {
        // Only the level meter is dirty (10 Hz timer): skip the outlined-text redraw.
        EnterCriticalSection(&g.capLock);
        bool running = g.capRunning;
        LeaveCriticalSection(&g.capLock);
        HDC mdc = CreateCompatibleDC(hdc);  // composite off-screen: no flicker
        HBITMAP mbmp = CreateCompatibleBitmap(hdc, w, Scale(3));
        HGDIOBJ old = SelectObject(mdc, mbmp);
        DrawLevelBar(mdc, w, running);
        BitBlt(hdc, 0, 0, w, Scale(3), mdc, 0, 0, SRCCOPY);
        SelectObject(mdc, old);
        DeleteObject(mbmp);
        DeleteDC(mdc);
        EndPaint(hwnd, &ps);
        return;
    }
    HDC dc = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);

    HBRUSH bg = CreateSolidBrush(KeyedNow() ? kKey : RGB(18, 18, 22));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);

    Transcriber::View v = g.tr->Snapshot(2000);  // only the tail can be visible
    EnterCriticalSection(&g.capLock);
    bool capRunning = g.capRunning;
    std::wstring capMsg = g.capMsg;
    LeaveCriticalSection(&g.capLock);

    const int pad = Scale(12);

    DrawLevelBar(dc, w, capRunning);  // level meter along the top edge

    // status line
    SelectObject(dc, g.fontStatus);
    TEXTMETRICW tm;
    GetTextMetricsW(dc, &tm);
    RECT st{pad, Scale(6), w - pad, Scale(6) + tm.tmHeight};
    std::wstring status = (capRunning ? L"● " : L"○ ") + capMsg + L"   ·   " + v.status;
    DrawOutlined(dc, status, st, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX | DT_LEFT,
                 capRunning ? RGB(170, 170, 180) : RGB(230, 150, 90), Scale(1), KeyedNow());

    // transcript, bottom-aligned like captions
    SelectObject(dc, g.fontText);
    RECT area{pad, st.bottom + Scale(6), w - pad, h - pad};
    std::wstring committed = v.committed;
    std::wstring full = committed;
    if (!v.tentative.empty()) {
        if (!full.empty() && full.back() != L'\n' && full.back() != L' ') full += L' ';
        full += v.tentative;
    }
    if (full.empty()) {
        full = v.modelReady ? L"Listening…"
                            : (v.loading ? L"Loading model…" : L"No model loaded.\nRight-click here or the tray icon → Load model…");
        committed.clear();
    }
    if (area.right > area.left && area.bottom > area.top) {
        const UINT fmt = DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL | DT_LEFT;
        TEXTMETRICW ttm;
        GetTextMetricsW(dc, &ttm);
        const int outline = std::max(2, int(std::lround(ttm.tmHeight * 0.075)));  // ~7.5 % of line height
        area.left += outline;  // keep the outline inside the clip
        area.right -= outline;
        area.bottom -= outline;
        RECT calc{0, 0, area.right - area.left, 0};
        DrawTextW(dc, full.c_str(), int(full.size()), &calc, fmt | DT_CALCRECT);
        int textH = calc.bottom;
        RECT draw = area;
        draw.top = area.bottom - textH;  // may be above area.top: clipped
        draw.bottom = area.bottom;
        RECT clipRect{area.left - outline, area.top, area.right + outline, area.bottom + outline};
        HRGN clip = CreateRectRgnIndirect(&clipRect);
        SelectClipRgn(dc, clip);
        // Greedy word wrap is prefix-stable, so drawing the whole text (outline + light grey)
        // and then the committed prefix in white at the same origin yields a two-tone result.
        DrawOutlined(dc, full, draw, fmt, RGB(175, 175, 182), outline);
        if (!committed.empty()) DrawOutlined(dc, committed, draw, fmt, RGB(255, 255, 255), 0, false);
        SelectClipRgn(dc, nullptr);
        DeleteObject(clip);
    }

    BitBlt(hdc, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(hwnd, &ps);
}

void SaveWindowRect() {
    WINDOWPLACEMENT wp{sizeof(wp)};
    if (GetWindowPlacement(g.hwnd, &wp)) {
        RECT r;
        GetWindowRect(g.hwnd, &r);
        g.cfg.rect = r;
        g.cfg.hasRect = true;
        SaveSettings(g.cfg);
    }
}

// ---------------------------------------------------------------- window proc
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g.msgTaskbarCreated && g.msgTaskbarCreated) {
        AddTray();
        g.trayShown = nullptr;
        UpdateTray();
        return 0;
    }
    switch (msg) {
        case WM_PAINT: Paint(hwnd); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_NCHITTEST: {
            POINT p{short(LOWORD(lp)), short(HIWORD(lp))};
            RECT r;
            GetWindowRect(hwnd, &r);
            const int b = Scale(7);
            bool L = p.x < r.left + b, R = p.x >= r.right - b, T = p.y < r.top + b, B = p.y >= r.bottom - b;
            if (T && L) return HTTOPLEFT;
            if (T && R) return HTTOPRIGHT;
            if (B && L) return HTBOTTOMLEFT;
            if (B && R) return HTBOTTOMRIGHT;
            if (L) return HTLEFT;
            if (R) return HTRIGHT;
            if (T) return HTTOP;
            if (B) return HTBOTTOM;
            return HTCAPTION;  // drag anywhere
        }
        case WM_NCLBUTTONDBLCLK: return 0;  // no maximise on double-click
        case WM_NCRBUTTONDOWN: return 0;  // avoid DefWindowProc's system-menu handling
        case WM_NCRBUTTONUP: {
            POINT p{short(LOWORD(lp)), short(HIWORD(lp))};
            ShowMenu(p);
            return 0;
        }
        case WM_CONTEXTMENU: {
            POINT p;
            GetCursorPos(&p);
            ShowMenu(p);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            mmi->ptMinTrackSize.x = Scale(220);
            mmi->ptMinTrackSize.y = Scale(80);
            return 0;
        }
        case WM_SIZE: InvalidateRect(hwnd, nullptr, FALSE); return 0;
        case WM_ENTERSIZEMOVE: g.inSizeMove = true; return 0;
        case WM_EXITSIZEMOVE: {
            g.inSizeMove = false;
            SaveWindowRect();
            POINT p;
            RECT r;
            GetCursorPos(&p);
            GetWindowRect(hwnd, &r);
            if (!PtInRect(&r, p)) SetRevealed(false);
            return 0;
        }
        case WM_NCMOUSEMOVE:
            if (g.cfg.transparentBg && !g.revealed) {
                SetRevealed(true);
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE | TME_NONCLIENT, hwnd, 0};
                TrackMouseEvent(&tme);
            }
            break;  // fall through to DefWindowProc
        case WM_NCMOUSELEAVE:
            if (!g.inSizeMove) SetRevealed(false);
            return 0;
        case WM_DPICHANGED: {
            g.dpi = HIWORD(wp);
            RebuildFonts();
            auto* r = reinterpret_cast<RECT*>(lp);
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEWHEEL:
            if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL)
                OnCommand(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? ID_FONT_BIGGER : ID_FONT_SMALLER);
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) SetVisible(false);
            else if (wp == 'C' && (GetKeyState(VK_CONTROL) & 0x8000)) CopyTranscript();
            else if (wp == 'S' && (GetKeyState(VK_CONTROL) & 0x8000)) SaveTranscriptDialog();
            return 0;
        case WM_COMMAND: OnCommand(LOWORD(wp)); return 0;
        case WM_TIMER:
            if (wp == kTimerLevel) {
                float l = g.capture.Level();
                if (std::fabs(l - g.levelShown) > 1e-4f) {
                    g.levelShown = l;
                    RECT bar{0, 0, 0, Scale(3)};
                    GetClientRect(hwnd, &bar);
                    bar.bottom = Scale(3);
                    InvalidateRect(hwnd, &bar, FALSE);
                }
            } else if (wp == kTimerDevice) {
                // Following "System default": restart when Windows switches the default mic, and
                // retry when the device went away.
                if (g.overrideDevice.empty() && g.cfg.deviceId.empty()) {
                    EnterCriticalSection(&g.capLock);
                    bool running = g.capRunning;
                    LeaveCriticalSection(&g.capLock);
                    static std::wstring lastTried;
                    static DWORD lastTry = 0;
                    std::wstring def = DefaultCaptureId();
                    bool changed = !def.empty() && def != g.capture.CurrentId();
                    bool retry = !def.empty() && !running && (def != lastTried || GetTickCount() - lastTry > 10000);
                    if (changed || retry) {  // failing device: retry at most every 10 s
                        lastTried = def;
                        lastTry = GetTickCount();
                        StartCapture();
                    }
                }
            } else if (wp == kTimerTestExit) {
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_APP_TRAY: {
            // Explorer (NOTIFYICON_VERSION_4) sends both the raw mouse message and the V4 event
            // for one click (WM_LBUTTONUP + NIN_SELECT, WM_RBUTTONUP + WM_CONTEXTMENU); other
            // shells may send only one of them. Act on the first and ignore its twin.
            static DWORD lastAction = 0;
            static UINT lastKind = 0;
            UINT ev = LOWORD(lp);
            UINT kind = (ev == WM_CONTEXTMENU || ev == WM_RBUTTONUP) ? 1
                        : (ev == NIN_SELECT || ev == NIN_KEYSELECT || ev == WM_LBUTTONUP) ? 2 : 0;
            if (!kind) return 0;
            DWORD now = GetTickCount();
            if (kind == lastKind && now - lastAction < 400) return 0;
            lastKind = kind;
            lastAction = now;  // arm before the modal menu: its loop can dispatch the twin event
            if (kind == 1) {
                POINT p;
                if (ev == WM_CONTEXTMENU) p = POINT{short(LOWORD(wp)), short(HIWORD(wp))};  // V4 anchor (keyboard-safe)
                else GetCursorPos(&p);
                ShowMenu(p);
            } else {
                SetVisible(!IsWindowVisible(hwnd));
            }
            lastAction = GetTickCount();  // after the (modal) menu closes
            return 0;
        }
        case WM_APP_UPDATE:
        case WM_APP_CAPTURE:
            UpdateTray();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_APP_FIRSTRUN:
            LoadModelDialog();
            return 0;
        case WM_DESTROY:
            if (!g.testOut.empty()) WriteUtf8File(g.testOut, g.tr->FullTranscript());
            Shell_NotifyIconW(NIM_DELETE, &g.nid);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

RECT DefaultRect() {
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int w = std::min<int>(Scale(900), (wa.right - wa.left) * 9 / 10);
    int h = Scale(170);
    int x = wa.left + ((wa.right - wa.left) - w) / 2;
    int y = wa.bottom - h - Scale(40);
    return RECT{x, y, x + w, y + h};
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    g.inst = inst;
    InitializeCriticalSection(&g.capLock);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g.cfg = LoadSettings();

    // Command line: --model <path>  --wav <path>  --test-exit-after <sec>  --test-out <path>
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    double testExit = 0;
    std::wstring cliModel;
    for (int i = 1; argv && i < argc; ++i) {
        std::wstring a = argv[i];
        bool more = i + 1 < argc;
        if (a == L"--model" && more) cliModel = argv[++i];
        else if (a == L"--wav" && more) g.overrideDevice = std::wstring(L"wav:") + argv[++i];
        else if (a == L"--test-exit-after" && more) testExit = _wtof(argv[++i]);
        else if (a == L"--test-out" && more) g.testOut = argv[++i];
    }
    if (argv) LocalFree(argv);
    if (!cliModel.empty()) g.cfg.modelPath = cliModel;

    g.iconIdle = MakeMicIcon(GetSystemMetrics(SM_CXSMICON) * 2, RGB(110, 110, 120));
    g.iconLive = MakeMicIcon(GetSystemMetrics(SM_CXSMICON) * 2, RGB(214, 48, 49));
    g.iconBusy = MakeMicIcon(GetSystemMetrics(SM_CXSMICON) * 2, RGB(225, 150, 30));
    g.iconBig = MakeMicIcon(GetSystemMetrics(SM_CXICON) * 2, RGB(214, 48, 49));

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = g.iconBig;
    wc.hIconSm = g.iconLive;
    wc.lpszClassName = L"WhisperLiveWnd";
    RegisterClassExW(&wc);

    g.dpi = 96;
    RECT r = DefaultRect();
    if (g.cfg.hasRect && MonitorFromRect(&g.cfg.rect, MONITOR_DEFAULTTONULL)) r = g.cfg.rect;

    g.hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, wc.lpszClassName, kAppName, WS_POPUP,
                             r.left, r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, nullptr);
    if (!g.hwnd) return 1;
    g.dpi = GetDpiForWindow(g.hwnd);
    if (!g.dpi) g.dpi = 96;
    if (!g.cfg.hasRect) {
        r = DefaultRect();
        SetWindowPos(g.hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    RebuildFonts();
    ApplyOpacity();

    g.msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    g.tr = std::make_unique<Transcriber>([] { PostMessageW(g.hwnd, WM_APP_UPDATE, 0, 0); });
    PushOptions();
    AddTray();

    if (g.cfg.visible || !g.overrideDevice.empty()) {
        ShowWindow(g.hwnd, SW_SHOWNOACTIVATE);
        SetTimer(g.hwnd, kTimerLevel, 100, nullptr);
    }
    StartCapture();
    if (!g.cfg.modelPath.empty() && GetFileAttributesW(g.cfg.modelPath.c_str()) != INVALID_FILE_ATTRIBUTES)
        g.tr->LoadModel(g.cfg.modelPath);
    else
        PostMessageW(g.hwnd, WM_APP_FIRSTRUN, 0, 0);
    SetTimer(g.hwnd, kTimerDevice, 2000, nullptr);
    if (testExit > 0) SetTimer(g.hwnd, kTimerTestExit, UINT(testExit * 1000), nullptr);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }

    g.capture.Stop();
    g.tr.reset();
    SaveSettings(g.cfg);
    CoUninitialize();
    return 0;
}
