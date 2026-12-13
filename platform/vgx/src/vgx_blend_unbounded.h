#pragma once

#include "vgx_gpu_price.h"

#include <array>
#include <cstddef>
#include <cstdint>

// Companion to GXV_BLEND_LEDGER. No area or time is imputed to a draw
// whose vertices could not be projected. Only the submitted work is counted.
namespace vgx::blendunbounded {
constexpr uint8_t kRenderTarget = 254, kUnknown = 255;
struct Texture {
    uint16_t w = 0, h = 0;
    uint8_t upload = kUnknown;
    bool mips = false;
    bool operator==(const Texture& a) const {
        return w == a.w && h == a.h && upload == a.upload && mips == a.mips;
    }
};
struct Key {
    uint64_t hash = 0;
    uint32_t stage = 0, info = 0;
    uint16_t scene = 0, width = 0, height = 0, fs = 0;
    uint8_t samples = 0, phase = 0, src = 0, dst = 0, equation = 0, alphaMask = 0, dstAlphaZero = 0;
    uint8_t texMask = 0, depthTest = 0, depthFunc = 0, depthWrite = 0, cull = 0;
    bool isStatic = false, unbounded = false;
    gpuprice::Class base = gpuprice::NoPrice, focus = gpuprice::NoPrice;
    std::array<Texture, 8> textures{};

    bool operator==(const Key& a) const {
        return hash == a.hash && stage == a.stage && scene == a.scene && phase == a.phase &&
               fs == a.fs && info == a.info && width == a.width && height == a.height && samples == a.samples &&
               base == a.base && focus == a.focus && isStatic == a.isStatic && unbounded == a.unbounded &&
               src == a.src && dst == a.dst && equation == a.equation && alphaMask == a.alphaMask &&
               dstAlphaZero == a.dstAlphaZero && depthTest == a.depthTest && depthFunc == a.depthFunc &&
               depthWrite == a.depthWrite && cull == a.cull && texMask == a.texMask && textures == a.textures;
    }
};
struct Entry {
    Key key{};
    uint32_t draws = 0;
    uint64_t indices = 0;
};

// Keep the whole ordered set of BlendRest draws in short scenes (including
// projectable siblings). A common scene draw/index signature can then be
// matched to a price trace without guessing from the per-window totals.
struct Scene {
    static constexpr std::size_t kLimit = 8;
    std::array<Key, kLimit> keys{};
    std::array<uint32_t, kLimit> indices{};
    uint32_t count = 0, occurrences = 0;
    uint64_t total = 0;
    bool hasMiss = false;

    bool Same(const Scene& a) const {
        if (count != a.count || total != a.total) return false;
        for (std::size_t i = 0; i < count; ++i)
            if (indices[i] != a.indices[i] || !(keys[i] == a.keys[i])) return false;
        return true;
    }
};

struct Ledger {
    std::array<Entry, 96> entries{};
    std::array<Scene, 12> examples{};
    Scene current{};
    std::size_t size = 0, nExamples = 0;
    uint32_t dropped = 0, overflow = 0, large = 0;

    void Add(const Key& k, uint32_t indices) {
        if (k.focus == gpuprice::BlendRest) {
            auto& s = current;
            if (s.count < Scene::kLimit) {
                s.keys[s.count] = k;
                s.indices[s.count] = indices;
                s.total += indices;
            }
            ++s.count;
            s.hasMiss |= k.unbounded && k.base == gpuprice::Blended;
        }
        if (!k.unbounded) return;
        std::size_t i = 0;
        while (i < size && !(entries[i].key == k)) ++i;
        if (i == size) {
            if (size == entries.size()) { ++dropped; return; }
            entries[size++] = Entry{k};
        }
        ++entries[i].draws;
        entries[i].indices += indices;
    }

    void CloseScene() {
        auto& s = current;
        if (s.hasMiss) {
            if (s.count > Scene::kLimit) {
                ++large;
            } else {
                std::size_t i = 0;
                while (i < nExamples && !examples[i].Same(s)) ++i;
                if (i == examples.size()) {
                    // Let a recurring set appear after a burst of one-offs.
                    // Rotate the victim so alternating scene slots can recur.
                    const std::size_t start = overflow++ % examples.size();
                    for (std::size_t j = 0; j < examples.size(); ++j) {
                        auto& old = examples[(start + j) % examples.size()];
                        if (old.occurrences != 1) continue;
                        old = s;
                        old.occurrences = 1;
                        break;
                    }
                } else {
                    if (i == nExamples) examples[nExamples++] = s;
                    ++examples[i].occurrences;
                }
            }
        }
        s.count = 0;
        s.total = 0;
        s.hasMiss = false;
    }

    const Scene* MostCommon() const {
        const Scene* best = nullptr;
        for (std::size_t i = 0; i < nExamples; ++i)
            if (!best || best->occurrences < examples[i].occurrences) best = &examples[i];
        return best;
    }

    void Reset() {
        size = nExamples = dropped = overflow = large = 0;
        current.count = 0;
        current.total = 0;
        current.hasMiss = false;
    }
};
} // namespace vgx::blendunbounded
