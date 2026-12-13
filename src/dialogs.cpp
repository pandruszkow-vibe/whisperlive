// Small programmatic modal dialogs (no resource templates, so the EXE stays one file).
#include "dialogs.h"

#include <commdlg.h>

#include <algorithm>
#include <vector>

namespace {

enum : int {
    WLD_FONT = 1001, WLD_SIZE, WLD_BOLD, WLD_CTEXT, WLD_CDRAFT, WLD_COUTLINE, WLD_OUTW, WLD_ALIGN, WLD_GAP,
    WLD_APPLY, WLD_RESET, WLD_EN, WLD_PL,
};

HWND gActiveDlg = nullptr;

struct Dlg {
    HWND hwnd = nullptr;
    UINT dpi = 96;
    bool done = false, ok = false;
    // display
    DisplayCfg* cfg = nullptr;
    DisplayCfg work;
    const std::function<void(const DisplayCfg&)>* onApply = nullptr;
    // prefill
    std::wstring* en = nullptr;
    std::wstring* pl = nullptr;
    HFONT font = nullptr;
};

int S(const Dlg& d, int v) { return MulDiv(v, int(d.dpi), 96); }

HWND Ctl(Dlg& d, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id,
         DWORD ex = 0) {
    HWND c = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, S(d, x), S(d, y), S(d, w), S(d, h), d.hwnd,
                             reinterpret_cast<HMENU>(INT_PTR(id)), nullptr, nullptr);
    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(d.font), TRUE);
    return c;
}

int GetInt(HWND h, int def, int lo, int hi) {
    wchar_t b[32];
    GetWindowTextW(h, b, 32);
    wchar_t* e = nullptr;
    long v = wcstol(b, &e, 10);
    if (e == b) return def;
    return int(std::clamp<long>(v, lo, hi));
}

std::wstring GetText(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring s(size_t(n) + 1, L'\0');
    GetWindowTextW(h, s.data(), n + 1);
    s.resize(size_t(n));
    return s;
}

int CALLBACK EnumFontsProc(const LOGFONTW* lf, const TEXTMETRICW*, DWORD type, LPARAM lp) {
    if (type & TRUETYPE_FONTTYPE) {
        if (lf->lfFaceName[0] != L'@') reinterpret_cast<std::vector<std::wstring>*>(lp)->push_back(lf->lfFaceName);
    }
    return 1;
}

void ReadDisplay(Dlg& d) {
    d.work.font = GetText(GetDlgItem(d.hwnd, WLD_FONT));
    if (d.work.font.empty()) d.work.font = L"Candara";
    d.work.pt = GetInt(GetDlgItem(d.hwnd, WLD_SIZE), d.work.pt, 8, 160);
    d.work.bold = SendMessageW(GetDlgItem(d.hwnd, WLD_BOLD), BM_GETCHECK, 0, 0) == BST_CHECKED;
    d.work.outlinePct = GetInt(GetDlgItem(d.hwnd, WLD_OUTW), d.work.outlinePct, 0, 25);
    d.work.align = int(std::clamp<LRESULT>(SendMessageW(GetDlgItem(d.hwnd, WLD_ALIGN), CB_GETCURSEL, 0, 0), 0, 2));
    d.work.lineGapPct = GetInt(GetDlgItem(d.hwnd, WLD_GAP), d.work.lineGapPct, 0, 100);
}

void WriteDisplay(Dlg& d) {
    SetWindowTextW(GetDlgItem(d.hwnd, WLD_FONT), d.work.font.c_str());
    SetWindowTextW(GetDlgItem(d.hwnd, WLD_SIZE), std::to_wstring(d.work.pt).c_str());
    SendMessageW(GetDlgItem(d.hwnd, WLD_BOLD), BM_SETCHECK, d.work.bold ? BST_CHECKED : BST_UNCHECKED, 0);
    SetWindowTextW(GetDlgItem(d.hwnd, WLD_OUTW), std::to_wstring(d.work.outlinePct).c_str());
    SendMessageW(GetDlgItem(d.hwnd, WLD_ALIGN), CB_SETCURSEL, WPARAM(d.work.align), 0);
    SetWindowTextW(GetDlgItem(d.hwnd, WLD_GAP), std::to_wstring(d.work.lineGapPct).c_str());
    for (int id : {WLD_CTEXT, WLD_CDRAFT, WLD_COUTLINE}) InvalidateRect(GetDlgItem(d.hwnd, id), nullptr, TRUE);
}

COLORREF* ColourFor(Dlg& d, int id) {
    return id == WLD_CTEXT ? &d.work.text : id == WLD_CDRAFT ? &d.work.draft : &d.work.outline;
}

LRESULT CALLBACK DlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Dlg* d = reinterpret_cast<Dlg*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
            break;
        case WM_DRAWITEM: {
            auto* di = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (d && d->cfg && (di->CtlID == WLD_CTEXT || di->CtlID == WLD_CDRAFT || di->CtlID == WLD_COUTLINE)) {
                HBRUSH b = CreateSolidBrush(*ColourFor(*d, int(di->CtlID)));
                FillRect(di->hDC, &di->rcItem, b);
                DeleteObject(b);
                FrameRect(di->hDC, &di->rcItem, static_cast<HBRUSH>(GetStockObject(GRAY_BRUSH)));
                if (di->itemState & ODS_FOCUS) {
                    RECT r = di->rcItem;
                    InflateRect(&r, -3, -3);
                    DrawFocusRect(di->hDC, &r);
                }
                return TRUE;
            }
            break;
        }
        case WM_COMMAND: {
            if (!d) break;
            const int id = LOWORD(wp);
            if (d->cfg && (id == WLD_CTEXT || id == WLD_CDRAFT || id == WLD_COUTLINE)) {
                static COLORREF custom[16];
                CHOOSECOLORW cc{sizeof(cc)};
                cc.hwndOwner = hwnd;
                cc.rgbResult = *ColourFor(*d, id);
                cc.lpCustColors = custom;
                cc.Flags = CC_FULLOPEN | CC_RGBINIT;
                if (ChooseColorW(&cc)) {
                    *ColourFor(*d, id) = cc.rgbResult;
                    InvalidateRect(GetDlgItem(hwnd, id), nullptr, TRUE);
                    ReadDisplay(*d);
                    (*d->onApply)(d->work);
                }
                return 0;
            }
            if (id == WLD_APPLY && d->cfg) {
                ReadDisplay(*d);
                (*d->onApply)(d->work);
                return 0;
            }
            if (id == WLD_RESET && d->cfg) {
                d->work = DisplayCfg{};
                WriteDisplay(*d);
                (*d->onApply)(d->work);
                return 0;
            }
            if (id == IDOK) {
                if (d->cfg) {
                    ReadDisplay(*d);
                    *d->cfg = d->work;
                    (*d->onApply)(d->work);
                } else {
                    *d->en = GetText(GetDlgItem(hwnd, WLD_EN));
                    *d->pl = GetText(GetDlgItem(hwnd, WLD_PL));
                }
                d->ok = d->done = true;
                return 0;
            }
            if (id == IDCANCEL) {
                d->done = true;
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (d) d->done = true;
            return 0;
    }
    // DefDlgProc (class has DLGWINDOWEXTRA): default-button handling and focus restore for IsDialogMessage.
    return DefDlgProcW(hwnd, msg, wp, lp);
}

void RegisterOnce() {
    static bool done = false;
    if (done) return;
    WNDCLASSW wc{};
    wc.lpfnWndProc = DlgProc;
    wc.cbWndExtra = DLGWINDOWEXTRA;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"WhisperLiveDlg";
    RegisterClassW(&wc);
    done = true;
}

bool RunModal(Dlg& d, const wchar_t* title, int w, int h, HWND owner, void (*build)(Dlg&)) {
    RegisterOnce();
    // Use the owner's DPI (the caller's value stays as the fallback).
    if (owner && IsWindow(owner)) {
        UINT od = GetDpiForWindow(owner);
        if (od) d.dpi = od;
    }
    // A hidden owner (caption window hidden from the menu) would leave the dialog hidden or unreachable
    // with the owner disabled: open the dialog unowned instead and leave the owner alone.
    const bool ownerShown = owner && IsWindowVisible(owner);
    HWND dlgOwner = ownerShown ? owner : nullptr;
    NONCLIENTMETRICSW ncm{sizeof(ncm)};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    ncm.lfMessageFont.lfHeight = -MulDiv(9, int(d.dpi), 72);
    d.font = CreateFontIndirectW(&ncm.lfMessageFont);

    RECT r{0, 0, S(d, w), S(d, h)};
    AdjustWindowRectEx(&r, WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_TOPMOST | WS_EX_DLGMODALFRAME);
    HMONITOR mon = MonitorFromWindow(owner ? owner : GetDesktopWindow(), MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    int cw = r.right - r.left, ch = r.bottom - r.top;
    int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - cw) / 2;
    int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - ch) / 2;
    d.hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, L"WhisperLiveDlg", title,
                             WS_CAPTION | WS_SYSMENU | WS_POPUP | WS_VISIBLE, x, y, cw, ch, dlgOwner, nullptr,
                             GetModuleHandleW(nullptr), &d);
    if (!d.hwnd) {
        DeleteObject(d.font);
        return false;
    }
    build(d);
    gActiveDlg = d.hwnd;
    if (ownerShown) EnableWindow(owner, FALSE);
    ShowWindow(d.hwnd, SW_SHOW);
    SetForegroundWindow(d.hwnd);
    SendMessageW(d.hwnd, DM_SETDEFID, IDOK, 0);  // Enter = OK (Esc = Cancel comes from IsDialogMessage)
    if (HWND first = GetNextDlgTabItem(d.hwnd, nullptr, FALSE)) SetFocus(first);  // first control, not the frame
    MSG m;
    // GetMessageW returns 0 when it pulls WM_QUIT: re-post it so the caller's loop also ends (otherwise an
    // Exit while this dialog is up leaves a windowless process holding the microphone). The owner being
    // destroyed also destroys this owned dialog, so stop as soon as our window is gone.
    while (!d.done && IsWindow(d.hwnd)) {
        BOOL r = GetMessageW(&m, nullptr, 0, 0);
        if (r == 0) {
            PostQuitMessage(int(m.wParam));
            break;
        }
        if (r < 0) break;
        if (!IsDialogMessageW(d.hwnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    if (ownerShown && IsWindow(owner)) EnableWindow(owner, TRUE);
    gActiveDlg = nullptr;
    if (IsWindow(d.hwnd)) DestroyWindow(d.hwnd);
    DeleteObject(d.font);
    return d.ok;
}

void BuildDisplay(Dlg& d) {
    Ctl(d, L"STATIC", L"Font", 0, 12, 16, 70, 18, 0);
    HWND cb = Ctl(d, L"COMBOBOX", L"", CBS_DROPDOWN | CBS_AUTOHSCROLL | CBS_SORT | WS_VSCROLL | WS_TABSTOP, 90, 12, 210, 260,
                  WLD_FONT);
    {
        std::vector<std::wstring> names;
        LOGFONTW lf{};
        lf.lfCharSet = DEFAULT_CHARSET;
        HDC dc = GetDC(nullptr);
        EnumFontFamiliesExW(dc, &lf, reinterpret_cast<FONTENUMPROCW>(EnumFontsProc), reinterpret_cast<LPARAM>(&names), 0);
        ReleaseDC(nullptr, dc);
        std::sort(names.begin(), names.end());
        names.erase(std::unique(names.begin(), names.end()), names.end());
        for (auto& n : names) SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(n.c_str()));
    }
    Ctl(d, L"STATIC", L"Size (pt)", 0, 12, 48, 70, 18, 0);
    Ctl(d, L"EDIT", L"", ES_NUMBER | WS_BORDER | WS_TABSTOP, 90, 44, 50, 22, WLD_SIZE);
    Ctl(d, L"BUTTON", L"Bold", BS_AUTOCHECKBOX | WS_TABSTOP, 160, 46, 70, 20, WLD_BOLD);
    Ctl(d, L"STATIC", L"Text colour", 0, 12, 82, 100, 18, 0);
    Ctl(d, L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, 120, 78, 60, 24, WLD_CTEXT);
    Ctl(d, L"STATIC", L"Draft colour", 0, 12, 112, 100, 18, 0);
    Ctl(d, L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, 120, 108, 60, 24, WLD_CDRAFT);
    Ctl(d, L"STATIC", L"Outline colour", 0, 12, 142, 100, 18, 0);
    Ctl(d, L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, 120, 138, 60, 24, WLD_COUTLINE);
    Ctl(d, L"STATIC", L"Outline width (% of line height, 0-25)", 0, 12, 176, 220, 18, 0);
    Ctl(d, L"EDIT", L"", ES_NUMBER | WS_BORDER | WS_TABSTOP, 240, 172, 50, 22, WLD_OUTW);
    Ctl(d, L"STATIC", L"Alignment", 0, 12, 208, 70, 18, 0);
    HWND al = Ctl(d, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, 90, 204, 120, 100, WLD_ALIGN);
    for (const wchar_t* t : {L"Left", L"Centre", L"Right"}) SendMessageW(al, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(t));
    Ctl(d, L"STATIC", L"Extra line gap (% of line height, 0-100)", 0, 12, 240, 230, 18, 0);
    Ctl(d, L"EDIT", L"", ES_NUMBER | WS_BORDER | WS_TABSTOP, 250, 236, 50, 22, WLD_GAP);
    Ctl(d, L"BUTTON", L"Reset", WS_TABSTOP, 12, 276, 70, 26, WLD_RESET);
    Ctl(d, L"BUTTON", L"Apply", WS_TABSTOP, 100, 276, 70, 26, WLD_APPLY);
    Ctl(d, L"BUTTON", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, 180, 276, 60, 26, IDOK);
    Ctl(d, L"BUTTON", L"Cancel", WS_TABSTOP, 246, 276, 60, 26, IDCANCEL);
    WriteDisplay(d);
}

void BuildPrefill(Dlg& d) {
    Ctl(d, L"STATIC",
        L"Prefill is given to Whisper as its initial prompt before every decode. Use it for names, jargon and "
        L"spelling you expect (e.g. \"Dr. Kowalski, Wrocław, Politechnika\"). Keep it short; ~400 characters max. "
        L"Line breaks become spaces.",
        0, 12, 8, 420, 62, 0);
    Ctl(d, L"STATIC", L"English prefill", 0, 12, 74, 200, 18, 0);
    HWND en = Ctl(d, L"EDIT", L"", ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_BORDER | WS_VSCROLL | WS_TABSTOP, 12, 92,
                  420, 74, WLD_EN);
    Ctl(d, L"STATIC", L"Polish prefill (Polski)", 0, 12, 172, 200, 18, 0);
    HWND pl = Ctl(d, L"EDIT", L"", ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_BORDER | WS_VSCROLL | WS_TABSTOP, 12, 190,
                  420, 74, WLD_PL);
    SendMessageW(en, EM_LIMITTEXT, 400, 0);
    SendMessageW(pl, EM_LIMITTEXT, 400, 0);
    SetWindowTextW(en, d.en->c_str());
    SetWindowTextW(pl, d.pl->c_str());
    Ctl(d, L"BUTTON", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, 300, 276, 60, 26, IDOK);
    Ctl(d, L"BUTTON", L"Cancel", WS_TABSTOP, 368, 276, 64, 26, IDCANCEL);
}

}  // namespace

HWND ActiveDialogWindow() { return gActiveDlg && IsWindow(gActiveDlg) ? gActiveDlg : nullptr; }

bool EditDisplayDialog(HWND owner, UINT dpi, DisplayCfg& cfg, const std::function<void(const DisplayCfg&)>& onApply) {
    Dlg d;
    d.dpi = dpi;
    d.cfg = &cfg;
    d.work = cfg;
    d.onApply = &onApply;
    bool ok = RunModal(d, L"Display settings", 318, 316, owner, BuildDisplay);
    if (!ok) onApply(cfg);  // revert any live preview
    return ok;
}

bool EditPrefillDialog(HWND owner, UINT dpi, std::wstring& en, std::wstring& pl) {
    Dlg d;
    d.dpi = dpi;
    std::wstring e = en, p = pl;
    d.en = &e;
    d.pl = &p;
    if (!RunModal(d, L"Prefill (initial prompt)", 444, 316, owner, BuildPrefill)) return false;
    en = e;
    pl = p;
    return true;
}
