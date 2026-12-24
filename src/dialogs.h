#pragma once
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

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

enum Dock { DOCK_BOTTOM = 0, DOCK_TOP, DOCK_CUSTOM };

// Where the caption window sits, relative to one screen.
struct Placement {
    int screen = 0;          // index into the screen list
    int dock = DOCK_BOTTOM;  // Bottom / Top are centred horizontally
    int widthPct = 100;      // % of screen width
    int height = 170;        // pixels, or % of screen height
    bool heightPct = false;
    int margin = 0;          // pixels from the docked edge (Bottom / Top)
    int x = 0, y = 0;        // Custom only: pixels from the screen's top-left corner
};

// Modal editor for the window placement; `onApply` moves the window (Apply / OK). Returns true on OK;
// on cancel the caller restores the old rectangle.
bool EditPlacementDialog(HWND owner, UINT dpi, const std::vector<std::wstring>& screens, Placement& p,
                         const std::function<void(const Placement&)>& onApply);

// The settings dialog window currently open, or nullptr. It is unowned when the caption window was
// hidden when it opened, so GetLastActivePopup(owner) would not find it.
HWND ActiveDialogWindow();
