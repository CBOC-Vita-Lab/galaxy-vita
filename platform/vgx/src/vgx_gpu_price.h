#pragma once

#include <cstdint>
#include <cstring>
#include "vgx_cmd.h"

// Diagnostic only. The extra submission changes overdraw and can change the
// picture. Measure marginal cost, never interpret it as an exact pass timer.
namespace vgx::gpuprice {
enum Class : uint8_t { Ocean, Bloom, Effects, Shadows, Cutout, Opaque, Blended, Indirect, Image, Hud, Sky, Count,
                       BlendOne, BlendRest, NoPrice, Shader };
inline const char* Name(Class c) {
    constexpr const char* names[] = {"ocean","bloom","particles","shadows","cutout","opaque",
                                     "blended","indirect","image","hud","sky","none","blend-one","blend-rest","none","shader"};
    return names[c];
}

inline Class Classify(unsigned phase, bool stencil, bool hud, bool discard, bool blend) {
    if (phase == 17) return Ocean;
    if (phase == 18) return Bloom;
    if (phase == 19) return Effects;
    if (phase == 20 || stencil || phase == 4 || phase == 6 || phase == 11) return Shadows;
    if (phase == 15 || hud) return Hud;
    if (phase == 14) return Image;
    if (phase == 13) return Indirect;
    if (phase == 8) return Sky;
    return discard ? Cutout : blend ? Blended : Opaque;
}

struct Trial {
    uint32_t seq = 0;
    uint32_t stage = 0;
    Class effect = Ocean;
    uint8_t samples = 0;
    bool repeat = false;
    uint8_t sweep = Count;
    uint64_t shader = 0;
};

// Mode 3 takes the ledger's keys from the diagnostic tour, never from
// renderer policy. A partial list, zero key or repeated arm disables it.
struct ShaderSweep {
    static constexpr uint8_t size = 5;
    uint64_t keys[size] = {};
    explicit operator bool() const { return keys[0] != 0; }

    static ShaderSweep Parse(const char* list) {
        if (!list) return {};
        ShaderSweep out;
        for (unsigned i = 0; i < size; ++i) {
            if (i && *list++ != ',') return {};
            uint64_t key = 0;
            for (unsigned j = 0; j < 16; ++j) {
                const char c = *list++;
                if (c >= '0' && c <= '9') key = (key << 4) | (c - '0');
                else if (c >= 'a' && c <= 'f') key = (key << 4) | (c - 'a' + 10);
                else return {};
            }
            if (!key) return {};
            for (unsigned j = 0; j < i; ++j) if (key == out.keys[j]) return {};
            out.keys[i] = key;
        }
        return *list ? ShaderSweep{} : out;
    }

    template <class ReadEnv>
    static ShaderSweep ForTour(ReadEnv read, bool multiplayer) {
        if (multiplayer) return {};
        const char* mode = read("GXV_GPU_PRICE");
        const char* boot = read("PETARI_BOOT");
        const char* tour = read("PETARI_STAGE");
        const char* demo = read("SMG_MP_DEMO");
        const char* ledger = read("GXV_BLEND_LEDGER");
        // Unlike EnvInt, do not accept partial numbers such as "1flow".
        if (!mode || std::strcmp(mode, "3") || !boot || std::strcmp(boot, "1") || !tour || !*tour ||
            (demo && std::strcmp(demo, "0")) || (ledger && std::strcmp(ledger, "0"))) return {};
        return Parse(read("GXV_GPU_PRICE_KEYS"));
    }
};

inline Class ShaderFocus(const Trial& trial, const DrawRec& r, uint64_t hash, bool efbColour) {
    const auto& rs = r.rs;
    if (!hash || hash != trial.shader || !efbColour || r.pricePhase != 10 || !r.vbuf ||
        r.stOp || r.hud || r.playerMark || r.prim != PRIM_TRIANGLES) return NoPrice;
    if (!rs.colorWrite || rs.alphaWrite || rs.dstAlphaZero || !rs.blend || rs.blendEq != BE_ADD ||
        rs.blendSrc != BF_SRC_ALPHA || rs.blendDst != BF_INV_SRC_ALPHA || rs.cull != CULL_BACK ||
        !rs.depthTest || rs.depthFunc != CMP_LEQUAL || rs.depthWrite) return NoPrice;
    return Shader;
}

// Narrow second sweep. The single-sample blended material has no portable
// registry ID; match on actual shader text statistics and record the stable
// key hash separately in the ledger. Refuse masked and non-EFB work.
inline Class Focus(Class base, uint32_t info, bool efbColour, bool blend) {
    if (!efbColour) return NoPrice;
    if (base == Ocean || base == Opaque) return base;
    if (!blend || !(info & 0x80000000u) || base == Shadows) return NoPrice;
    const bool simple = (info & 0x54000000u) == 0x14000000u && ((info >> 8) & 0xffffu) == 0x0101;
    return simple ? BlendOne : BlendRest;
}

// Compare slots zero/two and one/three. Each pair sees the same parity
// for half-rate work. Reverse treatment order on the next complete sweep.
inline Trial Schedule(uint32_t seq, uint32_t stage, uint8_t samples, bool focus = false, const ShaderSweep& shaders = {}) {
    constexpr Class classes[] = {Ocean, BlendOne, BlendRest, Opaque};
    const uint8_t sweep = shaders ? ShaderSweep::size : focus ? static_cast<uint8_t>(sizeof(classes)/sizeof(classes[0])) : uint8_t(Count);
    const uint32_t block = seq / 4;
    const bool middle = (seq & 3u) == 1 || (seq & 3u) == 2;
    const Class effect = shaders ? Shader : focus ? classes[block % sweep] : static_cast<Class>(block % Count);
    return {seq, stage, effect, samples, middle != ((block / sweep) % 2 != 0), sweep,
            shaders ? shaders.keys[block % sweep] : 0};
}

struct Cost {
    Trial trial;
    uint32_t hit = 0, idx = 0, extra = 0, refused = 0;
};

struct Budget {
    unsigned count = 0;
    uint32_t indices = 0;
    bool Draw(Cost& c, uint32_t n, bool unsafe) {
        if (!n || unsafe || count >= 256 || n > 350000u - indices) {
            ++c.refused;
            return false;
        }
        ++count;
        indices += n;
        ++c.hit;
        c.idx += n;
        if (c.trial.repeat) ++c.extra;
        return c.trial.repeat;
    }
};
} // namespace vgx::gpuprice
