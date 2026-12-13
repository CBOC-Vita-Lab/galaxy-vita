#pragma once
#include "vgx_shadergen.h"

namespace vgx::water {
inline bool ProjectedCapture(const FsKey& k) {
    return !k.silhFuse() && !k.preAlpha() && !k.colorDead() &&
           k.numStages == 4 && k.numTexGens == 5 && k.numIndStages == 1 &&
           k.texProjMask == 8 && k.ind[0].texCoord == 2 && k.ind[0].texMap == 2 &&
           !k.stage[0].ind && !k.stage[1].ind && !k.stage[2].ind &&
           k.stage[3].ind == 0x270 && k.stage[3].texEnable &&
           k.stage[3].texMap == 1 && k.stage[3].texCoord == 3;
}

// BuildTevC decodes three columns of signed 11-bit coefficients and one
// common exponent. Reject zero, negative or asymmetric scales. In the
// precomputed path iv comes from normalized texture channels, not a prior
// displaced coordinate. Neither dot therefore has any nonzero cross term.
inline bool EqualPositiveDiagonal(uint32_t col0, uint32_t col1, uint32_t col2) {
    constexpr uint32_t mask = 0x7ffu;
    const uint32_t diag = col0 & mask;
    return diag && diag < 0x400u && !(col0 & (mask << 11)) &&
           (col1 & 0x3fffffu) == (diag << 11) && !(col2 & 0x3fffffu);
}

// Only a single independently sampled, precomputed lookup can share
// one offset between both axes. No dependence on asset or scene IDs.
inline bool SimpleWarp(const FsKey& k) {
    if (k.numStages < 1 || k.numStages > 2 || k.numIndStages != 1 || !k.indPre() ||
        k.indPre() > k.numStages || !k.indVs(0) || !k.texVec2() || k.texProjMask ||
        k.numTexGens > 8 || k.ind[0].texCoord >= k.numTexGens || k.ind[0].texMap >= 8 ||
        k.preAlpha() || k.silhFuse() || k.rejectZero() || k.atPass() || k.waterDiagonal() ||
        k.alphaTestOn || k.ztex || k.fog || k.dstAlpha || k.colorDead() || k.alphaDead() ||
        k.logicSrc || k.regFromVtx) return false;
    for (unsigned i = 0; i < k.numStages; ++i) {
        const auto& s = k.stage[i];
        if (s.rasChan == 5 || s.rasChan == 6 || s.texOff || s.texMap >= 8 || s.texCoord >= k.numTexGens ||
            s.ind != (i+1 == k.indPre() ? 0x270u : 0u)) return false;
    }
    const auto& s = k.stage[k.indPre()-1];
    return s.texEnable && s.texCoord != k.ind[0].texCoord;
}

// vitaGL translates tex2Dlod directly. A GLES 1.00 fragment shader needs
// EXT_shader_texture_lod; only the GL fixture explicitly checks for it.
constexpr uint8_t kMaskedWarp = 4;
#if defined(VGX_MASK_WARP_TEST)
inline bool maskLodAvailable = false;
#elif defined(__VGX_VITA__)
constexpr bool maskLodAvailable = true;
#else
constexpr bool maskLodAvailable = false;
#endif

inline bool MaskShape(const FsKey& k) {
    if (!SimpleWarp(k) || k.numStages != 2 || k.indPre() != 1 || k.stage[0].lodBias) return false;
    const auto& a = k.stage[0];
    const auto& b = k.stage[1];
    // Final alpha = clamp(0 + mix(TEXA, 0, 0), 0, 1), read after the
    // original texture swizzle. Never move a dependent or shared read.
    return b.texEnable && b.alpha == 0x089ff0 && b.texMap != a.texMap &&
           b.texMap != k.ind[0].texMap && b.texCoord != k.ind[0].texCoord &&
           b.texCoord != a.texCoord && a.texMap != k.ind[0].texMap;
}

inline bool MaskState(const FsKey& k, const RenderState& rs, unsigned mask, const TexBind* textures) {
    if (!maskLodAvailable || !rs.blend || !rs.colorWrite || rs.alphaWrite || rs.depthWrite ||
        rs.dstAlphaZero || rs.blendEq != BE_ADD || rs.blendSrc != BF_SRC_ALPHA ||
        rs.blendDst != BF_INV_SRC_ALPHA || !MaskShape(k)) return false;
    const unsigned offset = k.ind[0].texMap, target = k.stage[0].texMap, opacity = k.stage[1].texMap;
    if (mask != ((1u << offset) | (1u << target) | (1u << opacity))) return false;
    const TexBind& m = textures[opacity];
    // ClassifyWarp has proved both inputs are single-level. Matching
    // non-mip filters exclude min/mag changes, trilinear AF and auto-mips.
    auto levelZero = [&](const TexBind& t) {
        return t.texId && t.texId != m.texId && !t.lodSteps &&
               t.minFilter <= FILT_LINEAR && t.minFilter == t.magFilter;
    };
    return m.texId && levelZero(textures[offset]) && levelZero(textures[target]);
}

template<class Intensity>
inline uint8_t ClassifyWarp(const FsKey& k, const uint32_t* bp, unsigned mask, const TexBind* textures, Intensity i8,
                            const RenderState* zeroMask = nullptr) {
    if (k.scalarWarp() || !SimpleWarp(k) || !EqualPositiveDiagonal(bp[6], bp[7], bp[8])) return 0;
    const unsigned offset = k.ind[0].texMap, target = k.stage[k.indPre()-1].texMap;
    const unsigned needs = (1u << offset) | (1u << target);
    if ((mask & needs) != needs || !textures[target].texId || !textures[offset].texId ||
        !i8(textures[offset].texId)) return 0;
    if (!i8(textures[target].texId)) return 1;
    return zeroMask && MaskState(k, *zeroMask, mask, textures) ? kMaskedWarp : 2;
}

inline bool CanSpecialize(const FsKey& k, const uint32_t* bp) {
    return k.indPre() == 4 && k.rejectZero() && !k.waterDiagonal() && ProjectedCapture(k) &&
           EqualPositiveDiagonal(bp[6], bp[7], bp[8]);
}

// The first two stages only read the unmodified intensity of map 0.
// Their alpha never reaches a later stage. The mask and displaced
// capture are deliberately NOT assumed to be intensity textures.
inline bool ScalarShape(const FsKey& k) {
    if (!ProjectedCapture(k) || !k.indVs(0) || !k.texVec2() || k.indPre() != 4 ||
        !k.rejectZero() || k.atPass() || k.alphaDead() || k.inWrap || k.regFromVtx ||
        k.logicSrc || k.ztex || k.fog || k.dstAlpha || !k.alphaTestOn || k.alphaTest != 0x64) return false;
    constexpr uint32_t rgb[] = {0x008fff, 0x30f80f, 0x070320, 0x08f840};
    constexpr uint32_t alpha[] = {0x009ff0, 0x10f070, 0x00f670, 0x001ff0};
    constexpr unsigned maps[] = {0, 0, 3, 1}, coords[] = {0, 1, 4, 3};
    for (int i = 0; i < 4; ++i) {
        const auto& s = k.stage[i];
        if (s.color != rgb[i] || s.alpha != alpha[i] || !s.texEnable || s.texOff || s.lodBias ||
            s.texMap != maps[i] || s.texCoord != coords[i] || s.texSwap != 0xe4 ||
            s.rasSwap != 0xe4 || s.rasChan != (i == 2 ? 0 : 7)) return false;
    }
    return true;
}

// The color term read from TEV register 0 is uniform only for an
// unfolded key. ScalarShape also excludes wrap and vertex substitutions.
inline bool NeutralAdd(const int reg[4], const int tint[4]) {
    return static_cast<unsigned>(reg[0]) <= 255 && reg[0] == reg[1] && reg[0] == reg[2] &&
           static_cast<unsigned>(reg[3]) <= 255 &&
           static_cast<unsigned>(tint[0] | tint[1] | tint[2]) <= 255;
}
} // namespace vgx::water
