#pragma once

#include "vgx_cmd.h"
#include "vgx_indcap_vis.h"
#include "vgx_recsig.h"
#include <algorithm>

namespace vgx::indcapvis {
// A sampler may be bound to the same capture on more than one unit.
// Only fetch the shader's per-unit mask if a matching unit is present.
template <class Sources>
inline uint32_t Channels(const DrawRec& draw, uint32_t id, const Sources& sources) {
    uint32_t result = 0;
    for (unsigned bits = draw.texMask; bits; bits &= bits - 1) {
        const unsigned m = __builtin_ctz(bits);
        if (draw.tex[m].texId != id) continue;
        if (draw.fsId >= sources.size() || !sources[draw.fsId]) return 0xf;
        result |= (sources[draw.fsId]->texChan >> (4 * m)) & 0xfu;
    }
    return result;
}

// Each overwrite ends the lifetime of this capture. A copy can read the
// old value and replace it in the same command; the read wins.
// sigs (GXV_REC_SIG, vgx_recsig.h; may be null): a word per record; a record whose word lacks the texture's class does not sample it.
inline size_t NextReader(const CmdBuf& buf, size_t from, uint32_t id, const uint32_t* sigs = nullptr) {
    const size_t end = buf.cmds.size();
    const uint32_t cls = recsig::Bit(id);
    for (size_t i = from; i < end; ++i) {
        const Cmd& cmd = buf.cmds[i];
        if (cmd.type == CMD_DRAW) {
            if (sigs && !(sigs[cmd.arg] & cls)) continue;
            const auto& d = buf.draws[cmd.arg];
            for (unsigned bits = d.texMask; bits; bits &= bits - 1)
                if (d.tex[__builtin_ctz(bits)].texId == id) return i;
        } else if (cmd.type == CMD_COPY_TEX) {
            const auto& c = buf.copyTex[cmd.arg];
            if (c.srcTex == id) return i;
            if (!c.skip && c.texId == id) return end;
        } else if ((cmd.type == CMD_TEX_FREE && cmd.arg == id) ||
                   (cmd.type == CMD_TEX_UPLOAD && buf.uploads[cmd.arg].texId == id)) {
            return end;
        }
    }
    return end;
}

// GXV_INDCAP_COVER: the EFB pixels a reader can write (its scissor cut to its extent and to the EFB); an atlas copy counts as the whole EFB.
inline uint32_t ReaderPixels(const CmdBuf& buf, const Cmd& cmd, int efbW, int efbH) {
    if (cmd.type != CMD_DRAW) return static_cast<uint32_t>(efbW * efbH);
    const DrawRec& d = buf.draws[cmd.arg];
    const int x0 = std::max({0, static_cast<int>(d.exX), static_cast<int>(d.rs.scX)}), y0 = std::max({0, static_cast<int>(d.exY), static_cast<int>(d.rs.scY)});
    const int x1 = std::min({efbW, d.exX + d.exW, d.rs.scX + d.rs.scW}), y1 = std::min({efbH, d.exY + d.exH, d.rs.scY + d.rs.scH});
    return x1 > x0 && y1 > y0 ? static_cast<uint32_t>((x1 - x0) * (y1 - y0)) : 0u;
}
// The sum over the readers of `id` from command `first` on, up to `enough` (then the rest is not looked at).
inline uint32_t ReadersPixels(const CmdBuf& buf, size_t first, uint32_t id, int efbW, int efbH, uint32_t enough, const uint32_t* sigs = nullptr) {
    uint32_t px = 0;
    for (size_t i = first; i < buf.cmds.size() && px < enough; i = NextReader(buf, i + 1, id, sigs)) px += ReaderPixels(buf, buf.cmds[i], efbW, efbH);
    return px;
}

// Read until a channel not contained in the raw buffer is requested.
// A *skipped* second copy is not an overwrite and ends no lifetime.
template <class Sources>
inline bool CanHandOver(const CmdBuf& buf, size_t from, uint32_t id, uint32_t valid, const Sources& sources, const uint32_t* sigs = nullptr) {
    for (size_t j = NextReader(buf, from, id, sigs); j < buf.cmds.size(); j = NextReader(buf, j + 1, id, sigs)) {
        const Cmd& cmd = buf.cmds[j];
        const uint32_t need = cmd.type == CMD_COPY_TEX ? 0xfu : Channels(buf.draws[cmd.arg], id, sources);
        if (need & ~valid) return false;
    }
    return true;
}

// Start at the known first reader. Only invisible readers require a
// lookahead. V_HELD is a final refusal, not a reason to ignore a later
// visible/atlas/occlusion reader in the diagnostic classification.
inline Verdict ClassifyReaders(const CmdBuf& buf, size_t first, uint32_t id, const Facts& facts, const uint32_t* sigs = nullptr) {
    Verdict verdict = V_VISIBLE;
    for (size_t i = first; i < buf.cmds.size(); i = NextReader(buf, i + 1, id, sigs)) {
        const Cmd& cmd = buf.cmds[i];
        Reader r;
        if (cmd.type == CMD_COPY_TEX) r.atlas = true;
        else {
            const DrawRec& d = buf.draws[cmd.arg];
            r.occ = d.occ != 0;
            r.exX = d.exX; r.exY = d.exY; r.exW = d.exW; r.exH = d.exH;
            r.scX = d.rs.scX; r.scY = d.rs.scY; r.scW = d.rs.scW; r.scH = d.rs.scH;
        }
        verdict = Decide(&r, 1, facts);
        if (verdict != V_DRY && verdict != V_HELD) break;
    }
    return verdict;
}
} // namespace vgx::indcapvis
