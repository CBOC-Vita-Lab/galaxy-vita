#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace vgx::drawmemo {

struct Part {
    const uint8_t* data;
    uint32_t size;
};

struct Counts {
    uint64_t lookups = 0, hits = 0, misses = 0, verifies = 0, mismatches = 0;
    uint64_t bytesFingerprinted = 0, bytesCompared = 0, bytesReused = 0, entriesStored = 0, bypasses = 0;
};

class Cache {
    static constexpr size_t kSlots = 64;
    static constexpr size_t kEntryLimit = 8u << 10;
    struct Entry {
        uint64_t hash;
        uint32_t aux;
        uint32_t keySize, inputSize, outputSize;
        uint16_t nParts;
        bool valid;
        std::array<uint32_t, 22> partSize;
        std::array<uint8_t, kEntryLimit> bytes;
    };
    std::array<Entry, kSlots> entries_;
    std::array<uint8_t, kEntryLimit> scratch_;
    Counts counts_;

    static uint64_t PartsSize(const Part* parts, size_t n) {
        uint64_t size = 0;
        for (size_t i = 0; i < n; ++i) size += parts[i].size;
        return size;
    }
    static size_t Slot(uint64_t hash) { return static_cast<size_t>(hash) & (kSlots - 1); }

public:
    Cache() noexcept {
        for (Entry& e : entries_) {
            e.hash = 0; e.aux = 0;
            e.keySize = e.inputSize = e.outputSize = 0;
            e.nParts = 0; e.valid = false; e.partSize.fill(0);
        }
    }
    static constexpr size_t kMaxParts = 22;
    static constexpr size_t kMaxEntryBytes = kEntryLimit;
    static bool CanFit(size_t keySize, const Part* parts, size_t nParts, size_t outputSize) {
        return nParts <= kMaxParts && keySize + PartsSize(parts, nParts) + outputSize <= kEntryLimit;
    }

    int Find(uint64_t hash, const uint8_t* key, size_t keySize, const Part* parts, size_t nParts, size_t outputSize) {
        ++counts_.lookups;
        const uint64_t inputSize = PartsSize(parts, nParts);
        counts_.bytesFingerprinted += keySize + inputSize;
        if (nParts > kMaxParts || keySize + inputSize + outputSize > kEntryLimit) {
            ++counts_.bypasses;
            return -1;
        }
        Entry& e = entries_[Slot(hash)];
        if (!e.valid || e.hash != hash || e.nParts != nParts || e.keySize != keySize || e.inputSize != inputSize || e.outputSize != outputSize) {
            ++counts_.misses;
            return -1;
        }
        counts_.bytesCompared += keySize + inputSize;
        if (keySize && std::memcmp(e.bytes.data(), key, keySize) != 0) { ++counts_.misses; return -1; }
        size_t off = keySize;
        for (size_t i = 0; i < nParts; ++i) {
            if (e.partSize[i] != parts[i].size || (parts[i].size && std::memcmp(e.bytes.data() + off, parts[i].data, parts[i].size) != 0)) {
                ++counts_.misses;
                return -1;
            }
            off += parts[i].size;
        }
        return static_cast<int>(Slot(hash));
    }

    void Copy(int slot, uint8_t* output, uint32_t& aux) const {
        const Entry& e = entries_[static_cast<size_t>(slot)];
        if (e.outputSize) std::memcpy(output, e.bytes.data() + e.keySize + e.inputSize, e.outputSize);
        aux = e.aux;
    }

    void NoteReuse(int slot) {
        const Entry& e = entries_[static_cast<size_t>(slot)];
        ++counts_.hits;
        counts_.bytesReused += e.outputSize;
    }

    void Reuse(int slot, uint8_t* output, uint32_t& aux) {
        Copy(slot, output, aux);
        NoteReuse(slot);
    }

    void Verify(int slot, const uint8_t* output, size_t outputSize, uint32_t aux) {
        const Entry& e = entries_[static_cast<size_t>(slot)];
        ++counts_.verifies;
        counts_.bytesCompared += outputSize;
        if (e.aux != aux || e.outputSize != outputSize ||
            (outputSize && std::memcmp(e.bytes.data() + e.keySize + e.inputSize, output, outputSize) != 0)) ++counts_.mismatches;
    }

    void Store(uint64_t hash, const uint8_t* key, size_t keySize, const Part* parts, size_t nParts,
               const uint8_t* output, size_t outputSize, uint32_t aux) {
        const uint64_t inputSize = PartsSize(parts, nParts);
        if (nParts > kMaxParts || keySize + inputSize + outputSize > kEntryLimit) { ++counts_.bypasses; return; }
        Entry& e = entries_[Slot(hash)];
        e.valid = false;
        e.keySize = static_cast<uint32_t>(keySize);
        e.inputSize = static_cast<uint32_t>(inputSize);
        e.outputSize = static_cast<uint32_t>(outputSize);
        if (keySize) std::memcpy(e.bytes.data(), key, keySize);
        size_t off = keySize;
        for (size_t i = 0; i < nParts; ++i) {
            e.partSize[i] = parts[i].size;
            if (parts[i].size) std::memcpy(e.bytes.data() + off, parts[i].data, parts[i].size);
            off += parts[i].size;
        }
        e.nParts = static_cast<uint16_t>(nParts);
        if (outputSize) std::memcpy(e.bytes.data() + off, output, outputSize);
        e.hash = hash;
        e.aux = aux;
        e.valid = true;
        ++counts_.entriesStored;
    }

    void InvalidateHash(uint64_t hash) { entries_[Slot(hash)].valid = false; }

    uint8_t* Scratch() { return scratch_.data(); }
    size_t ScratchSize() const { return scratch_.size(); }
    void Bypass() { ++counts_.bypasses; }
    const Counts& counters() const { return counts_; }
};

} // namespace vgx::drawmemo
