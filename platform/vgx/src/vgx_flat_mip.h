#pragma once

#include "vgx_cmd.h"
#include <cstring>

namespace vgx::flatmip {

// Authored distance fades can have distinct values at every level but
// identical texels inside each level. A level-zero test alone is unsafe.
inline bool UniformLevels(const TexUpload& up) {
    if (!up.preserveI4Mips || up.player || up.genMips || up.autoMip || up.mirrorWrap ||
        up.format != TF_RGBA8 || up.width != up.height || up.width < 2 || up.width > 256 ||
        (up.width & (up.width - 1u)) || up.authored < 2 || up.authored != up.levels.size()) return false;
    size_t side = up.width;
    for (const auto& level : up.levels) {
        if (!side || level.size() != side * side * 4) return false;
        if (level.size() > 4 && std::memcmp(level.data(), level.data() + 4, level.size() - 4)) return false;
        side >>= 1;
    }
    return true;
}

// A constant level has the same bytes in linear and Morton order. Only
// admit whole tiles and keep every level 64-byte aligned, including the
// last authored level. The largest supported chain runs from 256 to 8.
struct I8Chain {
    unsigned width = 0, count = 0;
    uint8_t value[6]{};

    unsigned Bytes() const {
        if (width < 16 || width > 256 || (width & (width-1)) || count < 2 ||
            count > sizeof value || (width >> (count-1)) < 8) return 0;
        unsigned bytes = 0;
        for (unsigned i = 0; i < count; ++i) bytes += (width >> i) * (width >> i);
        return bytes;
    }
};

inline I8Chain PlanI8(const TexUpload& up) {
    I8Chain p{up.width, up.authored};
    if (!up.texId || !p.Bytes() || !UniformLevels(up)) return {};
    for (unsigned i = 0; i < p.count; ++i) {
        const auto& level = up.levels[i];
        if (level[0] != level[1] || level[0] != level[2] || level[0] != level[3]) return {};
        p.value[i] = level[0];
    }
    return p;
}

// Hand off a single, complete CPU-filled allocation. No generated mip,
// transfer or resize can overwrite the supplied levels. After handoff the
// driver owns the block, even if the caller later replaces the texture.
template<class Allocate, class Probe, class Release, class Adopt>
inline bool InstallI8(const I8Chain& p, Allocate allocate, Probe probe, Release release, Adopt adopt) {
    const unsigned bytes = p.Bytes();
    if (!bytes) return false;
    auto* data = static_cast<uint8_t*>(allocate(64u, bytes));
    if (!data) return false;
    if ((reinterpret_cast<uintptr_t>(data) & 63u) || !probe(data)) {
        release(data);
        return false;
    }
    unsigned offset = 0;
    for (unsigned l = 0; l < p.count; ++l) {
        const unsigned size = (p.width >> l) * (p.width >> l);
        std::memset(data + offset, p.value[l], size);
        offset += size;
    }
    if (adopt(data)) return true;
    release(data);
    return false;
}

// Keep the original mip selection and inter-level interpolation. Change
// both spatial filters together so the magnification crossover stays put.
inline bool Select(uint8_t& min, uint8_t& mag, const TexBind& b, bool anisotropic) {
    if (anisotropic || mag != FILT_LINEAR || b.wrapS > WRAP_REPEAT || b.wrapT > WRAP_REPEAT) return false;
    if (min == FILT_LIN_MIP_LIN) min = FILT_NEAR_MIP_LIN;
    else if (min == FILT_LIN_MIP_NEAR) min = FILT_NEAR_MIP_NEAR;
    else return false;
    mag = FILT_NEAR;
    return true;
}
} // namespace vgx::flatmip
