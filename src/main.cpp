// WhisperLive — always-on-top live transcript of a microphone, using whisper.cpp.
// Single EXE: Win32 + WASAPI + statically linked whisper.cpp. Author: Opus 5.5
#include <windows.h>
#include <objbase.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "bench.h"
#include "capture.h"
#include "dialogs.h"
#include "icon.h"
#include "transcriber.h"

namespace {

constexpr wchar_t kAppName[] = L"WhisperLive";
constexpr wchar_t kRegKey[] = L"Software\\WhisperLive";
constexpr UINT WM_APP_TRAY = WM_APP + 1;
constexpr UINT WM_APP_UPDATE = WM_APP + 2;
constexpr UINT WM_APP_CAPTURE = WM_APP + 3;
constexpr UINT WM_APP_FIRSTRUN = WM_APP + 4;
constexpr UINT WM_APP_TESTDLG = WM_APP + 5;  // test hook: open a settings dialog
constexpr UINT_PTR kTimerLevel = 1;
constexpr UINT_PTR kTimerTestExit = 2;
constexpr UINT_PTR kTimerDevice = 3;  // follows the system default mic / retries a lost device
constexpr UINT_PTR kTimerTopmost = 4;  // keeps the captions above a full-screen projector app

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
    ID_USE_PROMPT,
    ID_CLEAN_OUTPUT,
    ID_HIDE_TENTATIVE,
    ID_SNAP_BOTTOM,
    ID_DISPLAY_DLG,
    ID_PREFILL_DLG,
    ID_OPEN_LOG,
    ID_PLACE_DLG,
    ID_LOCK,
    ID_CHAN_MIX = 500,
    ID_CHAN_BASE = 501,  // 501..564 = channel 1..64 (Dante Virtual Soundcard goes to 64)
    ID_BG_BASE = 190,    // 190..193 backgrounds
    ID_LINES_BASE = 195, // 195..199 line limits
    ID_DEV_DEFAULT = 200,
    ID_DEV_BASE = 201,  // 201..299 devices
    ID_LANG_BASE = 300,  // 300..399 languages
    ID_OPACITY_BASE = 400,
};

struct Lang {
    const char* code;
    const wchar_t* name;
};
// Deliberately only Polish and English. "auto" chooses between exactly these two.
const Lang kLangs[] = {
    {"auto", L"Auto (Polish / English)"},
    {"en", L"English"},
    {"pl", L"Polish (Polski)"},
};
const int kOpacities[] = {100, 90, 80, 70, 60, 50};

// Backgrounds. Black / chroma green suit a projector feed or a vMix/OBS/ATEM keyer;
// "transparent" colour-keys the background so only the outlined text floats on screen.
enum Bg { BG_DARK = 0, BG_BLACK, BG_GREEN, BG_TRANSPARENT, BG_COUNT };
const wchar_t* const kBgNames[BG_COUNT] = {L"Dark grey", L"Black (luma key / projector)", L"Chroma green #00B140",
                                           L"Transparent (text only)"};
const COLORREF kBgColours[BG_COUNT] = {RGB(18, 18, 22), RGB(0, 0, 0), RGB(0, 177, 64), RGB(0, 0, 1)};
// Transparent-mode colour key. Near-black, so anti-aliased edges of the black outline blend into
// black rather than into a visible fringe colour. LWA_COLORKEY matches this value EXACTLY.
constexpr COLORREF kKey = RGB(0, 0, 1);
// A user colour equal to the key would be keyed out (invisible AND click-through). Nudge it by one
// unit of blue (visually identical). Applied on registry load (old settings) and at paint time
// (colour picker / Reset), so no code path can put the key colour on screen.
inline COLORREF KeySafe(COLORREF c) { return (c & 0xFFFFFF) == kKey ? RGB(0, 0, 2) : (c & 0xFFFFFF); }
const int kLineLimits[] = {0, 1, 2, 3, 4};  // 0 = fill the window

// ---------------------------------------------------------------- settings
struct Settings {
    std::wstring modelPath;
    std::wstring deviceId;  // empty = system default
    std::string language = "auto";
    bool translate = false;
    bool fast = false;
    bool usePrompt = false;  // A/B: prompt-on lost an utterance start once in 12 runs; loops occur either way
    DisplayCfg disp;             // font, size, colours, outline, alignment, line gap
    std::wstring prefillEn, prefillPl;  // initial prompt per language (names, jargon, spelling)
    int opacity = 90;
    int background = BG_DARK;
    bool cleanOutput = false;    // hide status line + level meter (program feed)
    bool hideTentative = false;  // show only final text (audience never sees rewrites)
    int maxLines = 0;            // 0 = fill window; else roll-up captions with N lines
    int channel = -1;            // input channel of the device, -1 = mix all
    bool visible = true;
    bool locked = false;         // no drag/resize, mouse clicks pass through to the app below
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
    s.usePrompt = RegDword(k, L"UsePrompt", 0) != 0;
    s.disp.pt = std::clamp<int>(int(RegDword(k, L"FontPt", 18)), 8, 160);
    s.disp.font = RegStr(k, L"FontName", L"Candara");
    if (s.disp.font.empty()) s.disp.font = L"Candara";
    s.disp.bold = RegDword(k, L"FontBold", 1) != 0;
    s.disp.text = KeySafe(COLORREF(RegDword(k, L"ColText", RGB(255, 255, 255)) & 0xFFFFFF));
    s.disp.draft = KeySafe(COLORREF(RegDword(k, L"ColDraft", RGB(175, 175, 182)) & 0xFFFFFF));
    s.disp.outline = KeySafe(COLORREF(RegDword(k, L"ColOutline", RGB(0, 0, 0)) & 0xFFFFFF));
    s.disp.outlinePct = std::clamp<int>(int(RegDword(k, L"OutlinePct", 8)), 0, 25);
    s.disp.align = std::clamp<int>(int(RegDword(k, L"Align", 0)), 0, 2);
    s.disp.lineGapPct = std::clamp<int>(int(RegDword(k, L"LineGapPct", 0)), 0, 100);
    s.prefillEn = RegStr(k, L"PrefillEn", L"");
    s.prefillPl = RegStr(k, L"PrefillPl", L"");
    s.opacity = std::clamp<int>(int(RegDword(k, L"Opacity", 90)), 30, 100);
    s.visible = RegDword(k, L"Visible", 1) != 0;
    s.locked = RegDword(k, L"Locked", 0) != 0;
    s.background = std::clamp<int>(int(RegDword(k, L"Background", BG_DARK)), 0, BG_COUNT - 1);
    s.cleanOutput = RegDword(k, L"CleanOutput", 0) != 0;
    s.hideTentative = RegDword(k, L"HideTentative", 0) != 0;
    s.maxLines = std::clamp<int>(int(RegDword(k, L"MaxLines", 0)), 0, 4);
    s.channel = std::clamp<int>(int(RegDword(k, L"Channel", 0)) - 1, -1, 63);  // stored +1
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

// Command-line overrides (--model, --no-prompt) apply to this run only: while one is active the
// registry keeps the value that was saved before it. A deliberate change by the user (Load model...,
// the "previous text as context" toggle) ends the override and is persisted.
struct CliOverride {
    bool model = false, prompt = false;
    std::wstring savedModel;
    bool savedPrompt = false;
} gCli;

void SaveSettings(const Settings& s) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegKey, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return;
    RegPutStr(k, L"ModelPath", gCli.model ? gCli.savedModel : s.modelPath);
    RegPutStr(k, L"DeviceId", s.deviceId);
    RegPutStr(k, L"Language", Widen(s.language));
    RegPutDword(k, L"Translate", s.translate);
    RegPutDword(k, L"Fast", s.fast);
    RegPutDword(k, L"UsePrompt", gCli.prompt ? gCli.savedPrompt : s.usePrompt);
    RegPutDword(k, L"FontPt", DWORD(s.disp.pt));
    RegPutStr(k, L"FontName", s.disp.font);
    RegPutDword(k, L"FontBold", s.disp.bold);
    RegPutDword(k, L"ColText", s.disp.text);
    RegPutDword(k, L"ColDraft", s.disp.draft);
    RegPutDword(k, L"ColOutline", s.disp.outline);
    RegPutDword(k, L"OutlinePct", DWORD(s.disp.outlinePct));
    RegPutDword(k, L"Align", DWORD(s.disp.align));
    RegPutDword(k, L"LineGapPct", DWORD(s.disp.lineGapPct));
    RegPutStr(k, L"PrefillEn", s.prefillEn);
    RegPutStr(k, L"PrefillPl", s.prefillPl);
    RegPutDword(k, L"Opacity", DWORD(s.opacity));
    RegPutDword(k, L"Visible", s.visible);
    RegPutDword(k, L"Locked", s.locked);
    RegPutDword(k, L"Background", DWORD(s.background));
    RegPutDword(k, L"CleanOutput", s.cleanOutput);
    RegPutDword(k, L"HideTentative", s.hideTentative);
    RegPutDword(k, L"MaxLines", DWORD(s.maxLines));
    RegPutDword(k, L"Channel", DWORD(s.channel + 1));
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
    int dragHit = 0;          // HT* code while the user is dragging / resizing, else 0
    POINT dragFrom{};
    RECT dragRect{};
    bool menuOpen = false;    // our popup menu is being tracked
    int modalDepth = 0;       // >0 while a settings or file dialog runs its own message loop

    // test hooks
    std::wstring testOut;
    std::wstring overrideDevice;  // e.g. wav:C:\file.wav
};
App g;

int Scale(int v) { return MulDiv(v, int(g.dpi), 96); }

// Modal dialogs run nested message loops, and only the caption window is disabled: tray clicks and
// posted commands still arrive. While one is open, nothing else may start (no nested dialogs, no model
// load, no Exit from under the dialog); the tray instead brings the open dialog to the front.
struct ModalScope {
    ModalScope() { ++g.modalDepth; }
    ~ModalScope() { --g.modalDepth; }
    ModalScope(const ModalScope&) = delete;
    ModalScope& operator=(const ModalScope&) = delete;
};

bool ModalBusy() {
    if (!g.modalDepth) return false;
    HWND p = ActiveDialogWindow();  // unowned when the caption window was hidden
    if (!p) p = GetLastActivePopup(g.hwnd);
    if (p && p != g.hwnd) SetForegroundWindow(p);
    return true;
}

void RebuildFonts() {
    if (g.fontText) DeleteObject(g.fontText);
    if (g.fontStatus) DeleteObject(g.fontStatus);
    // Default Candara (ships with Windows Vista and later); GDI substitutes a similar face if the
    // chosen one is missing. Greyscale anti-aliasing: ClearType colour fringes look wrong against an outline.
    g.fontText = CreateFontW(-MulDiv(g.cfg.disp.pt, int(g.dpi), 72), 0, 0, 0, g.cfg.disp.bold ? FW_BOLD : FW_NORMAL, FALSE,
                             FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                             DEFAULT_PITCH | FF_SWISS, g.cfg.disp.font.c_str());
    g.fontStatus = CreateFontW(-MulDiv(9, int(g.dpi), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS,
                               L"Segoe UI");
}

// Colours actually painted, derived from the user's choices (the stored settings are not modified).
// Why substitute rather than nudge/warn: a downstream chroma/luma keyer has a tolerance, so a
// one-unit nudge of text that matches the key background would still be eaten, and a dialog
// warning would have to know the background (and extra UI is unwelcome mid-show). So:
//  - any mode: the exact transparency key is nudged away (KeySafe);
//  - green / black key backgrounds: TEXT/DRAFT within kNear per channel of the background are drawn
//    white instead, so captions never silently vanish;
//  - OUTLINE is left alone when near the background: it then merely blends away, text stays visible.
// KNOWN LIMITATION (not fixed, needs per-pixel alpha / UpdateLayeredWindow, separate backlog item):
// in transparent mode GDI anti-aliased edges blend with the key colour, so with a non-black
// outline, or outline width 0 with light text, a dark halo (not exactly the key) is NOT keyed.
COLORREF PaintColour(COLORREF c, bool isText) {
    c = KeySafe(c);
    if (!isText) return c;
    const int bg = g.cfg.background;
    if (bg != BG_BLACK && bg != BG_GREEN) return c;
    constexpr int kNear = 40;
    const COLORREF b = kBgColours[bg];
    if (std::abs(int(GetRValue(c)) - int(GetRValue(b))) <= kNear && std::abs(int(GetGValue(c)) - int(GetGValue(b))) <= kNear &&
        std::abs(int(GetBValue(c)) - int(GetBValue(b))) <= kNear)
        return RGB(255, 255, 255);
    return c;
}

// Keyed pixels are click-through, so in transparent mode the background is revealed while
// the pointer is over the window (entered via the text), letting the user move/resize it.
bool KeyedNow() { return g.cfg.background == BG_TRANSPARENT && !g.revealed; }
COLORREF BgColour() { return g.cfg.background == BG_TRANSPARENT ? (g.revealed ? kBgColours[BG_DARK] : kKey) : kBgColours[g.cfg.background]; }

void ApplyOpacity() {
    // Keyed backgrounds (black / green / transparent) must stay 100 % opaque, or a keyer
    // downstream sees the key colour blended with whatever is behind the window.
    const bool keyBg = g.cfg.background != BG_DARK;
    BYTE alpha = keyBg ? 255 : BYTE(g.cfg.opacity * 255 / 100);
    SetLayeredWindowAttributes(g.hwnd, kKey, alpha, LWA_ALPHA | (KeyedNow() ? LWA_COLORKEY : 0));
}

void SetRevealed(bool r) {
    if (g.revealed == r) return;
    g.revealed = r;
    ApplyOpacity();
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

// Draws text with a black outline by stamping it at offsets around a circle, then the fill.
// Keeps GDI's anti-aliasing (a path-based StrokeAndFillPath outline would be aliased).
// Stamps per ring: about one every 1.5 px of circumference so large outlines stay solid, capped so a
// 25 % outline on a huge font stays affordable.
int OutlineSteps(int r) { return std::clamp(int(std::ceil(2 * 3.14159265358979 * r / 1.5)), 8, 128); }

void DrawOutlined(HDC dc, const std::wstring& text, RECT r, UINT fmt, COLORREF fill, int radius, bool outline = true) {
    if (text.empty()) return;
    if (outline && radius > 0) {
        SetTextColor(dc, RGB(0, 0, 0));
        for (int ring = radius; ring > 0; ring -= std::max(1, radius / 2)) {
            const int steps = OutlineSteps(ring);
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

void SaveWindowRect();
RECT DefaultRect();

int OutlinePx(int lineH) {
    return g.cfg.disp.outlinePct == 0 ? 0 : std::max(2, int(std::lround(lineH * g.cfg.disp.outlinePct / 100.0)));
}
int LineGapPx(int lineH) { return int(std::lround(lineH * g.cfg.disp.lineGapPct / 100.0)); }

// ---------------------------------------------------------------- actions
void StartCapture() {
    g.capture.Stop();
    g.tr->ResetAudio();
    std::wstring id = g.overrideDevice.empty() ? g.cfg.deviceId : g.overrideDevice;
    g.capture.Start(
        id, g.cfg.channel, [](const float* s, size_t n) { g.tr->Push(s, n); },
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
    o.usePrompt = g.cfg.usePrompt;
    auto flat = [](const std::wstring& w) {  // line breaks and runs of blanks become one space
        std::wstring o;
        for (wchar_t c : w) {
            if (c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
            if (c == L' ' && (o.empty() || o.back() == L' ')) continue;
            o += c;
        }
        if (!o.empty() && o.back() == L' ') o.pop_back();
        return Narrow(o);
    };
    o.prefillEn = flat(g.cfg.prefillEn);
    o.prefillPl = flat(g.cfg.prefillPl);
    g.tr->SetOptions(o);
}

void LoadModelDialog() {
    if (ModalBusy()) return;
    ModalScope modal;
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
    gCli.model = false;  // an explicit choice replaces any --model override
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
    if (ModalBusy()) return;
    ModalScope modal;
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

// A full-screen (possibly topmost) projector app can end up above us: put the captions back on top of
// the topmost band, without activating. Not while our own menu or dialog is up (it would be buried).
void KeepOnTop() {
    if (g.modalDepth || g.menuOpen || g.dragHit || !IsWindowVisible(g.hwnd)) return;
    SetWindowPos(g.hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

// WS_EX_TRANSPARENT on a layered window sends mouse input to whatever is underneath.
void ApplyLock() {
    LONG_PTR ex = GetWindowLongPtrW(g.hwnd, GWL_EXSTYLE);
    ex = g.cfg.locked ? (ex | WS_EX_TRANSPARENT) : (ex & ~LONG_PTR(WS_EX_TRANSPARENT));
    SetWindowLongPtrW(g.hwnd, GWL_EXSTYLE, ex);
}

struct Screens {
    std::vector<RECT> rects;
    std::vector<HMONITOR> handles;
    std::vector<std::wstring> names;
};
BOOL CALLBACK AddScreen(HMONITOR mon, HDC, LPRECT, LPARAM lp) {
    auto* s = reinterpret_cast<Screens*>(lp);
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(mon, &mi)) {
        const RECT& r = mi.rcMonitor;
        std::wstring n = L"Screen " + std::to_wstring(s->rects.size() + 1) + L": " + std::to_wstring(r.right - r.left) +
                         L" × " + std::to_wstring(r.bottom - r.top) + L" at " + std::to_wstring(r.left) + L", " +
                         std::to_wstring(r.top) + ((mi.dwFlags & MONITORINFOF_PRIMARY) ? L" (primary)" : L"");
        s->rects.push_back(r);
        s->handles.push_back(mon);
        s->names.push_back(n);
    }
    return TRUE;
}

// Describes the current window rectangle in the dialog's terms (nothing extra is stored).
Placement CurrentPlacement(const Screens& s) {
    Placement p;
    RECT r;
    GetWindowRect(g.hwnd, &r);
    HMONITOR mon = MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTONEAREST);
    for (size_t i = 0; i < s.handles.size(); ++i)
        if (s.handles[i] == mon) p.screen = int(i);
    if (s.rects.empty()) return p;
    const RECT m = s.rects[size_t(p.screen)];
    const int mw = m.right - m.left, mh = m.bottom - m.top, w = r.right - r.left;
    p.widthPct = std::clamp(MulDiv(w, 100, mw), 1, 100);
    p.height = r.bottom - r.top;
    p.x = r.left - m.left;
    p.y = r.top - m.top;
    const int above = r.top - m.top, below = m.bottom - r.bottom;
    const bool centred = std::abs((r.left - m.left) - (m.right - r.right)) <= 2;
    p.dock = DOCK_CUSTOM;
    p.margin = std::max(0, below);
    if (centred && below >= 0 && below <= above && below <= mh / 4) p.dock = DOCK_BOTTOM;
    else if (centred && above >= 0 && above <= mh / 4) {
        p.dock = DOCK_TOP;
        p.margin = above;
    }
    return p;
}

// Relative to the whole screen (not the work area): a full-screen projector app covers the taskbar.
void ApplyPlacement(const Screens& s, const Placement& p) {
    if (p.screen < 0 || p.screen >= int(s.rects.size())) return;
    const RECT m = s.rects[size_t(p.screen)];
    const int mw = m.right - m.left, mh = m.bottom - m.top;
    const int w = std::clamp(MulDiv(mw, p.widthPct, 100), std::min(Scale(220), mw), mw);
    const int h = std::clamp(p.heightPct ? MulDiv(mh, p.height, 100) : p.height, std::min(Scale(80), mh), mh);
    int x = m.left + (mw - w) / 2;
    int y = m.bottom - h - p.margin;
    if (p.dock == DOCK_TOP) y = m.top + p.margin;
    if (p.dock == DOCK_CUSTOM) {
        x = m.left + p.x;
        y = m.top + p.y;
    }
    // Never leave the chosen screen (an off-screen window could not be dragged back).
    x = std::clamp<int>(x, m.left, m.right - w);
    y = std::clamp<int>(y, m.top, m.bottom - h);
    // Twice: moving to a screen with another DPI makes WM_DPICHANGED rescale the first request.
    for (int i = 0; i < 2; ++i) SetWindowPos(g.hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
    InvalidateRect(g.hwnd, nullptr, FALSE);
}

void PlacementDialog() {
    ModalScope modal;
    Screens s;
    EnumDisplayMonitors(nullptr, nullptr, AddScreen, reinterpret_cast<LPARAM>(&s));
    if (s.rects.empty()) return;
    RECT before;
    GetWindowRect(g.hwnd, &before);
    Placement p = CurrentPlacement(s);
    auto apply = [&s](const Placement& q) { ApplyPlacement(s, q); };
    if (EditPlacementDialog(g.hwnd, g.dpi, s.names, p, apply)) {
        SaveWindowRect();
    } else if (IsWindow(g.hwnd)) {
        for (int i = 0; i < 2; ++i)
            SetWindowPos(g.hwnd, HWND_TOPMOST, before.left, before.top, before.right - before.left,
                         before.bottom - before.top, SWP_NOACTIVATE);
    }
}

// Full monitor width (work area), tall enough for the line limit (or 3 lines), at the bottom.
void SnapToBottom() {
    HMONITOR mon = MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfoW(mon, &mi)) return;
    HDC dc = GetDC(g.hwnd);
    HGDIOBJ old = SelectObject(dc, g.fontText);
    TEXTMETRICW tm;
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, g.fontStatus);
    TEXTMETRICW sm;
    GetTextMetricsW(dc, &sm);
    SelectObject(dc, old);
    ReleaseDC(g.hwnd, dc);
    int lines = g.cfg.maxLines ? g.cfg.maxLines : 3;
    int outline = OutlinePx(tm.tmHeight);
    int gap = LineGapPx(tm.tmHeight);
    int chrome = g.cfg.cleanOutput ? Scale(12) : Scale(6) + sm.tmHeight + Scale(6);
    int h = chrome + lines * tm.tmHeight + (lines - 1) * gap + Scale(12) + outline;
    RECT wa = mi.rcWork;
    int margin = Scale(16);
    SetWindowPos(g.hwnd, HWND_TOPMOST, wa.left + margin, wa.bottom - h - margin, (wa.right - wa.left) - 2 * margin, h,
                 SWP_NOACTIVATE);
    SaveWindowRect();
}

void ShowMenu(POINT pt) {
    if (ModalBusy()) return;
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

    HMENU ch = CreatePopupMenu();
    const int devCh = std::min(g.capture.Channels(), 64);
    // Count unknown (device down / not started yet): still offer channels so one can be pre-selected.
    const int nch = devCh > 0 ? devCh : std::min(64, std::max(8, g.cfg.channel + 1));
    AppendMenuW(ch, MF_STRING | (g.cfg.channel < 0 ? MF_CHECKED : 0), ID_CHAN_MIX, L"Mix all channels");
    if (nch > 1) AppendMenuW(ch, MF_SEPARATOR, 0, nullptr);
    for (int c = 0; nch > 1 && c < nch; ++c) {
        std::wstring t = L"Channel " + std::to_wstring(c + 1);
        AppendMenuW(ch, MF_STRING | (g.cfg.channel == c ? MF_CHECKED : 0) | (c % 16 == 0 && c ? MF_MENUBARBREAK : 0),
                    ID_CHAN_BASE + UINT(c), t.c_str());
    }
    if (devCh > 0 && g.cfg.channel >= devCh) {
        std::wstring t = L"Channel " + std::to_wstring(g.cfg.channel + 1) + L" (not on this device)";
        AppendMenuW(ch, MF_STRING | MF_GRAYED | MF_CHECKED, 0, t.c_str());
    }
    if (devCh == 1) AppendMenuW(ch, MF_STRING | MF_GRAYED, 0, L"(device is mono)");
    if (devCh == 0) AppendMenuW(ch, MF_STRING | MF_GRAYED, 0, L"(device channel count not known yet)");
    std::wstring chLabel = g.cfg.channel < 0 ? L"Input channel: mix" : L"Input channel: " + std::to_wstring(g.cfg.channel + 1);
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(ch), chLabel.c_str());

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
    AppendMenuW(m, MF_STRING | (g.cfg.usePrompt ? MF_CHECKED : 0), ID_USE_PROMPT, L"Use previous text as context");
    {
        const bool has = !g.cfg.prefillEn.empty() || !g.cfg.prefillPl.empty();
        AppendMenuW(m, MF_STRING | (has ? MF_CHECKED : 0), ID_PREFILL_DLG, L"Prefill (initial prompt)…");
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);

    HMENU op = CreatePopupMenu();
    for (size_t i = 0; i < std::size(kOpacities); ++i) {
        std::wstring t = std::to_wstring(kOpacities[i]) + L"%";
        AppendMenuW(op, MF_STRING | (g.cfg.opacity == kOpacities[i] ? MF_CHECKED : 0), ID_OPACITY_BASE + UINT(i), t.c_str());
    }
    HMENU bgm = CreatePopupMenu();
    for (int i = 0; i < BG_COUNT; ++i)
        AppendMenuW(bgm, MF_STRING | (g.cfg.background == i ? MF_CHECKED : 0), ID_BG_BASE + UINT(i), kBgNames[i]);
    HMENU lines = CreatePopupMenu();
    for (size_t i = 0; i < std::size(kLineLimits); ++i) {
        std::wstring t = kLineLimits[i] ? std::to_wstring(kLineLimits[i]) + (kLineLimits[i] == 1 ? L" line" : L" lines")
                                        : std::wstring(L"Fill window");
        AppendMenuW(lines, MF_STRING | (g.cfg.maxLines == kLineLimits[i] ? MF_CHECKED : 0), ID_LINES_BASE + UINT(i), t.c_str());
    }
    HMENU disp = CreatePopupMenu();
    AppendMenuW(disp, MF_POPUP, reinterpret_cast<UINT_PTR>(bgm), L"Background");
    AppendMenuW(disp, MF_POPUP, reinterpret_cast<UINT_PTR>(lines), L"Lines shown");
    AppendMenuW(disp, MF_POPUP | (g.cfg.background != BG_DARK ? MF_GRAYED : 0), reinterpret_cast<UINT_PTR>(op),
                g.cfg.background != BG_DARK ? L"Opacity (100 % with key backgrounds)" : L"Opacity");
    AppendMenuW(disp, MF_STRING | (g.cfg.cleanOutput ? MF_CHECKED : 0), ID_CLEAN_OUTPUT, L"Clean output (hide status line and meter)");
    AppendMenuW(disp, MF_STRING | (g.cfg.hideTentative ? MF_CHECKED : 0), ID_HIDE_TENTATIVE, L"Final text only (hide grey draft)");
    AppendMenuW(disp, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(disp, MF_STRING, ID_DISPLAY_DLG, L"Font, colours, outline, alignment…");
    AppendMenuW(disp, MF_STRING, ID_FONT_BIGGER, L"Larger text\tCtrl+Wheel");
    AppendMenuW(disp, MF_STRING, ID_FONT_SMALLER, L"Smaller text");
    AppendMenuW(disp, MF_STRING, ID_PLACE_DLG, L"Position and size…");
    AppendMenuW(disp, MF_STRING, ID_SNAP_BOTTOM, L"Snap to bottom of this monitor");
    AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(disp), L"Display");
    AppendMenuW(m, MF_STRING | (g.cfg.locked ? MF_CHECKED : 0), ID_LOCK,
                g.cfg.locked ? L"Lock position (click-through; untick here to unlock)" : L"Lock position (click-through)");
    AppendMenuW(m, MF_STRING, ID_TOGGLE_WINDOW, IsWindowVisible(g.hwnd) ? L"Hide window" : L"Show window");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_COPY, L"Copy transcript");
    AppendMenuW(m, MF_STRING, ID_SAVE, L"Save transcript…");
    AppendMenuW(m, MF_STRING, ID_CLEAR, L"Clear transcript");
    AppendMenuW(m, MF_STRING, ID_OPEN_LOG, L"Open diagnostic log");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_EXIT, L"Exit");

    // The menu needs us in the foreground (or it would not close on an outside click); afterwards the
    // keyboard goes back to whoever had it, e.g. the projector app.
    HWND prev = GetForegroundWindow();
    g.menuOpen = true;
    SetForegroundWindow(g.hwnd);
    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, g.hwnd, nullptr);
    PostMessageW(g.hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);  // destroys submenus too
    g.menuOpen = false;
    if (cmd) SendMessageW(g.hwnd, WM_COMMAND, cmd, 0);
    // Only if we still hold the foreground (the user did not click elsewhere). Not after "Open
    // diagnostic log": the editor takes the foreground itself, possibly a moment later.
    if (cmd != ID_OPEN_LOG && prev && prev != g.hwnd && IsWindow(prev) && GetForegroundWindow() == g.hwnd)
        SetForegroundWindow(prev);
}

void OnCommand(UINT id) {
    if (ModalBusy()) return;
    if (id == ID_DEV_DEFAULT || (id >= ID_DEV_BASE && id < ID_DEV_BASE + 99)) {
        std::wstring nid;
        if (id != ID_DEV_DEFAULT) {
            size_t i = id - ID_DEV_BASE;
            if (i >= g.menuDevices.size()) return;
            nid = g.menuDevices[i].id;
        }
        if (nid != g.cfg.deviceId) g.cfg.channel = -1;  // channel numbers are per device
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
    if (id == ID_CHAN_MIX || (id >= ID_CHAN_BASE && id < ID_CHAN_BASE + 64)) {
        g.cfg.channel = id == ID_CHAN_MIX ? -1 : int(id - ID_CHAN_BASE);
        SaveSettings(g.cfg);
        StartCapture();
        return;
    }
    if (id >= ID_BG_BASE && id < ID_BG_BASE + BG_COUNT) {
        g.cfg.background = int(id - ID_BG_BASE);
        g.revealed = false;
        ApplyOpacity();
        SaveSettings(g.cfg);
        InvalidateRect(g.hwnd, nullptr, FALSE);
        return;
    }
    if (id >= ID_LINES_BASE && id < ID_LINES_BASE + std::size(kLineLimits)) {
        g.cfg.maxLines = kLineLimits[id - ID_LINES_BASE];
        SaveSettings(g.cfg);
        InvalidateRect(g.hwnd, nullptr, FALSE);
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
        case ID_USE_PROMPT: g.cfg.usePrompt = !g.cfg.usePrompt; gCli.prompt = false; SaveSettings(g.cfg); PushOptions(); break;
        case ID_TOGGLE_WINDOW: SetVisible(!IsWindowVisible(g.hwnd)); break;
        case ID_COPY: CopyTranscript(); break;
        case ID_SAVE: SaveTranscriptDialog(); break;
        case ID_CLEAR: g.tr->ClearTranscript(); break;
        case ID_CLEAN_OUTPUT:
            g.cfg.cleanOutput = !g.cfg.cleanOutput;
            SaveSettings(g.cfg);
            InvalidateRect(g.hwnd, nullptr, FALSE);
            break;
        case ID_HIDE_TENTATIVE:
            g.cfg.hideTentative = !g.cfg.hideTentative;
            SaveSettings(g.cfg);
            InvalidateRect(g.hwnd, nullptr, FALSE);
            break;
        case ID_SNAP_BOTTOM: SnapToBottom(); break;
        case ID_PLACE_DLG: PlacementDialog(); break;
        case ID_LOCK:
            g.cfg.locked = !g.cfg.locked;
            ApplyLock();
            if (g.cfg.locked) SetRevealed(false);
            SaveSettings(g.cfg);
            break;
        case ID_DISPLAY_DLG: {
            ModalScope modal;
            DisplayCfg c = g.cfg.disp;
            auto apply = [](const DisplayCfg& d) {
                g.cfg.disp = d;
                RebuildFonts();
                InvalidateRect(g.hwnd, nullptr, FALSE);
            };
            EditDisplayDialog(g.hwnd, g.dpi, c, apply);  // cancel re-applies the old settings
            SaveSettings(g.cfg);
            break;
        }
        case ID_PREFILL_DLG: {
            ModalScope modal;
            std::wstring en = g.cfg.prefillEn, pl = g.cfg.prefillPl;
            if (EditPrefillDialog(g.hwnd, g.dpi, en, pl)) {
                g.cfg.prefillEn = en;
                g.cfg.prefillPl = pl;
                SaveSettings(g.cfg);
                PushOptions();
            }
            break;
        }
        case ID_FONT_BIGGER:
        case ID_FONT_SMALLER:
            g.cfg.disp.pt = std::clamp(g.cfg.disp.pt + (id == ID_FONT_BIGGER ? 2 : -2), 8, 160);
            RebuildFonts();
            SaveSettings(g.cfg);
            InvalidateRect(g.hwnd, nullptr, FALSE);
            break;
        case ID_OPEN_LOG: {  // %TEMP%\WhisperLive.log, written by the transcriber (devices, per-pass timing)
            wchar_t dir[MAX_PATH];
            DWORD n = GetTempPathW(MAX_PATH, dir);
            if (n && n < MAX_PATH)
                ShellExecuteW(g.hwnd, L"open", (std::wstring(dir) + L"WhisperLive.log").c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        }
        case ID_EXIT: DestroyWindow(g.hwnd); break;
    }
}

// ---------------------------------------------------------------- painting
void DrawLevelBar(HDC dc, int w, bool capRunning) {
    RECT strip{0, 0, w, Scale(3)};
    HBRUSH bg = CreateSolidBrush(BgColour());
    FillRect(dc, &strip, bg);
    DeleteObject(bg);
    float db = 20.0f * std::log10(g.levelShown + 1e-9f);
    float frac = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
    RECT bar{0, 0, LONG(w * frac), Scale(3)};
    HBRUSH barBrush = CreateSolidBrush(capRunning ? (frac > 0.92f ? RGB(230, 80, 60) : RGB(70, 190, 110)) : RGB(90, 90, 90));
    FillRect(dc, &bar, barBrush);
    DeleteObject(barBrush);
}

// Greedy word wrap. Returns [begin,end) spans into `t`; leading/trailing spaces of a line are dropped,
// '\n' always breaks (an empty paragraph yields an empty span, i.e. a blank line).
struct LineSpan {
    size_t b, e;
};
std::vector<LineSpan> WrapLines(HDC dc, const std::wstring& t, int maxW) {
    std::vector<LineSpan> out;
    const size_t n = t.size();
    size_t i = 0;
    for (;;) {
        size_t pe = t.find(L'\n', i);
        if (pe == std::wstring::npos) pe = n;
        size_t q = i;
        while (q < pe && t[q] == L' ') ++q;
        if (q >= pe) {
            out.push_back({pe, pe});
        } else {
            size_t ls = q, le = q;
            while (q < pe) {
                size_t we = q;
                while (we < pe && t[we] != L' ') ++we;
                SIZE sz{0, 0};
                GetTextExtentPoint32W(dc, t.c_str() + ls, int(we - ls), &sz);
                if (sz.cx > maxW && le > ls) {
                    out.push_back({ls, le});
                    ls = q;
                }
                // A single word wider than the line is broken by characters (largest prefix that fits, at
                // least one character, never between the halves of a surrogate pair).
                for (;;) {
                    GetTextExtentPoint32W(dc, t.c_str() + ls, int(we - ls), &sz);
                    if (sz.cx <= maxW || we - ls <= 1) break;
                    size_t lo = 1, hi = we - ls - 1;  // largest k in [lo,hi] with prefix width <= maxW (else lo)
                    while (lo < hi) {
                        size_t mid = (lo + hi + 1) / 2;
                        SIZE ms{0, 0};
                        GetTextExtentPoint32W(dc, t.c_str() + ls, int(mid), &ms);
                        if (ms.cx <= maxW) lo = mid;
                        else hi = mid - 1;
                    }
                    if (lo > 1 && t[ls + lo - 1] >= 0xD800 && t[ls + lo - 1] <= 0xDBFF) --lo;
                    out.push_back({ls, ls + lo});
                    ls += lo;
                }
                le = we;
                q = we;
                while (q < pe && t[q] == L' ') ++q;
            }
            out.push_back({ls, le});
        }
        if (pe >= n) break;
        i = pe + 1;
    }
    return out;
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
        if (g.cfg.cleanOutput) {
            EndPaint(hwnd, &ps);
            return;
        }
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

    HBRUSH bg = CreateSolidBrush(BgColour());
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);

    Transcriber::View v = g.tr->Snapshot(2000);  // only the tail can be visible
    EnterCriticalSection(&g.capLock);
    bool capRunning = g.capRunning;
    std::wstring capMsg = g.capMsg;
    LeaveCriticalSection(&g.capLock);

    const int pad = Scale(12);

    RECT st{pad, 0, w - pad, 0};
    if (!g.cfg.cleanOutput) {
        DrawLevelBar(dc, w, capRunning);  // level meter along the top edge
        SelectObject(dc, g.fontStatus);
        TEXTMETRICW tm;
        GetTextMetricsW(dc, &tm);
        st = RECT{pad, Scale(6), w - pad, Scale(6) + tm.tmHeight};
        std::wstring status = (capRunning ? L"● " : L"○ ") + capMsg + L"   ·   " + v.status;
        DrawOutlined(dc, status, st, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX | DT_LEFT,
                     capRunning ? RGB(170, 170, 180) : RGB(230, 150, 90), Scale(1), KeyedNow());
    }

    // transcript, bottom-aligned like captions
    SelectObject(dc, g.fontText);
    RECT area{pad, st.bottom + Scale(6), w - pad, h - pad};
    std::wstring committed = v.committed;
    std::wstring full = committed;
    if (!v.tentative.empty() && !g.cfg.hideTentative) {
        if (!full.empty() && full.back() != L'\n' && full.back() != L' ') full += L' ';
        full += v.tentative;
    }
    if (full.empty() && !(g.cfg.cleanOutput && v.modelReady)) {  // clean feed stays blank while idle
        full = v.modelReady ? L"Listening…"
                            : (v.loading ? L"Loading model…" : L"No model loaded.\nRight-click here or the tray icon → Load model…");
        committed.clear();
    }
    if (area.right > area.left && area.bottom > area.top) {
        TEXTMETRICW ttm;
        GetTextMetricsW(dc, &ttm);
        const DisplayCfg& dc_ = g.cfg.disp;
        const int outline = OutlinePx(ttm.tmHeight);
        const int lineH = ttm.tmHeight, gap = LineGapPx(ttm.tmHeight), pitch = lineH + gap;
        area.left += outline;  // keep the outline inside the clip
        area.right -= outline;
        area.bottom -= outline;
        if (g.cfg.maxLines > 0)  // roll-up captions: only the last N lines
            area.top = std::max<LONG>(area.top, area.bottom - (g.cfg.maxLines * lineH + (g.cfg.maxLines - 1) * gap));
        const auto lines = WrapLines(dc, full, std::max<int>(1, int(area.right - area.left)));
        const int nl = int(lines.size());
        const int top0 = area.bottom - (nl * lineH + (nl - 1) * gap);  // may be above area.top: clipped
        // With a line limit, inset the top by the outline width so the outline of the hidden line
        // above (its descenders) can't bleed in; that strip is the font's internal leading.
        RECT clipRect{area.left - outline, g.cfg.maxLines > 0 ? area.top + outline : area.top - outline,
                      area.right + outline, area.bottom + outline};
        HRGN clip = CreateRectRgnIndirect(&clipRect);
        SelectClipRgn(dc, clip);
        const size_t cIdx = committed.size();  // [0,cIdx) final (text colour), the rest draft colour
        auto ext = [&](size_t b, size_t e) {
            SIZE sz{0, 0};
            if (e > b) GetTextExtentPoint32W(dc, full.c_str() + b, int(e - b), &sz);
            return int(sz.cx);
        };
        for (int k = 0; k < nl; ++k) {
            const int y = top0 + k * pitch;
            if (y + lineH < clipRect.top || y > clipRect.bottom) continue;  // not visible
            const size_t b = lines[size_t(k)].b, e = lines[size_t(k)].e;
            if (e <= b) continue;
            const int lw = ext(b, e);
            int x = area.left;
            if (dc_.align == 1) x = area.left + ((area.right - area.left) - lw) / 2;
            else if (dc_.align == 2) x = area.right - lw;
            const size_t m = std::clamp(cIdx, b, e);  // split point inside this line
            const int x2 = x + ext(b, m);
            if (outline > 0) {
                SetTextColor(dc, PaintColour(dc_.outline, false));
                for (int ring = outline; ring > 0; ring -= std::max(1, outline / 2)) {
                    const int steps = OutlineSteps(ring);
                    for (int i = 0; i < steps; ++i) {
                        double ang = 2 * 3.14159265358979 * i / steps;
                        int dx = int(std::lround(std::cos(ang) * ring)), dy = int(std::lround(std::sin(ang) * ring));
                        if (m > b) TextOutW(dc, x + dx, y + dy, full.c_str() + b, int(m - b));
                        if (e > m) TextOutW(dc, x2 + dx, y + dy, full.c_str() + m, int(e - m));
                    }
                }
            }
            if (m > b) {
                SetTextColor(dc, PaintColour(dc_.text, true));
                TextOutW(dc, x, y, full.c_str() + b, int(m - b));
            }
            if (e > m) {
                SetTextColor(dc, PaintColour(dc_.draft, true));
                TextOutW(dc, x2, y, full.c_str() + m, int(e - m));
            }
        }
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
// True when at least half of `r` lies on one monitor (the one it overlaps most).
bool MostlyOnMonitor(const RECT& r) {
    HMONITOR mon = MonitorFromRect(&r, MONITOR_DEFAULTTONULL);
    MONITORINFO mi{sizeof(mi)};
    RECT inter;
    return mon && GetMonitorInfoW(mon, &mi) && IntersectRect(&inter, &r, &mi.rcMonitor) &&
           (inter.right - inter.left) * (inter.bottom - inter.top) * 2 >= (r.right - r.left) * (r.bottom - r.top);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    static const UINT msgShow = RegisterWindowMessageW(L"WhisperLive.ShowExisting");
    if (msg == msgShow) {  // a second launch asks us to come forward (show only, never hide)
        if (!ModalBusy() && !IsWindowVisible(hwnd)) SetVisible(true);
        return 0;
    }
    if (msg == g.msgTaskbarCreated && g.msgTaskbarCreated) {
        AddTray();
        g.trayShown = nullptr;
        UpdateTray();
        return 0;
    }
    switch (msg) {
        case WM_PAINT: Paint(hwnd); return 0;
        case WM_ERASEBKGND: return 1;
        // Never take the focus from the projector app (WS_EX_NOACTIVATE is set too).
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_NCHITTEST: {
            if (g.cfg.locked) return HTTRANSPARENT;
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
        // Own drag / resize: the system's move loop activates the window, and does not move a
        // non-activating window live.
        case WM_NCLBUTTONDOWN:
            if (!g.cfg.locked) {
                g.dragHit = int(wp);
                GetCursorPos(&g.dragFrom);
                GetWindowRect(hwnd, &g.dragRect);
                SetCapture(hwnd);
            }
            return 0;
        case WM_MOUSEMOVE: {
            if (!g.dragHit) break;
            if (!(wp & MK_LBUTTON)) {
                ReleaseCapture();
                return 0;
            }
            POINT p;
            GetCursorPos(&p);
            const int dx = p.x - g.dragFrom.x, dy = p.y - g.dragFrom.y, ht = g.dragHit;
            const LONG minW = Scale(220), minH = Scale(80);
            RECT r = g.dragRect;
            if (ht == HTCAPTION) OffsetRect(&r, dx, dy);
            if (ht == HTLEFT || ht == HTTOPLEFT || ht == HTBOTTOMLEFT) r.left = std::min<LONG>(r.left + dx, r.right - minW);
            if (ht == HTRIGHT || ht == HTTOPRIGHT || ht == HTBOTTOMRIGHT) r.right = std::max<LONG>(r.right + dx, r.left + minW);
            if (ht == HTTOP || ht == HTTOPLEFT || ht == HTTOPRIGHT) r.top = std::min<LONG>(r.top + dy, r.bottom - minH);
            if (ht == HTBOTTOM || ht == HTBOTTOMLEFT || ht == HTBOTTOMRIGHT) r.bottom = std::max<LONG>(r.bottom + dy, r.top + minH);
            SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_NCLBUTTONUP:
            if (g.dragHit) ReleaseCapture();
            return 0;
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
        case WM_CAPTURECHANGED: {
            if (!g.dragHit) return 0;
            g.dragHit = 0;
            SaveWindowRect();
            POINT p;
            RECT r;
            GetCursorPos(&p);
            GetWindowRect(hwnd, &r);
            if (!PtInRect(&r, p)) SetRevealed(false);
            return 0;
        }
        case WM_NCMOUSEMOVE:
            if (g.cfg.background == BG_TRANSPARENT && !g.revealed) {
                SetRevealed(true);
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE | TME_NONCLIENT, hwnd, 0};
                TrackMouseEvent(&tme);
            }
            break;  // fall through to DefWindowProc
        case WM_NCMOUSELEAVE:
            if (!g.dragHit) SetRevealed(false);
            return 0;
        case WM_DISPLAYCHANGE: {
            // Projector unplugged / resolution changed: keep the window on a visible monitor.
            RECT r;
            GetWindowRect(hwnd, &r);
            if (!MostlyOnMonitor(r)) {
                RECT d = DefaultRect();
                SetWindowPos(hwnd, HWND_TOPMOST, d.left, d.top, d.right - d.left, d.bottom - d.top, SWP_NOACTIVATE);
                SaveWindowRect();
            }
            return 0;
        }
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
            // An inactive window may not see Ctrl in wParam, so also ask for the physical key.
            if ((GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) || (GetAsyncKeyState(VK_CONTROL) & 0x8000))
                OnCommand(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? ID_FONT_BIGGER : ID_FONT_SMALLER);
            return 0;
        // No keyboard shortcuts: the window never takes the focus. (And no Esc-to-hide.)
        case WM_COMMAND: OnCommand(LOWORD(wp)); return 0;
        case WM_TIMER:
            if (wp == kTimerLevel && !g.cfg.cleanOutput) {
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
                if (g.overrideDevice.empty() && !g.cfg.deviceId.empty()) {
                    // Explicit device (e.g. USB/Dante interface): after a dropout, retry every 5 s.
                    static DWORD lastTry = 0;
                    EnterCriticalSection(&g.capLock);
                    bool running = g.capRunning;
                    LeaveCriticalSection(&g.capLock);
                    if (!running && GetTickCount() - lastTry > 5000) {
                        lastTry = GetTickCount();
                        StartCapture();
                    }
                } else if (g.overrideDevice.empty() && g.cfg.deviceId.empty()) {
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
            } else if (wp == kTimerTopmost) {
                KeepOnTop();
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
            if (ModalBusy()) return 0;  // a dialog is open: bring it forward instead of a nested menu
            DWORD now = GetTickCount();
            if (kind == lastKind && now - lastAction < 400) return 0;
            lastKind = kind;
            lastAction = now;  // arm before the modal menu: its loop can dispatch the twin event
            if (kind == 1) {
                POINT p;
                if (ev == WM_CONTEXTMENU) p = POINT{short(LOWORD(wp)), short(HIWORD(wp))};  // V4 anchor (keyboard-safe)
                else GetCursorPos(&p);
                ShowMenu(p);
            } else if (!IsWindowVisible(hwnd)) {
                SetVisible(true);  // left click only ever shows: hiding is a deliberate menu action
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
        case WM_APP_TESTDLG:
            OnCommand(wp == 1 ? ID_DISPLAY_DLG : wp == 2 ? ID_PREFILL_DLG : ID_PLACE_DLG);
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
    {   // --bench: headless benchmark, before any UI, settings or registry access
        int benchCode = 0;
        if (RunBenchIfRequested(&benchCode)) return benchCode;
    }
    g.inst = inst;
    InitializeCriticalSection(&g.capLock);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g.cfg = LoadSettings();

    // Command line: --model <path>  --wav <path>  --test-exit-after <sec>  --test-out <path>
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    double testExit = 0;
    std::wstring cliModel;
    bool noPrompt = false;
    int testDlg = 0;
    for (int i = 1; argv && i < argc; ++i) {
        std::wstring a = argv[i];
        bool more = i + 1 < argc;
        if (a == L"--model" && more) cliModel = argv[++i];
        else if (a == L"--wav" && more) g.overrideDevice = std::wstring(L"wav:") + argv[++i];
        else if (a == L"--test-exit-after" && more) testExit = _wtof(argv[++i]);
        else if (a == L"--test-out" && more) g.testOut = argv[++i];
        else if (a == L"--no-prompt") noPrompt = true;
        else if (a == L"--test-open-display") testDlg = 1;
        else if (a == L"--test-open-prefill") testDlg = 2;
        else if (a == L"--test-open-position") testDlg = 3;
    }
    if (argv) LocalFree(argv);

    // Single-instance guard: a second launch shows the running window and exits. Runs with a test hook
    // (--wav, --test-*) skip the guard (and never hold the mutex) so tests can run beside a real instance
    // and in parallel with each other.
    const bool testRun = !g.overrideDevice.empty() || !g.testOut.empty() || testExit > 0 || testDlg;
    if (!testRun) {
        HANDLE mtx = CreateMutexW(nullptr, TRUE, L"Local\\WhisperLive.SingleInstance");
        if (mtx && GetLastError() == ERROR_ALREADY_EXISTS) {
            UINT msgShow = RegisterWindowMessageW(L"WhisperLive.ShowExisting");
            for (int tries = 0; tries < 20; ++tries) {  // the first instance may still be creating its window
                HWND other = FindWindowW(L"WhisperLiveWnd", nullptr);
                if (other) {
                    PostMessageW(other, msgShow, 0, 0);
                    break;
                }
                Sleep(100);
            }
            CloseHandle(mtx);
            return 0;
        }
        // The handle stays open (owned) until the process exits.
    }
    if (!cliModel.empty()) {
        gCli.model = true;
        gCli.savedModel = g.cfg.modelPath;
        g.cfg.modelPath = cliModel;
    }
    if (noPrompt) {
        gCli.prompt = true;
        gCli.savedPrompt = g.cfg.usePrompt;
        g.cfg.usePrompt = false;
    }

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
    if (g.cfg.hasRect && MostlyOnMonitor(g.cfg.rect)) r = g.cfg.rect;

    g.hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE, wc.lpszClassName, kAppName, WS_POPUP,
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
    ApplyLock();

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
    SetTimer(g.hwnd, kTimerTopmost, 1000, nullptr);
    if (testDlg) PostMessageW(g.hwnd, WM_APP_TESTDLG, WPARAM(testDlg), 0);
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
