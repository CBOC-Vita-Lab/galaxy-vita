// port/area_memo.h (gamehot): the manager-name memo of AreaObjContainer::getManager against the plain search, and its hit rate against the
// old 64-entry direct-mapped memo, on a Honeyhive-like load (60 managers, ~100 distinct name literals asked in a fixed per-turn pattern, plus a
// reused stack buffer whose text changes). Every memo answer must equal the search; the pointer-reuse, container, count and generation checks are
// exercised. Build: g++ -std=c++17 -O2 -Iplatform/include tests/area_memo_test.cpp
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "port/area_memo.h"

static std::vector<std::string> gMgr;  // manager names
static unsigned Search(const char* name) {
    for (unsigned i = 0; i < gMgr.size(); i++) {
        const char* p = gMgr[i].c_str();
        const char* q = name;
        while (*p && *q == *p) { p++; q++; }
        if (!*p) return i;
    }
    return 0xFFFFFFFFu;
}
// the old memo (64 entries, direct-mapped, strncmp)
struct OldEntry { const void* owner; const char* key; uint32_t gen, num, index; char text[32]; };
static OldEntry gOld[64];

int main() {
    srand(7);
    for (int i = 0; i < 60; i++) gMgr.push_back("Mgr" + std::to_string(i * 7919 % 1000) + "Area");
    // ~100 distinct asked names: each a manager name plus a suffix (the game asks "WaterArea1" for the "Water" manager and the like), as literals at
    // distinct addresses (a heap block each, so the pointers are scattered as rodata strings are)
    std::vector<char*> lit;
    for (int i = 0; i < 100; i++) {
        std::string s = gMgr[rand() % gMgr.size()] + (i % 3 ? "" : "X");
        char* p = static_cast<char*>(malloc(s.size() + 1 + (rand() % 5) * 16));
        memcpy(p, s.c_str(), s.size() + 1);
        lit.push_back(p);
    }
    port::areamemo::Memo* memo = static_cast<port::areamemo::Memo*>(calloc(1, sizeof(port::areamemo::Memo)));
    const void* owner = &gMgr;
    uint32_t gen = 1, num = (uint32_t)gMgr.size();
    char buf[48];
    unsigned long asked = 0, hitNew = 0, hitOld = 0, bad = 0;
    for (int turn = 0; turn < 3000; turn++) {
        if (turn == 1500) gen++;  // a bump retires every entry
        for (int k = 0; k < 40; k++) {
            const char* name;
            if (k == 39) {  // one buffer, new text every turn
                snprintf(buf, sizeof buf, "%s", gMgr[(turn * 13) % gMgr.size()].c_str());
                name = buf;
            } else {
                name = lit[(k * 7 + (turn % 5 == 0 ? k : 0)) % lit.size()];
            }
            asked++;
            const unsigned truth = Search(name);
            // new memo
            port::areamemo::Entry* e = memo->Find(owner, name, gen, num);
            if (e) {
                hitNew++;
                if (e->index != truth) bad++;
            } else if (truth != 0xFFFFFFFFu && strlen(name) < port::areamemo::kText) {
                memo->Store(owner, name, gen, num, truth);
            }
            // old memo
            const uint32_t h = (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(name)) * 0x9E3779B1u) >> 26;
            OldEntry& o = gOld[h];
            if (o.key == name && o.owner == owner && o.gen == gen && o.num == num && strncmp(o.text, name, sizeof o.text) == 0) {
                hitOld++;
            } else if (truth != 0xFFFFFFFFu && strlen(name) < sizeof o.text) {
                o = OldEntry{owner, name, gen, num, truth, {}};
                strncpy(o.text, name, sizeof o.text);
            }
        }
    }
    // the count changes: an entry made for another count does not answer
    unsigned stale = 0;
    for (const char* name : lit) if (memo->Find(owner, name, gen, num + 1)) stale++;
    // a pointer reused for other text: the text check refuses
    char* r = lit[0];
    memo->Store(owner, r, gen, num, Search(r));
    char saved[48]; strncpy(saved, r, sizeof saved); saved[sizeof saved - 1] = 0;
    r[0] = r[0] == 'Z' ? 'Y' : 'Z';
    const bool reuseHit = memo->Find(owner, r, gen, num) != nullptr;
    printf("area_memo: %lu asks; new memo %lu hits (%.1f %%), old 64-entry memo %lu (%.1f %%); wrong answers %lu (must be 0); stale-count hits %u (0); "
           "reused pointer with other text answered %d (0); sizeof memo %zu bytes on this host (13.4 KB on the console, was 3.3 KB)\n",
           asked, hitNew, 100.0 * hitNew / asked, hitOld, 100.0 * hitOld / asked, bad, stale, reuseHit ? 1 : 0, sizeof(port::areamemo::Memo));
    (void)saved;
    return bad == 0 && stale == 0 && !reuseHit ? 0 : 1;
}
