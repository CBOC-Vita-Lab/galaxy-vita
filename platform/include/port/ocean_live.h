// GXV_OCEAN_LIVE (decomp Game/Map/OceanBowl.cpp, the surface seen from above): 0 as before, 1 on with a shader of its own, 2 (the code's default) on without a new shader and also for
// Game/Map/OceanRingDrawer.cpp (Sea Slide). Only where the copy is read without the ripple (GXV_IND_FLAT, Performance); 1 and 2 change nothing in Quality.
// The game draws the sea as   out = a * (waves + K * capture) + (1 - a) * scene,   where `capture` is a copy of the whole picture made just before (the "Indirect"
// capture), moved by the ripple. Performance reads that copy without the ripple (GXV_IND_FLAT=1), so at every pixel capture = scene, and
//     out = a * waves + scene * (1 - a * (1 - K)):   an ordinary blend; no copy is needed.
// K differs a little by channel (200, 230, 210 of 255) and the blend has one factor: k = the middle of the three; the rest, a * (K - k) * scene, is put in as a
// constant for a half-bright scene. Largest error: 7.5 levels of 255, where the scene behind the water is black or white; 0 at half bright.
// Without the copy a picture has one break of its render scene less (measured on the console: ~1.2 ms of pixel and ~1.3 ms of vertex time each, vgx_draw.cpp
// GXV_PREVCAP; every 2nd picture with GXV_INDCAP_HALFRATE), if the sea was the copy's only reader (GXV_INDCAP_SKIP finds out), and the sea one texture read less a pixel.
// The scene is also this picture's, not the previous one's as on the half-rate pictures.
// =1: NEW SHADER: one fragment program (5 TEV stages, 3 texture reads) on the wet form's vertex program. Pure parts (tests/ocean_live.cpp).
// =2: the same sum in two draws, exact in every channel, with programs the game already uses (port/ocean_shade.h, tests/water_view_gl_game.cpp):
//     scene * (1 - a * (1 - K)):  blend ZERO / INVSRCCLR, the source colour a * (1 - K) = the bloom's "texture x colour" program, the texture a ramp read at a;
//     + a * waves:                the sea's own underwater form (Beach Bowl), or its usual form with a black texture in the copy's place (Sea Slide), added.
//     Where the sea lies over itself (a low camera looks through a crest at the wave behind it) the two draws would tint and brighten twice, while the game's last layer hides the
//     others: a bright rim along the crests. FoldMeter finds that before anything is drawn; such a picture reads its copy as before (made in that picture: GXV_INDCAP_COVER).
#pragma once

#include <stdint.h>

namespace port::oceanlive {
struct Regs {
    int16_t tint[3];  // added to the waves' colour
    uint8_t cover;    // (1 - k) of 255
};
constexpr Regs Make(int r, int g, int b) {
    const int lo = r < g ? (r < b ? r : b) : (g < b ? g : b), hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
    const int k = (lo + hi) / 2;
    return Regs{{static_cast<int16_t>((r - k) / 2), static_cast<int16_t>((g - k) / 2), static_cast<int16_t>((b - k) / 2)}, static_cast<uint8_t>(255 - k)};
}
// The ramp texture (8 x 4 texels of I8, one block): texel column i = i / 7; a read at (RampU(a), 0.5) gives a.
constexpr int kRampW = 8, kRampH = 4;
constexpr uint8_t RampTexel(int column) {
    return static_cast<uint8_t>((column * 255 + 3) / 7);
}
constexpr float RampU(float a) {
    return ((a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a) * 7.0f + 0.5f) * 0.125f;
}
// The alpha of one texel of a GX image, 0..255 (what TEXA reads); -1: a format not known here. w: the image's width.
inline int TexelAlpha(const uint8_t* img, int format, int w, int x, int y) {
    const auto at = [&](int bw, int bh, int bytes) { return img + ((y / bh) * ((w + bw - 1) / bw) + x / bw) * bytes; };
    const auto pair = [&](const uint8_t* b) { return b + ((y & 3) * 4 + (x & 3)) * 2; };
    switch (format) {
    case 0: { const uint8_t b = at(8, 8, 32)[(y & 7) * 4 + (x & 7) / 2]; return ((x & 1) ? b & 15 : b >> 4) * 17; }  // I4
    case 1: return at(8, 4, 32)[(y & 3) * 8 + (x & 7)];                                                             // I8
    case 2: return (at(8, 4, 32)[(y & 3) * 8 + (x & 7)] >> 4) * 17;                                                 // IA4
    case 3: return pair(at(4, 4, 32))[0];                                                                          // IA8
    case 4: return 255;                                                                                            // RGB565
    case 5: { const uint8_t hi = pair(at(4, 4, 32))[0]; return hi & 0x80 ? 255 : ((hi >> 4) & 7) * 255 / 7; }         // RGB5A3
    case 6: return pair(at(4, 4, 64))[0];                                                                          // RGBA8
    default: return -1;
    }
}
// The alpha of a whole small image, and a read of it as the texture unit's (GX_LINEAR; clamped to the edge or repeated). 0..1.
struct Mask {
    static constexpr int kMax = 128;  // (the game's Mask.bti: 128 x 128, I8)
    const uint8_t* from = nullptr;
    int w = 0, h = 0;
    bool repeatS = false, repeatT = false;
    uint8_t a[kMax * kMax];
    // false: a format or a size not taken here
    bool Set(const uint8_t* img, int format, int width, int height, bool rs, bool rt) {
        if (from == img && w == width && h == height) return true;
        from = nullptr;
        if (width < 1 || height < 1 || width > kMax || height > kMax) return false;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                const int v = TexelAlpha(img, format, width, x, y);
                if (v < 0) return false;
                a[y * width + x] = static_cast<uint8_t>(v);
            }
        from = img;
        w = width;
        h = height;
        repeatS = rs;
        repeatT = rt;
        return true;
    }
    static int Wrap(int i, int n, bool rep) { return rep ? ((i % n) + n) % n : i < 0 ? 0 : i >= n ? n - 1 : i; }
    float At(float s, float t) const {
        const float fx = s * w - 0.5f, fy = t * h - 0.5f;
        if (!(fx > -1e6f && fx < 1e6f && fy > -1e6f && fy < 1e6f)) return 0.0f;
        int x = static_cast<int>(fx), y = static_cast<int>(fy);
        x -= fx < x;
        y -= fy < y;
        const float ax = fx - x, ay = fy - y;
        const int x0 = Wrap(x, w, repeatS), x1 = Wrap(x + 1, w, repeatS), y0 = Wrap(y, h, repeatT) * w, y1 = Wrap(y + 1, h, repeatT) * w;
        const float top = a[y0 + x0] + (a[y0 + x1] - a[y0 + x0]) * ax, low = a[y1 + x0] + (a[y1 + x1] - a[y1 + x0]) * ax;
        return (top + (low - top) * ay) * (1.0f / 255.0f);
    }
};
// How much of the picture shows the surface from its other side, in pixels of 960 x 544: a height field that is seen from one side only lies nowhere over itself.
struct FoldMeter {
    struct Point {
        float x, y;
        unsigned out;                 // the picture's edges it is beyond (1 left, 2 right, 4 below, 8 above), 16: beside or behind the camera
    };
    float m[3][4];                    // world to view (the camera looks along -z), its first two rows scaled to pixels from the middle of the picture
    float side[2] = {0.0f, 0.0f};     // the pixels of the cells by the way they turn
    // tx, ty: the tangents of half the field of view
    FoldMeter(const float view[3][4], float tx, float ty) {
        const float k[3] = {480.0f / tx, 272.0f / ty, -1.0f};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 4; ++j) m[i][j] = view[i][j] * k[i];
    }
    Point At(float x, float y, float z) const {
        const float w = m[2][0] * x + m[2][1] * y + m[2][2] * z + m[2][3];
        if (!(w > 20.0f)) return {0.0f, 0.0f, 16u};
        const float r = 1.0f / w;
        const float px = (m[0][0] * x + m[0][1] * y + m[0][2] * z + m[0][3]) * r, py = (m[1][0] * x + m[1][1] * y + m[1][2] * z + m[1][3]) * r;
        return {px, py, (px < -480.0f ? 1u : px > 480.0f ? 2u : 0u) | (py < -272.0f ? 4u : py > 272.0f ? 8u : 0u)};
    }
    // The cells between two lines of `n` points.
    void Strip(const Point* one, const Point* two, int n) {
        for (int i = 0; i + 1 < n; ++i) {
            const Point &a = one[i], &b = two[i], &c = two[i + 1], &d = one[i + 1];
            if ((a.out & b.out & c.out & d.out) || ((a.out | b.out | c.out | d.out) & 16u)) continue;
            const float twice = (c.x - a.x) * (d.y - b.y) - (d.x - b.x) * (c.y - a.y);
            if (twice < 0.0f) side[1] -= twice * 0.5f;
            else side[0] += twice * 0.5f;
        }
    }
    float Folded() const { return side[0] < side[1] ? side[0] : side[1]; }
};
// More than this: the copy. (The game's waves from 600 units above Beach Bowl's water: up to 800 pixels, 0.01 % of the picture more than 8 levels off without the copy; from 400 units
// 3,000 pixels and 0.2 %, thin bright lines; Sea Slide from 850 units 1,250 and 0.2 %, from 250 units 30,000 and 3 %.)
constexpr float kFoldPixels = 900.0f;
// The copy stays until this many drawn seas in a row did not need it: what is drawn between the copy and the sea is seen through the water only without the copy, and must not blink with
// the waves.
struct FoldHold {
    int left = 0;
    bool Copy(float folded) {
        if (folded > kFoldPixels) left = 60;
        else if (left > 0) --left;
        return left > 0;
    }
};
}  // namespace port::oceanlive
