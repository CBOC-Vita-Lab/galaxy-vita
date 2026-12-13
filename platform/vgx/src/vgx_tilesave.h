// GXV_TILESAVE (gpu-beach, 11 Dec 2026): a tile of the EFB that is saved and put back with nothing drawn into it in between. No GL, no SDK: the scan of a
// picture's commands, the decision, the census and the log line, so tests/vgx_tilesave_test.cpp can drive them without the game.
//
// The simple bloom (BloomEffectSimple::draw: Beach Bowl above water, every "SimpleBloom" area) works in the EFB's top-left tile: it saves the tile into a
// texture (_20: a 1:1 colour copy of 1/4 x 1/4 of the EFB), draws its threshold / blur there, copies the result out, and puts the tile back with one
// unblended quad before the glow is added. With the folded and the fast chains (GXV_BLOOM_FOLD / GXV_BLOOM_FAST, the console's defaults) the front end
// finds that the draws in the tile are an offscreen pass (IsolatePasses) and the back end draws them into a target of their own: the EFB's tile is never
// touched. The save is then a copy scene of its own on the GPU (a render target, a copy quad, a store: about 1 ms of GPU and most of 1 ms of render thread
// on the console, whatever its size) and the put-back a quad that writes the pixels that are already there.
//
// The game marks the save (PORT_GX_MARK_TILE_SAVE: "the next EFB copy is a tile save; this picture puts it back with one draw of that texture, texel for
// pixel, colour unchanged"). At the end of the picture, after the passes were isolated, the front end checks that leaving out the copy AND the put-back is
// an identity, and leaves both out. It is an identity when:
//   - the copy is one 1:1 colour copy of an EFB rectangle with the identity conversion in red, green and blue, no clear, not a depth copy, not made
//     from a pass or an atlas, not a fill, not already left out;
//   - the put-back is the first draw after the copy that samples its texture and is outside every offscreen pass: ONE unblended rectangle that writes
//     every pixel of its extent (DrawRec::cover: no alpha test), whose extent is exactly the copy's rectangle, which samples that texture alone, writes
//     colour and NOT alpha (the copy's alpha row therefore does not matter), neither tests nor writes depth, no stencil work, not merged with another draw;
//   - between the two no draw outside a pass writes colour into the rectangle, no copy clears colour there, the target does not change and the picture
//     does not end (an offscreen pass is drawn into its own target: its draws do not count, which is the whole point);
//   - no other draw or atlas copy of the picture samples the texture: not before the copy (that would read an earlier picture's save), not inside a pass,
//     not after the put-back before the texture is written again.
// The put-back is a texel-for-pixel copy of the save (the same rectangle, the same size at every render size whose width and height are multiples of 4:
// every rung of the console), so its colour is what the EFB holds: nothing changes. A multisampled EFB is refused (the copy resolves it: the put-back
// then writes resolved colour into every sample), as is a diagnostic or capture frame. Check the executing frame's target, not
// the previous frame's host flags. A fractional tile size resamples the original pixels even if no other draw touched them.
//
// The save's texture then keeps what an earlier picture left in it. Nothing reads that (the reader was the put-back); as a tripwire the scan counts a
// "stale read" when a picture samples a texture whose last save was left out before it is written again, and the switch goes off for the rest of the run.
//
//   GXV_TILESAVE=0   off (default): the marker is not written, nothing changes.   1 on.   2 count only (the line says "would be").
// Log (basic log, every GXV_TILESAVE_LOG marked saves, default 300; 0 none):
//   "tilesave: GXV_TILESAVE=1: N pictures with a marked save, M saves, D left out with their put-back (a copy scene and a covering quad less each);
//    kept: <reason> n ...; stale reads 0 (must be 0)"
#pragma once

#include "vgx_cmd.h"

#include <cstdint>
#include <cstdio>

namespace vgx::tilesave {

enum Reason : int {
    kDropped = 0,   // the save and its put-back were left out (=2: would be)
    kHost,          // multisampled EFB, or a diagnostic / capture frame
    kCopyShape,     // the marked copy is not a plain 1:1 colour copy of an EFB rectangle with the identity conversion and no clear
    kNoPutBack,     // the picture has no draw outside a pass that samples the save after it
    kPutShape,      // that draw is not one unblended covering rectangle of the save's extent that writes colour only
    kTouched,       // a draw outside a pass, or a copy's clear, writes colour into the rectangle between the save and the put-back (the chain was not isolated)
    kSharedRead,    // another draw or atlas copy samples the save's texture (inside a pass, or after the put-back)
    kEarlierRead,   // a draw before the save samples its texture: an earlier picture's save is read
    kBoundary,      // the target changes, the picture is shown or the texture is written / freed between the save and the put-back
    kCount
};
inline const char* ReasonName(int r) {
    static const char* const n[kCount] = {"dropped", "host frame / msaa", "copy shape", "no put-back", "put-back shape", "tile drawn into", "shared reader", "earlier reader", "boundary"};
    return r >= 0 && r < kCount ? n[r] : "?";
}

inline bool RectOverlap(const EfbRect& a, const EfbRect& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h && a.w > 0 && a.h > 0 && b.w > 0 && b.h > 0;
}
inline bool ExactGrid(const CopyTexCmd& c, int ew, int eh, int rw, int rh) {
    return ew > 0 && eh > 0 && rw > 0 && rh > 0 && !(rw % 4) && !(rh % 4) &&
           c.src.x == 0 && c.src.y == 0 && c.src.w * 4 == ew && c.src.h * 4 == eh;
}
inline bool DrawSamples(const DrawRec& d, uint32_t texId) {
    for (unsigned mask = d.texMask & 255u; mask; mask &= mask - 1)
        if (d.tex[__builtin_ctz(mask)].texId == texId) return true;
    return false;
}
inline bool ReplacesTexture(const CopyTexCmd& t) {
    // Partial atlas writes and skipped copies leave old texels live.
    return !t.skip && !t.dstTexW;
}
// The copy's own shape (see the header). The alpha row is free: the put-back does not write alpha.
inline bool CopyShapeOk(const CopyTexCmd& c) {
    if (c.depth || c.fromPass || c.srcTex || c.dstTexW || c.fill || c.skip || c.clear.enable || c.transient || c.dry || c.swapOk) return false;
    if (c.gxFmt != 4 || c.texId == 0 || c.src.w <= 0 || c.src.h <= 0 || c.dstW != c.src.w || c.dstH != c.src.h) return false;
    for (int r = 0; r < 3; ++r) {
        if (c.add[r] != 0.0f) return false;
        for (int col = 0; col < 4; ++col)
            if (c.mat[r][col] != (r == col ? 1.0f : 0.0f)) return false;
    }
    return true;
}
// The put-back's own shape for the copy c.
inline bool PutShapeOk(const DrawRec& d, const CopyTexCmd& c) {
    if (!d.cover || d.rs.blend || d.rs.depthTest || d.rs.depthWrite || !d.rs.colorWrite || d.rs.alphaWrite || d.rs.dstAlphaZero != 0) return false;
    if (d.stOp != 0 || d.clearQ != 0 || d.fuseFs != 0 || d.occ != 0 || d.joined != 0 || d.prim != PRIM_TRIANGLES) return false;
    if (d.exX != c.src.x || d.exY != c.src.y || d.exW != c.src.w || d.exH != c.src.h) return false;
    return d.vtxCount == 4 && d.idxCount == 6 && d.texMask == 1 && d.tex[0].texId == c.texId;
}

// The scan of one picture for the marked copy at command `at` (a CMD_COPY_TEX). hostBits: vgx::bb::HostBlock() (not 0: refused). On kDropped *putAt is the
// index of the put-back's command.
inline Reason Scan(const CmdBuf& b, size_t at, uint32_t hostBits, size_t* putAt) {
    if (putAt) *putAt = SIZE_MAX;
    if (hostBits != 0) return kHost;
    const std::vector<Cmd>& cmds = b.cmds;
    if (at >= cmds.size() || cmds[at].type != CMD_COPY_TEX || cmds[at].arg >= b.copyTex.size()) return kCopyShape;
    const CopyTexCmd& c = b.copyTex[cmds[at].arg];
    if (!CopyShapeOk(c)) return kCopyShape;
    const uint32_t tex = c.texId;
    // a reader before the save, back to the texture's previous write of this picture
    for (size_t j = at; j-- > 0;) {
        const Cmd& k = cmds[j];
        if (k.type == CMD_DRAW && k.arg < b.draws.size()) {
            if (DrawSamples(b.draws[k.arg], tex)) return kEarlierRead;
        } else if (k.type == CMD_COPY_TEX && k.arg < b.copyTex.size()) {
            const CopyTexCmd& t = b.copyTex[k.arg];
            if (t.srcTex == tex) return kEarlierRead;
            if (t.texId == tex && ReplacesTexture(t)) break;
        } else if ((k.type == CMD_TEX_UPLOAD && k.arg < b.uploads.size() && b.uploads[k.arg].texId == tex) || (k.type == CMD_TEX_FREE && k.arg == tex)) {
            break;
        }
    }
    bool inPass = false;
    size_t put = SIZE_MAX;
    for (size_t j = at + 1; j < cmds.size(); ++j) {
        const Cmd& k = cmds[j];
        switch (k.type) {
        case CMD_PASS_BEGIN:
            inPass = true;
            break;
        case CMD_DRAW: {
            if (k.arg >= b.draws.size()) return kBoundary;
            const DrawRec& d = b.draws[k.arg];
            const bool reads = DrawSamples(d, tex);
            if (put != SIZE_MAX || inPass) {
                if (reads) return kSharedRead;
                break;
            }
            if (reads) {
                if (!PutShapeOk(d, c)) return kPutShape;
                put = j;
                break;
            }
            if (d.rs.colorWrite && RectOverlap(EfbRect{d.exX, d.exY, d.exW, d.exH}, c.src)) return kTouched;
            break;
        }
        case CMD_COPY_TEX: {
            if (k.arg >= b.copyTex.size()) return kBoundary;
            const CopyTexCmd& t = b.copyTex[k.arg];
            if (t.fromPass && !t.passMore) inPass = false; // (the copy that ends the pass)
            if (t.srcTex == tex) return kSharedRead;
            if (t.texId == tex) {
                if (put == SIZE_MAX) return kBoundary;
                if (ReplacesTexture(t)) { j = cmds.size(); break; }
            }
            // (a copy's clear acts on the EFB's rectangle, a pass's copy's too)
            if (put == SIZE_MAX && t.clear.enable && t.clear.color && RectOverlap(t.src, c.src)) return kTouched;
            break;
        }
        case CMD_COPY_DISP:
        case CMD_SET_TARGET:
            if (put == SIZE_MAX) return kBoundary;
            break;
        case CMD_PRESENT:
            if (put == SIZE_MAX) return kNoPutBack;
            j = cmds.size();
            break;
        case CMD_TEX_FREE:
            if (k.arg == tex) {
                if (put == SIZE_MAX) return kBoundary;
                j = cmds.size();
            }
            break;
        case CMD_TEX_UPLOAD:
            if (k.arg < b.uploads.size() && b.uploads[k.arg].texId == tex) {
                if (put == SIZE_MAX) return kBoundary;
                j = cmds.size();
            }
            break;
        default:
            break;
        }
    }
    if (put == SIZE_MAX) return kNoPutBack;
    if (putAt) *putAt = put;
    return kDropped;
}

// The tripwire: the textures whose last save was left out. A picture that samples one before writing it again reads an older picture's tile.
struct StaleSet {
    static constexpr int kMax = 8;
    uint32_t tex[kMax] = {};
    int n = 0;
    bool overflow = false;
    bool Has(uint32_t id) const {
        for (int i = 0; i < n; ++i)
            if (tex[i] == id) return true;
        return false;
    }
    void Add(uint32_t id) {
        if (Has(id)) return;
        if (n == kMax) { overflow = true; return; }
        tex[n++] = id;
    }
    void Remove(uint32_t id) {
        for (int i = 0; i < n; ++i)
            if (tex[i] == id) { tex[i] = tex[--n]; return; }
    }
};
// Walks one picture (before this picture's own saves are left out: `dropAt[k]` are the commands of the saves that WILL be left out, ascending, `putAt[k]`
// their put-backs, which go with them) and returns the stale reads: draws / atlas copies that sample a texture of the set before the picture writes it
// again. Updates the set: a copy that is made (or an upload / free) takes its texture out, a save left out puts it in.
inline unsigned StaleWalk(const CmdBuf& b, StaleSet& set, const size_t* dropAt, const size_t* putAt, size_t drops) {
    unsigned stale = 0;
    size_t nd = 0;
    for (size_t j = 0; j < b.cmds.size(); ++j) {
        const Cmd& k = b.cmds[j];
        if (k.type == CMD_DRAW && k.arg < b.draws.size()) {
            if (!set.n) continue;
            bool isPut = false;
            for (size_t q = 0; q < drops; ++q) isPut = isPut || putAt[q] == j;
            if (isPut) continue; // (left out with its save)
            const DrawRec& d = b.draws[k.arg];
            for (unsigned mask = d.texMask & 255u; mask; mask &= mask - 1)
                if (set.Has(d.tex[__builtin_ctz(mask)].texId)) { ++stale; break; }
        } else if (k.type == CMD_COPY_TEX && k.arg < b.copyTex.size()) {
            const CopyTexCmd& t = b.copyTex[k.arg];
            if (t.srcTex && set.Has(t.srcTex)) ++stale;
            while (nd < drops && dropAt[nd] < j) ++nd;
            if (nd < drops && dropAt[nd] == j) set.Add(t.texId);
            else if (ReplacesTexture(t)) set.Remove(t.texId);
        } else if (k.type == CMD_TEX_FREE) {
            set.Remove(k.arg);
        } else if (k.type == CMD_TEX_UPLOAD && k.arg < b.uploads.size()) {
            set.Remove(b.uploads[k.arg].texId);
        }
    }
    return stale;
}

// Track the same hypothetical omissions in count-only mode. If a read
// is unsafe or tracking fills up, keep this frame intact, including the
// writes that replace any earlier skipped saves.
inline bool CheckPlan(const CmdBuf& b, StaleSet& live, const size_t* dropAt, const size_t* putAt, size_t drops, unsigned& stale) {
    StaleSet next = live;
    stale = StaleWalk(b, next, dropAt, putAt, drops);
    if (!stale && !next.overflow) {
        live = next;
        return true;
    }
    StaleWalk(b, live, nullptr, nullptr, 0);
    return false;
}

struct Census {
    // (a window: what happened since the last line, so that a line read in a stage's stretch of the log speaks of that stage)
    uint64_t pictures = 0;          // pictures with at least one marked save
    uint64_t saves = 0, dropped = 0, reason[kCount] = {};
    uint64_t staleReads = 0;        // since the start; MUST stay 0
    bool selfOff = false;           // a stale read was seen: nothing is left out any more
    void Picture() { ++pictures; }
    void Note(Reason r) {
        ++saves;
        if (r >= 0 && r < kCount) ++reason[r];
        if (r == kDropped) ++dropped;
    }
    // One line every `every` marked saves (0: never), then the window starts again. Returns its length, 0 when there is none.
    int Line(char* out, size_t cap, uint64_t every, int mode) {
        if (!every || saves < every) return 0;
        int n = std::snprintf(out, cap,
                              "tilesave: GXV_TILESAVE=%d: %llu pictures with a marked save, %llu saves, %llu %s with their put-back (a copy scene and a covering quad less each); kept:",
                              mode, static_cast<unsigned long long>(pictures), static_cast<unsigned long long>(saves), static_cast<unsigned long long>(dropped),
                              mode == 1 ? "left out" : "would be left out");
        bool any = false;
        for (int r = 1; r < kCount; ++r) {
            if (!reason[r] || n <= 0 || n >= static_cast<int>(cap)) continue;
            n += std::snprintf(out + n, cap - static_cast<size_t>(n), " %s %llu", ReasonName(r), static_cast<unsigned long long>(reason[r]));
            any = true;
        }
        if (!any && n > 0 && n < static_cast<int>(cap)) n += std::snprintf(out + n, cap - static_cast<size_t>(n), " none");
        if (n > 0 && n < static_cast<int>(cap))
            n += std::snprintf(out + n, cap - static_cast<size_t>(n), "; stale reads %llu (must be 0)%s", static_cast<unsigned long long>(staleReads),
                               selfOff ? ": SWITCHED OFF for the rest of the run" : "");
        pictures = saves = dropped = 0;
        for (uint64_t& r : reason) r = 0;
        return n;
    }
};

} // namespace vgx::tilesave
