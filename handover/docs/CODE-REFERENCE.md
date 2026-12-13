# WhisperLive code reference

Scope: every file in `/home/claude/whisperlive` (src/*.cpp, src/*.h, CMakeLists.txt, cmake/*, tools/*, src/app.rc, src/app.manifest) plus `/home/claude/harness/{build.sh,wenv.sh,pipe.py}`. whisper.cpp is v1.9.6 (CMakeLists.txt:11,86; `/home/claude/whisper.cpp` is `git describe` = v1.9.6).

Citation form: `file:line` or `file:a-b`. Paths without a directory are in `/home/claude/whisperlive/src/`. Line numbers were taken from the files as read; if a file is edited they drift. Statements marked **[inferred]** are my reading of the code and were not run.

The app: a Win32 C++17 single EXE. A WASAPI capture thread feeds 16 kHz mono float into a `Transcriber`. A worker thread repeatedly runs whisper.cpp on the not-yet-final audio and publishes "committed" (final) and "tentative" (draft) text. The UI thread paints that text into a topmost layered window.

---------------------------------------------------------------------------------------------------

## 1. File-by-file map

Line counts (`wc -l`): main.cpp 1169, transcriber.cpp 582, capture.cpp 489, dialogs.cpp 300, textfilter.h 174, icon.cpp 99, transcriber.h 74, capture.h 57, dialogs.h 25, icon.h 5, app.rc 36, app.manifest 29, app.ico (binary), CMakeLists.txt 120, cmake/mingw-w64-x86_64.cmake 10, cmake/mingw_compat.h 16, cmake/vk_loader_shim.c 48, tools/make_icon.py 113, tools/wine_smoke_test.sh 49, harness/build.sh 9, harness/wenv.sh 2, harness/pipe.py 18.

Translation units compiled into the EXE: main.cpp, dialogs.cpp, icon.cpp, capture.cpp, transcriber.cpp, app.rc (CMakeLists.txt:95-101). textfilter.h is header-only and included only by transcriber.cpp:22.

### 1.1 src/main.cpp (1169 lines) - UI, settings, window, menu, painting

Everything is in an anonymous namespace (main.cpp:19-1080) except `wWinMain` (main.cpp:1082).

Constants (main.cpp:21-77):

| Name | Value | Line |
|---|---|---|
| `kAppName` | `L"WhisperLive"` | 21 |
| `kRegKey` | `L"Software\\WhisperLive"` (under HKCU) | 22 |
| `WM_APP_TRAY` | `WM_APP+1` | 23 |
| `WM_APP_UPDATE` | `WM_APP+2` | 24 |
| `WM_APP_CAPTURE` | `WM_APP+3` | 25 |
| `WM_APP_FIRSTRUN` | `WM_APP+4` | 26 |
| `WM_APP_TESTDLG` | `WM_APP+5` | 27 |
| `kTimerLevel` | 1 | 28 |
| `kTimerTestExit` | 2 | 29 |
| `kTimerDevice` | 3 | 30 |
| menu IDs | see section 5.1 | 32-57 |
| `kLangs` | `auto`, `en`, `pl` | 64-68 |
| `kOpacities` | 100, 90, 80, 70, 60, 50 | 69 |
| `Bg` enum | `BG_DARK=0, BG_BLACK, BG_GREEN, BG_TRANSPARENT, BG_COUNT(=4)` | 73 |
| `kBgColours` | dark `RGB(18,18,22)`, black `RGB(0,0,0)`, green `RGB(0,177,64)` (#00B140), transparent `RGB(0,0,1)` | 76 |
| `kLineLimits` | 0,1,2,3,4 (0 = fill window) | 77 |
| `kKey` (colour key) | `RGB(0,0,1)` | 265 |

Types and functions:

- `struct Lang {code, name}` (59-62). `struct Settings` (80-98): all persisted settings; defaults in-struct (language "auto", opacity 90, background `BG_DARK`, maxLines 0, channel -1, visible true, hasRect false, `DisplayCfg disp`).
- `RegStr/RegDword/RegPutStr/RegPutDword` (100-122): thin registry helpers. `RegStr` uses a 2048-wchar stack buffer; a value larger than 4096 bytes makes `RegQueryValueExW` fail with ERROR_MORE_DATA and the default is returned silently (100-109).
- `Widen/Narrow` (124-137): UTF-8 <-> UTF-16 via `MultiByteToWideChar/WideCharToMultiByte`. A second private `Widen` exists in transcriber.cpp:30.
- `LoadSettings` (139-179) / `SaveSettings` (181-215): see section 5.2. `SaveSettings` rewrites every value on every call, and is called from many places (every menu toggle, window move/size end, exit).
- `struct App` (218-245) and global `App g` (246): the single global state. Fields: `inst, hwnd, cfg, tr (unique_ptr<Transcriber>), capture (AudioCapture), menuDevices, capLock (CRITICAL_SECTION), capRunning, capMsg, iconIdle/Live/Busy/Big, trayShown, nid, msgTaskbarCreated, fontText, fontStatus, dpi, levelShown, revealed, inSizeMove, testOut, overrideDevice`.
- `Scale(v)` (248): `MulDiv(v, g.dpi, 96)`.
- `RebuildFonts` (250-261): text font = `CreateFontW(-MulDiv(pt, dpi, 72), ..., FW_BOLD or FW_NORMAL, ... ANTIALIASED_QUALITY, face = cfg.disp.font)`; status font = Segoe UI 9 pt normal. Greyscale AA is deliberate (comment 253-254).
- `KeyedNow()` (269): `background == BG_TRANSPARENT && !revealed`. `BgColour()` (270): transparent -> (revealed ? dark grey : kKey), otherwise `kBgColours[background]`.
- `ApplyOpacity` (272-278): `alpha = (background != BG_DARK) ? 255 : opacity*255/100`; `SetLayeredWindowAttributes(hwnd, kKey, alpha, LWA_ALPHA | (KeyedNow() ? LWA_COLORKEY : 0))`.
- `SetRevealed(bool)` (280-285): toggles `g.revealed`, re-applies opacity (adds/removes colour key), invalidates.
- `DrawOutlined(dc, text, rect, fmt, fill, radius, outline=true)` (289-305): stamps the text in black (`RGB(0,0,0)`, hard-coded) at offsets on circles then draws the fill with `DrawTextW`. Used only for the status line (main.cpp:783). Ring spacing and step count are the same rule as the transcript (see 3.3).
- `UpdateTray` (308-325): chooses icon (loading -> busy; modelReady && capRunning -> live; else idle), builds tooltip `"WhisperLive — <model|loading model|no model loaded>\n<capMsg>"` truncated to 127 chars, and only calls `Shell_NotifyIconW(NIM_MODIFY)` if icon or tooltip changed. `AddTray` (327-340): `uID=1`, callback `WM_APP_TRAY`, `NIM_ADD` then `NIM_SETVERSION` with `NOTIFYICON_VERSION_4`.
- `OutlinePx(lineH)` (345-347): 0 if `outlinePct==0`, else `max(2, lround(lineH*outlinePct/100))`. `LineGapPx` (348): `lround(lineH*lineGapPct/100)`.
- `StartCapture` (351-364): `capture.Stop(); tr->ResetAudio();` then `capture.Start(id, cfg.channel, onSamples -> tr->Push, onStatus -> {lock capLock; capRunning/capMsg; PostMessage WM_APP_CAPTURE})`. `id = overrideDevice` if set (the `--wav` path) else `cfg.deviceId`.
- `PushOptions` (366-381): copies language/translate/fast/usePrompt and the two prefills into `Transcriber::Options`. Prefill text is flattened: `\r \n \t` -> space, trimmed of spaces, converted to UTF-8 (372-379).
- `LoadModelDialog` (383-398): `GetOpenFileNameW` (filter `*.bin`), saves path, `tr->LoadModel`.
- `CopyTranscript` (400-411): `FullTranscript()` to the clipboard as `CF_UNICODETEXT`.
- `WriteUtf8File` (413-421): UTF-8 without BOM, `CREATE_ALWAYS`. `SaveTranscriptDialog` (423-436).
- `SetVisible` (438-444): show with `SW_SHOWNOACTIVATE` and start the level timer (100 ms), or hide and kill it; saves settings.
- `SnapToBottom` (447-470): see section 3.3.
- `ShowMenu(POINT)` (472-574): builds the popup (section 5.1), `TrackPopupMenu(TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_NONOTIFY)`, posts `WM_NULL`, destroys the menu, and `SendMessageW(WM_COMMAND, cmd)` to itself (569-573).
- `OnCommand(UINT id)` (576-673): dispatches the ID ranges first (577-622), then a `switch` (623-672).
- `DrawLevelBar` (676-687), `struct LineSpan`, `WrapLines` (691-726), `Paint` (728-868): section 3.3.
- `SaveWindowRect` (870-879): stores `GetWindowRect` in `cfg.rect`, `hasRect=true`, saves. Called from `WM_EXITSIZEMOVE`, `SnapToBottom`, `WM_DISPLAYCHANGE`.
- `WndProc` (882-1068): section 2.4.
- `DefaultRect` (1070-1078): `w = min(Scale(900), 90 % of work-area width)`, `h = Scale(170)`, horizontally centred, `y = wa.bottom - h - Scale(40)`.
- `wWinMain` (1082-1169): startup/shutdown sequence in section 2.5.

### 1.2 src/transcriber.h (74 lines) / src/transcriber.cpp (582 lines) - whisper worker

`class Transcriber` (transcriber.h:12-74).

- `Options` (14-21): `language="auto"`, `translate`, `fast`, `usePrompt`, `prefillEn`, `prefillPl` (UTF-8).
- `View` (22-30): `committed, tentative, status, modelName, modelReady, loading, multilingual`.
- Public: ctor(`onChange`), dtor, `LoadModel(wstring)` (async), `SetOptions`, `Push(const float*, size_t)`, `ResetAudio`, `ClearTranscript`, `Snapshot(size_t maxCommittedChars) const`, `FullTranscript() const` (32-44).
- Private: `Worker`, static `AbortCallback`, `Notify`, `SetStatus`; members listed in section 2.2 (47-73).

transcriber.cpp anonymous namespace (25-100):

| Item | Line | Notes |
|---|---|---|
| `kRate` | 27 | `WHISPER_SAMPLE_RATE` = 16000 |
| `kFrame` | 28 | `kRate/10` = 1600 samples = 100 ms |
| `Widen`, `LTrim` | 30-41 | `LTrim` strips `" \t\r\n"` from the left |
| `IsNoise(seg)` | 44-52 | true if empty after trim, or wrapped `[...]`, `(...)`, `*...*`, or contains U+266A and total size <= 12 bytes |
| `TailForPrompt(s, maxBytes)` | 55-59 | returns `s` if short; else substring after the first space at/after `size-maxBytes`; empty if no space |
| `DetectPlEn(ctx,pcm,n,threads)` | 63-70 | `whisper_pcm_to_mel` + `whisper_lang_auto_detect`, returns "pl" if `probs[pl] > probs[en]` else "en"; `""` on any failure |
| `FileLoader` | 73-82 | `whisper_model_loader` callbacks over a `FILE*` from `_wfopen` (non-ASCII paths) |
| `g_logMutex`, `g_lastError`, `LogCallback` | 84-93 | whisper/ggml log sink: `OutputDebugStringA`; the last ERROR-level line (trailing CR/LF stripped) is kept for the load-failure message |
| `DefaultThreads()` | 95-98 | `clamp(hardware_concurrency()-1, 1, 8)` |

Member functions: ctor (102-106, sets log callback, status "No model loaded", starts worker), dtor (108-113: `quit_=true; abort_=true; notify; join`), `LoadModel` (115-121), `SetOptions` (123-126), `Push` (128-134), `ResetAudio` (136-140), `ClearTranscript` (142-149), `Snapshot` (151-181), `FullTranscript` (183-200), `AbortCallback` (202-205), `Notify` (207-209), `SetStatus` (211-217), `Worker` (219-580). Worker detail in sections 3 and 4.

### 1.3 src/textfilter.h (174 lines)

Header-only namespace `textfilter`. Full detail in section 7.

### 1.4 src/capture.h (57 lines) / src/capture.cpp (489 lines) - WASAPI capture

capture.h: `struct CaptureDevice {id, name, isDefault}` (11-15); `DefaultCaptureId()` (18); `EnumerateCaptureDevices()` (21); `class AudioCapture` (25-57): `Start(deviceId, channel, SamplesFn, StatusFn)`, `Stop`, `Level()` (atomic float, linear RMS with decay), `Channels()` (atomic int, native channel count, 0 = unknown), `CurrentId()` (mutex-guarded). A device id beginning `wav:` selects the WAV test source (capture.h:23-24 comment, capture.cpp:246).

capture.cpp:

- Own GUID/PROPERTYKEY definitions (27-32), "identical on MSVC and MinGW": `kCLSID_MMDeviceEnumerator`, `kIID_IMMDeviceEnumerator`, `kIID_IAudioClient`, `kIID_IAudioCaptureClient`, `kPKEY_FriendlyName` (pid 14), `kSubFloat` (IEEE float sub-format GUID).
- `AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM` (0x80000000) and `..._SRC_DEFAULT_QUALITY` (0x08000000) are defined locally if headers lack them (17-22).
- `kRate = 16000` (34). `Com<T>` smart pointer (36-53). `HrText(what, hr)` -> `"<what> failed (0x%08lX)"` (55-59). `FriendlyName(IMMDevice*)` (61-71, fallback `"(unnamed device)"`).
- `Biquad` (74-90): RBJ low-pass, direct form II transposed with doubles.
- `Converter` (93-173): interleaved PCM16/PCM24/PCM32/float32 -> 16 kHz mono float. Section 3.1.
- `DefaultCaptureId` (177-191), `AudioCapture::CurrentId` (193-196), `EnumerateCaptureDevices` (198-232; active endpoints only, sorted by friendly name with `wstring <`).
- `AudioCapture::Start` (234-250), `Stop` (252-262), `Deliver` (264-272), `RunWasapi` (274-419), `RunWav` (421-489).

### 1.5 src/dialogs.h (25 lines) / src/dialogs.cpp (300 lines) - modal settings dialogs

- `struct DisplayCfg` (dialogs.h:8-18), defaults: font `L"Candara"`, `pt=18`, `bold=true`, `text=RGB(255,255,255)`, `draft=RGB(175,175,182)`, `outline=RGB(0,0,0)`, `outlinePct=8`, `align=0` (0 left, 1 centre, 2 right), `lineGapPct=0`.
- `EditDisplayDialog(owner, dpi, cfg, onApply)` (dialogs.cpp:279-288) / `EditPrefillDialog(owner, dpi, en, pl)` (290-300).
- Programmatic dialogs (no resource template): window class `WhisperLiveDlg` (172), `RunModal` (177-217) runs its own message loop.
- Control IDs (11-14): `WLD_FONT=1001, WLD_SIZE=1002, WLD_BOLD=1003, WLD_CTEXT=1004, WLD_CDRAFT=1005, WLD_COUTLINE=1006, WLD_OUTW=1007, WLD_ALIGN=1008, WLD_GAP=1009, WLD_APPLY=1010, WLD_RESET=1011, WLD_EN=1012, WLD_PL=1013` (plus system `IDOK`=1, `IDCANCEL`=2).
- `struct Dlg` (16-28), `S()` DPI scale (30), `Ctl()` child creator (32-38), `GetInt` (40-47, `wcstol`, clamped, default if unparsable), `GetText` (49-55), `EnumFontsProc` (57-62: TrueType only, skips names starting `@`), `ReadDisplay/WriteDisplay` (64-82), `ColourFor` (84-86), `DlgProc` (88-162), `RegisterOnce` (164-175), `BuildDisplay` (219-255), `BuildPrefill` (257-275).
- Behaviour: display dialog is 318x316 dialog units-ish px (scaled by DPI) (285). Colour buttons are `BS_OWNERDRAW` swatches drawn in `WM_DRAWITEM` (94-109); clicking opens `ChooseColorW` with `CC_FULLOPEN|CC_RGBINIT` and a `static COLORREF custom[16]` (114-125) and immediately calls `onApply` (live preview). Apply calls `onApply`; Reset sets `DisplayCfg{}` defaults and applies (133-138); OK writes into `*cfg` and applies (139-143); Cancel/close sets done without applying, and `EditDisplayDialog` then calls `onApply(cfg)` with the untouched original to undo the preview (286).
- Field clamps in `ReadDisplay`: size 8..160, outline width 0..25, gap 0..100, align 0..2 (67-71). Empty font name -> "Candara" (66).
- Prefill dialog: two multi-line edits, `EM_LIMITTEXT` 400 chars each (269-270) (444x316, 296).
- `RunModal` disables the owner (`EnableWindow(owner, FALSE)`, 200), pumps messages with `IsDialogMessageW`, re-posts `WM_QUIT` if seen (204-207).

### 1.6 src/icon.h (5 lines) / src/icon.cpp (99 lines)

`HICON MakeMicIcon(int size, COLORREF disc)` (icon.h:5; icon.cpp:41-99). Draws a white microphone on a coloured disc into a 32-bit top-down DIB section (BI_BITFIELDS, ARGB masks), 4x4 supersampling (`ss=4`, line 61), straight (non-premultiplied) alpha, empty 1-bpp mask. `Classify(u,v)` (20-37) returns 0 outside / 1 disc / 2 glyph from geometry in unit coordinates: disc radius 0.5 centred 0.5; capsule = segment (0.5,0.30)-(0.5,0.47) radius 0.105; U-holder = lower half ring radius 0.19 +-0.028 around (0.5,0.47); U arms at u=0.31 and 0.69, v 0.40..0.47, half-width 0.028; stem u=0.5 half-width 0.028, v 0.66..0.77; base v=0.775 +-0.028, u 0.5 +-0.13. `SegDist` (12-18). Size < 8 is forced to 16 (42). Caller owns the `HICON`. The geometry is mirrored by tools/make_icon.py:18-36; change both together.

### 1.7 src/app.rc (36 lines), src/app.manifest (29 lines), src/app.ico

- app.rc: `#define IDI_APPICON 1` (3), `IDI_APPICON ICON "app.ico"` (5), `CREATEPROCESS_MANIFEST_RESOURCE_ID RT_MANIFEST "app.manifest"` (7), `VERSIONINFO` 1.0.0.0 with strings (9-36; FileDescription "WhisperLive - live whisper.cpp transcript overlay", OriginalFilename `WhisperLive.exe`, LegalCopyright "MIT licence", translation 0x409/1200).
- app.manifest: Common-Controls 6.0.0.0 dependency (6-10), supportedOS `{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}` (Windows 10/11) (12-16), `dpiAware true/pm` (17), `dpiAwareness PerMonitorV2,PerMonitor` (18), `activeCodePage UTF-8` (19), `requestedExecutionLevel asInvoker uiAccess=false` (25).
- The window/tray icons are drawn at runtime by `MakeMicIcon`; only the EXE's file icon comes from app.ico (resource ID 1). Build regenerates when app.rc, app.manifest or app.ico change (CMakeLists.txt:102-103).

### 1.8 tools/

- `make_icon.py` (113 lines): stdlib-only generator for src/app.ico. `DISC=(214,48,49)` (5), `SS=4` (6), `BMP_SIZES=[16,20,24,32,40,48,64]` (7), `PNG_SIZE=256` (8), `seg_dist` (11), `classify` (18, mirrors icon.cpp `Classify`), `render` (39), `bmp_entry` (65, 32-bit BMP in ICO with AND mask zeros), `png_bytes` (77, 256x256 PNG-in-ICO), `main` (95, writes `../src/app.ico`).
- `wine_smoke_test.sh` (49 lines): section 6.6.

### 1.9 cmake/ and CMakeLists.txt: section 6.

---------------------------------------------------------------------------------------------------

## 2. Threading model

### 2.1 Threads

| Thread | Created at | What it runs | Touches |
|---|---|---|---|
| UI (main) thread | process start | `wWinMain` message loop (main.cpp:1158-1162), `WndProc`, all painting, menus, dialogs, file dialogs, tray, settings I/O, `StartCapture/Stop`. COM is STA (`CoInitializeEx(COINIT_APARTMENTTHREADED)`, main.cpp:1085). | `g.*`; `Transcriber` public API; `AudioCapture` public API |
| WASAPI capture thread | `AudioCapture::Start` (capture.cpp:246-249), one per `Start`, joined in `Stop` | `RunWasapi` (or `RunWav`). COM MTA (`CoInitializeEx(COINIT_MULTITHREADED)`, capture.cpp:275). Event-driven loop | `onSamples_` -> `Transcriber::Push`; `onStatus_` (-> capLock + PostMessage); `level_`, `channels_` atomics; `currentId_` under `idMutex_` |
| Transcriber worker thread | `Transcriber` ctor (transcriber.cpp:105), joined in dtor | `Transcriber::Worker`: audio gating, `whisper_full`, model loading, text commit | `m_`-guarded state; `ctx` (private to this thread); `onChange_` (-> PostMessage) |
| whisper/ggml internals | inside `whisper_full` / `whisper_init_with_params` | `n_threads = DefaultThreads()` CPU threads (and the Vulkan backend in the vulkan build) | Not under app control. Exact thread-creation behaviour of ggml-cpu in v1.9.6 was not inspected **[unverified]** |

The device/default-mic polling is not a thread; it is `kTimerDevice` on the UI thread.

Re-entrancy note: `TrackPopupMenu`, `GetOpenFileNameW`, `GetSaveFileNameW`, `MessageBoxW` and `RunModal` (dialogs.cpp:177-217) all run nested message loops on the UI thread, so `WM_TIMER`, `WM_APP_*`, `WM_PAINT` keep being dispatched while a menu or dialog is open (e.g. the device timer can call `StartCapture` while the menu is open; the `g.menuDevices` vector is only replaced in `ShowMenu`, main.cpp:481).

### 2.2 Locks and atomics

| Object | Kind | Guards / purpose | Where |
|---|---|---|---|
| `Transcriber::m_` | `std::mutex` (mutable) | `incoming_, modelRequest_, hasModelRequest_, resetRequest_, opts_, committed_, tentative_, status_, modelName_, modelReady_, loading_, multilingual_` (transcriber.h:52-72). Held only briefly; never held across `whisper_full` or `Notify()`. | transcriber.cpp passim |
| `Transcriber::cv_` | `condition_variable` | Only used as a 50 ms timed sleep for the worker (`wait_for(lk, 50 ms)`, transcriber.cpp:252) and woken by `LoadModel` / dtor. `Push` does NOT notify it, so audio is picked up on the next 50 ms tick. | 111, 120, 252 |
| `Transcriber::quit_` | `atomic<bool>` | worker exit | 109, 253 |
| `Transcriber::abort_` | `atomic<bool>` | Makes `AbortCallback` return true so a running `whisper_full` aborts. Set by `LoadModel` and dtor; cleared by the worker at loop top only if `!quit_ && !hasModelRequest_` (transcriber.cpp:280-283). | 119, 202-205 |
| `Transcriber::notifyPending_` | `mutable atomic<bool>` | Coalesces `onChange_` posts: `Notify()` posts only on false->true (207-209); `Snapshot()` sets it false BEFORE reading (154). Note `Snapshot(0)` (used by `UpdateTray`, `ShowMenu`) also clears it. | 154, 208 |
| `g_logMutex` / `g_lastError` | file-static mutex/string | last ggml ERROR log line, cleared before each model load (302-304) and read on failure (316-319) | transcriber.cpp:84-93 |
| `AudioCapture::idMutex_` | `mutable std::mutex` | `currentId_` | capture.cpp:194, 242, 303 |
| `AudioCapture::level_` | `atomic<float>`, relaxed | decayed RMS, written on capture thread, read by the UI 10 Hz timer | capture.cpp:269-270, main.cpp:985 |
| `AudioCapture::channels_` | `atomic<int>`, relaxed | native channel count; reset to 0 in `Start` (239), set in `RunWasapi` (318) / `RunWav` (467) | |
| `AudioCapture::stopEvent_` | manual-reset Win32 event | `Stop()` signals it and joins; capture loop waits on it | capture.cpp:245, 253-256, 367, 477 |
| `App::capLock` | `CRITICAL_SECTION` | `capRunning`, `capMsg` (status callback writes on the capture thread; `UpdateTray` and `Paint` read on the UI thread). Initialised main.cpp:1084, never deleted. | main.cpp:227-229, 358-361, 310-313, 744-746, 768-771 |

Not locked (single-thread by convention): `g.cfg` (UI only), `g.menuDevices` (UI only), `g.levelShown` (UI only), the worker's local state (`pending`, `noiseFloor`, `lastRunSize`, ...).

Lock-order facts: the worker takes `m_` and (separately, never nested) `g_logMutex`. Nothing takes `m_` and `capLock` together. `Notify()` -> `onChange_` -> `PostMessageW` (non-blocking, no lock held at any call site; the one place a lock_guard stays alive near a commit, transcriber.cpp:553, has no `Notify` inside its scope).

### 2.3 Message passing

Custom window messages (all posted to `g.hwnd`, handled in `WndProc`):

| Message | Value | Sender | Handler |
|---|---|---|---|
| `WM_APP_TRAY` | `WM_APP+1` | Shell (tray `uCallbackMessage`, main.cpp:333) | main.cpp:1025-1049. `LOWORD(lp)` = event; `WM_CONTEXTMENU`/`WM_RBUTTONUP` -> menu (kind 1); `NIN_SELECT`/`NIN_KEYSELECT`/`WM_LBUTTONUP` -> show window if hidden (kind 2). Same-kind events within 400 ms of the last action are ignored (twin-event suppression, 1029-1038); `lastAction` is re-armed after the modal menu closes (1047). For `WM_CONTEXTMENU` the anchor point is `LOWORD/HIWORD(wp)` (1041). |
| `WM_APP_UPDATE` | `WM_APP+2` | `Transcriber` `onChange_` lambda (main.cpp:1141), from the worker thread (and UI-thread `ClearTranscript`) | 1050-1053: `UpdateTray(); InvalidateRect(hwnd, nullptr, FALSE)` |
| `WM_APP_CAPTURE` | `WM_APP+3` | capture status callback (main.cpp:362), capture thread | same handler as `WM_APP_UPDATE` |
| `WM_APP_FIRSTRUN` | `WM_APP+4` | `wWinMain` when no valid model file (1153) | `LoadModelDialog()` (1055-1057) |
| `WM_APP_TESTDLG` | `WM_APP+5` | `wWinMain` for `--test-open-display/-prefill` (1155) | `wp==1` -> `ID_DISPLAY_DLG`, else `ID_PREFILL_DLG` (1058-1060) |

Other messages of note: `WM_COMMAND` self-sent from `ShowMenu` (573); registered `TaskbarCreated` message re-adds the tray icon (883-888, registered 1140); `WM_NULL` posted after `TrackPopupMenu` (571).

Timers (all `SetTimer(g.hwnd, id, ms, nullptr)` on the UI thread):

| ID | Name | Period | Started | Purpose |
|---|---|---|---|---|
| 1 | `kTimerLevel` | 100 ms | `SetVisible(true)` (441) and startup if visible or `--wav` (1145-1148); killed on hide (442) | if `!cleanOutput`: read `capture.Level()`; if `|level - levelShown| > 1e-4` invalidate only the top 3-px strip (984-992) |
| 2 | `kTimerTestExit` | `testExit*1000` ms | `--test-exit-after` (1156) | `DestroyWindow` (1021-1022) |
| 3 | `kTimerDevice` | 2000 ms | startup (1154) | device follow / retry logic, section 2.4 |

Sample/data hand-off between threads: capture thread -> `Transcriber::Push` (copy under `m_`) -> worker drains `incoming_` into its private `pending` each tick -> worker publishes text under `m_` -> UI calls `Snapshot` (copy under `m_`).

### 2.4 `WndProc` message handling (main.cpp:882-1068)

- `WM_PAINT` -> `Paint`; `WM_ERASEBKGND` returns 1 (no erase; double-buffered paint).
- `WM_NCHITTEST` (892-907): border band `Scale(7)` px gives resize hit codes (corners, edges); everything else returns `HTCAPTION`, so the whole window drags and there is no client-area mouse input.
- `WM_NCLBUTTONDBLCLK` and `WM_NCRBUTTONDOWN` return 0 (908-909). `WM_NCRBUTTONUP` -> `ShowMenu(p)` (910-914). `WM_CONTEXTMENU` -> `ShowMenu(GetCursorPos)` (915-920).
- `WM_GETMINMAXINFO`: min track size `Scale(220) x Scale(80)` (921-926).
- `WM_SIZE` invalidates. `WM_ENTERSIZEMOVE/EXITSIZEMOVE` set `inSizeMove`; exit saves rect and un-reveals if the cursor left the window (928-938).
- `WM_NCMOUSEMOVE`: if transparent background and not revealed, `SetRevealed(true)` and `TrackMouseEvent(TME_LEAVE|TME_NONCLIENT)`; then falls to `DefWindowProc` (939-945). `WM_NCMOUSELEAVE`: un-reveal unless `inSizeMove` (946-948).
- `WM_DISPLAYCHANGE`: if the window rect is not on a monitor, or less than half of its area intersects that monitor, move to `DefaultRect()` (949-963).
- `WM_DPICHANGED`: store dpi, rebuild fonts, apply suggested rect (964-972).
- `WM_MOUSEWHEEL`: with Ctrl, font +/-2 pt via `OnCommand(ID_FONT_BIGGER/SMALLER)` (973-976). `WM_KEYDOWN`: Ctrl+C copy, Ctrl+S save (977-981). No Esc handling by design (978).
- `WM_COMMAND` -> `OnCommand(LOWORD(wp))` (982).
- `WM_TIMER` (983-1024):
  - `kTimerLevel`: see table above. (If `cleanOutput` is true and the timer is `kTimerLevel`, control falls through the if/else-if chain and nothing happens.)
  - `kTimerDevice`:
    - Branch A, `overrideDevice.empty() && !cfg.deviceId.empty()` (explicit device): if capture is not running and `GetTickCount() - lastTry > 5000` (function-static `lastTry`), `StartCapture()`.
    - Branch B, `overrideDevice.empty() && cfg.deviceId.empty()` (system default): `def = DefaultCaptureId()`; `changed = !def.empty() && def != capture.CurrentId()`; `retry = !def.empty() && !running && (def != lastTried || tick - lastTry > 10000)`; if `changed || retry`, remember `lastTried/lastTry` and `StartCapture()`. Separate function-statics `lastTried`, `lastTry`.
    - With `--wav` (`overrideDevice` non-empty) the timer does nothing.
  - `kTimerTestExit`: `DestroyWindow`.
- `WM_DESTROY`: if `--test-out` was given, write `FullTranscript()` as UTF-8; delete tray icon; `PostQuitMessage(0)` (1061-1065).

### 2.5 Start-up and shutdown order (main.cpp:1082-1169)

1. `g.inst`; `InitializeCriticalSection(&g.capLock)`; `CoInitializeEx` STA; `LoadSettings`.
2. Command line (section 5.3) applied: `--model` replaces `cfg.modelPath`; `--no-prompt` forces `cfg.usePrompt=false`. Both are written back to the registry by later `SaveSettings` calls (including the one at exit).
3. Create four icons with `MakeMicIcon`: idle grey `RGB(110,110,120)`, live red `RGB(214,48,49)`, busy amber `RGB(225,150,30)`, big (class icon) red; sizes `SM_CXSMICON*2` / `SM_CXICON*2` (1110-1113).
4. Register class `WhisperLiveWnd`; rect = `DefaultRect()` unless `hasRect` and `MonitorFromRect(..., MONITOR_DEFAULTTONULL)` finds a monitor (1124-1126).
5. `CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_LAYERED, WS_POPUP)`; `g.dpi = GetDpiForWindow`; if no saved rect, re-place using `DefaultRect()` now at the real dpi (1133-1136) (the first call used dpi 96).
6. `RebuildFonts`, `ApplyOpacity`, register `TaskbarCreated`, construct `Transcriber` (worker thread starts here), `PushOptions`, `AddTray`.
7. Show window and start level timer if `cfg.visible || --wav`; `StartCapture()`; load model if `modelPath` exists on disk, else post `WM_APP_FIRSTRUN`; start device timer; test hooks.
8. Message loop. On exit: `capture.Stop()`, `tr.reset()` (joins worker; `abort_` aborts any running inference), `SaveSettings`, `CoUninitialize`.

---------------------------------------------------------------------------------------------------

## 3. Data flow, end to end

### 3.1 Device -> capture -> 16 kHz mono float

`StartCapture` (main.cpp:351) -> `AudioCapture::Start` (capture.cpp:234) -> thread `RunWasapi` (274).

1. Open device: `id` empty -> `GetDefaultAudioEndpoint(eCapture, eConsole)`, else `GetDevice(id)`. Failure messages: `"No default microphone"` / `"Selected microphone not found — retrying"` (294-298). Friendly name and resolved id stored (299-307).
2. `bufferDuration = 2000000` (100-ns units = 200 ms) (309). `GetMixFormat` gives native channel count -> `channels_` (314-318).
3. Channel request `want_ch = channel_` (288). `select = want_ch >= 0 && want_ch < nChannels` (319). If `want_ch >= 0` but not on the device: fail with `"Channel N not on <name> (has M)"` (320-324); it never silently mixes. If selected, name gets `" · ch N"` appended (326).
4. Path A, "direct" (only when no channel is selected, 328-341): request mono IEEE-float 32-bit 16000 Hz (`WAVEFORMATEX` built by hand) with `AUDCLNT_SHAREMODE_SHARED`, flags `EVENTCALLBACK | AUTOCONVERTPCM | SRC_DEFAULT_QUALITY`. The Windows audio engine does the downmix and resample. Success sets `direct=true`. Samples are used as-is (395-397).
5. Path B, fallback (also always used for a selected channel) (342-354): re-activate a fresh `IAudioClient` if A was attempted (a failed `Initialize` leaves the client unusable, 343-347), `conv.Configure(mixFormat, select ? want_ch : -1)`, `Initialize` shared/event-callback with the device mix format.
   - `Converter::Configure` (96-118): accepts float32, or PCM 16/24/32 bit (by `nBlockAlign/nChannels`; EXTENSIBLE with `cbSize>=22` checks the SubFormat GUID against float); else "Unsupported device sample format" (352). `step_ = rate/16000`.
   - Channel select: one channel, or sum of all divided by `sqrt(channels)` (power-preserving) (122-128).
   - If `rate > 16000`: two cascaded biquads, low-pass at 7000 Hz with Q 0.5412 and 1.3066 (4th-order Butterworth) (112-116, 129).
   - Resample: linear interpolation with `t_`/`prev_` state; output while `t_ <= 1.0`, advance by `step_`, then `t_ -= 1` (131-136).
   - 24-bit samples are shifted into the top 3 bytes of an int32 and divided by 2^31 (153-156).
6. Event loop (364-412): `WaitForMultipleObjects({stopEvent_, audioEvent}, 1000 ms)`. If no packet has been seen for > 4000 ms (`GetTickCount64`) -> failure `"No audio from device (stalled) — retrying"` (374-377). Per wake-up it drains packets (`GetNextPacketSize`/`GetBuffer`/`ReleaseBuffer`); `AUDCLNT_BUFFERFLAGS_SILENT` packets become zeros (396-400). `AUDCLNT_E_DEVICE_INVALIDATED` -> `"Microphone disconnected — retrying"` (408).
7. `Deliver(buf, n)` (264-272): `rms = sqrt(mean(s^2))`; `level_ = max(rms, level_*exp(-n/(0.25*16000)))` (time constant 0.25 s); then `onSamples_(s, n)`.
8. On exit of the loop: `onStatus_(false, failure or "Microphone stopped")` (417); `onStatus_(true, name)` fired once after successful start (365).

WAV test source (`RunWav`, 422-489): reads the whole file (< 2 GiB), parses RIFF chunks `fmt ` and `data` (the chunk walk pads odd lengths, 441-449), supports PCM 16/24/32 and float via `Converter`, channel select via `channel_` (falls back to average if out of range and says so in the name, 472-473), delivers 100 ms chunks paced by `WaitForSingleObject(stopEvent_, 100)` (so real time plus processing drift), and after EOF delivers 1600 zero samples every 100 ms forever. 8-bit PCM or other formats -> `"Unsupported WAV format"`.

The two WASAPI paths downmix differently: path A uses the OS mixer, path B (`Converter`) uses sum/sqrt(N). So "Mix all channels" levels differ depending on which path was taken (see section 8).

### 3.2 Transcriber::Push -> worker -> View

1. `Transcriber::Push` (128-134): append to `incoming_` under `m_`. If `incoming_ > 120 s` (1,920,000 samples), erase the oldest so only the last 60 s remain (131-133). This protects against a stalled worker (e.g. during a model load).
2. The worker wakes every ~50 ms (252), moves `incoming_` into `pending` (audio awaiting finalisation) and `nfCarry` (noise-floor tracker feed), under `m_` (274-278).
3. State machine and numbers: section 4.
4. Publish: `committed_` (UTF-8, append-only except `ClearTranscript`), `tentative_` (UTF-8, replaced each run), `status_`. After every publish `Notify()` -> `PostMessageW(WM_APP_UPDATE)` (coalesced).
5. UI: `Paint` -> `Snapshot(2000)` (transcriber.cpp:151-181):
   - Take the last `maxChars*3` = 6000 bytes of `committed_`, advance `start` past UTF-8 continuation bytes (`(b & 0xC0)==0x80`) (158-160).
   - Widen to UTF-16; if longer than 2000 wchars, cut at the first `' '` or `'\n'` at/after `size-2000` and drop through it (`substr(cut+1)`), or hard-cut if none; drop a leading low surrogate (170-177).
   - `tentative` widened in full. `status`, `modelName`, `modelReady`, `loading`, `multilingual` copied.
   - `Snapshot(0)` returns only the metadata fields (committed/tentative stay empty).
6. `FullTranscript()` (183-200): `committed_` + (`" "` unless empty or ending `'\n'`) + `tentative_`, then `\n` -> `\r\n`, bare `\r` dropped.

### 3.3 Paint (main.cpp:728-868)

Window: layered, topmost, tool window, `WS_POPUP` (1128). Every paint is composed in an off-screen bitmap and blitted once (758-766, 863).

1. Fast path (738-757): if the dirty rect lies entirely within the top `Scale(3)` px, only the level bar is redrawn (skipped completely when `cleanOutput`), via a 3-px-high memory bitmap. This is what the 100 ms timer triggers.
2. Background fill with `BgColour()` (762-765); `SetBkMode(TRANSPARENT)`.
3. `Snapshot(2000)`; read `capRunning/capMsg` under `capLock` (767-771). `pad = Scale(12)`.
4. If `!cleanOutput`: `DrawLevelBar` along the top and the status line (775-785): font Segoe UI 9 pt; text `"● " or "○ "` + `capMsg` + `"   ·   "` + `v.status`; colour `RGB(170,170,180)` when running else `RGB(230,150,90)`; rect `{pad, Scale(6), w-pad, Scale(6)+tmHeight}`, `DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX|DT_LEFT`; black outline stamped only when `KeyedNow()` (784). When `cleanOutput`, `st = {pad,0,w-pad,0}`.
   - Level bar (676-687): strip `Scale(3)` high, `dB = 20*log10(levelShown + 1e-9)`, `frac = clamp((dB+60)/60, 0, 1)`, colours: running and `frac > 0.92` -> `RGB(230,80,60)`; running -> `RGB(70,190,110)`; not running -> `RGB(90,90,90)`.
5. Text area: `area = {pad, st.bottom + Scale(6), w-pad, h-pad}` (789). Text selection: `full = committed`; if `tentative` non-empty and not `hideTentative`: insert one `' '` unless `full` is empty or ends with `'\n'` or `' '`, then append tentative (790-795). If `full` is empty and not (`cleanOutput && modelReady`): placeholder `"Listening…"` (model ready) / `"Loading model…"` / `"No model loaded.\nRight-click here or the tray icon → Load model…"`, and `committed` is cleared so the placeholder is drawn in the draft colour (796-800). So a clean feed stays blank when idle.
6. Metrics: `lineH = tmHeight` (includes internal leading), `outline = OutlinePx(lineH)`, `gap = LineGapPx(lineH)`, `pitch = lineH + gap` (805-806). `area.left += outline; area.right -= outline; area.bottom -= outline` (807-809).
7. Line limit: if `maxLines > 0`, `area.top = max(area.top, area.bottom - (N*lineH + (N-1)*gap))` (810-811).
8. Wrap: `WrapLines(dc, full, max(1, area.right - area.left))` (812). Greedy word wrap (694-726): split on `'\n'` (empty paragraph -> one empty span, i.e. blank line); within a paragraph skip leading spaces, add whole words (space-delimited) while `GetTextExtentPoint32W(dc, text+lineStart, wordEnd-lineStart) <= maxW`; if the word overflows and the line is non-empty, emit the line and start a new one at the word; lines never include leading/trailing spaces. A single word wider than the line is placed alone on its own line and overflows (clipped). Each test measures from the line start, so kerning across the whole line is respected.
9. Bottom-alignment: `top0 = area.bottom - (nl*lineH + (nl-1)*gap)` (814); line `k` is at `y = top0 + k*pitch`. So the newest line sits at the bottom and older lines scroll up/off the top.
10. Clip region: `{area.left-outline, (maxLines>0 ? area.top+outline : area.top-outline), area.right+outline, area.bottom+outline}` (817-820). With a line limit the top is inset by `outline` so descender outline of the hidden line above cannot bleed in (comment 815-816). Lines whose y-range is outside the clip are skipped (829).
11. Alignment per line (832-835): left `x = area.left`; centre `x = area.left + (areaWidth - lw)/2`; right `x = area.right - lw`, with `lw = GetTextExtent` of the line.
12. Two-tone: `cIdx = committed.size()` (821). Per line, split point `m = clamp(cIdx, b, e)` (836); `[b,m)` drawn in `disp.text`, `[m,e)` in `disp.draft`, the second part positioned at `x2 = x + ext(b,m)` (837). The inter-line space between committed and draft belongs to the draft side.
13. Outline stamping (838-849): `SetTextColor(disp.outline)`; `steps = outline <= 2 ? 8 : 16`; rings `ring = outline; ring > 0; ring -= max(1, outline/2)` (e.g. outline 8 -> rings 8 and 4; outline 2 -> rings 2 and 1; outline 3 -> 3, 2, 1); at each ring, `steps` points at angle `2*pi*i/steps` with `(lround(cos*ring), lround(sin*ring))`; `TextOutW` of both segments at that offset. Then fill text drawn once in each colour (850-857). All text is `TextOutW` with `SetBkMode(TRANSPARENT)` (not path based) to keep GDI anti-aliasing.
14. Blit, cleanup. Status line outlining (`DrawOutlined`) is separate (section 1.1).

`SnapToBottom` (main.cpp:447-470): `lines = maxLines ? maxLines : 3`; `chrome = cleanOutput ? Scale(12) : Scale(6) + statusTextHeight + Scale(6)`; `h = chrome + lines*tmHeight + (lines-1)*gap + Scale(12) + outline`; window x = `rcWork.left + Scale(16)`, width = work width - 2*Scale(16), y = `rcWork.bottom - h - Scale(16)`, `HWND_TOPMOST`, `SWP_NOACTIVATE`; then `SaveWindowRect`. The formula mirrors Paint's layout constants (6 + status + 6 above the text; `pad`=12 plus `outline` below). Change Paint layout and this must change too.

---------------------------------------------------------------------------------------------------

## 4. Worker loop: faithful pseudo-code (transcriber.cpp:219-580)

Constants: `kRate=16000`, `kFrame=1600` (100 ms). All sample counts below are at 16 kHz: 0.6 s = 9600; 1 s = 16000; 1.2 s = 19200; 2 s = 32000; 3 s = 48000; 8 s = 128000; 25 s = 400000.

Worker-local state (transcriber.cpp:220-236): `ctx=null`, `pending` (not-yet-final audio), `nfCarry` (partial-block feed for noise tracker), `noiseFloor=0.01`, `lastRunSize=0`, `pendingBreak=false`, `carrySilence=0`, `lastStepSec`, `langShown`, `stickyLang`, `candidateLang`, `droppedSec=0`, `lagWarnUntil`, `backendLabel`, `loadError`, `loadErrorUntil`, `lastOpts` (default `Options`: language "auto", translate false).

`commitText(text)` (238-244, takes `m_`): `t = text; if committed_ empty or ends with '\n': t = LTrim(t); else if t non-empty and t[0] not ' ' and not '\n': t = " " + t; committed_ += t`. Consequences: committed text never starts with a space or newline; paragraph break `"\n"` is dropped if committed is empty or already ends in `'\n'` (so breaks never stack and never lead); a later chunk after `"\n"` has leading whitespace stripped; the join between chunks is exactly one space.

```
loop forever:
  # ---- 1. intake (under m_) ----
  lock m_; cv_.wait_for(50 ms)                                   # 251-252
  if quit_: break
  if hasModelRequest_: doLoad=true; modelPath=modelRequest_; hasModelRequest_=false
  if resetRequest_:    doReset=true; resetRequest_=false
  opts = opts_ (copy)
  # lag guard
  if incoming_.size() > 8 s:                                      # 267-273
      droppedSec += (incoming_.size() - 2 s) / kRate
      keep only the last 2 s of incoming_
      pending.clear(); lastRunSize = 0
      lagWarnUntil = now + 30 s
  if incoming_ non-empty: append to pending AND nfCarry; incoming_.clear()
  unlock
  lock m_: if !quit_ && !hasModelRequest_: abort_ = false          # 280-283

  # ---- 2. model load (in this thread; blocks audio processing) ----
  if doLoad:                                                      # 285-362
      loading_=true; status_="Loading <name>…"; Notify
      clear g_lastError
      f = _wfopen(path,"rb");  if opened: nctx = whisper_init_with_params(loader, use_gpu=true)
      err = !opened ? "cannot open file" : (!nctx ? (g_lastError or "not a valid whisper.cpp ggml model") : "")
      backend = " · CPU"
      if nctx: free old ctx; ctx = nctx
               first ggml device with type GPU -> backend = " · GPU: <description or name>"
               backendLabel = backend; loadError.clear()
      else:    loadError = "!! Model load failed: <err>" + (ctx ? " (still using <old>)" : ""); loadErrorUntil = now + 60 s
      lock m_: loading_=false; modelReady_ = (ctx != null); multilingual_ = ctx ? whisper_is_multilingual : true
               if nctx: modelName_ = name
               status_ = nctx ? "<name> · multilingual|English-only<backend>" : "Model load failed: <err>[ — still using <old>]"
               tentative_.clear()
      pending.clear(); lastRunSize=0; pendingBreak=false; stickyLang.clear(); candidateLang.clear()
      lock m_: incoming_.clear()          # audio queued during load is discarded
      Notify
      if !ctx: continue
  # NB: carrySilence is not reset by a load.

  if opts.language != lastOpts.language || opts.translate != lastOpts.translate:
      stickyLang.clear(); candidateLang.clear()                   # 363-366
  lastOpts = opts
  if doReset:                                                     # 368-376
      stickyLang.clear(); candidateLang.clear(); pending.clear(); lastRunSize=0; pendingBreak=false
      lock m_: tentative_.clear()          # (noiseFloor and nfCarry are NOT reset)

  # ---- 3. adaptive noise floor (runs even with no model) ----
  while nfCarry.size() >= kFrame:                                 # 379-386
      rms = RMS(first 1600 samples)
      noiseFloor = (rms < noiseFloor) ? 0.7*noiseFloor + 0.3*rms : noiseFloor*1.005
      noiseFloor = clamp(noiseFloor, 1e-5, 0.05)
      drop those 1600 samples

  if !ctx: pending.clear(); continue                              # 388-391
  n = pending.size()
  if n < kFrame: continue                                         # 394

  # ---- 4. voice analysis of the whole pending buffer ----
  voiceThr = max(noiseFloor * 3.0, 0.0025)                        # 395
  frames = n / kFrame                                             # trailing partial block ignored
  for each 100 ms block: voiced = RMS(block) > voiceThr
      voiced++ ; firstVoiced = index of first voiced ; trailingQuiet = consecutive quiet blocks at the end

  # ---- 5. pure silence ----
  if voiced == 0:                                                 # 408-427
      if pendingBreak && carrySilence + n >= 2 s: commitText("\n"); pendingBreak=false; Notify
      if n > 3 s: pending = last 0.5 s (8000 samples); lastRunSize = 0
      lock m_: if tentative_ non-empty: clear it and Notify
      continue

  # ---- 6. lone click/pop ----
  if trailingQuiet >= 8 && voiced < 2:                            # 429-441
      if pendingBreak: carrySilence += n
      pending.clear(); lastRunSize = 0
      clear tentative_ (Notify if it had text)
      continue

  # ---- 7. paragraph break on speech resume ----
  if pendingBreak:                                                # 442-448
      if carrySilence + firstVoiced*kFrame >= 2 s: commitText("\n"); Notify
      pendingBreak = false

  silenceEnd = (trailingQuiet >= 8)                               # >= 0.8 s quiet at the tail
  if n < 1.2 s: continue                                          # 450 (applies even when silenceEnd)
  if !silenceEnd && n < lastRunSize + 0.6 s && n >= lastRunSize: continue   # 451-453

  # ---- 8. whisper parameters ----
  wp = whisper_full_default_params(GREEDY)
  n_threads = clamp(hw-1, 1, 8); print_* = false; no_context = true; single_segment = false
  suppress_blank = true; suppress_nst = true; temperature_inc = 0.0       # no temperature fallback
  multi = whisper_is_multilingual(ctx)
  translate = multi && opts.translate
  autoLang = multi && opts.language == "auto"
  runLang = !multi ? "en" : (opts.language == "pl" ? "pl" : "en")
  if autoLang:
      if stickyLang non-empty: runLang = stickyLang
      else: runLang = DetectPlEn(ctx, pending, n, threads)               # mel + lang logits over the WHOLE pending buffer
            if empty: runLang = candidateLang.empty() ? "en" : candidateLang
  wp.language = runLang; wp.detect_language = false
  wp.abort_callback = AbortCallback
  if opts.fast: wp.audio_ctx = min(1500, n*50/kRate + 128)               # 20 ms units + 128 margin
  prompt = (runLang == "pl") ? prefillPl : prefillEn
  if opts.usePrompt: tail = TailForPrompt(committed_, 200)               # under m_
                     if tail non-empty: prompt += (prompt empty or ends ' ' ? "" : " ") + tail
  if prompt non-empty: wp.initial_prompt = prompt

  # ---- 9. run ----
  nRun = n
  if silenceEnd && trailingQuiet > 2:
      nRun = max(n - (trailingQuiet - 2) * kFrame, 1.2 s)               # feed only ~0.2 s of trailing silence
  rc = whisper_full(ctx, wp, pending, nRun);  lastStepSec = elapsed
  if rc != 0 || abort_: continue          # lastRunSize not updated, nothing published

  # ---- 10. segment filter ----
  for each segment i:
      keep = text && !IsNoise(text) && no_speech_prob < 0.6
      if keep && IsHallucinationPhrase(text):                                  # stock phrases only
          a = t0*160, b = t1*160 (samples; t in 10 ms units), clamped to [0, n]
          rms = RMS(pending[a..b))  (0 if b <= a)
          if rms < 1.5*voiceThr || no_speech_prob > 0.3: keep = false
      texts[i] = keep ? CollapseRepetition(CollapseCharLoops(text)) : ""
      starts[i] = t0
  langShown = runLang

  # ---- 11. language lock (auto mode only) ----
  if autoLang && stickyLang.empty():
      if n >= 3 s && candidateLang == runLang: stickyLang = runLang
      else: candidateLang = runLang

  # ---- 12. commit rules ----
  lastRunSize = n
  if silenceEnd || n >= 25 s:                                                  # 545-554
      commitText(join(all segments))
      pending.clear(); lastRunSize = 0
      pendingBreak = silenceEnd
      carrySilence = silenceEnd ? trailingQuiet*kFrame : 0
      stickyLang.clear(); candidateLang.clear()
      tentative_.clear()
  elif n >= 8 s && nseg >= 2 && starts[nseg-1] > 0:                            # 555-561 partial commit
      commitText(join(segments 0..nseg-2))
      cut = min(n, starts[nseg-1]*160); pending.erase(first cut samples)
      lastRunSize = pending.size()
      tentative_ = LTrim(texts[nseg-1])
  else:
      tentative_ = LTrim(join(all segments))                                   # 562-565

  # ---- 13. status line (under m_) ----
  status_ = "<model> · <langShown>[→en if translate&&multi] · step %.2f s · buffer %.1f s<backendLabel>"
            (wchar_t buf[200]; buffer = pending.size()/kRate AFTER commit/cut)
  if now < loadErrorUntil && loadError non-empty: status_ = loadError + " · " + status_
  if now < lagWarnUntil:  status_ = "!! TOO SLOW: skipped %.0f s of audio — use a smaller model or Fast mode · " + status_
  Notify
```

Notes on the numbers (all from the lines cited above):

- Voice threshold: `max(3*noiseFloor, 0.0025)` RMS (linear float, full scale 1.0). Noise floor starts at 0.01, is clamped to `[1e-5, 0.05]`, falls with an IIR (0.7/0.3) on any quieter block and creeps up 0.5 % per 100 ms block (about 5 %/s) on any block at or above it. It therefore also rises during sustained speech.
- "Silence end" = 8 consecutive quiet 100 ms blocks at the buffer tail (>= 0.8 s) with at least 2 voiced blocks in the buffer.
- Tentative cadence: a run happens when the buffer has grown by at least 0.6 s since the last run, and the buffer is at least 1.2 s. A silence-end run fires immediately (still needing >= 1.2 s).
- Run size: whole `pending` (up to 25 s). Hard cap 25 s (400000 samples) forces a commit of everything (whisper window is 30 s; header comment at transcriber.cpp:8).
- Partial commit: only after 8 s of buffer, with >= 2 segments, and the last segment must start after t=0; commits all but the last segment and cuts the audio at the last segment's t0 (10 ms resolution -> 160 samples per unit).
- `Fast` mode: `audio_ctx = min(1500, n*50/16000 + 128)`; whisper units are 20 ms (50 per second) (comment at 489).
- Comment header of transcriber.cpp (3-10) is slightly out of date vs code: it says "every ~0.6 s" and "buffer exceeds 8 s", which matches; it does not mention the 1.2 s minimum, the lone-click filter, the paragraph-break rule or language lock.

Model load details: the new context is created before the old one is freed (peak memory is two models, 322-323). A failed load with an existing model keeps the old context, `modelReady_` stays true, `modelName_` is not changed. The ggml log callback is installed once in the ctor (103) and applies globally.

---------------------------------------------------------------------------------------------------

## 5. Command IDs, registry values, command line

### 5.1 Menu command IDs (main.cpp:32-57, built in `ShowMenu` 472-574, handled in `OnCommand` 576-673)

Plain enum items (sequential from 100, main.cpp:33-48):

| ID | Value | Menu text (where) | Action (`OnCommand`) |
|---|---|---|---|
| `ID_LOAD_MODEL` | 100 | "Load model…" (top) | `LoadModelDialog()`: open dialog, save path, `tr->LoadModel` (624) |
| `ID_TRANSLATE` | 101 | "Translate to English" (greyed when a loaded model is English-only) | toggle `cfg.translate`, save, `PushOptions` (625) |
| `ID_FAST` | 102 | "Fast mode (lower latency, less accurate)" | toggle `cfg.fast`, save, `PushOptions` (626) |
| `ID_TOGGLE_WINDOW` | 103 | "Hide window" / "Show window" | `SetVisible(!IsWindowVisible)` (628) |
| `ID_COPY` | 104 | "Copy transcript\tCtrl+C" | `CopyTranscript` (629) |
| `ID_SAVE` | 105 | "Save transcript…\tCtrl+S" | `SaveTranscriptDialog` (630) |
| `ID_CLEAR` | 106 | "Clear transcript" | `tr->ClearTranscript()` (631) |
| `ID_EXIT` | 107 | "Exit" | `DestroyWindow` (671) |
| `ID_FONT_BIGGER` | 108 | Display > "Larger text\tCtrl+Wheel" | `pt += 2` clamp 8..160, rebuild fonts, save, repaint (664-670) |
| `ID_FONT_SMALLER` | 109 | Display > "Smaller text" | `pt -= 2`, same |
| `ID_USE_PROMPT` | 110 | "Use previous text as context" | toggle `cfg.usePrompt`, save, `PushOptions` (627) |
| `ID_CLEAN_OUTPUT` | 111 | Display > "Clean output (hide status line and meter)" | toggle, save, repaint (632-636) |
| `ID_HIDE_TENTATIVE` | 112 | Display > "Final text only (hide grey draft)" | toggle, save, repaint (637-641) |
| `ID_SNAP_BOTTOM` | 113 | Display > "Snap to bottom of this monitor" | `SnapToBottom()` (642) |
| `ID_DISPLAY_DLG` | 114 | Display > "Font, colours, outline, alignment…" | `EditDisplayDialog` with live apply lambda (`g.cfg.disp = d; RebuildFonts(); Invalidate`), then `SaveSettings` (643-653) |
| `ID_PREFILL_DLG` | 115 | "Prefill (initial prompt)…" (checked if either prefill non-empty) | `EditPrefillDialog`; on OK store, save, `PushOptions` (654-663) |

Range IDs:

| Range | Constant | Items | Action |
|---|---|---|---|
| 190..193 | `ID_BG_BASE=190` (+`BG_COUNT`=4) | Display > Background: "Dark grey", "Black (luma key / projector)", "Chroma green #00B140", "Transparent (text only)" (kBgNames 74-75) | set `cfg.background`, `revealed=false`, `ApplyOpacity`, save, repaint (603-610) |
| 195..199 | `ID_LINES_BASE=195` (+5) | Display > Lines shown: "Fill window", "1 line", "2 lines", "3 lines", "4 lines" | `cfg.maxLines = kLineLimits[i]`, save, repaint (611-616) |
| 200 | `ID_DEV_DEFAULT` | Microphone > "System default" | `deviceId` cleared (see device rule below), save, `StartCapture` |
| 201..298 (handler accepts up to 299) | `ID_DEV_BASE=201` | Microphone > one item per active capture device, sorted by name, label `"<name>  (default)"` for the system default; list capped at 98 devices (`i < 98`, 485) | `deviceId = menuDevices[i].id`, `overrideDevice.clear()`, save, `StartCapture` (577-590). Looked up by index in `g.menuDevices`, the list captured at the last `ShowMenu`. |
| 300..302 | `ID_LANG_BASE=300` (range allows 300..399) | Language: Auto (Polish / English), English, Polish (Polski) | `cfg.language`, save, `PushOptions` (591-596). Submenu greyed when the loaded model is English-only. |
| 400..405 | `ID_OPACITY_BASE=400` | Display > Opacity: 100/90/80/70/60/50 % (submenu greyed unless background is Dark grey) | `cfg.opacity`, `ApplyOpacity`, save (617-622) |
| 500 | `ID_CHAN_MIX` | Input channel > "Mix all channels" | `cfg.channel=-1`, save, `StartCapture` |
| 501..564 | `ID_CHAN_BASE=501` | Input channel > "Channel 1".."Channel 64" (column break every 16, 504) | `cfg.channel = id-501`, save, `StartCapture` (597-602) |
| 0 | - | headers and disabled informational items ("Model: …", "(no capture devices found)", "(saved device not present)", "Channel N (not on this device)", "(device is mono)", "(device channel count not known yet)") | no action |

Device rule: selecting a different device than `cfg.deviceId` resets `cfg.channel = -1` because channel numbers are per device (584). The channel submenu shows `min(capture.Channels(),64)` entries; if the count is unknown it offers `min(64, max(8, cfg.channel+1))` (497-499).

Menu structure (top level, in order): header (greyed model line), separator, Microphone >, Input channel: … >, Load model…, Language >, Translate to English, Fast mode, Use previous text as context, Prefill…, separator, Display > (Background >, Lines shown >, Opacity >, Clean output, Final text only, separator, Font/colours…, Larger text, Smaller text, Snap to bottom), Show/Hide window, separator, Copy, Save, Clear, separator, Exit.

Keyboard (window focused): Ctrl+C, Ctrl+S (`WM_KEYDOWN`, 977-981); Ctrl+Wheel font size (973-976). The "\tCtrl+C" text in the menu is a label only, not an accelerator table.

### 5.2 Registry values: `HKCU\Software\WhisperLive` (LoadSettings main.cpp:139-179; SaveSettings 181-215)

If the key cannot be opened for reading, struct defaults apply (142). Loaded values are clamped as listed; saved values are written unmodified.

| Name | Type | Default | Clamp / validation | Line (load) |
|---|---|---|---|---|
| `ModelPath` | REG_SZ | `""` | none | 143 |
| `DeviceId` | REG_SZ | `""` (= system default) | none | 144 |
| `Language` | REG_SZ | `"auto"` | must equal one of `auto`,`en`,`pl`, else `auto` | 145-147 |
| `Translate` | DWORD | 0 | `!= 0` | 148 |
| `Fast` | DWORD | 0 | `!= 0` | 149 |
| `UsePrompt` | DWORD | 0 | `!= 0` | 150 |
| `FontPt` | DWORD | 18 | 8..160 | 151 |
| `FontName` | REG_SZ | `"Candara"` | empty -> Candara | 152-153 |
| `FontBold` | DWORD | 1 | `!= 0` | 154 |
| `ColText` | DWORD | `RGB(255,255,255)` | `& 0xFFFFFF` (COLORREF 0x00BBGGRR) | 155 |
| `ColDraft` | DWORD | `RGB(175,175,182)` | `& 0xFFFFFF` | 156 |
| `ColOutline` | DWORD | `RGB(0,0,0)` | `& 0xFFFFFF` | 157 |
| `OutlinePct` | DWORD | 8 | 0..25 | 158 |
| `Align` | DWORD | 0 | 0..2 (0 left, 1 centre, 2 right) | 159 |
| `LineGapPct` | DWORD | 0 | 0..100 | 160 |
| `PrefillEn` | REG_SZ | `""` | none (dialog limits to 400 chars; registry load does not) | 161 |
| `PrefillPl` | REG_SZ | `""` | none | 162 |
| `Opacity` | DWORD | 90 | 30..100 (menu only offers 100..50; only applies on Dark grey) | 163 |
| `Visible` | DWORD | 1 | `!= 0` | 164 |
| `Background` | DWORD | 0 | 0..3 | 165 |
| `CleanOutput` | DWORD | 0 | `!= 0` | 166 |
| `HideTentative` | DWORD | 0 | `!= 0` | 167 |
| `MaxLines` | DWORD | 0 | 0..4 | 168 |
| `Channel` | DWORD | 0 | stored as `channel + 1`; loaded as `clamp(value - 1, -1, 63)`; so 0 = mix all, 1 = channel 1 | 169 |
| `HasRect` | DWORD | 0 | if nonzero the four below are read | 170 |
| `Left`,`Top`,`Right`,`Bottom` | DWORD | 0 | cast to `LONG` (negative coordinates round-trip via two's complement) | 172-175 |

At startup the saved rect is only used if `MonitorFromRect(&rect, MONITOR_DEFAULTTONULL)` is non-null (main.cpp:1126). `Visible=0` is ignored when `--wav` is given (1145).

### 5.3 Command-line flags (main.cpp:1088-1105)

| Flag | Effect |
|---|---|
| `--model <path>` | override `cfg.modelPath` (persisted at next save) |
| `--wav <path>` | `overrideDevice = "wav:<path>"`; plays the WAV as the audio source in real time; forces the window visible; disables the device timer logic |
| `--test-exit-after <sec>` | `kTimerTestExit` closes the app after N seconds (`_wtof`) |
| `--test-out <path>` | on `WM_DESTROY` write `FullTranscript()` UTF-8 to this path |
| `--no-prompt` | force `cfg.usePrompt = false` (persisted at next save) |
| `--test-open-display` | post `WM_APP_TESTDLG` wp=1 (opens the display dialog at start) |
| `--test-open-prefill` | post `WM_APP_TESTDLG` wp=2 |

Flags that need a value are ignored if the value is missing (`more` check, 1097-1101). Unknown arguments are ignored.

---------------------------------------------------------------------------------------------------

## 6. Build system

### 6.1 CMakeLists.txt (120 lines)

- `cmake_minimum_required(3.20)`; `project(WhisperLive LANGUAGES C CXX RC)` (1-2). Non-WIN32 targets: FATAL_ERROR with a pointer to the toolchain file (4-6).
- Options/cache vars (8-11):
  - `WL_AVX2` (ON): ON -> `GGML_AVX/AVX2/FMA/F16C/BMI2/SSE42 = ON` (39-45); OFF -> AVX, AVX2, FMA, F16C, BMI2 OFF, SSE42 ON ("SSE4.2-only compat build", 46-52). Output name `WhisperLive-compat` when OFF (118-119).
  - `WL_VULKAN` (OFF): sets `GGML_VULKAN=ON` and does the shim setup (55-78); output name `WhisperLive-vulkan` (116-117), which takes precedence over `-compat`. CPU ISA flags still follow `WL_AVX2`.
  - `WL_VULKAN_HEADERS_SRC` (`/usr/include`): host directory holding `vulkan/`, `vk_video/`, `spirv/` (10).
  - `WHISPER_CPP_DIR` (empty): existing whisper.cpp checkout; empty means fetch `v1.9.6` from `https://github.com/ggml-org/whisper.cpp` with `FetchContent` (`GIT_SHALLOW TRUE`) (80-93).
- C++17, no extensions, default build type Release (13-18).
- MSVC: static CRT `MultiThreaded$<$<CONFIG:Debug>:Debug>` set before the whisper targets are created, `/utf-8`, and `/MANIFEST:NO` for the exe because the manifest is embedded via app.rc (20-23, 112-114). MinGW: see 6.2.
- whisper/ggml forced cache settings (32-38): `BUILD_SHARED_LIBS OFF`, `WHISPER_BUILD_EXAMPLES/TESTS/SERVER OFF`, `GGML_OPENMP OFF`, `GGML_NATIVE OFF` (so no `-march=native`; ISA is chosen only by the `WL_AVX2` switch).
- whisper is added `EXCLUDE_FROM_ALL`; for the fetch path it uses `FetchContent_Populate` + `add_subdirectory` (80-92). Newer CMake versions warn about `FetchContent_Populate` (policy CMP0169) **[inferred]**.
- Target `WhisperLive` (`WIN32` subsystem) from main.cpp, dialogs.cpp, icon.cpp, capture.cpp, transcriber.cpp, app.rc (95-101). Private definitions: `UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00` (105). Links `whisper ole32 comdlg32 shell32 user32 gdi32 advapi32` (106). Include dir `src` (107). MinGW link options `-municode -mwindows -static` (109-111). `-municode` is required because the entry point is `wWinMain`.
- The set_source_files_properties line (102-103) makes the rc object depend on app.manifest and app.ico.

Build commands (from README.md lines ~257-262, 247): `cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DCMAKE_BUILD_TYPE=Release && cmake --build build -j`; compat: add `-DWL_AVX2=OFF`; vulkan: add `-DWL_VULKAN=ON` (needs `glslc`, `libvulkan-dev`, `spirv-headers` per README:241).

### 6.2 MinGW cross toolchain and compat shim

- `cmake/mingw-w64-x86_64.cmake` (10 lines): `CMAKE_SYSTEM_NAME Windows` (2), processor x86_64 (3), compilers `x86_64-w64-mingw32-gcc-posix` / `g++-posix` (4-5), `windres` (6), `CMAKE_FIND_ROOT_PATH /usr/x86_64-w64-mingw32` (7), programs NEVER / libraries ONLY / includes ONLY in the root path (8-10). The "posix" thread model is required because `std::thread`/`std::mutex` need it.
- `CMakeLists.txt:24-30` (MinGW only): `add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-include cmake/mingw_compat.h>")` is applied before `add_subdirectory(whisper)`, so it reaches whisper/ggml too; plus global `add_link_options(-static)`.
- `cmake/mingw_compat.h` (16 lines): `#include <windows.h>` and, if missing, defines `THREAD_POWER_THROTTLING_CURRENT_VERSION 1`, `THREAD_POWER_THROTTLING_EXECUTION_SPEED 0x1`, `THREAD_POWER_THROTTLING_VALID_FLAGS`, and `typedef struct _THREAD_POWER_THROTTLING_STATE {ULONG Version, ControlMask, StateMask}`. Reason (comment 1-2): Ubuntu 24.04's mingw-w64 headers (v11) lack this type, which ggml-cpu uses on Windows. Guarded by `#ifdef __MINGW32__` and `#ifndef THREAD_POWER_THROTTLING_CURRENT_VERSION`, so it is a no-op on newer headers or MSVC.
- `cmake/vk_loader_shim.c` (48 lines): lets a Vulkan-enabled EXE start on machines without `vulkan-1.dll`.
  - `wl_vk_sym(name)` (16-22): `LoadLibraryExW(L"vulkan-1.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32)` once (`g_tried`/`g_mod` are plain statics, no lock), then `GetProcAddress`.
  - Exports four real symbols with the Vulkan calling convention: `vkGetInstanceProcAddr` (24-28), `vkGetDeviceProcAddr` (32-36), `vkGetPhysicalDeviceFeatures2` (38-42), `vkCmdCopyBuffer` (44-48). ggml-vulkan resolves everything else through vulkan-hpp's dispatcher seeded from `vkGetInstanceProcAddr` (comment 1-8); the other three are core entry points ggml-vulkan references directly (comment 30-31).
  - Build wiring (CMakeLists.txt:55-78): headers are staged by symlinking only `vulkan/`, `vk_video/`, `spirv/` from `WL_VULKAN_HEADERS_SRC` into `<build>/vk_inc` (comment: putting host `/usr/include` on a MinGW include path breaks libc headers). At configure time `execute_process` compiles the shim with `${CMAKE_C_COMPILER} -O2 -c` (no force-include, no other flags) and archives it as `<build>/vk_shim/libvulkan-1.a`; then `Vulkan_LIBRARY` and `Vulkan_INCLUDE_DIR` are forced into the cache so `find_package(Vulkan)` in ggml accepts the shim as the "import library". If a future ggml-vulkan references another core Vulkan function directly, the link will fail with an undefined symbol and a stub must be added to the shim **[inferred]**.
  - Runtime: without a Vulkan driver `vkGetInstanceProcAddr` returns NULL and no GPU backend appears; the app then shows `· CPU` (`Worker` backend loop, transcriber.cpp:325-333). With a GPU the status shows `· GPU: <description>`; the first device of type GPU is used, with no way to pick another. `use_gpu = true` is always requested (311).

### 6.3 /home/claude/harness/build.sh (9 lines) - quick dev build without CMake

Does the following (lines in build.sh):
1. `set -e`; `mkdir -p /home/claude/wl/dev && cd` there (3-4).
2. `X=x86_64-w64-mingw32-g++-posix`; include paths `-I/home/claude/whisper.cpp/include -I/home/claude/whisper.cpp/ggml/include` (5-6).
3. `windres src/app.rc -O coff -o app_res.o` (7).
4. Compile+link in one command (8): `-std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX -D_WIN32_WINNT=0x0A00 -include .../cmake/mingw_compat.h -municode -mwindows -static` over the five .cpp files + `app_res.o`, linking prebuilt static libs from `/home/claude/wbuild`: `src/libwhisper.a`, `ggml/src/ggml.a`, `ggml/src/ggml-cpu.a`, `ggml/src/ggml-base.a`, and `-lole32 -lcomdlg32 -lshell32 -luser32 -lgdi32 -ladvapi32`. Output `/home/claude/wl/dev/WhisperLive.exe`; `ls -la` at the end (9).
5. It does not add `-DNDEBUG`, does not use CMake, and depends on `/home/claude/wbuild` having been built already (that tree is a CMake build of `/home/claude/whisper.cpp`; its cache shows `GGML_VULKAN=OFF`, Release). Library names in `wbuild/ggml/src/` must match those four filenames; if ggml's static library layout changes (more backend libs) the link line must be extended.

### 6.4 /home/claude/harness/wenv.sh (2 lines)

Sets `XDG_RUNTIME_DIR=/run/user/0 WINEPREFIX=/root/.wine DISPLAY=:99 WINEDEBUG=-all` (1) and `W=/usr/lib/wine/wine64` (2). It is meant to be `source`d. `:99` and `/root/.wine` are the "main" display/prefix; wine_smoke_test.sh refuses to use them (see 6.6).

### 6.5 /home/claude/harness/pipe.py (18 lines)

Unrelated to the app: minimal Audacity `mod-script-pipe` client (`/tmp/audacity_script_pipe.{to,from}.<uid>`). Test harness only.

### 6.6 tools/wine_smoke_test.sh (49 lines)

Usage `wine_smoke_test.sh EXE MODEL WAV LANGUAGE TRANSLATE BUDGET_SECONDS OUTDIR [SHOT_INTERVAL=5]` (3). Env defaults: `SMOKE_DISPLAY=:98`, `SMOKE_PREFIX=/root/.wine-smoke`, `WINE=/usr/lib/wine/wine64` (6, 14-17). Refuses display `:99` or prefix `/root/.wine` (19). Steps: write `Language` (REG_SZ) and `Translate` (REG_DWORD) into the Wine registry (25-27); run the EXE with `--model --wav --test-exit-after --test-out` (30-32); screenshot with ImageMagick `import -window root` every INTERVAL seconds until exit or budget+60 s (37-40); kill on timeout (41); exit 0 if the transcript file is non-empty, 1 if empty/missing, 2 on usage/setup error (8, 45-49). Needs a running Xvfb on the display. Note the script only supplies `Language`/`Translate`; all other settings come from whatever the prefix holds.

---------------------------------------------------------------------------------------------------

## 7. textfilter.h (174 lines): every function, thresholds, phrase list

Namespace `textfilter`; all `inline`; no dependencies beyond the STL. The only caller is `Worker` (transcriber.cpp:516, 527).

- `Lower(s)` (11-31): UTF-8 in/out lowercase. ASCII `A-Z` +32. Two-byte sequences with lead byte `0xC3..0xD1`:
  - Lead `C3`, second `0x80..0x9E` except `0x97` (x): +0x20 (Latin-1 À-Þ -> à-þ).
  - Lead `C4`, second `0x84`, `0x86`, `0x98` (Ą, Ć, Ę): +1.
  - Lead `C5`, second `0x81`, `0x83`, `0x9A`, `0xB9`, `0xBB` (Ł, Ń, Ś, Ź, Ż): +1.
  - Lead `D0`, second `0x90..0x9F` (А-П): +0x20. Second `0xA0..0xAF` (Р-Я): lead becomes `D1`, second -0x20. Second `0x80..0x8F` (Ѐ-Џ): lead becomes `D1`, second +0x10.
  - Everything else unchanged (not lowercased: other Latin Extended-A letters such as `İ`/`Ğ`, Greek, other scripts). Polish `Ó` is handled by the C3 rule.
- `IsEdgePunct(s, i, len)` (34-53): true (and sets `len`) for ASCII ` \t\r\n . , ! ? " ' - : ; ( ) [ ] *`, and the 3-byte sequences U+2026 `…`, U+266A `♪`, U+201C/U+201D `“”`, U+2018/U+2019 `‘’`, U+2013/U+2014 `–—`, U+3002 `。`, U+3001 `、`, U+FF01 `！`, U+FF1F `？`; and the 2-byte `«` (C2 AB), `»` (C2 BB), NBSP (C2 A0). Anything else is not punctuation. Note `_`, `/`, `#`, `@`, `%` are not edge punctuation.
- `Normalize(in)` (56-77): `Lower`, strip edge punctuation/space from both ends (end scanning walks back to a UTF-8 lead byte), collapse inner whitespace runs (` \t\r\n`) to a single space.
- `HallucinationPhrases()` (79-100): static vector, each entry passed through `Normalize` at first use. Raw list (28 entries):
  - English: `thank you`, `thanks for watching`, `thank you for watching`, `thanks for watching!`, `please subscribe`, `subscribe to my channel`, `like and subscribe`, `bye`, `you`, `subtitles by the amara.org community`, `subtitles by the amara org community`, `transcription by castingwords`.
  - Polish: `napisy stworzone przez społeczność amara.org`, `napisy wykonane przez społeczność amara.org`, `dziękuję`, `dzięki za obejrzenie`.
  - German: `untertitel im auftrag des zdf, 2017`, `untertitel im auftrag des zdf`, `untertitel der amara.org-community`, `vielen dank`.
  - French: `sous-titres réalisés par la communauté d'amara.org`, `merci`.
  - Russian: `продолжение следует`, `субтитры сделал dimatorzok`, `редактор субтитров а.семкин корректор а.егорова`.
  - Spanish: `gracias`, `subtítulos realizados por la comunidad de amara.org`.
  - Japanese: `ご視聴ありがとうございました`.
  (`thanks for watching!` normalises to the same string as `thanks for watching`, so it is a harmless duplicate.)
- `IsHallucinationPhrase(text)` (104-110): `Normalize(text)` non-empty and exactly equal to an entry. Exact match only: `"Thank you very much"` does not match. The comment (102-103) says never use alone; `Worker` additionally requires quiet audio or high no-speech probability (transcriber.cpp:516-526, thresholds `rms < 1.5*voiceThr` or `no_speech_prob > 0.3`).
- `SplitWords(s)` (112-121): split on ` \t\r\n`.
- `CollapseRepetition(text)` (126-145): split into words; if fewer than 4 words return unchanged. Normalise each word (punctuation-only words compare literally). For `n = 1..4`: requires `words % n == 0` and `words / n >= 4`; if every word equals the word `n` positions earlier (cyclically, `nw[i] == nw[i % n]`), return the first `n` words once, joined by single spaces, preserving a leading space of the original. So `"No no no no"` -> `"No"`; `"a b a b a b a b"` -> `"a b"`. Applies only when the ENTIRE segment text is the repeated unit; a repeat embedded in a longer sentence is left alone.
- `CollapseCharLoops(s)` (151-172): scans left to right; at each UTF-8 character boundary, for unit length `u = 1..8` bytes (only while `i + u*6 <= size`), counts consecutive repeats of the `u`-byte unit; if `reps >= 12` for `u==1` or `>= 6` for `u>=2`, outputs one copy of the unit and skips all repeats. The first `u` (smallest) that qualifies wins. Examples (comment 147-148): `1-1-1-1-1-…`, `7.1.1.1.1…`, `ha ha ha…`. The `u==1` threshold of 12 is so numbers like `1000000` survive (161). Because the unit must start on a character boundary and whole units are kept/removed, multi-byte characters are not split (note: a unit length that is not a multiple of the char width could still straddle characters in the middle of a run; collapse only occurs on exact byte repeats so output stays valid UTF-8 **[inferred]**).

Order of application in Worker: `CollapseRepetition(CollapseCharLoops(text))` (transcriber.cpp:527), after the `IsNoise`, `no_speech_prob < 0.6` and hallucination-phrase gates.

---------------------------------------------------------------------------------------------------

## 8. Gotchas a maintainer will trip on

Rendering and text

1. Prefix-stable wrapping is load-bearing. `commitText` (transcriber.cpp:238-244) joins chunks with exactly one `' '` (none after `'\n'`), and `Paint` joins committed + tentative with exactly one `' '` (none when committed is empty or ends with `'\n'`/`' '`) (main.cpp:792-795). `tentative_` is LTrim'd (561, 564). Because these rules match, moving text from draft to final does not change the string being wrapped, only the colour split point `cIdx`. `WrapLines` is a greedy left-to-right wrap that drops spaces at line edges, so earlier lines do not reflow when text is appended. If you change any of these three joins (e.g. add a trailing space, change LTrim, change the wrapper to balance lines) visible lines will jump when a draft commits.
2. The window shows only the tail of the transcript. `Snapshot(2000)` cuts the committed text to at most 2000 wchars starting after a space/newline (transcriber.cpp:169-177). Once the transcript exceeds that, the cut point advances with each commit, so the first wrapped line (usually off-screen at the top) re-wraps; within one long paragraph with no `'\n'` this can shift the break positions of visible lines too **[inferred, not observed]**. Paragraph breaks (`'\n'`) reset the wrap.
3. Colour key `RGB(0,0,1)` (main.cpp:265). In transparent mode every pixel exactly equal to that colour is invisible and click-through (`LWA_COLORKEY`). The key is deliberately not pure black so a black outline `RGB(0,0,0)` (default) stays visible and its anti-aliased edge blends toward near-black. A user-picked text/draft/outline colour of exactly `RGB(0,0,1)` would vanish; the colour dialog does not forbid it. The "Black" background is `RGB(0,0,0)`, a different value, and is never keyed.
4. Transparent mode reveals the dark background (`kBgColours[BG_DARK]`) while the pointer is over the window (`revealed`), and alpha is forced to 255 for every non-dark-grey background (main.cpp:269-278). The `Opacity` setting only has an effect on Dark grey. Colour key + alpha: `LWA_ALPHA` and `LWA_COLORKEY` are both set in transparent mode (277).
5. Keyed backgrounds: green `RGB(0,177,64)`; do not choose it as a text/outline colour if keying downstream.
6. The status line outline (`DrawOutlined`, main.cpp:289) always uses black `RGB(0,0,0)` and is drawn only when `KeyedNow()` (784); transcript text uses `disp.outline` instead and always outlines when `outlinePct > 0` (even on opaque backgrounds). `OutlinePx` has a floor of 2 px when the percentage is non-zero (346).
7. Level-meter fast path: any `InvalidateRect` limited to the top `Scale(3)` px takes the cheap path in `Paint` (738). If you add UI elements into that strip or invalidate partial rects at the top, they will be cut. With `cleanOutput` that path returns without painting at all (739-742).
8. `SnapToBottom` duplicates Paint's vertical layout constants (6 + status height + 6 top, `pad`=12 + outline bottom); keep them in sync (main.cpp:460-468 vs 773-809).
9. `lineH = tmHeight` includes internal leading, so with a line limit the top of the clip is inset by `outline` (817); changing that makes descenders of the hidden line bleed in.
10. Outline cost: per visible line, `steps(8|16) x rings(2-4) x 2 TextOut` calls plus fills, every repaint (each worker update). Large outline percent (up to 25 %) with big fonts gets expensive. The rings formula `ring -= max(1, outline/2)` gives 2 rings for even outlines >= 4 (e.g. 8 -> 8,4) and 3 rings for odd ones (e.g. 5 -> 5,3,1; 3 -> 3,2,1); ring count never grows with size, but the circle radius and TextOut area do.

Settings and IDs

11. Registry `Channel` is stored as `channel + 1` (main.cpp:169, 208); 0 means "mix all". Any new code reading it directly must remember this.
12. Colours are stored as raw `COLORREF` (0x00BBGGRR), not `0xRRGGBB`.
13. `--model` and `--no-prompt` mutate `g.cfg`, and the next `SaveSettings` (any toggle, window move, or normal exit) persists them. Test runs therefore change the real registry of whichever prefix runs them. `wine_smoke_test.sh` uses a separate prefix for this reason (line 19).
14. Menu ID ranges are packed with no spare room: backgrounds 190-193 (up to 194 free), lines 195-199 (exactly full; a sixth entry would be 200 = `ID_DEV_DEFAULT`), devices 201-298 (handler allows 299; the menu stops at 98 devices), languages 300-399, opacity 400-405, channels 501-564. The plain enum items 100-115 are first checked after the ranges, but they are far below all ranges. `ID_CHAN_MIX=500` is explicit, which also fixes `ID_CHAN_BASE=501` (the enum auto-continues after an explicit value, main.cpp:49-50). `OnCommand` takes `LOWORD(wp)` of `WM_COMMAND` so IDs must fit 16 bits; menu items with ID 0 are informational.
15. Dialog control IDs (1001-1013, dialogs.cpp:12-13) live in a different window (`WhisperLiveDlg`), so they cannot collide with main menu IDs; but `IDOK`/`IDCANCEL` are used there.
16. The language list is deliberately only auto/en/pl and `Worker` maps any non-`"pl"` explicit value to `"en"` (transcriber.cpp:477). Adding a language requires: `kLangs` (main.cpp:64), the registry whitelist (146, automatic via `kLangs`), `Worker` language selection (477), `DetectPlEn` (only compares pl vs en), the hallucination list, and the README/menu text.
17. `UsePrompt` defaults to off with a comment explaining A/B results (main.cpp:86); `initial_prompt` is honoured by whisper.cpp even with `no_context=true` (checked in whisper.cpp:7108-7121 of the v1.9.6 checkout), and `carry_initial_prompt` stays false so it only affects the first decode window.

Threading and state

18. `Transcriber::Push` does not wake the worker; latency floor is the 50 ms `wait_for` plus any running `whisper_full` (transcriber.cpp:252). The queue is only drained between inferences.
19. Model load runs on the worker thread and blocks inference; audio arriving meanwhile is queued, then discarded after load (358). `LoadModel` also sets `abort_`, so an in-flight decode is cancelled.
20. `Snapshot(0)` clears `notifyPending_` without producing new text; it is used by `UpdateTray` and `ShowMenu`. This is harmless because a new `Notify` after the clear re-posts, but do not rely on `notifyPending_` as "UI is up to date".
21. `ClearTranscript` clears `committed_` and `tentative_` only; the worker's `pending` audio remains, so the draft for the utterance in progress can reappear on the next inference (transcriber.cpp:142-149 vs worker state).
22. `ResetAudio` (device change/restart) clears `incoming_` and requests a worker reset; the noise floor and `nfCarry` persist across devices. A device with very different gain starts with the old floor until it adapts (falls fast, rises ~5 %/s).
23. `StartCapture` (called by the 2 s timer branch A every >5 s while disconnected, branch B on default-device change) calls `ResetAudio`, so repeated retries keep discarding audio and tentative text.
24. `kTimerDevice` branch B compares the system default id against `capture.CurrentId()`. `currentId_` is initialised to the requested id (empty for "default") in `Start` and only filled with the real endpoint id once the thread has opened the device (capture.cpp:243, 299-307). A tick that lands in that window sees `changed == true` and restarts capture once more; harmless in practice, but a device that fails before the id is resolved while a default exists would be restarted every 2 s **[inferred]**.
25. The lag guard only triggers when more than 8 s accumulate in `incoming_` between two worker ticks, i.e. a single inference/load took > 8 s of real time. It does not reset `pendingBreak`, `carrySilence`, `stickyLang` (transcriber.cpp:267-273). The "TOO SLOW" text appears on the status line only after the next successful inference refresh (573-577).
26. Status text strings use `%ls`/`%hs` explicitly in `swprintf` (transcriber.cpp:569, capture.cpp:57). With MinGW's `swprintf`, plain `%s` has MSVC wide semantics; keep the explicit width prefixes. The status buffers are 200 and 160 wchars; long model names truncate the end of the line.
27. `capLock` is a `CRITICAL_SECTION` that is never deleted (process lifetime). `g.tr` is dereferenced by `UpdateTray`/`Paint` and by the capture callback; shutdown order (capture stopped, then `tr.reset()`) in main.cpp:1164-1165 is what keeps this safe, and `tr` is non-null from startup step 6 on. A `WM_PAINT` before `g.tr` exists would dereference null: `ApplyOpacity`/`RebuildFonts` run before `tr` is created (1137-1141) but the window is not shown until after (1145) **[inferred]**; `CreateWindowExW` with `WS_POPUP` and no `WS_VISIBLE` does not paint.
28. COM threading: UI thread is STA, capture thread MTA. `EnumerateCaptureDevices` and `DefaultCaptureId` are called on the UI thread (menu, timer), `RunWasapi` creates its own enumerator. Do not pass COM pointers between them.
29. Two different WASAPI downmixes: path A (default, OS mixer through `AUTOCONVERTPCM`) vs path B (`Converter`, sum/sqrt(N)). Path A is used whenever no specific channel is selected and the engine accepts the 16 kHz mono float format (capture.cpp:328-341). Level and behaviour for multichannel devices can therefore differ between "Mix all channels" and a selected channel, and README line ~ "Mix sums all of them scaled by 1/sqrt(N)" is only true on the fallback path.
30. The capture status callback fires on every stop, including the stop requested by `Stop()` during a restart (417), so `capRunning` flips false briefly during a restart before true again. `UpdateTray` and the retry logic read it.

Whisper behaviour assumptions

31. `temperature_inc = 0` (no fallback) is deliberate (transcriber.cpp:466-469); repetition loops are handled by `CollapseCharLoops`/`CollapseRepetition` instead.
32. Language auto-detect restriction: whisper.cpp cannot restrict auto-detect, so `DetectPlEn` runs `whisper_pcm_to_mel` + `whisper_lang_auto_detect` over the whole pending buffer (an extra encoder pass) until the language is locked, which needs two consecutive agreeing detections, the second on >= 3 s of audio (transcriber.cpp:537-542). The lock is dropped at every silence/25 s commit and on option change/reset/model load. A detection failure falls back to the previous candidate or `"en"`, and that fallback counts as a detection.
33. Single-model language handling: for an English-only model `runLang="en"`, translate and auto are disabled (`multi` false) (470-477); the menu greys Language/Translate only after a model is loaded and reports non-multilingual (main.cpp:522-525).
34. The first-pass short buffers: an utterance shorter than 1.2 s including its 0.8 s of trailing silence is not transcribed until more audio arrives (450). A lone burst of < 2 voiced blocks (< 200 ms) followed by 0.8 s of quiet is discarded without transcription (429-441), so a very short word ("no", "ok") spoken in isolation can be lost **[inferred from thresholds]**.
35. Silence commit feeds whisper only ~0.2 s of the trailing silence (`nRun`, 503) but timing for `carrySilence` uses the full measured trailing silence (550).
36. `Snapshot`/`FullTranscript` operate on UTF-8 bytes in `committed_`; `committed_` grows without bound for the life of the process (no trimming, only `Clear`). Long sessions grow memory slowly, and `TailForPrompt`/`Snapshot` only touch the tail.
37. whisper segment timestamps (`t0`, `t1`) are in 10 ms units relative to the audio passed to `whisper_full` (`nRun` samples); the code multiplies by `kRate/100` = 160 samples (transcriber.cpp:518-519, 557).

Build and toolchain

38. windows.h macro clashes: `NOMINMAX` and `WIN32_LEAN_AND_MEAN` are defined only for the `WhisperLive` target (CMakeLists.txt:105). Lean-and-mean means headers such as `objbase.h`, `commdlg.h`, `shellapi.h`, `mmdeviceapi.h`, `audioclient.h`, `propsys.h` must be included explicitly (they are: main.cpp:3-6, capture.cpp:6-9, dialogs.cpp:4). With NOMINMAX, use `std::min/std::max`/`std::clamp`; main.cpp relies on explicit template args where types differ (e.g. `std::max<LONG>`, `std::min<size_t>`). The force-included `mingw_compat.h` puts `<windows.h>` into whisper/ggml translation units without `NOMINMAX`; with MinGW headers this is harmless for C++ because the `min`/`max` macros are only defined when `!__cplusplus` (`/usr/x86_64-w64-mingw32/include/minwindef.h:170-173`), but ggml's C files do see the macros. MSVC does not get the force-include.
39. `-municode` is mandatory (entry point `wWinMain`); omit it and the link fails with a missing `WinMain`. `UNICODE`/`_UNICODE` are defined; every Win32 call in the code uses an explicit `W` suffix.
40. The MinGW build links `-static` globally and per target; both the posix thread model and static libstdc++/winpthread are needed for a single EXE (CMakeLists.txt:29, 110, toolchain 4-5).
41. `build.sh` links hard-coded library paths in `/home/claude/wbuild`; `CMakeLists.txt` instead builds whisper from source. Flags differ (`build.sh` has `-O2` and warnings; CMake Release is `-O3 -DNDEBUG` by default for GCC **[inferred]**), so behaviour/perf comparisons between them are not like-for-like. `build.sh` does not define `GGML_*` ISA macros; ISA support comes from how `/home/claude/wbuild` was configured.
42. The Vulkan shim's `g_tried`/`g_mod` are not thread-safe (vk_loader_shim.c:13-14, 16-22): two threads resolving the first symbol simultaneously would race. In practice ggml initialises Vulkan from a single thread.
43. `app.ico` is generated by `tools/make_icon.py` with the same geometry as `icon.cpp:Classify`; edit both. The EXE's file icon is the red disc (`DISC=(214,48,49)`); tray state colours are runtime-only.
44. Author/version strings appear in main.cpp:2 ("Author: Opus 5.5"), README, and app.rc (1.0.0.0); there is no version header or build stamp.
45. `FetchContent_Populate` plus `EXCLUDE_FROM_ALL`: only targets reachable from `whisper` are built. Install rules of whisper are not part of this project.

---------------------------------------------------------------------------------------------------

## Appendix A: where to change what

| Task | Place |
|---|---|
| New menu item | enum IDs main.cpp:32-57, `ShowMenu` 472-574, `OnCommand` 576-673, setting field + load/save (80-98, 139-215) |
| Change voice threshold / silence timing | transcriber.cpp:395 (`voiceThr`), 449 (`silenceEnd` = 8 blocks), 429 (click filter), 410/443 (2 s paragraph pause), 450-453 (run cadence) |
| Change commit limits | 545 (25 s), 555 (8 s, 2 segments), 267 (8 s lag), 416 (3 s silence trim) |
| Add hallucination phrase | textfilter.h:81-94 (list), gates in transcriber.cpp:515-526 |
| Change layout/margins | main.cpp:773-812 and `SnapToBottom` 460-468 |
| Change default font/colours | dialogs.h:8-18 (`DisplayCfg`) and `LoadSettings` defaults main.cpp:151-160 (kept equal by hand) |
| Add registry value | `Settings`, `LoadSettings`, `SaveSettings` (main.cpp) |
| Tray icon states/colours | main.cpp:1110-1113, `UpdateTray` 315 |
