#include "vgx_texdecode.h"
#include "vgx_cmd.h"
#include "vgx_common.h"

#include <algorithm>
#include <array>
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

namespace vgx {

namespace {
#if defined(__ARM_NEON)
// Eight grey texels as RGBA (the same value four times) / as luminance-alpha.
inline void StoreGray4(uint8_t* d, uint8x8_t v) {
    uint8x8x4_t q;
    q.val[0] = q.val[1] = q.val[2] = q.val[3] = v;
    vst4_u8(d, q);
}
inline void StoreGray2(uint8_t* d, uint8x8_t v) {
    uint8x8x2_t q;
    q.val[0] = q.val[1] = v;
    vst2_u8(d, q);
}
#endif
struct TileInfo { uint32_t tw, th, bytes; }; // tile width/height in texels, bytes per tile
TileInfo Tile(uint32_t fmt) {
    switch (fmt) {
    case 0x0: case 0x8: return {8, 8, 32};  // I4, C4
    case 0x1: case 0x2: case 0x9: return {8, 4, 32}; // I8, IA4, C8
    case 0x3: case 0x4: case 0x5: case 0xA: return {4, 4, 32}; // IA8, RGB565, RGB5A3, C14X2
    case 0x6: return {4, 4, 64};  // RGBA8
    case 0xE: return {8, 8, 32};  // CMPR
    default: return {4, 4, 32};
    }
}
inline void Put(uint8_t* d, uint32_t w, uint32_t h, uint32_t x, uint32_t y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (x >= w || y >= h) return;
    uint8_t* p = d + (static_cast<size_t>(y) * w + x) * 4;
    p[0] = r; p[1] = g; p[2] = b; p[3] = a;
}
inline void Dec565(uint16_t v, uint8_t* o) {
    const int r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
    o[0] = static_cast<uint8_t>((r << 3) | (r >> 2)); o[1] = static_cast<uint8_t>((g << 2) | (g >> 4));
    o[2] = static_cast<uint8_t>((b << 3) | (b >> 2)); o[3] = 255;
}
inline void Dec5A3(uint16_t v, uint8_t* o) {
    if (v & 0x8000) {
        const int r = (v >> 10) & 0x1F, g = (v >> 5) & 0x1F, b = v & 0x1F;
        o[0] = static_cast<uint8_t>((r << 3) | (r >> 2)); o[1] = static_cast<uint8_t>((g << 3) | (g >> 2));
        o[2] = static_cast<uint8_t>((b << 3) | (b >> 2)); o[3] = 255;
    } else {
        const int a = (v >> 12) & 0x7, r = (v >> 8) & 0xF, g = (v >> 4) & 0xF, b = v & 0xF;
        o[0] = static_cast<uint8_t>(r * 17); o[1] = static_cast<uint8_t>(g * 17); o[2] = static_cast<uint8_t>(b * 17);
        o[3] = static_cast<uint8_t>((a << 5) | (a << 2) | (a >> 1));
    }
}
inline void DecTlut(const uint8_t* tlut, uint32_t fmt, uint32_t entries, uint32_t idx, uint8_t* o) {
    if (!tlut || idx >= entries) { o[0] = o[1] = o[2] = 0; o[3] = 0; return; }
    const uint16_t v = be16(tlut + idx * 2);
    switch (fmt) {
    case 0: o[0] = o[1] = o[2] = static_cast<uint8_t>(v & 0xFF); o[3] = static_cast<uint8_t>(v >> 8); break; // IA8
    case 1: Dec565(v, o); break;
    default: Dec5A3(v, o); break;
    }
}
template <uint32_t fmt>
void DecodeLA88Tiles(const uint8_t* s, uint32_t w, uint32_t h, uint8_t* d) {
    const TileInfo t = Tile(fmt);
#if defined(__ARM_NEON)
    if constexpr (fmt != 1) {
        // Full tiles use vector stores; partial edge tiles stay bounded below.
        if (!(w & (t.tw - 1)) && !(h & (t.th - 1))) {
            const size_t stride = static_cast<size_t>(w) * 2;
            for (uint32_t ty = 0; ty < h; ty += t.th)
                for (uint32_t tx = 0; tx < w; tx += t.tw, s += t.bytes) {
                    uint8_t* row = d + static_cast<size_t>(ty) * stride + tx * 2;
                    if constexpr (fmt == 0) {
                        for (uint32_t y = 0; y < 8; y += 2) {
                            const uint8x8_t packed = vld1_u8(s + y * 4);
                            uint8x8_t hi = vshr_n_u8(packed, 4), lo = vand_u8(packed, vdup_n_u8(15));
                            hi = vorr_u8(hi, vshl_n_u8(hi, 4)); lo = vorr_u8(lo, vshl_n_u8(lo, 4));
                            const uint8x8x2_t pixels = vzip_u8(hi, lo);
                            StoreGray2(row + y * stride, pixels.val[0]);
                            StoreGray2(row + (y + 1) * stride, pixels.val[1]);
                        }
                    } else if constexpr (fmt == 2) {
                        for (uint32_t y = 0; y < 4; ++y) {
                            const uint8x8_t packed = vld1_u8(s + y * 8);
                            uint8x8x2_t pixels;
                            const uint8x8_t l = vand_u8(packed, vdup_n_u8(15)), a = vshr_n_u8(packed, 4);
                            pixels.val[0] = vorr_u8(l, vshl_n_u8(l, 4)); pixels.val[1] = vorr_u8(a, vshl_n_u8(a, 4));
                            vst2_u8(row + y * stride, pixels);
                        }
                    } else {
                        for (uint32_t y = 0; y < 4; ++y) vst1_u8(row + y * stride, vrev16_u8(vld1_u8(s + y * 8)));
                    }
                }
            return;
        }
    }
#endif
    for (uint32_t ty = 0; ty < h; ty += t.th)
        for (uint32_t tx = 0; tx < w; tx += t.tw, s += t.bytes) {
            const uint32_t rows = h - ty < t.th ? h - ty : t.th;
            const uint32_t columns = w - tx < t.tw ? w - tx : t.tw;
            for (uint32_t y = 0; y < rows; ++y) {
                uint8_t* out = d + (static_cast<size_t>(ty + y) * w + tx) * 2;
                if constexpr (fmt == 0) {
                    uint32_t x = 0;
                    for (; x + 1 < columns; x += 2, out += 4) {
                        const uint8_t packed = s[y * 4 + x / 2];
                        out[0] = out[1] = static_cast<uint8_t>((packed >> 4) * 17);
                        out[2] = out[3] = static_cast<uint8_t>((packed & 15) * 17);
                    }
                    if (x < columns) out[0] = out[1] = static_cast<uint8_t>((s[y * 4 + x / 2] >> 4) * 17);
                    continue;
                }
                for (uint32_t x = 0; x < columns; ++x, out += 2) {
                    const uint32_t p = y * t.tw + x;
                    uint8_t l, a;
                    if constexpr (fmt == 0) { l = static_cast<uint8_t>(((s[p / 2] >> ((p & 1) ? 0 : 4)) & 15) * 17); a = l; }
                    else if constexpr (fmt == 1) { l = a = s[p]; }
                    else if constexpr (fmt == 2) { l = static_cast<uint8_t>((s[p] & 15) * 17); a = static_cast<uint8_t>((s[p] >> 4) * 17); }
                    else { l = s[p * 2 + 1]; a = s[p * 2]; }
                    out[0] = l; out[1] = a;
                }
            }
        }
}
} // namespace

bool TexFormatIsCI(uint32_t fmt) { return fmt == 0x8 || fmt == 0x9 || fmt == 0xA; }

uint32_t TexLevelSize(uint32_t w, uint32_t h, uint32_t fmt) {
    const TileInfo t = Tile(fmt);
    return ((w + t.tw - 1) / t.tw) * ((h + t.th - 1) / t.th) * t.bytes;
}
uint32_t TexDataSize(uint32_t w, uint32_t h, uint32_t fmt, uint32_t levels) {
    uint32_t total = 0;
    for (uint32_t l = 0; l < levels; ++l) {
        total += TexLevelSize(w, h, fmt);
        if (w == 1 && h == 1) break;
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    return total;
}

namespace detail {
void DecodeTextureRef(const uint8_t* s, uint32_t w, uint32_t h, uint32_t fmt, const uint8_t* tlut, uint32_t tlutFmt,
                      uint32_t tlutEntries, uint8_t* d) {
    uint8_t c[4];
    switch (fmt) {
    case 0x0: // I4
        for (uint32_t ty = 0; ty < h; ty += 8)
            for (uint32_t tx = 0; tx < w; tx += 8)
                for (uint32_t y = 0; y < 8; ++y)
                    for (uint32_t x = 0; x < 8; x += 2, ++s) {
                        const uint8_t a = static_cast<uint8_t>((*s >> 4) * 17), b = static_cast<uint8_t>((*s & 0xF) * 17);
                        Put(d, w, h, tx + x, ty + y, a, a, a, a);
                        Put(d, w, h, tx + x + 1, ty + y, b, b, b, b);
                    }
        break;
    case 0x1: // I8
#if defined(__ARM_NEON)
        if (!(w & 7) && !(h & 3)) {
            // (the movies' three planes, every frame: whole tiles, one vector store per row of a tile)
            const size_t stride = static_cast<size_t>(w) * 4;
            for (uint32_t ty = 0; ty < h; ty += 4) {
                uint8_t* row = d + static_cast<size_t>(ty) * stride;
                for (uint32_t tx = 0; tx < w; tx += 8, s += 32, row += 32) {
                    const uint8x8_t r0 = vld1_u8(s), r1 = vld1_u8(s + 8), r2 = vld1_u8(s + 16), r3 = vld1_u8(s + 24);
                    StoreGray4(row, r0);
                    StoreGray4(row + stride, r1);
                    StoreGray4(row + 2 * stride, r2);
                    StoreGray4(row + 3 * stride, r3);
                }
            }
            break;
        }
#endif
        for (uint32_t ty = 0; ty < h; ty += 4)
            for (uint32_t tx = 0; tx < w; tx += 8)
                for (uint32_t y = 0; y < 4; ++y)
                    for (uint32_t x = 0; x < 8; ++x, ++s) Put(d, w, h, tx + x, ty + y, *s, *s, *s, *s);
        break;
    case 0x2: // IA4
        for (uint32_t ty = 0; ty < h; ty += 4)
            for (uint32_t tx = 0; tx < w; tx += 8)
                for (uint32_t y = 0; y < 4; ++y)
                    for (uint32_t x = 0; x < 8; ++x, ++s) {
                        const uint8_t i = static_cast<uint8_t>((*s & 0xF) * 17), a = static_cast<uint8_t>((*s >> 4) * 17);
                        Put(d, w, h, tx + x, ty + y, i, i, i, a);
                    }
        break;
    case 0x3: // IA8
        for (uint32_t ty = 0; ty < h; ty += 4)
            for (uint32_t tx = 0; tx < w; tx += 4)
                for (uint32_t y = 0; y < 4; ++y)
                    for (uint32_t x = 0; x < 4; ++x, s += 2) Put(d, w, h, tx + x, ty + y, s[1], s[1], s[1], s[0]);
        break;
    case 0x4: // RGB565
        for (uint32_t ty = 0; ty < h; ty += 4)
            for (uint32_t tx = 0; tx < w; tx += 4)
                for (uint32_t y = 0; y < 4; ++y)
                    for (uint32_t x = 0; x < 4; ++x, s += 2) {
                        Dec565(be16(s), c);
                        Put(d, w, h, tx + x, ty + y, c[0], c[1], c[2], 255);
                    }
        break;
    case 0x5: // RGB5A3
        for (uint32_t ty = 0; ty < h; ty += 4)
            for (uint32_t tx = 0; tx < w; tx += 4)
                for (uint32_t y = 0; y < 4; ++y)
                    for (uint32_t x = 0; x < 4; ++x, s += 2) {
                        Dec5A3(be16(s), c);
                        Put(d, w, h, tx + x, ty + y, c[0], c[1], c[2], c[3]);
                    }
        break;
    case 0x6: // RGBA8: 4x4 tiles, 32 bytes of AR pairs then 32 bytes of GB pairs
        for (uint32_t ty = 0; ty < h; ty += 4)
            for (uint32_t tx = 0; tx < w; tx += 4, s += 64)
                for (uint32_t y = 0; y < 4; ++y)
                    for (uint32_t x = 0; x < 4; ++x) {
                        const uint8_t* ar = s + (y * 4 + x) * 2;
                        const uint8_t* gb = ar + 32;
                        Put(d, w, h, tx + x, ty + y, ar[1], gb[0], gb[1], ar[0]);
                    }
        break;
    case 0x8: // C4
        for (uint32_t ty = 0; ty < h; ty += 8)
            for (uint32_t tx = 0; tx < w; tx += 8)
                for (uint32_t y = 0; y < 8; ++y)
                    for (uint32_t x = 0; x < 8; x += 2, ++s) {
                        DecTlut(tlut, tlutFmt, tlutEntries, *s >> 4, c);
                        Put(d, w, h, tx + x, ty + y, c[0], c[1], c[2], c[3]);
                        DecTlut(tlut, tlutFmt, tlutEntries, *s & 0xF, c);
                        Put(d, w, h, tx + x + 1, ty + y, c[0], c[1], c[2], c[3]);
                    }
        break;
    case 0x9: // C8
        for (uint32_t ty = 0; ty < h; ty += 4)
            for (uint32_t tx = 0; tx < w; tx += 8)
                for (uint32_t y = 0; y < 4; ++y)
                    for (uint32_t x = 0; x < 8; ++x, ++s) {
                        DecTlut(tlut, tlutFmt, tlutEntries, *s, c);
                        Put(d, w, h, tx + x, ty + y, c[0], c[1], c[2], c[3]);
                    }
        break;
    case 0xA: // C14X2
        for (uint32_t ty = 0; ty < h; ty += 4)
            for (uint32_t tx = 0; tx < w; tx += 4)
                for (uint32_t y = 0; y < 4; ++y)
                    for (uint32_t x = 0; x < 4; ++x, s += 2) {
                        DecTlut(tlut, tlutFmt, tlutEntries, be16(s) & 0x3FFF, c);
                        Put(d, w, h, tx + x, ty + y, c[0], c[1], c[2], c[3]);
                    }
        break;
    case 0xE: // CMPR: 8x8 tiles of four DXT1 blocks
        for (uint32_t ty = 0; ty < h; ty += 8)
            for (uint32_t tx = 0; tx < w; tx += 8)
                for (uint32_t sub = 0; sub < 4; ++sub, s += 8) {
                    const uint32_t bx = tx + (sub & 1) * 4, by = ty + (sub >> 1) * 4;
                    const uint16_t c0 = be16(s), c1 = be16(s + 2);
                    uint8_t pal[4][4];
                    Dec565(c0, pal[0]);
                    Dec565(c1, pal[1]);
                    if (c0 > c1) {
                        for (int k = 0; k < 3; ++k) {
                            pal[2][k] = static_cast<uint8_t>((pal[0][k] * 5 + pal[1][k] * 3) >> 3);
                            pal[3][k] = static_cast<uint8_t>((pal[1][k] * 5 + pal[0][k] * 3) >> 3);
                        }
                        pal[2][3] = pal[3][3] = 255;
                    } else {
                        for (int k = 0; k < 3; ++k) pal[2][k] = pal[3][k] = static_cast<uint8_t>((pal[0][k] + pal[1][k]) >> 1);
                        pal[2][3] = 255;
                        pal[3][3] = 0;
                    }
                    for (uint32_t y = 0; y < 4; ++y) {
                        const uint8_t rowBits = s[4 + y];
                        for (uint32_t x = 0; x < 4; ++x) {
                            const uint8_t* q = pal[(rowBits >> (6 - x * 2)) & 3];
                            Put(d, w, h, bx + x, by + y, q[0], q[1], q[2], q[3]);
                        }
                    }
                }
        break;
    default:
        for (uint32_t i = 0; i < w * h; ++i) { d[i * 4] = 255; d[i * 4 + 1] = 0; d[i * 4 + 2] = 255; d[i * 4 + 3] = 255; }
        break;
    }
}

} // namespace detail

// GXV_TEXDEC_FAST (default 1; 0 = DecodeTextureRef only): the same texels, written a whole row of a tile at a time. The reference
// path above places every texel through Put (a bounds test and four byte stores) and decodes a palette entry again for every
// texel; on the console that is where the front end's "texture decode" time of a stage arrival goes (r49: 94 ms in the 5 s of
// the lit Observatory's arrival). The fast path takes levels made of whole tiles only (every level of 8x8 and up in the formats
// of 4-texel tiles; partial edge tiles stay with the reference) and gives byte-identical output (tests/vgx_texdecode_fast.cpp
// compares the two over every format, random texels and palettes, and odd sizes).
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
namespace {
// One RGBA8 texel as the 32-bit word whose little-endian bytes are R, G, B, A.
inline uint32_t Px(uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return r | (g << 8) | (b << 16) | (a << 24); }
inline void St(uint8_t* d, uint32_t v) { std::memcpy(d, &v, 4); }
inline uint32_t Px565(uint32_t v) {
    const uint32_t r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
    return Px((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2), 255);
}
inline uint32_t Px5A3(uint32_t v) {
    if (v & 0x8000) {
        const uint32_t r = (v >> 10) & 0x1F, g = (v >> 5) & 0x1F, b = v & 0x1F;
        return Px((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2), 255);
    }
    const uint32_t a = (v >> 12) & 0x7, r = (v >> 8) & 0xF, g = (v >> 4) & 0xF, b = v & 0xF;
    return Px(r * 17, g * 17, b * 17, ((a << 5) | (a << 2) | (a >> 1)) & 0xFF);
}
inline uint32_t PxTlut(const uint8_t* tlut, uint32_t fmt, uint32_t entries, uint32_t idx) {
    uint8_t c[4];
    DecTlut(tlut, fmt, entries, idx, c);
    return Px(c[0], c[1], c[2], c[3]);
}
// Whole tiles of tw x th texels: `row(src, y, out)` writes texel row y of the tile at src to out (tw texels).
template <uint32_t tw, uint32_t th, uint32_t bytes, typename Row>
inline void Tiles(const uint8_t* s, uint32_t w, uint32_t h, uint8_t* d, Row row) {
    const size_t stride = static_cast<size_t>(w) * 4;
    for (uint32_t ty = 0; ty < h; ty += th) {
        uint8_t* band = d + static_cast<size_t>(ty) * stride;
        for (uint32_t tx = 0; tx < w; tx += tw, s += bytes)
            for (uint32_t y = 0; y < th; ++y) row(s, y, band + y * stride + tx * 4);
    }
}
} // namespace

namespace detail {
bool DecodeTextureFast(const uint8_t* s, uint32_t w, uint32_t h, uint32_t fmt, const uint8_t* tlut, uint32_t tlutFmt,
                       uint32_t tlutEntries, uint8_t* d) {
    if (!w || !h) return false;
    const TileInfo t = Tile(fmt);
    if ((w % t.tw) || (h % t.th)) return false; // (a partial tile: the reference's bounded writes)
    switch (fmt) {
    case 0x0: // I4
#if defined(__ARM_NEON)
    {
        const size_t stride = static_cast<size_t>(w) * 4;
        for (uint32_t ty = 0; ty < h; ty += 8) {
            uint8_t* band = d + static_cast<size_t>(ty) * stride;
            for (uint32_t tx = 0; tx < w; tx += 8, s += 32) {
                uint8_t* row = band + static_cast<size_t>(tx) * 4;
                for (uint32_t y = 0; y < 8; y += 2) {
                    const uint8x8_t packed = vld1_u8(s + y * 4);
                    uint8x8_t hi = vshr_n_u8(packed, 4), lo = vand_u8(packed, vdup_n_u8(15));
                    hi = vorr_u8(hi, vshl_n_u8(hi, 4));
                    lo = vorr_u8(lo, vshl_n_u8(lo, 4));
                    const uint8x8x2_t pixels = vzip_u8(hi, lo);
                    StoreGray4(row + static_cast<size_t>(y) * stride, pixels.val[0]);
                    StoreGray4(row + static_cast<size_t>(y + 1) * stride, pixels.val[1]);
                }
            }
        }
        return true;
    }
#else
        Tiles<8, 8, 32>(s, w, h, d, [](const uint8_t* p, uint32_t y, uint8_t* o) {
            for (uint32_t x = 0; x < 4; ++x) {
                const uint32_t b = p[y * 4 + x], hi = (b >> 4) * 17u, lo = (b & 0xF) * 17u;
                St(o + x * 8, hi * 0x01010101u);
                St(o + x * 8 + 4, lo * 0x01010101u);
            }
        });
        return true;
#endif
    case 0x1: // I8 (the reference has NEON for this one)
#if defined(__ARM_NEON)
        return false;
#else
        Tiles<8, 4, 32>(s, w, h, d, [](const uint8_t* p, uint32_t y, uint8_t* o) {
            for (uint32_t x = 0; x < 8; ++x) St(o + x * 4, p[y * 8 + x] * 0x01010101u);
        });
        return true;
#endif
    case 0x2: // IA4
#if defined(__ARM_NEON)
    {
        const size_t stride = static_cast<size_t>(w) * 4;
        for (uint32_t ty = 0; ty < h; ty += 4) {
            uint8_t* band = d + static_cast<size_t>(ty) * stride;
            for (uint32_t tx = 0; tx < w; tx += 8, s += 32) {
                uint8_t* row = band + static_cast<size_t>(tx) * 4;
                for (uint32_t y = 0; y < 4; ++y) {
                    const uint8x8_t packed = vld1_u8(s + y * 8);
                    const uint8x8_t l = vand_u8(packed, vdup_n_u8(15)), a = vshr_n_u8(packed, 4);
                    uint8x8x4_t q;
                    q.val[0] = q.val[1] = q.val[2] = vorr_u8(l, vshl_n_u8(l, 4));
                    q.val[3] = vorr_u8(a, vshl_n_u8(a, 4));
                    vst4_u8(row + static_cast<size_t>(y) * stride, q);
                }
            }
        }
        return true;
    }
#else
        Tiles<8, 4, 32>(s, w, h, d, [](const uint8_t* p, uint32_t y, uint8_t* o) {
            for (uint32_t x = 0; x < 8; ++x) {
                const uint32_t b = p[y * 8 + x], i = (b & 0xF) * 17u, a = (b >> 4) * 17u;
                St(o + x * 4, Px(i, i, i, a));
            }
        });
        return true;
#endif
    case 0x3: // IA8
#if defined(__ARM_NEON)
    {
        const size_t stride = static_cast<size_t>(w) * 4;
        for (uint32_t ty = 0; ty < h; ty += 4) {
            uint8_t* band = d + static_cast<size_t>(ty) * stride;
            for (uint32_t tx = 0; tx < w; tx += 4, s += 32) {
                uint8_t* row = band + static_cast<size_t>(tx) * 4;
                const uint8x16x2_t ai = vld2q_u8(s);
                const uint8x16x2_t ii = vzipq_u8(ai.val[1], ai.val[1]);
                const uint8x16x2_t ia = vzipq_u8(ai.val[1], ai.val[0]);
                const uint16x8x2_t lo = vzipq_u16(vreinterpretq_u16_u8(ii.val[0]), vreinterpretq_u16_u8(ia.val[0]));
                const uint16x8x2_t hi = vzipq_u16(vreinterpretq_u16_u8(ii.val[1]), vreinterpretq_u16_u8(ia.val[1]));
                vst1q_u8(row, vreinterpretq_u8_u16(lo.val[0]));
                vst1q_u8(row + stride, vreinterpretq_u8_u16(lo.val[1]));
                vst1q_u8(row + 2 * stride, vreinterpretq_u8_u16(hi.val[0]));
                vst1q_u8(row + 3 * stride, vreinterpretq_u8_u16(hi.val[1]));
            }
        }
        return true;
    }
#else
        Tiles<4, 4, 32>(s, w, h, d, [](const uint8_t* p, uint32_t y, uint8_t* o) {
            for (uint32_t x = 0; x < 4; ++x) {
                const uint8_t* q = p + (y * 4 + x) * 2;
                St(o + x * 4, Px(q[1], q[1], q[1], q[0]));
            }
        });
        return true;
#endif
    case 0x4: // RGB565
        Tiles<4, 4, 32>(s, w, h, d, [](const uint8_t* p, uint32_t y, uint8_t* o) {
            for (uint32_t x = 0; x < 4; ++x) St(o + x * 4, Px565(be16(p + (y * 4 + x) * 2)));
        });
        return true;
    case 0x5: // RGB5A3
        Tiles<4, 4, 32>(s, w, h, d, [](const uint8_t* p, uint32_t y, uint8_t* o) {
            for (uint32_t x = 0; x < 4; ++x) St(o + x * 4, Px5A3(be16(p + (y * 4 + x) * 2)));
        });
        return true;
    case 0x6: // RGBA8
#if defined(__ARM_NEON)
    {
        const size_t stride = static_cast<size_t>(w) * 4;
        for (uint32_t ty = 0; ty < h; ty += 4) {
            uint8_t* band = d + static_cast<size_t>(ty) * stride;
            for (uint32_t tx = 0; tx < w; tx += 4, s += 64) {
                uint8_t* row = band + static_cast<size_t>(tx) * 4;
                const uint8x16x2_t ar = vld2q_u8(s);
                const uint8x16x2_t gb = vld2q_u8(s + 32);
                const uint8x16x2_t rg = vzipq_u8(ar.val[1], gb.val[0]);
                const uint8x16x2_t ba = vzipq_u8(gb.val[1], ar.val[0]);
                const uint16x8x2_t lo = vzipq_u16(vreinterpretq_u16_u8(rg.val[0]), vreinterpretq_u16_u8(ba.val[0]));
                const uint16x8x2_t hi = vzipq_u16(vreinterpretq_u16_u8(rg.val[1]), vreinterpretq_u16_u8(ba.val[1]));
                vst1q_u8(row, vreinterpretq_u8_u16(lo.val[0]));
                vst1q_u8(row + stride, vreinterpretq_u8_u16(lo.val[1]));
                vst1q_u8(row + 2 * stride, vreinterpretq_u8_u16(hi.val[0]));
                vst1q_u8(row + 3 * stride, vreinterpretq_u8_u16(hi.val[1]));
            }
        }
        return true;
    }
#else
        Tiles<4, 4, 64>(s, w, h, d, [](const uint8_t* p, uint32_t y, uint8_t* o) {
            for (uint32_t x = 0; x < 4; ++x) {
                const uint8_t* ar = p + (y * 4 + x) * 2;
                const uint8_t* gb = ar + 32;
                St(o + x * 4, Px(ar[1], gb[0], gb[1], ar[0]));
            }
        });
        return true;
#endif
    case 0x8: { // C4: the 16 entries decoded once
        uint32_t pal[16];
        for (uint32_t i = 0; i < 16; ++i) pal[i] = PxTlut(tlut, tlutFmt, tlutEntries, i);
        Tiles<8, 8, 32>(s, w, h, d, [&pal](const uint8_t* p, uint32_t y, uint8_t* o) {
            for (uint32_t x = 0; x < 4; ++x) {
                const uint32_t b = p[y * 4 + x];
                St(o + x * 8, pal[b >> 4]);
                St(o + x * 8 + 4, pal[b & 0xF]);
            }
        });
        return true;
    }
    case 0x9: { // C8: the 256 entries decoded once (when the level has at least as many texels; else per texel)
        if (static_cast<uint64_t>(w) * h < 256) {
            Tiles<8, 4, 32>(s, w, h, d, [&](const uint8_t* p, uint32_t y, uint8_t* o) {
                for (uint32_t x = 0; x < 8; ++x) St(o + x * 4, PxTlut(tlut, tlutFmt, tlutEntries, p[y * 8 + x]));
            });
            return true;
        }
        uint32_t pal[256];
        for (uint32_t i = 0; i < 256; ++i) pal[i] = PxTlut(tlut, tlutFmt, tlutEntries, i);
        Tiles<8, 4, 32>(s, w, h, d, [&pal](const uint8_t* p, uint32_t y, uint8_t* o) {
            for (uint32_t x = 0; x < 8; ++x) St(o + x * 4, pal[p[y * 8 + x]]);
        });
        return true;
    }
    case 0xA: // C14X2 (16384 possible entries: decoded per texel)
        Tiles<4, 4, 32>(s, w, h, d, [&](const uint8_t* p, uint32_t y, uint8_t* o) {
            for (uint32_t x = 0; x < 4; ++x) St(o + x * 4, PxTlut(tlut, tlutFmt, tlutEntries, be16(p + (y * 4 + x) * 2) & 0x3FFFu));
        });
        return true;
    case 0xE: { // CMPR: 8x8 tiles of four 4x4 blocks
        const size_t stride = static_cast<size_t>(w) * 4;
        for (uint32_t ty = 0; ty < h; ty += 8)
            for (uint32_t tx = 0; tx < w; tx += 8)
                for (uint32_t sub = 0; sub < 4; ++sub, s += 8) {
                    const uint32_t bx = tx + (sub & 1) * 4, by = ty + (sub >> 1) * 4;
                    const uint16_t c0 = be16(s), c1 = be16(s + 2);
                    uint8_t p0[4], p1[4];
                    Dec565(c0, p0);
                    Dec565(c1, p1);
                    uint32_t pal[4];
                    pal[0] = Px(p0[0], p0[1], p0[2], 255);
                    pal[1] = Px(p1[0], p1[1], p1[2], 255);
                    if (c0 > c1) {
                        pal[2] = Px(((p0[0] * 5 + p1[0] * 3) >> 3) & 0xFF, ((p0[1] * 5 + p1[1] * 3) >> 3) & 0xFF, ((p0[2] * 5 + p1[2] * 3) >> 3) & 0xFF, 255);
                        pal[3] = Px(((p1[0] * 5 + p0[0] * 3) >> 3) & 0xFF, ((p1[1] * 5 + p0[1] * 3) >> 3) & 0xFF, ((p1[2] * 5 + p0[2] * 3) >> 3) & 0xFF, 255);
                    } else {
                        const uint32_t r = ((p0[0] + p1[0]) >> 1) & 0xFF, g = ((p0[1] + p1[1]) >> 1) & 0xFF, b = ((p0[2] + p1[2]) >> 1) & 0xFF;
                        pal[2] = Px(r, g, b, 255);
                        pal[3] = Px(r, g, b, 0);
                    }
                    uint8_t* o = d + static_cast<size_t>(by) * stride + static_cast<size_t>(bx) * 4;
                    for (uint32_t y = 0; y < 4; ++y, o += stride) {
                        const uint32_t rowBits = s[4 + y];
                        St(o, pal[(rowBits >> 6) & 3]);
                        St(o + 4, pal[(rowBits >> 4) & 3]);
                        St(o + 8, pal[(rowBits >> 2) & 3]);
                        St(o + 12, pal[rowBits & 3]);
                    }
                }
        return true;
    }
    default:
        return false;
    }
}
} // namespace detail
#else
namespace detail {
bool DecodeTextureFast(const uint8_t*, uint32_t, uint32_t, uint32_t, const uint8_t*, uint32_t, uint32_t, uint8_t*) { return false; }
} // namespace detail
#endif

void DecodeTexture(const uint8_t* s, uint32_t w, uint32_t h, uint32_t fmt, const uint8_t* tlut, uint32_t tlutFmt,
                   uint32_t tlutEntries, uint8_t* d) {
    const bool fast = VGX_KNOB(EnvInt("GXV_TEXDEC_FAST", 1) != 0) != 0;
    if (fast && detail::DecodeTextureFast(s, w, h, fmt, tlut, tlutFmt, tlutEntries, d)) return;
    detail::DecodeTextureRef(s, w, h, fmt, tlut, tlutFmt, tlutEntries, d);
}

bool DecodeTextureLA88(const uint8_t* s, uint32_t w, uint32_t h, uint32_t fmt, uint8_t* d) {
    if (fmt > 3 || !w || !h || !s || !d) return false;
#if defined(__ARM_NEON)
    if (fmt == 1 && !(w & 7) && !(h & 3)) {
        const size_t stride = static_cast<size_t>(w) * 2;
        for (uint32_t ty = 0; ty < h; ty += 4) {
            uint8_t* row = d + static_cast<size_t>(ty) * stride;
            for (uint32_t tx = 0; tx < w; tx += 8, s += 32, row += 16) {
                for (int r = 0; r < 4; ++r) {
                    const uint8x8_t v = vld1_u8(s + r * 8);
                    StoreGray2(row + r * stride, v);
                }
            }
        }
        return true;
    }
#endif
    switch (fmt) {
    case 0: DecodeLA88Tiles<0>(s, w, h, d); break;
    case 1: DecodeLA88Tiles<1>(s, w, h, d); break;
    case 2: DecodeLA88Tiles<2>(s, w, h, d); break;
    case 3: DecodeLA88Tiles<3>(s, w, h, d); break;
    }
    return true;
}

bool DecodeTextureI8(const uint8_t* s, uint32_t w, uint32_t h, uint32_t fmt, uint8_t* d) {
    if (fmt > 1 || !w || !h || !s || !d) return false;
    if (fmt == 1) {
        // GX I8: 8x4 tiles, 32 bytes/tile (1 byte/texel). Whole tiles are direct 8-byte row copies.
        if (!(w & 7u) && !(h & 3u)) {
            for (uint32_t ty = 0; ty < h; ty += 4)
                for (uint32_t tx = 0; tx < w; tx += 8, s += 32) {
                    uint8_t* row = d + static_cast<size_t>(ty) * w + tx;
                    for (uint32_t y = 0; y < 4; ++y) std::memcpy(row + static_cast<size_t>(y) * w, s + y * 8, 8);
                }
            return true;
        }
        for (uint32_t ty = 0; ty < h; ty += 4)
            for (uint32_t tx = 0; tx < w; tx += 8, s += 32) {
                const uint32_t rows = h - ty < 4u ? h - ty : 4u;
                const uint32_t cols = w - tx < 8u ? w - tx : 8u;
                for (uint32_t y = 0; y < rows; ++y)
                    std::memcpy(d + static_cast<size_t>(ty + y) * w + tx, s + y * 8, cols);
            }
        return true;
    }
    // GX I4: 8x8 tiles, 32 bytes/tile (4 bytes/row, high nibble first, * 17).
#if defined(__ARM_NEON)
    if (!(w & 7u) && !(h & 7u)) {
        for (uint32_t ty = 0; ty < h; ty += 8)
            for (uint32_t tx = 0; tx < w; tx += 8, s += 32) {
                uint8_t* row = d + static_cast<size_t>(ty) * w + tx;
                for (uint32_t y = 0; y < 8; y += 2) {
                    const uint8x8_t packed = vld1_u8(s + y * 4);
                    uint8x8_t hi = vshr_n_u8(packed, 4), lo = vand_u8(packed, vdup_n_u8(15));
                    hi = vorr_u8(hi, vshl_n_u8(hi, 4));
                    lo = vorr_u8(lo, vshl_n_u8(lo, 4));
                    const uint8x8x2_t pixels = vzip_u8(hi, lo);
                    vst1_u8(row + static_cast<size_t>(y) * w, pixels.val[0]);
                    vst1_u8(row + static_cast<size_t>(y + 1) * w, pixels.val[1]);
                }
            }
        return true;
    }
#endif
    for (uint32_t ty = 0; ty < h; ty += 8)
        for (uint32_t tx = 0; tx < w; tx += 8, s += 32) {
            const uint32_t rows = h - ty < 8u ? h - ty : 8u;
            const uint32_t cols = w - tx < 8u ? w - tx : 8u;
            for (uint32_t y = 0; y < rows; ++y) {
                uint8_t* out = d + static_cast<size_t>(ty + y) * w + tx;
                uint32_t x = 0;
                for (; x + 1 < cols; x += 2, out += 2) {
                    const uint8_t packed = s[y * 4 + x / 2];
                    out[0] = static_cast<uint8_t>((packed >> 4) * 17);
                    out[1] = static_cast<uint8_t>((packed & 15) * 17);
                }
                if (x < cols) out[0] = static_cast<uint8_t>((s[y * 4 + x / 2] >> 4) * 17);
            }
        }
    return true;
}

bool CmprToDxt1(const uint8_t* s, uint32_t w, uint32_t h, uint8_t* d, bool allowTransparent) {
    const uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4; // DXT1 blocks
    const uint32_t tw = (w + 7) / 8;                   // CMPR tiles per row
#if defined(__ARM_NEON)
    const uint8x16_t kEpMask = vreinterpretq_u8_u64(vcombine_u64(vcreate_u64(0x00000000FFFFFFFFull), vcreate_u64(0x00000000FFFFFFFFull)));
    const uint8x16_t kMask33 = vdupq_n_u8(0x33u);
    const uint8x16_t kMaskCC = vdupq_n_u8(0xCCu);
    const uint8x16_t kMask55 = vdupq_n_u8(0x55u);
#endif
    for (uint32_t by = 0; by < bh; ++by) {
        uint32_t bx = 0;
#if defined(__ARM_NEON)
        for (; bx + 1 < bw; bx += 2, d += 16) {
            const uint8_t* b = s + ((static_cast<size_t>(by >> 1) * tw + (bx >> 1)) * 4 + (by & 1) * 2) * 8;
            const uint8x16_t in = vld1q_u8(b);
            if (!allowTransparent) {
                const uint8x16_t trans = vandq_u8(vandq_u8(in, vshrq_n_u8(in, 1)), kMask55);
                const uint32x4_t tv = vreinterpretq_u32_u8(trans);
                if (vgetq_lane_u32(tv, 1) && be16(b) <= be16(b + 2)) return false;
                if (vgetq_lane_u32(tv, 3) && be16(b + 8) <= be16(b + 10)) return false;
            }
            const uint8x16_t swapped = vrev16q_u8(in);
            const uint8x16_t nib = vorrq_u8(vshlq_n_u8(in, 4), vshrq_n_u8(in, 4));
            const uint8x16_t rev = vorrq_u8(vshlq_n_u8(vandq_u8(nib, kMask33), 2), vshrq_n_u8(vandq_u8(nib, kMaskCC), 2));
            vst1q_u8(d, vbslq_u8(kEpMask, swapped, rev));
        }
#endif
        for (; bx < bw; ++bx, d += 8) {
            const uint8_t* b = s + ((static_cast<size_t>(by >> 1) * tw + (bx >> 1)) * 4 + (by & 1) * 2 + (bx & 1)) * 8;
            const uint32_t c0 = be16(b), c1 = be16(b + 2);
            d[0] = b[1]; d[1] = b[0]; d[2] = b[3]; d[3] = b[2];
            for (int y = 0; y < 4; ++y) {
                // GX puts the leftmost texel in the top two bits, DXT1 in the bottom two.
                const uint32_t r = b[4 + y];
                if (!allowTransparent && c0 <= c1 && ((r & (r >> 1)) & 0x55u)) return false; // entry 3 of a three-colour block
                d[4 + y] = static_cast<uint8_t>(((r & 0x03u) << 6) | ((r & 0x0Cu) << 2) | ((r & 0x30u) >> 2) | ((r & 0xC0u) >> 6));
            }
        }
    }
    return true;
}

// GXV_CMPRA (see the header; the Strikers port's CmprToDxt5, unchanged)
void CmprToDxt5(const uint8_t* s, uint32_t w, uint32_t h, uint8_t* d) {
    const uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4; // blocks
    const uint32_t tw = (w + 7) / 8;                   // CMPR tiles per row
    for (uint32_t by = 0; by < bh; ++by)
        for (uint32_t bx = 0; bx < bw; ++bx, d += 16) {
            const uint8_t* b = s + ((static_cast<size_t>(by >> 1) * tw + (bx >> 1)) * 4 + (by & 1) * 2 + (bx & 1)) * 8;
            const uint32_t c0 = be16(b), c1 = be16(b + 2);
            const bool three = c0 <= c1;
            // The colour block of DXT5 always has four colours, and the larger endpoint goes first so that no decoder can take it for a three-colour block.
            const uint32_t e0 = three ? c1 : c0, e1 = three ? c0 : c1;
            d[8] = static_cast<uint8_t>(e0); d[9] = static_cast<uint8_t>(e0 >> 8);
            d[10] = static_cast<uint8_t>(e1); d[11] = static_cast<uint8_t>(e1 >> 8);
            uint64_t alpha = 0; // 3-bit indices, first texel lowest: 0 = 255, 1 = 0
            for (uint32_t y = 0; y < 4; ++y) {
                const uint32_t r = b[4 + y];
                uint32_t row = 0;
                for (uint32_t x = 0; x < 4; ++x) {
                    uint32_t i = (r >> (6 - x * 2)) & 3u; // GX: the leftmost texel in the top two bits
                    if (three) {
                        if (i == 3) alpha |= 1ull << ((y * 4 + x) * 3);
                        if (c0 == c1) i = 0; // (one colour: no decoder can get this block wrong)
                        else i = i < 2 ? (i ^ 1u) : (((bx * 4 + x + by * 4 + y) & 1u) ? 3u : 2u); // (the endpoints changed places; the middle colour: see the header)
                    }
                    row |= i << (x * 2);
                }
                d[12 + y] = static_cast<uint8_t>(row);
            }
            d[0] = 255; d[1] = 0;
            for (int k = 0; k < 6; ++k) d[2 + k] = static_cast<uint8_t>(alpha >> (k * 8));
        }
}

// GXV_TEX16 (see the header; the Strikers port's Rgba16Format / PackRgba16, unchanged)
uint8_t Rgba16Format(const std::vector<std::vector<uint8_t>>& levels, bool allow5551) {
    enum : uint32_t { F565 = 1, F5551 = 2, F4444 = 4 };
    const auto rep5 = [](uint32_t v) { return ((v >> 3) << 3 | v >> 5) == v; };
    const auto rep6 = [](uint32_t v) { return ((v >> 2) << 2 | v >> 6) == v; };
    const auto rep4 = [](uint32_t v) { return (v >> 4) == (v & 15u); };
    uint32_t can = F565 | (allow5551 ? F5551 : 0u) | F4444;
    for (const std::vector<uint8_t>& lv : levels) {
        for (size_t i = 0; can && i + 4 <= lv.size(); i += 4) {
            const uint32_t r = lv[i], g = lv[i + 1], b = lv[i + 2], a = lv[i + 3];
            const bool c5 = rep5(r) && rep5(b);
            if (!(c5 && rep6(g) && a == 255)) can &= ~static_cast<uint32_t>(F565);
            if (!(c5 && rep5(g) && (a == 0 || a == 255))) can &= ~static_cast<uint32_t>(F5551);
            if (!(rep4(r) && rep4(g) && rep4(b) && rep4(a))) can &= ~static_cast<uint32_t>(F4444);
        }
        if (!can) return 0;
    }
    return (can & F565) ? TF_RGB565 : (can & F5551) ? TF_RGBA5551 : (can & F4444) ? TF_RGBA4444 : 0;
}

void PackRgba16(std::vector<uint8_t>& lv, uint8_t format) {
    const size_t n = lv.size() / 4;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t r = lv[i * 4], g = lv[i * 4 + 1], b = lv[i * 4 + 2], a = lv[i * 4 + 3];
        uint32_t v;
        if (format == TF_RGB565) v = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3;
        else if (format == TF_RGBA5551) v = (r >> 3) << 11 | (g >> 3) << 6 | (b >> 3) << 1 | a >> 7;
        else v = (r >> 4) << 12 | (g >> 4) << 8 | (b >> 4) << 4 | a >> 4;
        lv[i * 2] = static_cast<uint8_t>(v);
        lv[i * 2 + 1] = static_cast<uint8_t>(v >> 8);
    }
    lv.resize(n * 2);
}

void EncodeDxt1(const uint8_t* rgba, uint32_t w, uint32_t h, uint8_t* d) {
    const uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4;
#if (defined(__ARM_NEON) || defined(__ARM_NEON__)) && !defined(VGX_NO_NEON)
    const size_t rowBytes = static_cast<size_t>(w) * 4;
    static constexpr uint32_t kBits1[4] = {1u << 0, 1u << 2, 1u << 4, 1u << 6};
    static constexpr uint32_t kBits2[4] = {2u << 0, 2u << 2, 2u << 4, 2u << 6};
    static constexpr uint32_t kBits3[4] = {3u << 0, 3u << 2, 3u << 4, 3u << 6};
    const uint32x4_t vBits1 = vld1q_u32(kBits1);
    const uint32x4_t vBits2 = vld1q_u32(kBits2);
    const uint32x4_t vBits3 = vld1q_u32(kBits3);
    const auto hmin_u8 = [](uint8x16_t v) -> int {
        uint8x8_t m = vmin_u8(vget_low_u8(v), vget_high_u8(v));
        m = vpmin_u8(m, m);
        m = vpmin_u8(m, m);
        m = vpmin_u8(m, m);
        return vget_lane_u8(m, 0);
    };
    const auto hmax_u8 = [](uint8x16_t v) -> int {
        uint8x8_t m = vmax_u8(vget_low_u8(v), vget_high_u8(v));
        m = vpmax_u8(m, m);
        m = vpmax_u8(m, m);
        m = vpmax_u8(m, m);
        return vget_lane_u8(m, 0);
    };
#endif
    for (uint32_t by = 0; by < bh; ++by)
        for (uint32_t bx = 0; bx < bw; ++bx, d += 8) {
#if (defined(__ARM_NEON) || defined(__ARM_NEON__)) && !defined(VGX_NO_NEON)
            if (bx * 4 + 4 <= w && by * 4 + 4 <= h) {
                alignas(16) uint8_t blk[64];
                const uint8_t* src = rgba + (static_cast<size_t>(by) * 4 * w + static_cast<size_t>(bx) * 4) * 4;
                vst1q_u8(blk + 0, vld1q_u8(src));
                vst1q_u8(blk + 16, vld1q_u8(src + rowBytes));
                vst1q_u8(blk + 32, vld1q_u8(src + rowBytes * 2));
                vst1q_u8(blk + 48, vld1q_u8(src + rowBytes * 3));
                const uint8x16x4_t px4 = vld4q_u8(blk);
                const uint8x16_t R = px4.val[0], G = px4.val[1], B = px4.val[2];
                const int lo[3] = {hmin_u8(R), hmin_u8(G), hmin_u8(B)};
                const int hi[3] = {hmax_u8(R), hmax_u8(G), hmax_u8(B)};
                const auto to565 = [](const int* c) { return static_cast<uint32_t>(((c[0] >> 3) << 11) | ((c[1] >> 2) << 5) | (c[2] >> 3)); };
                uint32_t c0 = to565(hi), c1 = to565(lo);
                if (c0 < c1) { const uint32_t t = c0; c0 = c1; c1 = t; }
                d[0] = static_cast<uint8_t>(c0); d[1] = static_cast<uint8_t>(c0 >> 8);
                d[2] = static_cast<uint8_t>(c1); d[3] = static_cast<uint8_t>(c1 >> 8);
                if (c0 == c1) { d[4] = d[5] = d[6] = d[7] = 0; continue; } // (entry 0 of a three-colour block: opaque)
                uint8_t pal[4][4];
                Dec565(static_cast<uint16_t>(c0), pal[0]);
                Dec565(static_cast<uint16_t>(c1), pal[1]);
                for (int k = 0; k < 3; ++k) {
                    pal[2][k] = static_cast<uint8_t>((2 * pal[0][k] + pal[1][k] + 1) / 3);
                    pal[3][k] = static_cast<uint8_t>((pal[0][k] + 2 * pal[1][k] + 1) / 3);
                }
                const auto evalDist = [&](int e, uint32x4_t& d0, uint32x4_t& d1, uint32x4_t& d2, uint32x4_t& d3) {
                    const uint8x16_t dr = vabdq_u8(R, vdupq_n_u8(pal[e][0]));
                    const uint8x16_t dg = vabdq_u8(G, vdupq_n_u8(pal[e][1]));
                    const uint8x16_t db = vabdq_u8(B, vdupq_n_u8(pal[e][2]));
                    const uint16x8_t dr2Lo = vmull_u8(vget_low_u8(dr), vget_low_u8(dr));
                    const uint16x8_t dg2Lo = vmull_u8(vget_low_u8(dg), vget_low_u8(dg));
                    const uint16x8_t db2Lo = vmull_u8(vget_low_u8(db), vget_low_u8(db));
                    d0 = vaddw_u16(vaddl_u16(vget_low_u16(dr2Lo), vget_low_u16(dg2Lo)), vget_low_u16(db2Lo));
                    d1 = vaddw_u16(vaddl_u16(vget_high_u16(dr2Lo), vget_high_u16(dg2Lo)), vget_high_u16(db2Lo));
                    const uint16x8_t dr2Hi = vmull_u8(vget_high_u8(dr), vget_high_u8(dr));
                    const uint16x8_t dg2Hi = vmull_u8(vget_high_u8(dg), vget_high_u8(dg));
                    const uint16x8_t db2Hi = vmull_u8(vget_high_u8(db), vget_high_u8(db));
                    d2 = vaddw_u16(vaddl_u16(vget_low_u16(dr2Hi), vget_low_u16(dg2Hi)), vget_low_u16(db2Hi));
                    d3 = vaddw_u16(vaddl_u16(vget_high_u16(dr2Hi), vget_high_u16(dg2Hi)), vget_high_u16(db2Hi));
                };
                uint32x4_t bestD0, bestD1, bestD2, bestD3;
                evalDist(0, bestD0, bestD1, bestD2, bestD3);
                uint32x4_t bestB0 = vdupq_n_u32(0), bestB1 = vdupq_n_u32(0), bestB2 = vdupq_n_u32(0), bestB3 = vdupq_n_u32(0);
                const uint32x4_t bitsTab[3] = {vBits1, vBits2, vBits3};
                for (int e = 1; e < 4; ++e) {
                    uint32x4_t curD0, curD1, curD2, curD3;
                    evalDist(e, curD0, curD1, curD2, curD3);
                    const uint32x4_t bv = bitsTab[e - 1];
                    const uint32x4_t m0 = vcltq_u32(curD0, bestD0); bestD0 = vbslq_u32(m0, curD0, bestD0); bestB0 = vbslq_u32(m0, bv, bestB0);
                    const uint32x4_t m1 = vcltq_u32(curD1, bestD1); bestD1 = vbslq_u32(m1, curD1, bestD1); bestB1 = vbslq_u32(m1, bv, bestB1);
                    const uint32x4_t m2 = vcltq_u32(curD2, bestD2); bestD2 = vbslq_u32(m2, curD2, bestD2); bestB2 = vbslq_u32(m2, bv, bestB2);
                    const uint32x4_t m3 = vcltq_u32(curD3, bestD3); bestD3 = vbslq_u32(m3, curD3, bestD3); bestB3 = vbslq_u32(m3, bv, bestB3);
                }
                const uint16x8_t b01 = vcombine_u16(vmovn_u32(bestB0), vmovn_u32(bestB1));
                const uint16x8_t b23 = vcombine_u16(vmovn_u32(bestB2), vmovn_u32(bestB3));
                const uint8x16_t b0123 = vcombine_u8(vmovn_u16(b01), vmovn_u16(b23));
                const uint8x8_t p8 = vpadd_u8(vget_low_u8(b0123), vget_high_u8(b0123));
                const uint8x8_t p4 = vpadd_u8(p8, p8);
                const uint32_t packed = vget_lane_u32(vreinterpret_u32_u8(p4), 0);
                std::memcpy(d + 4, &packed, 4);
                continue;
            }
#endif
            uint8_t px[16][3];
            int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
            for (uint32_t y = 0; y < 4; ++y)
                for (uint32_t x = 0; x < 4; ++x) {
                    const uint32_t sx = bx * 4 + x < w ? bx * 4 + x : w - 1, sy = by * 4 + y < h ? by * 4 + y : h - 1;
                    const uint8_t* p = rgba + (static_cast<size_t>(sy) * w + sx) * 4;
                    for (int k = 0; k < 3; ++k) {
                        px[y * 4 + x][k] = p[k];
                        if (p[k] < lo[k]) lo[k] = p[k];
                        if (p[k] > hi[k]) hi[k] = p[k];
                    }
                }
            const auto to565 = [](const int* c) { return static_cast<uint32_t>(((c[0] >> 3) << 11) | ((c[1] >> 2) << 5) | (c[2] >> 3)); };
            uint32_t c0 = to565(hi), c1 = to565(lo);
            if (c0 < c1) { const uint32_t t = c0; c0 = c1; c1 = t; }
            d[0] = static_cast<uint8_t>(c0); d[1] = static_cast<uint8_t>(c0 >> 8);
            d[2] = static_cast<uint8_t>(c1); d[3] = static_cast<uint8_t>(c1 >> 8);
            if (c0 == c1) { d[4] = d[5] = d[6] = d[7] = 0; continue; } // (entry 0 of a three-colour block: opaque)
            uint8_t pal[4][4];
            Dec565(static_cast<uint16_t>(c0), pal[0]);
            Dec565(static_cast<uint16_t>(c1), pal[1]);
            for (int k = 0; k < 3; ++k) {
                pal[2][k] = static_cast<uint8_t>((2 * pal[0][k] + pal[1][k] + 1) / 3);
                pal[3][k] = static_cast<uint8_t>((pal[0][k] + 2 * pal[1][k] + 1) / 3);
            }
            for (uint32_t y = 0; y < 4; ++y) {
                uint32_t row = 0;
                for (uint32_t x = 0; x < 4; ++x) {
                    int best = 0, bestD = 1 << 30;
                    for (int e = 0; e < 4; ++e) {
                        int dist = 0;
                        for (int k = 0; k < 3; ++k) { const int df = px[y * 4 + x][k] - pal[e][k]; dist += df * df; }
                        if (dist < bestD) { bestD = dist; best = e; }
                    }
                    row |= static_cast<uint32_t>(best) << (x * 2);
                }
                d[4 + y] = static_cast<uint8_t>(row);
            }
        }
}

namespace {
constexpr std::array<uint32_t, 1020> MakeDownsampleRecip() {
    std::array<uint32_t, 1020> t{};
    for (uint32_t d = 1u; d < 1020u; ++d) t[d] = static_cast<uint32_t>(((1ull << 31u) + d - 1u) / d);
    return t;
}
constexpr std::array<uint32_t, 1020> kDownsampleInv = MakeDownsampleRecip();
} // namespace

void Downsample(const uint8_t* src, uint32_t w, uint32_t h, std::vector<uint8_t>& dst, uint32_t& dw, uint32_t& dh) {
    dw = w > 1 ? w / 2 : 1;
    dh = h > 1 ? h / 2 : 1;
    dst.resize(static_cast<size_t>(dw) * dh * 4);
    for (uint32_t y = 0; y < dh; ++y) {
        const uint32_t y0 = y * 2 < h ? y * 2 : h - 1, y1 = y * 2 + 1 < h ? y * 2 + 1 : h - 1;
        const uint8_t* row0 = src + static_cast<size_t>(y0) * w * 4;
        const uint8_t* row1 = src + static_cast<size_t>(y1) * w * 4;
        uint8_t* drow = dst.data() + static_cast<size_t>(y) * dw * 4;
        uint32_t x = 0;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        if (w >= 2u) {
            for (; x + 8u <= dw; x += 8u) {
                const uint8x16x4_t r0 = vld4q_u8(row0 + static_cast<size_t>(x) * 8u);
                const uint8x16x4_t r1 = vld4q_u8(row1 + static_cast<size_t>(x) * 8u);
                const uint8x16_t amin = vminq_u8(r0.val[3], r1.val[3]);
                const uint8x8_t amin8 = vmin_u8(vget_low_u8(amin), vget_high_u8(amin));
                bool fast = vget_lane_u64(vreinterpret_u64_u8(amin8), 0) == ~0ull;
                if (!fast) {
                    const uint8x16_t amax = vmaxq_u8(r0.val[3], r1.val[3]);
                    const uint8x8_t amax8 = vmax_u8(vget_low_u8(amax), vget_high_u8(amax));
                    fast = vget_lane_u64(vreinterpret_u64_u8(amax8), 0) == 0ull;
                }
                if (fast) {
                    uint8x8x4_t outPx;
                    outPx.val[0] = vrshrn_n_u16(vaddq_u16(vpaddlq_u8(r0.val[0]), vpaddlq_u8(r1.val[0])), 2);
                    outPx.val[1] = vrshrn_n_u16(vaddq_u16(vpaddlq_u8(r0.val[1]), vpaddlq_u8(r1.val[1])), 2);
                    outPx.val[2] = vrshrn_n_u16(vaddq_u16(vpaddlq_u8(r0.val[2]), vpaddlq_u8(r1.val[2])), 2);
                    outPx.val[3] = vrshrn_n_u16(vaddq_u16(vpaddlq_u8(r0.val[3]), vpaddlq_u8(r1.val[3])), 2);
                    vst4_u8(drow + static_cast<size_t>(x) * 4u, outPx);
                } else {
                    for (uint32_t k = 0; k < 8u; ++k) {
                        const size_t sx = static_cast<size_t>(x + k) * 8u;
                        const uint8_t* p00 = row0 + sx;
                        const uint8_t* p01 = p00 + 4;
                        const uint8_t* p10 = row1 + sx;
                        const uint8_t* p11 = p10 + 4;
                        uint8_t* d = drow + static_cast<size_t>(x + k) * 4u;
                        const uint32_t a00 = p00[3], a01 = p01[3], a10 = p10[3], a11 = p11[3];
                        const uint32_t wa = a00 + a01 + a10 + a11;
                        if (wa == 0u) {
                            for (int c = 0; c < 3; ++c) d[c] = static_cast<uint8_t>((p00[c] + p01[c] + p10[c] + p11[c] + 2) >> 2);
                            d[3] = 0;
                        } else if (wa == 1020u) {
                            for (int c = 0; c < 3; ++c) d[c] = static_cast<uint8_t>((p00[c] + p01[c] + p10[c] + p11[c] + 2) >> 2);
                            d[3] = 255;
                        } else {
                            const uint32_t half = wa >> 1;
                            const uint64_t inv = kDownsampleInv[wa];
                            for (int c = 0; c < 3; ++c) {
                                const uint32_t num = static_cast<uint32_t>(p00[c]) * a00 + static_cast<uint32_t>(p01[c]) * a01 +
                                                     static_cast<uint32_t>(p10[c]) * a10 + static_cast<uint32_t>(p11[c]) * a11 + half;
                                d[c] = static_cast<uint8_t>((static_cast<uint64_t>(num) * inv) >> 31u);
                            }
                            d[3] = static_cast<uint8_t>((wa + 2u) >> 2);
                        }
                    }
                }
            }
        }
#endif
        for (; x < dw; ++x) {
            const uint32_t x0 = x * 2 < w ? x * 2 : w - 1, x1 = x * 2 + 1 < w ? x * 2 + 1 : w - 1;
            const uint8_t* p00 = row0 + static_cast<size_t>(x0) * 4;
            const uint8_t* p01 = row0 + static_cast<size_t>(x1) * 4;
            const uint8_t* p10 = row1 + static_cast<size_t>(x0) * 4;
            const uint8_t* p11 = row1 + static_cast<size_t>(x1) * 4;
            uint8_t* d = drow + static_cast<size_t>(x) * 4;
            const uint32_t a00 = p00[3], a01 = p01[3], a10 = p10[3], a11 = p11[3];
            const uint32_t wa = a00 + a01 + a10 + a11;
            if (wa == 0u) {
                for (int c = 0; c < 3; ++c) d[c] = static_cast<uint8_t>((p00[c] + p01[c] + p10[c] + p11[c] + 2) >> 2);
                d[3] = 0;
            } else if (wa == 1020u) {
                for (int c = 0; c < 3; ++c) d[c] = static_cast<uint8_t>((p00[c] + p01[c] + p10[c] + p11[c] + 2) >> 2);
                d[3] = 255;
            } else {
                const uint32_t half = wa >> 1;
                const uint64_t inv = kDownsampleInv[wa];
                for (int c = 0; c < 3; ++c) {
                    const uint32_t num = static_cast<uint32_t>(p00[c]) * a00 + static_cast<uint32_t>(p01[c]) * a01 +
                                         static_cast<uint32_t>(p10[c]) * a10 + static_cast<uint32_t>(p11[c]) * a11 + half;
                    d[c] = static_cast<uint8_t>((static_cast<uint64_t>(num) * inv) >> 31u);
                }
                d[3] = static_cast<uint8_t>((wa + 2u) >> 2);
            }
        }
    }
}

} // namespace vgx
