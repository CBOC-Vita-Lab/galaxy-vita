// dma31 (17 Nov 2026), GXV_DMA_LOAD: the one large CPU copy of a texture upload done by the Vita's DMA engine (sceDmacMemcpy) instead of
// the CPU. Where: vgxvita_uploadSwizzled (vgx_host_galaxy_vita.cpp, GXV_TEX_SWIZZLE=1, the Vita default) copies every uncompressed game
// texture's level 0 (the decoded texels, in the back end's cached heap) into a GPU-mapped linear scratch before the transfer unit makes the
// mip levels and the swizzled chain: width x height x 2 or 4 bytes (a 128x128 RGBA8 texture is 64 KiB, 256x256 is 256 KiB), on the render
// thread, mostly while a stage loads (Observatory: 259 uploads, ~7 MiB, 691 ms of upload time in the 2.3 trace). The scratch is
// GPU-mapped (not cached for the CPU), where CPU stores are slow: Strikers measured 339-363 MB/s for sceClibMemcpy into such memory and
// 866-935 MB/s for sceDmacMemcpy (17 Nov console), and ~400 MB/s for the DMA engine at 768 bytes, so only large copies are given to it.
// sceDmacMemcpy is synchronous: the render thread waits for it as it waited for its own copy; the gain is only the copy's speed.
// Modes (0 = off, the default; read once):
//   0  memcpy, nothing counted (as before)
//   1  copies of GXV_DMA_LOAD_MIN bytes or more (default 65536) by sceDmacMemcpy; smaller ones, and any the call refuses, by memcpy
//   2  verify: as 1, then the copy is compared with its source byte for byte; a difference is counted (and logged once) and the copy is
//      made again by memcpy, so the texture is right either way. This is the check that the DMA engine saw the CPU's latest bytes (the
//      source is in cached memory; the SDK has no user call to write the CPU cache back, so the kernel's DMA call must do it).
//   3  census: memcpy as 0, but counted and timed - the "before" of a console A/B
// GXV_TEXUP_WC independently selects a CPU writer for eligible copies not handled by DMA.
//   0  original memcpy; 1  64-byte NEON writes; 2  also time, compare, repair and stop using the writer on a mismatch.
// GXV_DMA_LOAD=0 with WC=1 reads no clock; GXV_DMA_LOAD=3 times the same CPU path without requesting DMA.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace vgx::dmaload {
using DmaFn = int (*)(void* dst, const void* src, unsigned size); // sceDmacMemcpy: < 0 on error
using ClockFn = uint64_t (*)();                                    // microseconds
using WriteFn = void (*)(int mode, void* dst, const void* src, uint32_t n);
struct Config {
    int mode = 0;
    uint32_t minBytes = 65536;
    int wc = 0;
};
struct Census {
    uint64_t copies = 0, bytes = 0, us = 0;          // every timed copy
    uint64_t dmaCopies = 0, dmaBytes = 0, dmaUs = 0; // those the DMA engine made
    uint64_t refused = 0, mismatches = 0, verifyUs = 0, skippedRange = 0;
    uint64_t wcCopies = 0, wcBytes = 0, wcUs = 0, wcChecked = 0, wcBad = 0;
};
// Same address limit as vitaGL's VGL_DMA_SPAN_OK. Check both ranges
// before submitting anything, including transfers that cross the limit.
inline bool DmaRange(uintptr_t start, uint32_t n) {
    constexpr uint32_t end = 0x81000000u;
    return start && n && n <= end && start <= end - n;
}
// Only the swizzled uploader's contiguous, CPU-owned level zero -> aligned GPU allocation.
// The CPU can read high heap addresses that the DMA engine must never see.
inline bool WriteRange(uintptr_t dst, uintptr_t src, uint32_t n) {
    return dst && src && !(dst & 15u) && n >= 1024u && n <= 4u * 1024u * 1024u && !(n & 63u) &&
           dst <= UINTPTR_MAX - n && src <= UINTPTR_MAX - n && (dst + n <= src || src + n <= dst);
}
// The copy (dst and src do not overlap). The caller supplies dma only for engine-safe ranges.
// Returns true only when the DMA engine made it.
inline bool Copy(const Config& c, Census& s, void* dst, const void* src, uint32_t n, DmaFn dma, ClockFn clock,
                 bool* mismatchOut = nullptr, WriteFn writer = nullptr) {
    if (!n) return false;
    const bool timed = clock && (c.mode > 0 || c.wc == 2);
    const bool big = timed && (c.mode == 1 || c.mode == 2) && dma && n >= c.minBytes;
    const uint64_t t0 = timed ? clock() : 0;
    bool byDma = false;
    if (big) {
        byDma = dma(dst, src, n) >= 0;
        if (!byDma) ++s.refused;
    }
    const bool byWc = !byDma && writer && (c.wc == 1 || (c.wc == 2 && timed && !s.wcBad)) &&
                      WriteRange(reinterpret_cast<uintptr_t>(dst), reinterpret_cast<uintptr_t>(src), n);
    if (byWc) writer(1, dst, src, n); // Explicit mode 1, never vitaGL's switchable mode 3 (DMA).
    else if (!byDma) std::memcpy(dst, src, n);
    if (!timed) return false;
    const uint64_t t1 = clock();
    ++s.copies;
    s.bytes += n;
    s.us += t1 - t0;
    if (byDma) {
        ++s.dmaCopies;
        s.dmaBytes += n;
        s.dmaUs += t1 - t0;
    } else if (byWc) {
        ++s.wcCopies;
        s.wcBytes += n;
        s.wcUs += t1 - t0;
    }
    if ((byDma && c.mode == 2) || (byWc && c.wc == 2)) {
        if (byWc) ++s.wcChecked;
        if (std::memcmp(dst, src, n) != 0) {
            if (byWc) ++s.wcBad;
            else ++s.mismatches;
            std::memcpy(dst, src, n);
            if (mismatchOut) *mismatchOut = true;
        }
        s.verifyUs += clock() - t1;
    }
    return byDma;
}
// The census line's text (out: at least 512 bytes).
inline int Line(char* out, unsigned size, const Config& c, const Census& s) {
    const double mb = static_cast<double>(s.bytes) / 1048576.0, dmaMb = static_cast<double>(s.dmaBytes) / 1048576.0;
    const uint64_t cpuBytes = s.bytes - s.dmaBytes, cpuUs = s.us - s.dmaUs;
    const int len = std::snprintf(out, size,
                         "dma-load: GXV_DMA_LOAD=%d (min %u bytes): %llu texture level-0 copies, %.2f MB in %.1f ms; by the DMA engine %llu (%.2f MB, %.1f ms, "
                         "%.0f MB/s), by the CPU %llu (%.0f MB/s); refused %llu; verify: %llu differed, %.1f ms comparing; range skips %llu",
                         c.mode, c.minBytes, static_cast<unsigned long long>(s.copies), mb, static_cast<double>(s.us) / 1000.0,
                         static_cast<unsigned long long>(s.dmaCopies), dmaMb, static_cast<double>(s.dmaUs) / 1000.0,
                         s.dmaUs ? static_cast<double>(s.dmaBytes) / static_cast<double>(s.dmaUs) : 0.0, static_cast<unsigned long long>(s.copies - s.dmaCopies),
                         cpuUs ? static_cast<double>(cpuBytes) / static_cast<double>(cpuUs) : 0.0, static_cast<unsigned long long>(s.refused),
                         static_cast<unsigned long long>(s.mismatches), static_cast<double>(s.verifyUs) / 1000.0,
                         static_cast<unsigned long long>(s.skippedRange));
    if (!c.wc || len < 0 || static_cast<unsigned>(len) >= size) return len;
    const int extra = std::snprintf(out + len, size - len,
        "; GXV_TEXUP_WC=%d: %llu copies (%llu KiB, %.2f ms), %llu checked, %llu differ",
        c.wc, static_cast<unsigned long long>(s.wcCopies), static_cast<unsigned long long>(s.wcBytes >> 10),
        s.wcUs / 1000.0, static_cast<unsigned long long>(s.wcChecked), static_cast<unsigned long long>(s.wcBad));
    return extra < 0 ? extra : len + extra;
}
} // namespace vgx::dmaload
