// GXV_IND_FLAT (freeze25; stage key "ind_flat", default 0 = the path is unchanged): the dependent (indirect) texture read of a SIMPLE warp is
// left out of the fragment shader, so the stage reads its texture at the plain coordinate (one fetch, no indirect-texture read, no coordinate
// arithmetic that waits for a fetch). It is a visible simplification (the heat haze / glow layer no longer wobbles); the layer stays.
//   1: only draws that blend (haze, glow, additive layers); 2: every draw (the opaque warped surfaces too).
// A "simple" warp has no wrapping, no add-previous and no bump alpha: the matrix and bias only offset the coordinate. Anything else is kept.
// Pure logic (tests/vgx_indflat_test.cpp). The keys it makes are ordinary direct keys: a shader pack made for them has them, a pack without them
// falls back to the runtime compile (no pack refill is needed for correctness; a refill removes the first-use hitch).
// GXV_IND_FLAT_BACK (default 0 = 3.2.4, until an emulator or console run shows that it matters): with mode 1, a stage that samples the screen capture of an
// EARLIER picture keeps its warp. Models with the "IndDummy" texture are drawn before the picture's own capture, so they read the last picture, themselves
// included. 1: runs of cached display lists (models; their shapes of at most GXV_SOFTXFORM vertices and a list's first draw are streamed and stay flat), 2: every
// such draw. This puts the game's refraction back. It does not stop the feedback (add / (1 - gain)): a warp that varies over the glass settles about as bright as
// the flat read, only a shift that carries a pixel off the glass within a few steps is darker. A reader of this picture's own capture (water, haze) stays flat.
// GXV_IND_FLAT_KEEP (3.2.5, default 1; 0 = 3.2.4): with mode 1, a stage that reads an ordinary texture (not the screen capture) that CLAMPS along an axis the warp can
// shift by more than a fifth of the texture keeps it. That is not a wobble: these are highlights and reflections on glass and ice whose indirect texture also carries a
// fixed offset (Good Egg's glass capsule: blue minus 128 is about +110 everywhere), so without the read the highlight sits somewhere else, there over the whole view
// from inside (GitHub #43). Water and haze repeat their texture or read the capture: they stay flat, and with them the time mode 1 saves.
#pragma once
#include <cstdint>
namespace vgx::indflat {
inline constexpr uint32_t kMatrixMask = 0xFu << 9, kBiasMask = 0x7u << 4, kWrapMask = 0x3Fu << 13, kAddPrev = 1u << 20, kBumpAlpha = 0x3u << 7;
// ind = BP 0x10+stage (21 bits). True when the stage's indirect part may be dropped under `mode` for a draw that does / does not blend.
constexpr bool Eligible(int mode, uint32_t ind, bool blended) {
    if (mode <= 0) return false;
    if (mode == 1 && !blended) return false;
    if ((ind & (kMatrixMask | kBiasMask)) == 0) return false; // already direct
    return (ind & (kWrapMask | kAddPrev | kBumpAlpha)) == 0;
}
// The mode for one draw: `mode` unless the draw feeds on an earlier picture (see GXV_IND_FLAT_BACK above).
constexpr int ModeFor(int mode, int back, bool earlierCapture, bool model) {
    return mode == 1 && earlierCapture && (back >= 2 || (back == 1 && model)) ? 0 : mode;
}
// The indirect matrix a stage uses (0x06 / 0x07 / 0x08 + 3 x matrix, S and T rows): the most texels it can move S and T by. mtx = the three registers.
constexpr int S11(uint32_t v) { v &= 0x7FF; return static_cast<int>(v & 0x400 ? v - 0x800 : v); }
constexpr float MaxShift(const uint32_t mtx[3], uint32_t ind, bool t) {
    const int exp = static_cast<int>(((mtx[0] >> 22) & 3) | ((mtx[1] >> 22) & 3) << 2 | ((mtx[2] >> 22) & 3) << 4) - 17; // (2^exp / 1024 a step)
    float sum = 0;
    for (int c = 0; c < 3; ++c) {
        const int m = S11(mtx[c] >> (t ? 11 : 0));
        sum += static_cast<float>(m < 0 ? -m : m) * ((ind >> (4 + c)) & 1 ? 128.0f : 255.0f);
    }
    sum /= 1024.0f;
    for (int e = exp; e > 0; --e) sum *= 2.0f;
    for (int e = exp; e < 0; ++e) sum *= 0.5f;
    return sum;
}
// GXV_IND_FLAT_KEEP: whether the warp places the texture rather than wobbling it. clampS / clampT: the binding clamps; w, h: its size in texels.
constexpr bool Places(const uint32_t mtx[3], uint32_t ind, bool clampS, bool clampT, unsigned w, unsigned h) {
    const uint32_t sel = (ind >> 9) & 15; // (1..3: a matrix as it is; the dynamic ones, 5..11, scale by the coordinate and are left to mode 1)
    if (sel < 1 || sel > 3 || ((ind >> 2) & 3) != 0) return false; // (8-bit offsets only)
    return (clampS && MaxShift(mtx, ind, false) * 5.0f > static_cast<float>(w)) || (clampT && MaxShift(mtx, ind, true) * 5.0f > static_cast<float>(h));
}
// Mixed into the shader-key memo's hash so a mode change can never return a shader id found under another mode (0 for mode 0: nothing changes).
constexpr uint64_t Salt(int mode) { return mode <= 0 ? 0 : 0x9E3779B97F4A7C15ull * static_cast<uint64_t>(mode > 2 ? 2 : mode); }
} // namespace vgx::indflat
