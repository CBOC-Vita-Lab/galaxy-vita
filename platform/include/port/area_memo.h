// The manager-name memo of AreaObjContainer::getManager (GXV_AREA_GRID's memo, gt71 AREA): name pointer -> manager index. Header-only, so
// that tests/area_memo_test.cpp runs this very code against the plain search.
//
// gamehot (12 Dec 2026): the first memo was 64 entries, direct-mapped by the asked pointer. A Honeyhive turn asks ~40 named lookups from some
// 60-100 distinct literals, so ~20 % of them (console log "manager memo H of M": 8254 of 10647 and the like) collided or fell out and walked
// the ~60 managers, each a heap object, by name. Now 128 sets of two ways (13 KiB of static storage, was 3.3 KiB), a way is refilled in turn, and the
// text check is an inline loop (the memo's text is zero padded to 32 bytes) instead of a strncmp call. A hit still needs the same pointer, the
// same text, the same container, the same manager count and the same generation, so the answer is the one the search gives (the argument in
// AreaObjContainer.cpp is unchanged: it depends only on the asked text and on the managers' names and order).
#pragma once

#include <cstdint>
#include <cstring>

namespace port {
namespace areamemo {

constexpr unsigned kSets = 128;
constexpr unsigned kWays = 2;
constexpr unsigned kText = 32;

struct Entry {
    const void* owner;
    const char* key;
    uint32_t gen;
    uint32_t num;
    uint32_t index;
    char text[kText];
};

inline unsigned SetOf(const char* pName) {
    return (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pName)) * 0x9E3779B1u) >> 25;  // (7 bits)
}

// The zero-padded memo text against the asked text: what strncmp(e.text, pName, 32) == 0 says. The memo text always ends inside its 32 bytes
// (only a name shorter than 32 is kept), so the first NUL of the asked text ends the compare.
inline bool SameText(const char* memo, const char* asked) {
#ifdef PORT_LGRID_NEG
    (void)memo; (void)asked;
    return true;  // (the host test's negative control: the memo not checking the text)
#endif
    for (unsigned i = 0; i < kText; i++) {
        const char c = asked[i];
        if (c != memo[i]) return false;
        if (c == '\0') return true;
    }
    return true;
}

struct Memo {
    Entry e[kSets * kWays];
    uint8_t turn[kSets];  // the way a store takes next when no way is free

    // The entry for (owner, pName, gen, num) or nullptr.
    inline Entry* Find(const void* owner, const char* pName, uint32_t gen, uint32_t num) {
        Entry* s = &e[SetOf(pName) * kWays];
        for (unsigned w = 0; w < kWays; w++) {
            Entry& x = s[w];
            if (x.key == pName && x.owner == owner && x.gen == gen && x.num == num && SameText(x.text, pName)) return &x;
        }
        return nullptr;
    }
    // Keep (owner, pName) -> index. pName's text must be shorter than kText. An entry for the same pointer is refilled, else an empty or
    // stale way (an older container, count or generation), else the ways in turn.
    inline void Store(const void* owner, const char* pName, uint32_t gen, uint32_t num, uint32_t index) {
        const unsigned set = SetOf(pName);
        Entry* s = &e[set * kWays];
        Entry* v = nullptr;
        for (unsigned w = 0; w < kWays && v == nullptr; w++) {
            if (s[w].key == pName) v = &s[w];
        }
        for (unsigned w = 0; w < kWays && v == nullptr; w++) {
            if (s[w].key == nullptr || s[w].gen != gen || s[w].num != num || s[w].owner != owner) v = &s[w];
        }
        if (v == nullptr) {
            v = &s[turn[set] % kWays];
            turn[set] = static_cast<uint8_t>(turn[set] + 1);
        }
        v->owner = owner;
        v->key = pName;
        v->gen = gen;
        v->num = num;
        v->index = index;
        std::strncpy(v->text, pName, kText);
    }
};

}  // namespace areamemo
}  // namespace port
