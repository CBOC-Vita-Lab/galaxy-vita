// tools/test_ocean_live.sh: port/ocean_live.h (GXV_OCEAN_LIVE): the blend against the game's own formula.
#include "port/ocean_live.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
int main() {
    // the sea: the game's formula with the copy equal to the scene, against the blend, in 8-bit levels
    const int K[3] = {200, 230, 210};
    const auto k = port::oceanlive::Make(K[0], K[1], K[2]);
    double worst = 0, mid = 0;
    for (int ch = 0; ch < 3; ++ch)
        for (int al = 0; al <= 255; al += 5)
            for (int wave = 0; wave <= 167; wave += 4)
                for (int scene = 0; scene <= 255; scene += 5) {
                    const double a = al / 255.0, src = std::min(255.0, wave + scene * K[ch] / 255.0);
                    const double game = a * src + (1 - a) * scene;
                    const double col = std::clamp(static_cast<double>(wave + k.tint[ch]), 0.0, 255.0);
                    const double ours = std::min(255.0, a * col + scene * (1 - a * k.cover / 255.0));
                    const double e = std::fabs(game - ours);
                    if (wave >= 8 && wave + scene * K[ch] / 255.0 <= 255) { worst = std::max(worst, e); if (scene >= 120 && scene <= 135) mid = std::max(mid, e); }
                }
    std::printf("live sea: worst %.1f levels of 255 (black or white behind the water), %.1f behind a half-bright scene\n", worst, mid);
    if (worst > 8.6 || mid > 1.6) return std::puts("FAIL: live sea"), 1;

    // =2: two draws, each rounded to 8 bits as the frame buffer holds it: scene x (1 - a (1 - K)), then + a x waves
    using namespace port::oceanlive;
    double off = 0, clamped = 0;
    for (int ch = 0; ch < 3; ++ch)
        for (int al = 0; al <= 255; al += 5)
            for (int wave = 0; wave <= 127; wave += 4) // (half the product of two texels; the highlight line is 60)
                for (int scene = 0; scene <= 255; scene += 5) {
                    const double a = al / 255.0, under = wave + scene * K[ch] / 255.0;
                    const double game = a * std::min(255.0, under) + (1 - a) * scene;
                    const double one = std::floor(scene * (1 - std::floor(al * (255 - K[ch]) / 255.0 + 0.5) / 255.0) + 0.5);
                    const double two = std::min(255.0, one + std::floor(al * wave / 255.0 + 0.5));
                    (under <= 255 ? off : clamped) = std::max(under <= 255 ? off : clamped, std::fabs(game - two));
                }
    std::printf("live sea in two draws: worst %.2f levels (rounding), %.1f where the game's own sum is over white\n", off, clamped);
    if (off > 2.0 || clamped > 30) return std::puts("FAIL: live sea in two draws"), 1;

    // the ramp: read as the texture unit does (linear, clamped)
    for (int i = 0; i <= 1000; ++i) {
        const float a = i / 1000.0f, x = RampU(a) * kRampW - 0.5f;
        const int c = std::min(static_cast<int>(x), kRampW - 2);
        const double v = (RampTexel(c) + (RampTexel(c + 1) - RampTexel(c)) * (x - c)) / 255.0;
        if (std::fabs(v - a) > 0.003) return std::printf("FAIL: ramp at %.3f: %.3f\n", a, v), 1;
    }
    // the mask's alpha: one image of 16 x 8 in each format, against what was put in
    const auto want = [](int x, int y) { return (x * 13 + y * 29) & 255; };
    for (int f : {0, 1, 2, 3, 6}) {
        unsigned char img[16 * 8 * 4] = {};
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 16; ++x) {
                const int v = want(x, y), n4 = v >> 4;
                if (f == 0) img[(x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2] |= x & 1 ? n4 : n4 << 4;
                if (f == 1) img[((y / 4) * 2 + x / 8) * 32 + (y % 4) * 8 + x % 8] = v;
                if (f == 2) img[((y / 4) * 2 + x / 8) * 32 + (y % 4) * 8 + x % 8] = n4 << 4 | 5;
                if (f == 3 || f == 6) { unsigned char* b = img + ((y / 4) * 4 + x / 4) * (f == 3 ? 32 : 64) + ((y % 4) * 4 + x % 4) * 2; b[0] = v; b[1] = 7; }
            }
        Mask m;
        if (!m.Set(img, f, 16, 8, false, false)) return std::printf("FAIL: format %d\n", f), 1;
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 16; ++x) {
                const int v = want(x, y), e = f == 0 || f == 2 ? (v >> 4) * 17 : v;
                if (TexelAlpha(img, f, 16, x, y) != e) return std::printf("FAIL: format %d texel %d,%d\n", f, x, y), 1;
                if (std::fabs(m.At((x + 0.5f) / 16, (y + 0.5f) / 8) * 255 - e) > 0.01f) return std::printf("FAIL: format %d sample %d,%d\n", f, x, y), 1;
            }
    }
    const unsigned char cmpr[32] = {}, two[32] = {0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255};
    Mask m;
    if (TexelAlpha(cmpr, 14, 8, 0, 0) != -1 || m.Set(cmpr, 14, 8, 8, true, true) || m.Set(cmpr, 1, 256, 4, true, true)) return std::puts("FAIL: a format or size not known"), 1;
    static unsigned char game[128 * 128]; // (the size and format of the game's own mask)
    game[((100 / 4) * 16 + 90 / 8) * 32 + (100 % 4) * 8 + 90 % 8] = 200;
    if (!m.Set(game, 1, 128, 128, false, false) || std::fabs(m.At(90.5f / 128, 100.5f / 128) * 255 - 200) > 0.01f) return std::puts("FAIL: the game's mask"), 1;
    if (!m.Set(two, 1, 8, 4, true, false) || std::fabs(m.At(0.0f, 0.5f) - 0.5f) > 0.01f || std::fabs(m.At(-1.0f / 16, 9.0f) - 1.0f) > 0.01f || std::fabs(m.At(NAN, 0.0f)) > 0) return std::puts("FAIL: wrap"), 1;

    // the sea over itself: Beach Bowl's waves (OceanBowlPoint) seen from above, at the height of a camera over land and of one at the water
    const auto folded = [](float eye, float down, float t, float waves) {
        const float k = 3.14159265f / 180, cp = std::cos(down * k), sp = std::sin(down * k);
        const float view[3][4] = {{1, 0, 0, 0}, {0, cp, -sp, -(cp * eye - sp * 1500)}, {0, sp, cp, -(sp * eye + cp * 1500)}};
        const float ty = std::tan(22.5f * k);
        FoldMeter f(view, ty * 16 / 9, ty);
        FoldMeter::Point line[2][25];
        for (int x = 0; x < 25; ++x) {
            for (int y = 0; y < 25; ++y) {
                const float X = (y - 12) * 200.0f, Z = (x - 12) * 200.0f;
                line[x & 1][y] = f.At(X, waves * (30 * std::sin(t + 0.003f * (X + Z)) + 40 * std::sin(t + 0.003f * Z)), Z);
            }
            if (x) f.Strip(line[x & 1], line[(x - 1) & 1], 25);
        }
        return f.Folded();
    };
    float high = 0, low = 1e9f, flat = 0;
    for (float t = 0; t < 6.28f; t += 0.2f) {
        high = std::max(high, folded(850, 24, t, 1));
        low = std::min(low, folded(250, 8, t, 1));
        flat = std::max(flat, folded(100, 4, t, 0));
    }
    std::printf("the sea over itself: from 850 units above at most %.0f pixels, from 250 at least %.0f, no waves %.0f; the copy from %.0f on\n", high, low, flat, kFoldPixels);
    if (high > kFoldPixels || low < 2 * kFoldPixels || flat > 0) return std::puts("FAIL: the sea over itself"), 1;
    FoldHold hold;
    int flips = 0, copies = 0;
    bool was = hold.Copy(0);
    if (was) return std::puts("FAIL: a flat sea takes the copy"), 1;
    for (int i = 0; i < 600; ++i) { // (about the limit, up and down with the waves for 5 s, then calm)
        const bool now = hold.Copy(i < 300 && (i / 20) % 2 == 0 ? kFoldPixels + 1 : kFoldPixels - 1);
        flips += now != was;
        copies += now;
        was = now;
    }
    if (flips != 2 || copies != 300 + 59) return std::printf("FAIL: the hold: %d changes, %d copies\n", flips, copies), 1;
    std::puts("PASS: ocean live");
    return 0;
}
