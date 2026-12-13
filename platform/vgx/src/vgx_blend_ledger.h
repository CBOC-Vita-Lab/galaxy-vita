#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vgx::blendledger {

struct Key {
    uint64_t stage = 0, fsHash = 0;
    uint32_t texId = 0;
    uint16_t fs = 0, width = 0, height = 0, texWidth = 0, texHeight = 0, samples = 0;
    uint8_t phase = 0, target = 0, src = 0, dst = 0, equation = 0, colorMask = 0, alphaMask = 0, dstAlphaZero = 0;
    bool textureKnown = false;
};

inline bool Same(const Key& a, const Key& b) {
    return a.stage == b.stage && a.fsHash == b.fsHash && a.texId == b.texId && a.fs == b.fs && a.width == b.width && a.height == b.height &&
           a.texWidth == b.texWidth && a.texHeight == b.texHeight && a.samples == b.samples && a.phase == b.phase && a.target == b.target &&
           a.src == b.src && a.dst == b.dst && a.equation == b.equation && a.colorMask == b.colorMask && a.alphaMask == b.alphaMask &&
           a.dstAlphaZero == b.dstAlphaZero && a.textureKnown == b.textureKnown;
}

struct Entry {
    Key key{};
    uint32_t draws = 0;
    double screens = 0.0;
};

template <size_t Capacity>
struct Ledger {
    std::array<Entry, Capacity> entries{};
    std::size_t size = 0;
    uint64_t dropped = 0;

    void Reset() { size = 0; dropped = 0; }

    void Add(const Key& key, double screens) {
        for (std::size_t i = 0; i < size; ++i) {
            if (Same(entries[i].key, key)) {
                ++entries[i].draws;
                entries[i].screens += screens;
                return;
            }
        }
        if (size == Capacity) {
            ++dropped;
            std::size_t least = 0;
            for (std::size_t i = 1; i < size; ++i)
                if (entries[i].screens < entries[least].screens) least = i;
            if (screens <= entries[least].screens) return;
            entries[least] = Entry{key, 1, screens};
            return;
        }
        entries[size++] = Entry{key, 1, screens};
    }

    std::size_t Top(std::size_t* out, std::size_t limit) const {
        std::size_t n = 0;
        for (std::size_t i = 0; i < size && limit > 0; ++i) {
            if (n == limit && entries[i].screens <= entries[out[n - 1]].screens) continue;
            std::size_t at = n < limit ? n : n - 1;
            while (at > 0 && entries[i].screens > entries[out[at - 1]].screens) {
                out[at] = out[at - 1];
                --at;
            }
            out[at] = i;
            if (n < limit) ++n;
        }
        return n;
    }
};

} // namespace vgx::blendledger
