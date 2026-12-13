// Mac or Linux: bash tools/test_ocean_pack.sh
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
#include <revolution/gx/GXVert.h>
#include "port/ocean_pack.h"

static std::array<uint8_t, 32000> fifo, reference;
static std::array<unsigned, 256> boundaries;
static unsigned overflows;
uint8_t* __PortGXFifoPtr;
uint8_t* __PortGXFifoLimit;
void __PortGXFifoOverflow() {
    assert(overflows < boundaries.size());
    boundaries[overflows++] = static_cast<unsigned>(__PortGXFifoPtr - fifo.data());
    __PortGXFifoLimit = __PortGXFifoPtr + 1423;
}
void port_log_summary(const char*, ...) {}

struct Point {
    struct { float x, y, z; } mVertexPosition;
    uint8_t mAlpha;
};
struct Grid {
    Point points[625];
    Point* order[625];
    const Point* getPoint(int x, int y) const { return order[x * 25 + y]; }
};

static void Reset(unsigned offset, unsigned room) {
    fifo.fill(0xa5);
    __PortGXFifoPtr = fifo.data() + offset;
    __PortGXFifoLimit = __PortGXFifoPtr + room;
    overflows = 0;
    boundaries.fill(0);
}

template <bool Bloom>
static void Legacy(const Grid& grid, int row) {
    int index = row * 50;
    for (int col = 0; col < 25; ++col) {
        for (int x : {row + 1, row}) {
            const Point* p = grid.getPoint(x, col);
            GXPosition3f32(p->mVertexPosition.x, p->mVertexPosition.y, p->mVertexPosition.z);
            GXColor4u8(255, 255, 255, p->mAlpha);
            GXTexCoord2s16(index, index);
            if (!Bloom) GXTexCoord2s16(index, index);
            ++index;
        }
    }
}

template <bool Bloom>
static void Run(const Grid& grid, int mode) {
    using Writer = port::ocean::Strips<Bloom>;
    static_assert(Writer::kBytes == (Bloom ? 1000 : 1200));
    // Exhaust the first overflow through a strip including exact-limit and
    // unaligned payloads. Both the bytes and the overflow positions must match.
    for (unsigned room = 0; room <= Writer::kBytes + 8; ++room) {
        const int row = room % 24;
        const unsigned offset = 3 + room % 8;
        Reset(offset, room);
        Legacy<Bloom>(grid, row);
        const auto expected = boundaries;
        std::copy_n(fifo.begin(), offset + Writer::kBytes + 1, reference.begin());
        Reset(offset, room);
        Writer w;
        const bool eligible = __PortGXFifoBatch && !__PortGXFx && room > Writer::kBytes;
        const bool packed = w.TryWrite(grid, row);
        assert(packed == (mode == 1 && eligible));
        if (!packed) {
            assert(__PortGXFifoPtr == fifo.data() + offset && !overflows);
            Legacy<Bloom>(grid, row);
            if (w.original) w.Verify(grid, row);
        }
        assert(w.packed == unsigned(packed));
        assert(w.checked == unsigned(mode == 2 && eligible) && !w.differ);
        assert(__PortGXFifoPtr == fifo.data() + offset + Writer::kBytes);
        assert(boundaries == expected);
        assert(!std::memcmp(fifo.data(), reference.data(), offset + Writer::kBytes + 1));
    }
    // Mixed fast and fallback rows, with a primitive header before each payload.
    Writer w;
    for (bool trial : {false, true}) {
        Reset(1, Writer::kBytes + 4);
        for (int row = 0; row < 24; ++row) {
            GXCmd1u8(0x98);
            GXCmd1u16(50);
            if (!trial || !w.TryWrite(grid, row)) {
                Legacy<Bloom>(grid, row);
                if (trial && w.original) w.Verify(grid, row);
            }
        }
        if (!trial) reference = fifo;
        else assert(fifo == reference && !w.differ);
    }
    if (__PortGXFifoBatch && !__PortGXFx && mode) {
        assert(w.packed + w.checked > 0 && w.packed + w.checked < 24);
        w.Report();
    }
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const int mode = std::atoi(argv[1]);
    assert(port::ocean::PackMode() == mode);
    Grid grid{};
    std::mt19937 bits(42);
    for (int i = 0; i < 625; ++i) {
        auto& p = grid.points[i];
        for (float* f : {&p.mVertexPosition.x, &p.mVertexPosition.y, &p.mVertexPosition.z}) {
            const uint32_t word = bits();
            std::memcpy(f, &word, 4);
        }
        p.mAlpha = i;
        grid.order[i] = &p;
    }
    for (int i = 0; i < 3; ++i) {
        std::shuffle(grid.order, grid.order + 625, bits);
        __PortGXFifoBatch = i != 0;
        __PortGXFx = i == 1;
        Run<false>(grid, mode);
        Run<true>(grid, mode);
    }
    // Exact alpha-zero edge trimming: only complete edge triangles disappear;
    // prefix removal is even-sized so the surviving strip keeps its parity.
    for (auto& p : grid.points) p.mAlpha = 1;
    auto setVertexAlpha = [&grid](unsigned i, uint8_t alpha) {
        grid.order[((i & 1) ? 0 : 1) * 25 + i / 2]->mAlpha = alpha;
    };
    for (int i = 0; i < 4; ++i) setVertexAlpha(i, 0);
    for (int i = 47; i < 50; ++i) setVertexAlpha(i, 0);
    auto range = port::ocean::FindZeroRange(grid, 0);
    assert(range.first == 2 && range.count == 47 && range.removedTriangles == 3 && !range.empty);
    for (auto& p : grid.points) p.mAlpha = 0;
    range = port::ocean::FindZeroRange(grid, 0);
    assert(range.first == 48 && range.count == 2 && range.removedTriangles == 48 && range.empty);
    for (auto& p : grid.points) p.mAlpha = 1;
    grid.order[1 * 25 + 4]->mAlpha = 0;
    grid.order[0 * 25 + 4]->mAlpha = 0;
    range = port::ocean::FindZeroRange(grid, 0);
    assert(range.first == 0 && range.count == 50 && range.removedTriangles == 0 && !range.empty);
    // Compare all packed contiguous ranges (including odd suffixes) to
    // slices of a real GX strip. The UV index is not rebased after trim.
    Reset(5, 1201);
    Legacy<false>(grid, 0);
    reference = fifo;
    for (unsigned start = 0; start <= 46; start += 2) {
        for (unsigned len = 3; len <= 50 - start; ++len) {
            port::ocean::Strips<false> writer;
            Reset(5, len * 24 + 1);
            const bool sent = writer.TryWrite(grid, 0, start, len);
            assert(sent == (mode == 1));
            if (!sent) {
                std::memcpy(__PortGXFifoPtr, reference.data() + 5 + start * 24, len * 24);
                __PortGXFifoPtr += len * 24;
                if (writer.original) writer.Verify(grid, 0, start, len);
            }
            assert(!writer.differ && !overflows && __PortGXFifoPtr == fifo.data() + 5 + len * 24);
            assert(!std::memcmp(fifo.data() + 5, reference.data() + 5 + start * 24, len * 24));
            Reset(5, len * 24);
            assert(!writer.TryWrite(grid, 0, start, len) && !writer.original);
        }
    }
    for (unsigned trial = 0; trial < 12000; ++trial) {
        uint8_t alpha[50]{};
        const unsigned left = bits() % 51, right = bits() % 51;
        for (unsigned i = 0; i < 50; ++i) {
            if (i >= left && i < right) alpha[i] = static_cast<uint8_t>(bits() & 7u);
            setVertexAlpha(i, alpha[i]);
        }
        const auto keep = port::ocean::FindZeroRange(grid, 0);
        assert(!(keep.first & 1) && keep.first + keep.count <= 50 && keep.removedTriangles == 50 - keep.count);
        for (unsigned i = 0; i < 48; ++i) {
            if (i < keep.first || i + 2 >= keep.first + keep.count)
                assert(!alpha[i] && !alpha[i+1] && !alpha[i+2]);
        }
    }
    // Independent byte order check for signed zero, subnormal, NaN payload and a >255 index.
    auto& p = *grid.order[24 * 25];
    const uint32_t words[3] = {0x80000000u, 0x00000001u, 0x7fc01234u};
    std::memcpy(&p.mVertexPosition, words, sizeof words);
    p.mAlpha = 0x5a;
    Reset(1, 1201);
    port::ocean::Strips<false> w;
    if (!w.TryWrite(grid, 23)) Legacy<false>(grid, 23);
    const uint8_t first[] = {0x80,0,0,0, 0,0,0,1, 0x7f,0xc0,0x12,0x34,
                             255,255,255,0x5a, 4,126,4,126, 4,126,4,126};
    assert(!std::memcmp(fifo.data() + 1, first, sizeof first));
    if (mode == 2) {
        reference = fifo;
        p.mAlpha ^= 1;
        w.Verify(grid, 23);
        assert(w.checked == 1 && w.differ == 1 && reference == fifo);
    }
    std::printf("ocean-pack mode %d: payloads, guards, pointers and overflows match\n", mode);
}
