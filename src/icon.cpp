// Runtime-drawn microphone icon (no resource files needed for tray state colours).
// Geometry is mirrored by tools/make_icon.py, which generates the EXE icon resource.
#include "icon.h"

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <vector>

namespace {

float SegDist(float px, float py, float ax, float ay, float bx, float by) {
    float vx = bx - ax, vy = by - ay, wx = px - ax, wy = py - ay;
    float t = std::clamp((wx * vx + wy * vy) / (vx * vx + vy * vy), 0.0f, 1.0f);
    float dx = px - (ax + t * vx), dy = py - (ay + t * vy);
    return std::sqrt(dx * dx + dy * dy);
}

// 0 = outside, 1 = background disc, 2 = white glyph. Coordinates in [0,1].
int Classify(float u, float v) {
    float du = u - 0.5f, dv = v - 0.5f;
    if (du * du + dv * dv > 0.25f) return 0;
    // capsule body
    if (SegDist(u, v, 0.5f, 0.30f, 0.5f, 0.47f) < 0.105f) return 2;
    // U-shaped holder: lower half of ring around (0.5, 0.47)
    if (v >= 0.47f) {
        float r = std::sqrt((u - 0.5f) * (u - 0.5f) + (v - 0.47f) * (v - 0.47f));
        if (std::fabs(r - 0.19f) < 0.028f) return 2;
    }
    // arms of the U going up a little
    if (std::fabs(u - 0.31f) < 0.028f && v > 0.40f && v < 0.47f) return 2;
    if (std::fabs(u - 0.69f) < 0.028f && v > 0.40f && v < 0.47f) return 2;
    // stem and base
    if (std::fabs(u - 0.5f) < 0.028f && v > 0.66f && v < 0.77f) return 2;
    if (std::fabs(u - 0.5f) < 0.13f && std::fabs(v - 0.775f) < 0.028f) return 2;
    return 1;
}

}  // namespace

HICON MakeMicIcon(int size, COLORREF disc) {
    if (size < 8) size = 16;
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = size;
    bi.bV5Height = -size;  // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    HDC screen = GetDC(nullptr);
    void* bits = nullptr;
    HBITMAP color = CreateDIBSection(screen, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!color || !bits) return nullptr;

    const int ss = 4;  // 4x4 supersampling
    const float dr = GetRValue(disc), dg = GetGValue(disc), db = GetBValue(disc);
    auto* px = static_cast<uint32_t*>(bits);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            int nDisc = 0, nGlyph = 0;
            for (int sy = 0; sy < ss; ++sy)
                for (int sx = 0; sx < ss; ++sx) {
                    float u = (x + (sx + 0.5f) / ss) / size;
                    float v = (y + (sy + 0.5f) / ss) / size;
                    int c = Classify(u, v);
                    if (c == 1) ++nDisc;
                    else if (c == 2) ++nGlyph;
                }
            const float total = float(ss * ss);
            const float a = (nDisc + nGlyph) / total;
            uint32_t out = 0;
            if (a > 0) {
                // colour = weighted average of disc colour and white, straight (non-premultiplied) alpha
                float wg = nGlyph / float(nDisc + nGlyph);
                float r = dr * (1 - wg) + 255 * wg, g = dg * (1 - wg) + 255 * wg, b = db * (1 - wg) + 255 * wg;
                out = (uint32_t(a * 255 + 0.5f) << 24) | (uint32_t(r + 0.5f) << 16) | (uint32_t(g + 0.5f) << 8) |
                      uint32_t(b + 0.5f);
            }
            px[y * size + x] = out;
        }
    }

    std::vector<uint8_t> maskBits(((size + 15) / 16) * 2 * size, 0);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, maskBits.data());
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmColor = color;
    ii.hbmMask = mask;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(color);
    DeleteObject(mask);
    return icon;
}
