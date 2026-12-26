// GXV_REC_SIG (3.2.4): one word per draw record, made by the finishing thread while the record is hot in its cache, for the player's passes at the picture's end.
//
// The picture-end passes (shadow stencil, silhouette gate, dead / transient copies, pass isolation ...: vgx_draw.cpp FrontPresent) walk the command list several times a
// picture and mostly ask each draw one of two things: "do you write the EFB's alpha?" and "do you sample texture X?". A DrawRec is 236 bytes; both answers are far from its
// head, and the record was written by the other core, so every question costs a few cache misses (console profile, Beach Bowl: about 1 us a draw and walk, 9.5 % of the front
// end in these passes). The word answers "certainly not" without the record: 4 bytes a draw instead of 3-5 lines. Everything else is asked of the record as before.
//   bit 31      the record writes alpha (rs.alphaWrite).
//   bit 30      ... and not merely the constant 0 (vgx_draw.cpp SfAlphaKind 1) with a primitive that is no covering rectangle (cover, coverCull). The game draws its whole
//               opaque scene that way (GXSetDstAlpha(TRUE, 0)); to see it in the record takes the fragment key and the TEV block as well: two more lines.
//   bits 0..29  one bit per class (Bit) of a texture it samples (texMask, tex[]): a clear bit proves the texture is not sampled; a set one proves nothing.
// The word may only claim too much: a pass that takes a texture or the alpha write away leaves it, one that gives a record another texture adds the class (Add).
// GXV_REC_SIG: 1 (default) used; 0 the records are read, as before; 2 used and checked: every word against its record before the passes ("recsig:" lines, must be 0 bad).
// Only with the split on (GXV_SPLIT=1); else, and for a buffer whose word count is not its record count, the passes read the records.
#pragma once
#include "vgx_cmd.h"
#include "vgx_common.h"

namespace vgx {
namespace recsig {
constexpr uint32_t kAlpha = 0x80000000u, kOther = 0x40000000u;
inline uint32_t Bit(uint32_t texId) {
    const uint32_t c = (texId * 0x9E3779B1u) >> 27; // (0..31)
    return 1u << (c >= 30u ? c - 30u : c);
}
// keyDstAlpha: FsKey::dstAlpha of the record's fragment shader is known to be on; tevConst0: the destination-alpha constant in its TEV block is 0.0f.
inline uint32_t Of(const DrawRec& d, bool keyDstAlpha, bool tevConst0) {
#if defined(VGX_RECSIG_NEG)
    if (VGX_RECSIG_NEG == 1) return Bit(d.fsId); // (the host test's negative control: words that lie must change pictures and be reported by =2)
#endif
    uint32_t s = 0;
    if (d.rs.alphaWrite) { // (the tests of SfAlphaKind)
        const bool zero = (d.rs.blend && d.rs.dstAlphaZero == 1) || (!d.rs.blend && d.rs.dstAlphaZero == 0 && keyDstAlpha && tevConst0);
        s = kAlpha | (zero && !d.cover && !d.coverCull ? 0u : kOther);
    }
    for (uint32_t m = d.texMask; m; m &= m - 1) s |= Bit(d.tex[__builtin_ctz(m)].texId);
    return s;
}
} // namespace recsig
inline int RecSigMode() { return static_cast<int>(VGX_KNOB(static_cast<int32_t>([] { const long v = EnvInt("GXV_REC_SIG", 1); return v < 0 || v > 2 ? 1L : v; }()))); }
namespace split {
// (vgx_fesplit.cpp) The words of the records FinishFrame last handed over: null when there are not exactly `records` of them. The player's until the next FinishFrame.
uint32_t* FinishedSigs(size_t records);
} // namespace split
// (vgx_draw.cpp, the player) FsKey::dstAlpha of a fragment shader id.
bool FsIdDstAlpha(uint16_t fsId);
} // namespace vgx
