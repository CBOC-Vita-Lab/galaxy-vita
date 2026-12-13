// prewarm312 (12 Dec 2026): GXV_PREWARM312, "what a stage's models make the renderer do at their FIRST draw is done behind the closed screen instead". Pure parts (host tests:
// tests/prewarm312_model.cpp for this header alone, tests/vgx_prewarm312.cpp for the display-list cache with it).
//
//   GXV_PREWARM312=0   off (default): nothing below runs, no marker is written, the stream is the game's own byte for byte.
//   GXV_PREWARM312=1   on.
//   GXV_PREWARM312=2   verify: the prewarm runs as in 1, but a prewarmed display list is NOT trusted at its first draw: the draw builds it again the lazy way (the code that ran
//                      before this switch existed, with the registers of that draw) and the two builds are compared: "prewarm312: N checked, M differ". M must be 0. Nothing is
//                      saved in this mode (the lazy work is still done in play): it is the proof run, not the speed run.
//
// WHAT IS LAZY AT A FIRST DRAW (Codex R15-R18 traces; the report has the numbers)
//   display lists   vgx_dlcache.cpp CallListBody: the first call of a J3D shape's geometry list DECODES it (Build: every index resolved against the guest arrays, big-endian fixed
//                   point to floats) and draws it from the frame arena strip by strip (Emit); the second unchanged call PROMOTES it (Promote: welds the vertices, makes the index
//                   list, hands a static buffer to the back end). Keyed by (list address, size, vertex descriptor, the vertex formats it uses, the indexed arrays' addresses and
//                   strides) and valid while the write generations under the list and the array spans stand (SameState + ReadGenerations).
//   textures        vgx_texcache.cpp ResolveTextureFull: the first bind decodes / swizzles the texture and queues its upload. Keyed by (address, size, format, levels). The
//                   warm-up for these exists (GXV_TEXWARM: vgx_texwarm_id.h, the game's walk PortTexEnum.cpp); this switch turns it on and lets its book cover the whole visit.
//
// WHAT THIS SWITCH ADDS
//   The game (decomp/src/Game/System/PortDlEnum.cpp) walks every J3DModelData the stage has loaded while the screen is closed and, per shape, writes inside a warm-up scope
//   (PORT_GX_MARK_WARM_BEGIN / _END: the front end puts its registers back at the end) the shape's own vertex description list (the very list J3DShape::drawFast calls before the
//   shape's geometry) and, per geometry list, four markers that name it (kinds 43-46 below). The front end (vgx_dlcache.cpp DlPrewarm312List) then does for that list, with the
//   registers the stream has just set, exactly what the first two draws would have done: Build, then Promote, into the same map under the same key. It does not draw.
//   A prewarmed list that play never draws is held (not aged out) until the stage is left, within a byte cap; the rest of the cache's rules are untouched.
//
// Everything here is standard library only.
#pragma once

#include <cstdint>
#include <cstdio>
#include <stdio.h>  // (unqualified snprintf: game units map it to port_snprintf, so std::snprintf does not exist there)
#include <cstdlib>
#include <cstring>
// (the game's units and the start-up need the mode, the fan-out, the markers and the walk's share only: they define PORT_PREWARM312_NO_MANIFEST and get no containers, no sscanf)
#ifndef PORT_PREWARM312_NO_MANIFEST
#include <map>
#include <string>
#include <vector>
#endif

namespace port {
namespace prewarm312 {

inline int ClampMode(long v) { return v < 0 ? 0 : (v > 2 ? 2 : static_cast<int>(v)); }
inline int ModeFromText(const char* s) { return (s && *s) ? ClampMode(std::strtol(s, nullptr, 10)) : 0; }

// ---- the env fan-out (entry.cpp, before the members' own defaults; like GXV_SMOOTHSTART: a member written in env.txt, even as 0, wins)
//   GXV_TEXWARM=1            the texture book and its replay behind the closed screen (it is the first bind's own code path: same key, same hash, same conversion)
//   GXV_TEXWARM_ENUM=1       the textures of the stage's models that no book item names yet (a first visit), within the two caps below
//   GXV_TEXWARM_ENUM_MAX     256 textures a stage
//   GXV_TEXWARM_ENUM_MIB     4 MiB a stage (Beach Bowl binds 5.9 MiB of textures in its first minute and its video memory low-water is 30 MiB free: R18 trace18)
//   GXV_DL_KEEP_MIB=6        display lists not drawn for 600 pictures are let go and decoded again when they come back into view (trace18: "rebuilt after a sweep 11 (gone 49
//                            pictures on average)": first-use work in play that no prewarm at the load can remove); kept instead while they are under 6 MiB
struct Member { const char* name; const char* value; };
inline constexpr Member kMembers[] = {
    {"GXV_TEXWARM", "1"},
    {"GXV_TEXWARM_ENUM", "1"},
    {"GXV_TEXWARM_ENUM_MAX", "256"},
    {"GXV_TEXWARM_ENUM_MIB", "4"},
    {"GXV_DL_KEEP_MIB", "6"},
};
inline constexpr int kMemberCount = static_cast<int>(sizeof kMembers / sizeof kMembers[0]);
template <class Has, class Emit>
inline int FanOut(int mode, Has has, Emit emit) {
    int n = 0;
    if (mode <= 0) return 0;
    for (int i = 0; i < kMemberCount; ++i) {
        if (has(kMembers[i].name)) continue;
        emit(kMembers[i].name, kMembers[i].value);
        ++n;
    }
    return n;
}

// ---- the markers that name one geometry list (BP 0xFF, the kind in bits 0-7, 16 bits of payload in bits 8-23; platform/include/port/compat.h PORT_GX_MARK_PREWARM312_*)
// A list call is 32 bits of address and 32 of size; a marker carries 16. Four in a row, in this order; anything else between them drops what was gathered (a lost marker can
// only lose that list's prewarm: its first draw then builds it as before).
constexpr uint32_t kMarkAddrHi = 43, kMarkAddrLo = 44, kMarkSizeHi = 45, kMarkSizeLoGo = 46;
inline bool IsMarker(uint32_t kind) { return kind >= kMarkAddrHi && kind <= kMarkSizeLoGo; }
inline uint32_t MarkerWord(uint32_t kind, uint32_t payload16) { return (kind & 0xFFu) | ((payload16 & 0xFFFFu) << 8); }
// The four marker words for (addr, size), in the order they are written.
inline void Encode(uint32_t addr, uint32_t size, uint32_t out[4]) {
    out[0] = MarkerWord(kMarkAddrHi, addr >> 16);
    out[1] = MarkerWord(kMarkAddrLo, addr);
    out[2] = MarkerWord(kMarkSizeHi, size >> 16);
    out[3] = MarkerWord(kMarkSizeLoGo, size);
}
struct Assembler {
    uint32_t addr = 0, size = 0;
    uint8_t have = 0;  // how many of the four have arrived in order
    unsigned dropped = 0;
    void Reset() { have = 0; }
    // One marker. True when it completes a list: outAddr / outSize are then its address and size.
    bool Feed(uint32_t kind, uint32_t payload16, uint32_t& outAddr, uint32_t& outSize) {
        payload16 &= 0xFFFFu;
        const uint8_t want = static_cast<uint8_t>(kind - kMarkAddrHi);
        if (!IsMarker(kind) || want != have) {
            if (have) ++dropped;
            have = 0;
            if (kind != kMarkAddrHi) return false;  // (out of order: wait for the next list's first marker)
        }
        switch (kind) {
            case kMarkAddrHi: addr = payload16 << 16; size = 0; have = 1; return false;
            case kMarkAddrLo: addr |= payload16; have = 2; return false;
            case kMarkSizeHi: size = payload16 << 16; have = 3; return false;
            default: break;
        }
        size |= payload16;
        have = 0;
        outAddr = addr;
        outSize = size;
        return addr != 0 && size != 0;
    }
};

// ---- what happened to one named list (vgx_dlcache.cpp DlPrewarm312List)
enum Outcome : uint8_t {
    kBuilt = 0,        // decoded and (where the play path would) promoted: the first draw is a hit
    kAlready,          // the cache holds this list for this vertex state already (drawn before, or named twice)
    kOff,              // the cache is off, or this picture is traced: nothing is cached at a draw either
    kTiny,             // a list the play path decodes at every call (GXV_DL_TINY): no entry to make
    kNotGuest,         // not in tracked guest memory
    kBypassed,         // the cache has given the list up for now (rewritten every picture): left alone
    kVariantsFull,     // the list holds as many variants as it may (GXV_DL_VARIANTS): none is evicted for a prewarm
    kNotPure,          // Build refuses it (state commands inside, unreadable arrays): the play path's own first call decides, as before
    kRaced,            // the game wrote over what the build read while it ran: left for the first draw to build again
    kCapBytes,         // the byte cap is reached (GXV_PREWARM312_DL_KIB)
    kCapLists,         // the count cap is reached (GXV_PREWARM312_DL_MAX)
    kNoScope,          // named outside a warm-up scope: ignored (the registers are not a shape's)
    kNotListed,        // the stage has a manifest, the list is not in it, and the unlisted lists' half of the byte cap is used up
    kOutcomes
};
inline const char* OutcomeName(uint8_t o) {
    static const char* const k[kOutcomes] = {"built", "already there", "cache off", "tiny", "not guest memory", "bypassed", "variants full", "not a pure list", "raced",
                                              "byte cap", "count cap", "outside a scope", "not in the manifest"};
    return o < kOutcomes ? k[o] : "?";
}

// ---- the caps and the tally of a stage's pass
struct Caps {
    uint64_t maxBytes = 6ull << 20;  // decoded vertices still in the heap + static buffer bytes of the lists this pass made (GXV_PREWARM312_DL_KIB, default 6144)
    unsigned maxLists = 4096;        // (GXV_PREWARM312_DL_MAX)
};
struct Tally {
    uint32_t stage = 0;
    unsigned n[kOutcomes] = {};
    unsigned promoted = 0;           // of the built: handed to the back end as a static buffer
    uint64_t bytes = 0;              // what the built lists hold (KeepEntryBytes: heap + static buffer)
    uint64_t listBytes = 0;          // the guest bytes of the built lists (what was decoded)
    uint64_t verts = 0;
    double ms = 0;                   // front-end time of the pass (Build + Promote)
    unsigned scopes = 0;
    unsigned manifestItems = 0;      // the stage's manifest when the pass began (0: none, every list is taken within the caps)
    unsigned manifestHits = 0;       // of the built: lists the manifest named
    unsigned manifestAdded = 0;      // lists this visit added to it
    // play
    unsigned usedInPlay = 0;         // prewarmed lists the game drew since (seen at a sweep or at the stage's end)
    unsigned playBuilds = 0;         // lists decoded at a draw with the screen open (the number this switch exists to bring to 0)
    unsigned playBuildsHadPrewarm = 0;  // of those: the list had been prewarmed under ANOTHER vertex state (the walk's guess of the arrays was wrong: see the report's risks)
    uint64_t playBuildVerts = 0;
    // verify (mode 2)
    unsigned checked = 0, differ = 0;
    void Reset(uint32_t s) { *this = Tally{}; stage = s; }
    bool Any() const { for (unsigned i = 0; i < kOutcomes; ++i) if (n[i]) return true; return false; }
};
// May another list be built? (The cap is tested before the build: the pass can pass it by one list, at most the largest list's decode.)
inline Outcome Gate(const Caps& c, const Tally& t) {
    if (t.n[kBuilt] >= c.maxLists) return kCapLists;
    if (t.bytes >= c.maxBytes) return kCapBytes;
    return kBuilt;
}

// ---- the stage manifest (GXV_PREWARM312_BOOK, default 1 with the switch on): which geometry lists a stage has actually drawn, learned in play and kept on the card, one
// small text file a stage (<GXV_PREWARM312_FILE>.<stage>); GXV_PREWARM312_SEED names a file of the same format shipped with the package (made by logging runs: the card's
// files joined). It holds no game data: a list is named by the XXH3-64 of its bytes and its size, with the time it was first drawn after the screen opened and the visits
// that drew it. What it is for: a stage holds more geometry than a visit draws, and the pass has a byte cap. With a manifest for the stage, the lists in it are prewarmed
// whatever the walk's order; a list NOT in it only while the pass is under half its cap (a first visit, or a part of the stage nobody has reached yet, still gets its share).
// A list drawn in play that was not prewarmed (built at its draw) is added; one prewarmed and drawn has its visit counted; when a stage's list is full, the entry seen least
// (then first drawn latest) makes room.
#ifndef PORT_PREWARM312_NO_MANIFEST
constexpr unsigned kManMaxItems = 1024;   // lists a stage keeps (a 1024-line file is about 40 KiB: under the card queue's 64 KiB slot)
constexpr unsigned kManMaxStages = 96;
struct ManItem {
    uint64_t id = 0;        // XXH3-64 of the list's bytes
    uint32_t nbytes = 0;
    uint32_t tMs = 0;       // first drawn this long after the screen opened, the earliest seen (0: behind the closed screen, or not known)
    uint8_t seen = 1;       // visits that drew it (saturating)
};
class Manifest {
public:
    static const char* Magic() { return "prewarm312-manifest 1"; }
    // A list the stage drew. True when the stage's list changed (its file is then out of date). `count`: a visit's first sight of it (bumps `seen`).
    bool Note(uint32_t stage, uint64_t id, uint32_t nbytes, uint32_t tMs, bool count = true) {
        if (!stage || !id || !nbytes) return false;
        auto f = m_.find(stage);
        if (f == m_.end()) {
            if (m_.size() >= kManMaxStages) return false;
            f = m_.emplace(stage, Stage()).first;
        }
        std::vector<ManItem>& v = f->second.items;
        for (ManItem& o : v)
            if (o.id == id && o.nbytes == nbytes) {
                bool ch = false;
                if (tMs && (o.tMs == 0 || tMs < o.tMs)) { o.tMs = tMs; ch = true; }
                if (count && o.seen < 250) { ++o.seen; ch = true; }
                if (ch) f->second.dirty = true;
                return ch;
            }
        ManItem it;
        it.id = id; it.nbytes = nbytes; it.tMs = tMs;
        if (v.size() >= kManMaxItems) {
            size_t worst = 0;
            for (size_t i = 1; i < v.size(); ++i)
                if (v[i].seen < v[worst].seen || (v[i].seen == v[worst].seen && v[i].tMs > v[worst].tMs)) worst = i;
            if (v[worst].seen > 1) return false;  // (everything kept was drawn in two visits or more: a newcomer waits)
            v[worst] = it;
        } else {
            v.push_back(it);
        }
        f->second.dirty = true;
        return true;
    }
    bool Has(uint32_t stage, uint64_t id, uint32_t nbytes) const {
        const auto f = m_.find(stage);
        if (f == m_.end()) return false;
        for (const ManItem& o : f->second.items)
            if (o.id == id && o.nbytes == nbytes) return true;
        return false;
    }
    size_t Count(uint32_t stage) const { const auto f = m_.find(stage); return f == m_.end() ? 0 : f->second.items.size(); }
    bool StageDirty(uint32_t stage) const { const auto f = m_.find(stage); return f != m_.end() && f->second.dirty; }
    void CleanStage(uint32_t stage) { const auto f = m_.find(stage); if (f != m_.end()) f->second.dirty = false; }
    // "<stage hex> <id hex> <nbytes> <tMs> <seen>" a line, earliest first use first; the first line is the magic.
    std::string SerializeStage(uint32_t stage) const {
        std::string s = Magic();
        s += "\n";
        const auto f = m_.find(stage);
        if (f == m_.end()) return s;
        char line[96];
        for (const ManItem& it : f->second.items) {
            snprintf(line, sizeof line, "%08x %016llx %u %u %u\n", static_cast<unsigned>(stage), static_cast<unsigned long long>(it.id), it.nbytes, it.tMs, it.seen);
            s += line;
        }
        return s;
    }
    // Returns the items taken (any stage: a seed file holds many); a wrong magic or a bad line stops the parse (what was read stays), a last line cut short is dropped.
    unsigned Parse(const char* text, size_t len) {
        const std::string t(text, len);
        size_t pos = t.find('\n');
        if (pos == std::string::npos || t.compare(0, pos, Magic()) != 0) return 0;
        unsigned taken = 0;
        ++pos;
        while (pos < t.size()) {
            const size_t e = t.find('\n', pos);
            if (e == std::string::npos) break;
            const std::string line = t.substr(pos, e - pos);
            pos = e + 1;
            if (line == Magic()) continue;  // (files joined into a seed)
            unsigned stage = 0, nbytes = 0, tms = 0, seen = 0;
            unsigned long long id = 0;
            char tail = 0;
            if (sscanf(line.c_str(), "%x %llx %u %u %u%c", &stage, &id, &nbytes, &tms, &seen, &tail) != 5) break;
            if (!stage || !id || !nbytes || seen > 255) break;
            const bool had = Has(stage, id, nbytes);
            Note(stage, id, nbytes, tms, false);
            const auto f = m_.find(stage);
            if (f == m_.end()) continue;
            for (ManItem& o : f->second.items)
                if (o.id == id && o.nbytes == nbytes) { if (seen > o.seen) o.seen = static_cast<uint8_t>(seen > 250 ? 250 : seen); break; }
            if (!had && Has(stage, id, nbytes)) ++taken;
            f->second.dirty = false;  // (what the file holds)
        }
        return taken;
    }
private:
    struct Stage { std::vector<ManItem> items; bool dirty = false; };
    std::map<uint32_t, Stage> m_;
};
#endif  // PORT_PREWARM312_NO_MANIFEST
// With a manifest for the stage: may a list that is NOT in it still be built? (While the pass is under half its byte cap.)
inline bool UnlistedAllowed(const Caps& c, const Tally& t) { return t.bytes < c.maxBytes / 2; }

// ---- verify (mode 2): what a build made, folded. The caller hashes; this only says what goes in and compares.
struct Sig {
    uint64_t content = 0;   // the entry's own source hash (list bytes + the array spans it read)
    uint64_t decoded = 0;   // XXH3 of the decoded vertex bytes
    uint64_t shape = 0;     // XXH3 of the segment table, the masks, the formats' rows, the array uses (address, stride, span)
    uint32_t verts = 0, segs = 0;
    uint8_t promotable = 0, rigidCopy = 0;
    bool operator==(const Sig& o) const {
        return content == o.content && decoded == o.decoded && shape == o.shape && verts == o.verts && segs == o.segs && promotable == o.promotable && rigidCopy == o.rigidCopy;
    }
    bool operator!=(const Sig& o) const { return !(*this == o); }
};
// Which part differs first (for the log line of a mismatch).
inline const char* SigDiff(const Sig& a, const Sig& b) {
    if (a.content != b.content) return "the source bytes (the list or an array changed between the prewarm and the draw)";
    if (a.verts != b.verts || a.segs != b.segs) return "the primitive table's size";
    if (a.shape != b.shape) return "the primitive table / formats / array spans";
    if (a.decoded != b.decoded) return "the decoded vertices";
    if (a.promotable != b.promotable || a.rigidCopy != b.rigidCopy) return "the promotion policy flags";
    return "nothing";
}

// ---- the lines
// At the screen's opening: what the pass did. `texN / texKiB / texMs / texPlanned`: the texture replay's numbers behind the closed screen (TexWarmSnapshot).
inline size_t FormatOpen(char* out, size_t cap, const Tally& t, int mode, const Caps& c, unsigned walkShapes, unsigned walkLists, bool walkDone, unsigned texN,
                         unsigned long long texKiB, double texMs, unsigned texPlanned) {
    const int n = snprintf(out, cap,
        "prewarm312: stage %08x screen open (GXV_PREWARM312=%d): display lists prewarmed %u (%u promoted to static buffers; %llu vertices, %llu KiB of lists decoded) in %.1f ms, "
        "%llu KiB held (cap %llu KiB); already in the cache %u; left alone: tiny %u, not a pure list %u, bypassed %u, variants full %u, raced %u, not guest memory %u, cache off %u, "
        "outside a scope %u; over the cap: bytes %u, count %u; manifest: %u lists known for the stage, %u of the prewarmed are in it, %u not in it left for their first draw; game walk: %u shapes, %u lists named in %u scopes, %s; textures behind the closed screen: %u uploads, %llu KiB, "
        "%.1f ms (book %u planned; GXV_TEXWARM)",
        static_cast<unsigned>(t.stage), mode, t.n[kBuilt], t.promoted, static_cast<unsigned long long>(t.verts), static_cast<unsigned long long>(t.listBytes >> 10), t.ms,
        static_cast<unsigned long long>(t.bytes >> 10), static_cast<unsigned long long>(c.maxBytes >> 10), t.n[kAlready], t.n[kTiny], t.n[kNotPure], t.n[kBypassed],
        t.n[kVariantsFull], t.n[kRaced], t.n[kNotGuest], t.n[kOff], t.n[kNoScope], t.n[kCapBytes], t.n[kCapLists], t.manifestItems, t.manifestHits, t.n[kNotListed], walkShapes, walkLists, t.scopes,
        walkDone ? "finished" : "NOT finished (the screen opened first: the rest is built at its first draw, as before)", texN, texKiB, texMs, texPlanned);
    return n < 0 ? 0 : (static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : cap - 1);
}
// In play (every `when`) and when the stage is left: what play still had to build.
inline size_t FormatPlay(char* out, size_t cap, const Tally& t, int mode, const char* when) {
    const int n = snprintf(out, cap,
        "prewarm312: stage %08x %s (GXV_PREWARM312=%d): display lists first built in play %u (%llu vertices; %u of them prewarmed under another vertex state) [target 0]; "
        "prewarmed %u, drawn since %u, not drawn yet %u (%llu KiB held until the stage is left); manifest: %u lists added this visit",
        static_cast<unsigned>(t.stage), when, mode, t.playBuilds, static_cast<unsigned long long>(t.playBuildVerts), t.playBuildsHadPrewarm, t.n[kBuilt], t.usedInPlay,
        t.n[kBuilt] > t.usedInPlay ? t.n[kBuilt] - t.usedInPlay : 0u, static_cast<unsigned long long>(t.bytes >> 10), t.manifestAdded);
    return n < 0 ? 0 : (static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : cap - 1);
}
// The verify line, exactly "prewarm312: N checked, M differ" and then what it is about.
inline size_t FormatVerify(char* out, size_t cap, const Tally& t, const char* detail) {
    const int n = snprintf(out, cap, "prewarm312: %u checked, %u differ%s%s", t.checked, t.differ, detail && *detail ? " " : "", detail ? detail : "");
    return n < 0 ? 0 : (static_cast<size_t>(n) < cap ? static_cast<size_t>(n) : cap - 1);
}

// ---- the game's walk: how much to name in one closed-screen frame. A list's front-end cost goes with its bytes (R18: 78 lists, 89391 vertices: 77 ms of Build and about
// 135 ms of Promote at 500 MHz), so the frame's share is counted in list KiB; the turns behind the closed fade are forgiven by the pacer, and fewer, longer turns keep the
// number of game turns the opening runs behind the fade near what it is today (9-10).
struct WalkBudget {
    uint32_t maxKiB = 256;      // (GXV_PREWARM312_FRAME_KIB)
    uint32_t maxLists = 512;    // lists a frame at most (a stage of tiny shapes)
    uint32_t usedBytes = 0, lists = 0;
    void NewFrame() { usedBytes = 0; lists = 0; }
    bool Allow(uint32_t nextBytes) const { return lists == 0 || (lists < maxLists && usedBytes + nextBytes <= (maxKiB << 10)); }
    void Spend(uint32_t bytes) { usedBytes += bytes; ++lists; }
};

}  // namespace prewarm312
}  // namespace port
