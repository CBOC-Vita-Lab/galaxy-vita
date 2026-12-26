// GXV_OCEAN_LIVE (decomp Game/Map/OceanBowl.cpp, the surface seen from above): 0 as before (the code's default), 1 on.
// The game draws the sea as   out = a * (waves + K * capture) + (1 - a) * scene,   where `capture` is a copy of the whole picture made just before (the "Indirect"
// capture), moved by the ripple. Performance reads that copy without the ripple (GXV_IND_FLAT=1), so at every pixel capture = scene, and
//     out = a * waves + scene * (1 - a * (1 - K)):   an ordinary blend; no copy is needed.
// K differs a little by channel (200, 230, 210 of 255) and the blend has one factor: k = the middle of the three; the rest, a * (K - k) * scene, is put in as a
// constant for a half-bright scene. Largest error: 7.5 levels of 255, where the scene behind the water is black or white; 0 at half bright.
// Without the copy a picture has one break of its render scene less (measured on the console: ~1.2 ms of pixel and ~1.3 ms of vertex time each, vgx_draw.cpp
// GXV_PREVCAP; every 2nd picture with GXV_INDCAP_HALFRATE), if the sea was the copy's only reader (GXV_INDCAP_SKIP finds out), and the sea one texture read less a pixel.
// The scene is also this picture's, not the previous one's as on the half-rate pictures.
// NEW SHADER: one fragment program (5 TEV stages, 3 texture reads) on the wet form's vertex program. Pure parts (tests/ocean_live.cpp).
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
}  // namespace port::oceanlive
