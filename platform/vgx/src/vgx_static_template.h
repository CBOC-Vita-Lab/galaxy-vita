#pragma once

#include "vgx_fesplit.h"
#include <cstdint>
#include <cstring>

namespace vgx::staticmemo {

class Cache {
    struct Slot {
        bool valid = false;
        uint32_t hash = 0;
        DrawRec rec{};
    };
    Slot slots_[128]{};

    static uint32_t Hash(uint32_t vbuf, uint32_t idxOffset, uint16_t vsId, uint16_t fsId) noexcept {
        uint32_t h = vbuf ^ (idxOffset + 0x9e3779b9u + (vbuf << 6) + (vbuf >> 2));
        h ^= uint32_t(vsId) * 0x85ebca6bu;
        h ^= uint32_t(fsId) * 0xc2b2ae35u;
        h ^= h >> 16;
        h *= 0x7feb352du;
        h ^= h >> 15;
        h *= 0x846ca68bu;
        return h ^ (h >> 16);
    }

    static uint32_t Hash(const DrawRec& r) noexcept {
        return Hash(r.vbuf, r.idxOffset, r.vsId, r.fsId);
    }

    static uint32_t Hash(const split::DrawJob& j, const split::DrawStateRef& st) noexcept {
        return Hash(j.vbuf, j.idxOffset, st.vsId, st.useFs);
    }

    static bool Matches(const DrawRec& r, const split::DrawJob& j, const split::DrawStateRef& st) noexcept {
        return j.kind == split::JOB_STATIC && st.rs && st.tex &&
               r.prim == j.prim && r.vbuf == j.vbuf && r.vtxOffset == j.vtxOffset &&
               r.vtxCount == j.count && r.idxOffset == j.idxOffset && r.idxCount == j.idxCount &&
               r.vtxFirst == j.vtxFirst && r.layoutMask == j.layoutMask &&
               r.vsId == st.vsId && r.fsId == st.useFs && r.texMask == st.texMask &&
               std::memcmp(&r.rs, st.rs, sizeof(RenderState)) == 0 &&
               std::memcmp(r.tex, st.tex, sizeof(r.tex)) == 0;
    }

public:
    const DrawRec* Find(const split::DrawJob& j, const split::DrawStateRef& st) const noexcept {
        if (j.kind != split::JOB_STATIC || !st.rs || !st.tex) return nullptr;
        const uint32_t hash = Hash(j, st);
        const Slot& slot = slots_[hash & 127u];
        return slot.valid && slot.hash == hash && Matches(slot.rec, j, st) ? &slot.rec : nullptr;
    }

    void Store(const DrawRec& rec) noexcept {
        const uint32_t hash = Hash(rec);
        Slot& slot = slots_[hash & 127u];
        slot.rec = rec;
        slot.hash = hash;
        slot.valid = true;
    }

    static bool Same(const DrawRec& a, const DrawRec& b) noexcept {
#define VGX_STATIC_EQ(field) (a.field == b.field)
        return VGX_STATIC_EQ(vsId) && VGX_STATIC_EQ(fsId) && VGX_STATIC_EQ(prim) && VGX_STATIC_EQ(texMask) &&
               VGX_STATIC_EQ(cover) && VGX_STATIC_EQ(ab) && VGX_STATIC_EQ(joined) && VGX_STATIC_EQ(playerMark) &&
               VGX_STATIC_EQ(exX) && VGX_STATIC_EQ(exY) && VGX_STATIC_EQ(exW) && VGX_STATIC_EQ(exH) &&
               VGX_STATIC_EQ(abX) && VGX_STATIC_EQ(abY) && VGX_STATIC_EQ(abW) && VGX_STATIC_EQ(abH) &&
               VGX_STATIC_EQ(pricePhase) && VGX_STATIC_EQ(layoutMask) && VGX_STATIC_EQ(vbuf) &&
               VGX_STATIC_EQ(vtxOffset) && VGX_STATIC_EQ(vtxCount) && VGX_STATIC_EQ(idxOffset) &&
               VGX_STATIC_EQ(idxCount) && VGX_STATIC_EQ(vtxFirst) && VGX_STATIC_EQ(vchunk) &&
               VGX_STATIC_EQ(coverCull) && VGX_STATIC_EQ(hud) && VGX_STATIC_EQ(stOp) && VGX_STATIC_EQ(occ) &&
               VGX_STATIC_EQ(clearQ) && VGX_STATIC_EQ(depthMark) && VGX_STATIC_EQ(clearRgba) &&
               VGX_STATIC_EQ(fuseFs) && VGX_STATIC_EQ(owner) &&
               std::memcmp(a.ublock, b.ublock, sizeof(a.ublock)) == 0 &&
               std::memcmp(&a.rs, &b.rs, sizeof(a.rs)) == 0 &&
               std::memcmp(a.tex, b.tex, sizeof(a.tex)) == 0;
#undef VGX_STATIC_EQ
    }
};

} // namespace vgx::staticmemo
