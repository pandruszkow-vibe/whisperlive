#pragma once
#include <windows.h>

#include <functional>
#include <string>

// How the live text is drawn.
struct DisplayCfg {
    std::wstring font = L"Candara";
    int pt = 18;
    bool bold = true;
    COLORREF text = RGB(255, 255, 255);    // final text
    COLORREF draft = RGB(175, 175, 182);   // tentative text
    COLORREF outline = RGB(0, 0, 0);
    int outlinePct = 8;                    // outline width, % of line height (0 = none)
    int align = 0;                         // 0 left, 1 centre, 2 right
    int lineGapPct = 0;                    // extra space between lines, % of line height
};

// Modal editor for the display settings; `onApply` is called for live preview (Apply / OK).
// Returns true if the user pressed OK (cfg updated), false on cancel (cfg untouched).
bool EditDisplayDialog(HWND owner, UINT dpi, DisplayCfg& cfg, const std::function<void(const DisplayCfg&)>& onApply);

// Modal editor for the two prefill texts (initial prompt per language). Returns true on OK.
bool EditPrefillDialog(HWND owner, UINT dpi, std::wstring& en, std::wstring& pl);

// The settings dialog window currently open, or nullptr. It is unowned when the caption window was
// hidden when it opened, so GetLastActivePopup(owner) would not find it.
HWND ActiveDialogWindow();
