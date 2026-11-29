#pragma once
#include <windows.h>

// Draws a white microphone on a coloured disc. Caller owns the HICON (DestroyIcon).
HICON MakeMicIcon(int size, COLORREF disc);
