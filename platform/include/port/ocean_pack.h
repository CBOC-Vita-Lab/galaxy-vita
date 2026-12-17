#pragma once

#include "port/diagnostics.h"
#include "port/gx_fifo.h"
#include "port/hot_knob.h"
#include "port/ocean_zero.h"

namespace port::ocean {

inline int ZeroMode() {
    return PORT_HOT_KNOB(int, [] {
        const char* v = std::getenv("GXV_OCEAN_ZERO");
        return v && (v[0] == '1' || v[0] == '2') && !v[1] ? v[0] - '0' : 0;
    }());
}

inline int PackMode() {
    return PORT_HOT_KNOB(int, [] {
        const char* v = std::getenv("GXV_OCEAN_PACK");
        return v && (v[0] == '1' || v[0] == '2') && !v[1] ? v[0] - '0' : 0;
    }());
}

// Only the payload, after the real GXBegin has emitted its dirty state and header.
// Bloom uses two texture indices per vertex, the surface four. No new GX opcodes.
template <bool Bloom>
struct Strips {
    static constexpr unsigned kCount = 50;
    static constexpr unsigned kBytes = kCount * (Bloom ? 20 : 24);
    const int mode = PackMode();
    unsigned packed = 0, checked = 0, differ = 0, submitted = 0;
    const uint8_t* original = nullptr;

    template <class Point>
    static inline uint8_t* Vertex(uint8_t* dst, const Point& p, unsigned index) {
        dst = __PortGXPut_f32(dst, p.mVertexPosition.x);
        dst = __PortGXPut_f32(dst, p.mVertexPosition.y);
        dst = __PortGXPut_f32(dst, p.mVertexPosition.z);
        dst = __PortGXPut_u32(dst, 0xffffff00u | p.mAlpha);
        const uint32_t pair = index * 0x10001u;
        dst = __PortGXPut_u32(dst, pair);
        if constexpr (!Bloom) dst = __PortGXPut_u32(dst, pair);
        return dst;
    }

    template <class Bowl>
    static uint8_t* Write(uint8_t* dst, const Bowl& bowl, unsigned row, unsigned first, unsigned count) {
        unsigned index = row * kCount + first;
        const unsigned end = (first + count) / 2;
        for (unsigned y = first / 2; y < end; ++y) {
            dst = Vertex(dst, *bowl.getPoint(row + 1, y), index++);
            dst = Vertex(dst, *bowl.getPoint(row, y), index++);
        }
        if (count & 1u) dst = Vertex(dst, *bowl.getPoint(row + 1, end), index);
        return dst;
    }

    // A write ending exactly at the limit would publish an overflow in GXVert.h.
    // Keep the original GX writers (including their overflow boundaries) in that case.
    template <class Bowl>
    bool TryWrite(const Bowl& bowl, unsigned row, unsigned first = 0, unsigned count = kCount) {
        original = nullptr;
        ++submitted;
        uint8_t* dst;
        const unsigned bytes = count * (kBytes / kCount);
        if (!mode || __PortGXFx || count < 3 || count > kCount || first > kCount - count || (first & 1u)) return false;
        if (!__PortGXFifoRoom(&dst, bytes)) {
            if (mode == 1 && __PortGXFifoBatch && __PortGXFifoReserve) __PortGXFifoReserve(bytes);
            if (!__PortGXFifoRoom(&dst, bytes)) return false;
        }
        if (mode == 2) {
            original = dst;
            return false;
        }
        __PortGXFifoCommit(Write(dst, bowl, row, first, count));
        ++packed;
        return true;
    }

    // Only for a strip that fit in full. The old bytes remain in the FIFO.
    template <class Bowl>
    __attribute__((noinline)) void Verify(const Bowl& bowl, unsigned row, unsigned first = 0, unsigned count = kCount) {
        uint8_t trial[kBytes];
        const unsigned bytes = count * (kBytes / kCount);
        uint8_t* end = Write(trial, bowl, row, first, count);
        ++checked;
        if (end != trial + bytes || __PortGXFifoPtr != original + bytes || std::memcmp(original, trial, bytes)) ++differ;
    }

    void Report() const {
#if PORT_LOGGING
        if (!mode) return;
        // One producer, the game's GX writer. Keep surface and bloom totals separate.
        static unsigned draws = 0, nPacked = 0, nChecked = 0, nDiffer = 0, nSubmitted = 0;
        nSubmitted += submitted;
        nPacked += packed;
        nChecked += checked;
        nDiffer += differ;
        if ((draws++ % 256) == 0 || differ)
            port_log_summary("ocean-pack: GXV_OCEAN_PACK=%d %s: %u strips, %u packed, %u checked, %u differ, %u fallback",
                             mode, Bloom ? "bloom" : "surface", nSubmitted, nPacked, nChecked, nDiffer, nSubmitted - nPacked - nChecked);
#endif
    }
};
} // namespace port::ocean
