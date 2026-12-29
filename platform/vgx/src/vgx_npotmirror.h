// GXV_NPOT_MIRROR (default 1; 0 = before): a texture that is MIRRORED along a power-of-two side while its other side is not a power of two.
// The GX wraps each axis on its own (a mirror or a repeat needs a power of two on THAT axis only), so half an emblem of, say, 128 x 120 with
// S = mirror, T = clamp is legal there and is how a symmetric picture is stored. The Vita's GPU mirrors swizzled textures only, and those have
// two power-of-two sides, so the port clamped BOTH axes of every such texture: the second half then repeats the last column of the first.
// Here: the odd side, which is only ever clamped, is resampled to a power of two at the upload (linear, texel centres kept, so the texture
// coordinates stay as they are) and the texture goes the ordinary swizzled way with its mirror. No shader and no draw changes.
// GXV_NPOT_WRAP (default 1; 0 = 3.2.4): the same for a texture that is REPEATED along its power-of-two side (a strip of 64 x 160, S = repeat): it was clamped on both
// axes too, so everything past its first tile showed the last column smeared. (Mario Party 5 and Melee HD fixed theirs the same way.) Memory: the odd side goes to the NEXT
// power of two, under twice the bytes; a texture that would take more than kMaxTexels stays clamped.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace vgx::npotmirror {

inline bool Pow2(uint32_t v) { return v && !(v & (v - 1u)); }
constexpr uint32_t kMaxSide = 1024, kMinSide = 8; // (what vgx_backend_gl.cpp TexSwizzleUpload stores swizzled)
constexpr uint32_t kMaxTexels = 1u << 18;         // (GXV_NPOT_WRAP: 1 MiB as RGBA8)

// The side `n` is resampled to: the first power of two at or over 1.5 n (a linear picture of a linear picture: the finer grid keeps the edges), at most kMaxSide.
inline uint32_t Side(uint32_t n) {
    uint32_t p = kMinSide;
    while (p < n) p <<= 1;
    if (p < n + n / 2 && p * 2 <= kMaxSide) p <<= 1;
    return p;
}

// The same for a repeat: the first power of two at or over n.
inline uint32_t SideNext(uint32_t n) {
    uint32_t p = kMinSide;
    while (p < n) p <<= 1;
    return p;
}

// Exactly one side a power of two, that one mirrored, and the sizes the swizzled path takes.
inline bool Wanted(uint32_t w, uint32_t h, bool mirrorS, bool mirrorT) {
    if (w < kMinSide || h < kMinSide || w > kMaxSide || h > kMaxSide || Pow2(w) == Pow2(h)) return false;
    return Pow2(w) ? mirrorS : mirrorT;
}
// ... that one repeated, and the memory cap.
inline bool WantedRepeat(uint32_t w, uint32_t h, bool repeatS, bool repeatT) {
    return Wanted(w, h, repeatS, repeatT) && (Pow2(w) ? w * SideNext(h) : SideNext(w) * h) <= kMaxTexels;
}

// One level of `bpp` 8-bit channels, tightly packed: the side that is not a power of two resampled, clamped at its ends.
// `next`: to the next power of two (a repeat), else to Side()'s finer one (a mirror).
inline void Resample(const std::vector<uint8_t>& in, uint32_t w, uint32_t h, uint32_t bpp, std::vector<uint8_t>& out, uint32_t& ow, uint32_t& oh, bool next = false) {
    const bool rows = Pow2(w); // (the height is the odd side)
    ow = rows ? w : next ? SideNext(w) : Side(w);
    oh = rows ? next ? SideNext(h) : Side(h) : h;
    out.resize(static_cast<size_t>(ow) * oh * bpp);
    const uint32_t from = rows ? h : w, to = rows ? oh : ow;
    // the texel centre (j + 0.5) / to in the source, in 1/256 texel: ((2 j + 1) from - to) / (2 to)
    struct At { uint32_t a, b, f; };
    const auto at = [from, to](uint32_t j) {
        const int64_t num = static_cast<int64_t>(2u * j + 1u) * from - to;
        const int64_t s = num <= 0 ? 0 : (num * 128 + to / 2) / to;
        const uint32_t a = static_cast<uint32_t>(s >> 8);
        return a >= from - 1u ? At{from - 1u, from - 1u, 0u} : At{a, a + 1u, static_cast<uint32_t>(s & 255)};
    };
    if (rows) {
        const size_t row = static_cast<size_t>(w) * bpp;
        for (uint32_t j = 0; j < to; ++j) {
            const At t = at(j);
            const uint8_t *pa = in.data() + t.a * row, *pb = in.data() + t.b * row;
            uint8_t* d = out.data() + j * row;
            const uint32_t f = t.f, g = 256u - f;
            if (!f) { std::memcpy(d, pa, row); continue; }
            size_t i = 0;
            for (; i + 4 <= row; i += 4) { // (four bytes at once, two to a word: each sum is under 65536)
                uint32_t x, y;
                std::memcpy(&x, pa + i, 4);
                std::memcpy(&y, pb + i, 4);
                const uint32_t lo = (x & 0x00FF00FFu) * g + (y & 0x00FF00FFu) * f + 0x00800080u, hi = ((x >> 8) & 0x00FF00FFu) * g + ((y >> 8) & 0x00FF00FFu) * f + 0x00800080u;
                x = ((lo >> 8) & 0x00FF00FFu) | (hi & 0xFF00FF00u);
                std::memcpy(d + i, &x, 4);
            }
            for (; i < row; ++i) d[i] = static_cast<uint8_t>((pa[i] * g + pb[i] * f + 128u) >> 8);
        }
    } else {
        std::vector<At> cols(to); // (a row at a time: a column at a time misses the cache at every texel)
        for (uint32_t j = 0; j < to; ++j) cols[j] = at(j);
        for (uint32_t y = 0; y < h; ++y) {
            const uint8_t* src = in.data() + static_cast<size_t>(y) * w * bpp;
            uint8_t* d = out.data() + static_cast<size_t>(y) * ow * bpp;
            for (const At& t : cols)
                for (uint32_t c = 0; c < bpp; ++c) *d++ = static_cast<uint8_t>((src[t.a * bpp + c] * (256u - t.f) + src[t.b * bpp + c] * t.f + 128u) >> 8);
        }
    }
}

// GXV_NPOT_DUMP=1 (test only): a stage of such a texture as ux0:data/smg/npot_<tag>_<w>x<h>x<bpp>.bin
inline void Dump(const char* tag, const std::vector<uint8_t>& v, uint32_t w, uint32_t h, uint32_t bpp) {
    static const bool on = [] { const char* e = std::getenv("GXV_NPOT_DUMP"); return e && *e == '1'; }();
    if (!on) return;
    char path[128];
    std::snprintf(path, sizeof path, "ux0:data/smg/npot_%s_%ux%ux%u.bin", tag, static_cast<unsigned>(w), static_cast<unsigned>(h), static_cast<unsigned>(bpp));
    if (std::FILE* f = std::fopen(path, "wb")) { std::fwrite(v.data(), 1, v.size(), f); std::fclose(f); }
}

} // namespace vgx::npotmirror
