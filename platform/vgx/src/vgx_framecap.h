// Frame capture / replay laboratory (diagnostic builds only: PORT_RUNTIME_DIAGNOSTICS).
//
// One picture's complete front-end input, in a compact portable file:
//   * the GX command stream the front end consumed for the picture (chunk boundaries kept: the same ProcessStream calls are made again),
//   * the front end's register state at the start of the picture (BP / XF / CP, palette memory), as a record the replay turns back into
//     ordinary register writes (BuildPrelude), so the replayed state is whatever the parser's own code makes of it,
//   * every range of guest memory the front end resolved during the picture (display lists, vertex arrays, textures, palettes, EFB copy
//     destinations), keyed by the console address the stream names, with its bytes.
// Replay feeds those bytes through the real front end, back end and GPU as often as asked (vgx_framecap_rt.h, vgx_galaxy.cpp).
//
// This header is pure (no front-end state): the file format, the memory-range recorder, the replay address map, the register prelude
// and the statistics. tests/vgx_framecap.cpp round-trips it on the host. The front end's reach into it is NoteRef() only.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "vgx_common.h"

namespace vgx::framecap {

constexpr uint32_t kVersion = 1;
// Kinds of reference (bit flags; a range may be several).
enum : uint32_t { kList = 1, kArray = 2, kTex = 4, kTlut = 8, kDest = 16 };
// Console address the replay gives the palette memory pages it loads back (BP 0x64 / 0x65): above any address the game uses.
constexpr uint32_t kTlutFakeBase = 0xE8000000u;
constexpr uint32_t kTlutPage = 512;

inline uint64_t Fnv64(const void* p, size_t n, uint64_t h = 0xCBF29CE484222325ull) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 0x100000001B3ull; }
    return h;
}

// ------------------------------------------------------------------------------------------------ the front end's view
// Called by the front end where it resolves a console address (gxAddr) to host memory (host, at least len readable bytes). One relaxed
// load of a null pointer when no capture is running; nothing at all in a quiet build.
struct Sink {
    virtual void Note(uint32_t gxAddr, const uint8_t* host, uint32_t len, uint32_t kind) = 0;
    virtual ~Sink() = default;
};
inline std::atomic<Sink*> g_sink{nullptr};
inline void NoteRef(uint32_t gxAddr, const uint8_t* host, uint32_t len, uint32_t kind) {
    if constexpr (diag::kEnabled) {
        Sink* const s = g_sink.load(std::memory_order_relaxed);
        if (__builtin_expect(s != nullptr, 0)) s->Note(gxAddr, host, len, kind);
    }
}

// ------------------------------------------------------------------------------------------------ guest memory
struct Seg {
    uint32_t addr = 0, len = 0, kinds = 0;
    std::vector<uint8_t> data;  // len bytes; empty: not materialised (all zero: an EFB copy destination that nothing read)
    uint8_t* ext = nullptr;     // replay: the bytes live here instead (the game's own RAM bank, loaded in place)
    const uint8_t* bytes() const { return ext ? ext : (data.empty() ? nullptr : data.data()); }
};
using MemMap = std::map<uint32_t, Seg>;

// The union of the ranges the front end resolved, with their bytes. Overlapping or touching ranges become one. The first bytes seen win
// (a range the game rewrote later in the picture keeps what the front end read first), except over destination-only (zero) ranges.
class MemSet {
public:
    explicit MemSet(uint64_t budgetBytes) : budget_(budgetBytes) {}
    // host == nullptr: reserve [addr, addr + len) as zeros (an EFB copy destination).
    void Add(uint32_t addr, const uint8_t* host, uint32_t len, uint32_t kind) {
        if (!len) return;
        uint64_t end = static_cast<uint64_t>(addr) + len;
        if (end > 0x100000000ull) end = 0x100000000ull;
        len = static_cast<uint32_t>(end - addr);
        const bool dest = host == nullptr;
        auto it = segs_.upper_bound(addr);
        if (it != segs_.begin()) {
            auto p = std::prev(it);
            if (static_cast<uint64_t>(p->first) + p->second.len >= addr) it = p;
        }
        auto first = it, last = it;
        uint64_t lo = addr, hi = end;
        while (last != segs_.end() && last->first <= hi) {
            lo = std::min<uint64_t>(lo, last->first);
            hi = std::max<uint64_t>(hi, static_cast<uint64_t>(last->first) + last->second.len);
            ++last;
        }
        if (first == last) { // nothing near: a new range
            Seg s;
            s.addr = addr; s.len = len; s.kinds = kind;
            if (!dest) {
                if (!Room(len)) return;
                s.data.assign(host, host + len);
                stored_ += len;
            }
            segs_.emplace(addr, std::move(s));
            return;
        }
        if (std::next(first) == last && first->first <= addr && static_cast<uint64_t>(first->first) + first->second.len >= end) { // covered
            Seg& s = first->second;
            s.kinds |= kind;
            if (!dest && s.data.empty()) { // a zero reservation read for real: the bytes replace the zeros
                if (!Room(s.len)) return;
                s.data.assign(s.len, 0);
                stored_ += s.len;
                std::memcpy(s.data.data() + (addr - s.addr), host, len);
            }
            return;
        }
        // Merge: the new bytes first, then what the existing ranges hold over them.
        Seg n;
        n.addr = static_cast<uint32_t>(lo);
        n.len = static_cast<uint32_t>(hi - lo);
        n.kinds = kind;
        bool anyData = !dest;
        uint64_t freed = 0;
        for (auto i = first; i != last; ++i) {
            n.kinds |= i->second.kinds;
            if (!i->second.data.empty()) { anyData = true; freed += i->second.data.size(); }
        }
        if (anyData) {
            if (stored_ - freed + n.len > budget_) { ++dropped_; return; }
            n.data.assign(n.len, 0);
            if (!dest) std::memcpy(n.data.data() + (addr - n.addr), host, len);
            for (auto i = first; i != last; ++i)
                if (!i->second.data.empty()) std::memcpy(n.data.data() + (i->first - n.addr), i->second.data.data(), i->second.len);
            stored_ = stored_ - freed + n.len;
        }
        segs_.erase(first, last);
        segs_.emplace(n.addr, std::move(n));
    }
    MemMap& Map() { return segs_; }
    uint64_t Stored() const { return stored_; }
    uint32_t Dropped() const { return dropped_; }
    void Clear() { segs_.clear(); stored_ = 0; dropped_ = 0; }

private:
    bool Room(uint64_t n) {
        if (stored_ + n > budget_) { ++dropped_; return false; }
        return true;
    }
    MemMap segs_;
    uint64_t budget_;
    uint64_t stored_ = 0;
    uint32_t dropped_ = 0;
};

// Replay's resolver: console address -> the loaded bytes, with the readable bytes that follow.
class AddrMap {
public:
    void Build(MemMap& m) {
        v_.clear();
        for (auto& kv : m) {
            Seg& s = kv.second;
            const uint8_t* p = s.bytes();
            if (!p) continue;
            v_.push_back({s.addr, s.len, p});
        }
    }
    const uint8_t* Resolve(uint32_t addr, uint32_t* avail) const {
        *avail = 0;
        size_t lo = 0, hi = v_.size();
        while (lo < hi) { // last entry with start <= addr
            const size_t mid = (lo + hi) / 2;
            if (v_[mid].addr <= addr) lo = mid + 1; else hi = mid;
        }
        if (!lo) return nullptr;
        const E& e = v_[lo - 1];
        const uint64_t off = static_cast<uint64_t>(addr) - e.addr;
        if (off >= e.len) return nullptr;
        *avail = static_cast<uint32_t>(e.len - off);
        return e.p + off;
    }
    size_t Count() const { return v_.size(); }

private:
    struct E { uint32_t addr, len; const uint8_t* p; };
    std::vector<E> v_;
};

// ------------------------------------------------------------------------------------------------ register state
// Portable copy of the front end's register file at the start of the picture (the fields vgx::State keeps as raw registers).
struct StateSnap {
    uint32_t bp[256] = {};
    int32_t tevReg[16] = {}, tevKonst[16] = {};  // [register][r, g, b, a], PREV, REG0..2
    uint32_t xfPos[256] = {};                    // XF 0x0000..0x00FF (float bits)
    uint32_t xfNrm[96] = {};                     // 0x0400..0x045F
    uint32_t xfPost[256] = {};                   // 0x0500..0x05FF
    uint32_t xfLight[128] = {};                  // 0x0600..0x067F
    uint32_t xfReg[0x58] = {};                   // 0x1000..0x1057
    uint32_t cpRaw[26] = {}, cpRawValid = 0;     // CP 0x50, 0x60, 0x70..0x97 as last written
    uint32_t matIdxA = 0, matIdxB = 0;           // CP 0x30 / 0x40
    uint32_t cpBase[16] = {}, cpStride[16] = {}; // CP 0xA0+n / 0xB0+n
    uint32_t efbW = 640, efbH = 456;
    struct Run { uint16_t slot, pages; };        // palette memory pages in use (the bytes are memory ranges at kTlutFakeBase + slot * 512)
    std::vector<Run> tlut;
};

inline void Be32(std::vector<uint8_t>& o, uint32_t v) {
    o.push_back(static_cast<uint8_t>(v >> 24)); o.push_back(static_cast<uint8_t>(v >> 16));
    o.push_back(static_cast<uint8_t>(v >> 8));  o.push_back(static_cast<uint8_t>(v));
}
inline void Be16(std::vector<uint8_t>& o, uint32_t v) { o.push_back(static_cast<uint8_t>(v >> 8)); o.push_back(static_cast<uint8_t>(v)); }

// The command bytes that put a front end into `s`: palette loads, BP writes (but not the registers that act: PE sync, copy trigger,
// palette load), XF memory and registers, CP registers. Applied before every replayed run, so each run starts from the same state.
inline void BuildPrelude(const StateSnap& s, std::vector<uint8_t>& o) {
    o.clear();
    // palette memory: BP 0x64 = source address >> 5, BP 0x65 = slot | count (units of 32 bytes) << 10; at most 0x7FF units a load
    for (const StateSnap::Run& r : s.tlut) {
        uint32_t slot = r.slot, pages = r.pages;
        while (pages) {
            const uint32_t n = std::min<uint32_t>(pages, 127u);
            o.push_back(0x61); Be32(o, (0x64u << 24) | (((kTlutFakeBase + slot * kTlutPage) >> 5) & 0xFFFFFFu));
            o.push_back(0x61); Be32(o, (0x65u << 24) | (slot & 0x3FFu) | ((n * (kTlutPage / 32)) << 10));
            slot += n; pages -= n;
        }
    }
    for (uint32_t r = 0; r < 256; ++r) {
        if (r == 0x45 || r == 0x47 || r == 0x48 || r == 0x52 || r == 0x64 || r == 0x65 || r == 0xFE || r == 0xFF || (r >= 0xE0 && r <= 0xE7)) continue;
        o.push_back(0x61); Be32(o, (r << 24) | (s.bp[r] & 0xFFFFFFu));
    }
    for (int i = 0; i < 4; ++i) { // TEV colour registers and konst colours (BP 0xE0..0xE7: RA then BG, bit 23 selects konst)
        for (int k = 0; k < 2; ++k) {
            const int32_t* c = (k ? s.tevKonst : s.tevReg) + i * 4;
            const uint32_t ra = (static_cast<uint32_t>(c[0]) & 0x7FFu) | ((static_cast<uint32_t>(c[3]) & 0x7FFu) << 12) | (k ? 0x800000u : 0u);
            const uint32_t bg = (static_cast<uint32_t>(c[2]) & 0x7FFu) | ((static_cast<uint32_t>(c[1]) & 0x7FFu) << 12) | (k ? 0x800000u : 0u);
            o.push_back(0x61); Be32(o, ((0xE0u + i * 2) << 24) | ra);
            o.push_back(0x61); Be32(o, ((0xE1u + i * 2) << 24) | bg);
        }
    }
    auto xf = [&](uint32_t addr, const uint32_t* w, uint32_t n) {
        for (uint32_t i = 0; i < n;) {
            const uint32_t c = std::min<uint32_t>(16u, n - i);
            o.push_back(0x10); Be16(o, c - 1); Be16(o, addr + i);
            for (uint32_t j = 0; j < c; ++j) Be32(o, w[i + j]);
            i += c;
        }
    };
    xf(0x0000, s.xfPos, 256);
    xf(0x0400, s.xfNrm, 96);
    xf(0x0500, s.xfPost, 256);
    xf(0x0600, s.xfLight, 128);
    xf(0x1000, s.xfReg, 0x58);
    auto cp = [&](uint32_t reg, uint32_t v) { o.push_back(0x08); o.push_back(static_cast<uint8_t>(reg)); Be32(o, v); };
    cp(0x30, s.matIdxA);
    cp(0x40, s.matIdxB);
    for (uint32_t slot = 0; slot < 26; ++slot) {
        if (!((s.cpRawValid >> slot) & 1u)) continue;
        const uint32_t reg = slot == 0 ? 0x50u : slot == 1 ? 0x60u : 0x70u + (((slot - 2) >> 3) << 4) + ((slot - 2) & 7u);
        cp(reg, s.cpRaw[slot]);
    }
    for (uint32_t n = 0; n < 16; ++n) { cp(0xA0 + n, s.cpBase[n]); cp(0xB0 + n, s.cpStride[n]); }
}

// ------------------------------------------------------------------------------------------------ the capture file
struct Capture {
    std::vector<std::pair<std::string, std::string>> meta;  // key = value text lines
    StateSnap state;
    std::vector<uint32_t> chunkLen;                          // the ProcessStream calls, by byte count
    std::vector<uint8_t> stream;                             // all chunks, concatenated
    MemMap mem;
    std::string Meta(const std::string& key, const std::string& dflt = "") const {
        for (const auto& kv : meta) if (kv.first == key) return kv.second;
        return dflt;
    }
    void SetMeta(const std::string& key, const std::string& value) {
        for (auto& kv : meta) if (kv.first == key) { kv.second = value; return; }
        meta.emplace_back(key, value);
    }
};

struct Writer { virtual bool Put(const void* p, size_t n) = 0; virtual ~Writer() = default; };
struct Reader { virtual bool Get(void* p, size_t n) = 0; virtual ~Reader() = default; };
// Where Read puts the bytes of a range (replay on the console: guest RAM, in place). Null return: use a vector.
using AllocFn = uint8_t* (*)(void* user, uint32_t addr, uint32_t len);

namespace fmt {
constexpr char kMagic[8] = {'G', 'X', 'F', 'C', 'A', 'P', '1', 0};
constexpr uint32_t Tag(const char (&t)[5]) { return static_cast<uint32_t>(t[0]) | (static_cast<uint32_t>(t[1]) << 8) | (static_cast<uint32_t>(t[2]) << 16) | (static_cast<uint32_t>(t[3]) << 24); }
constexpr uint32_t kMeta = Tag("META"), kStat = Tag("STAT"), kStrm = Tag("STRM"), kRngs = Tag("RNGS"), kBlob = Tag("BLOB"), kEnd = Tag("END_");
inline void Le32(std::vector<uint8_t>& o, uint32_t v) { for (int i = 0; i < 4; ++i) o.push_back(static_cast<uint8_t>(v >> (8 * i))); }
inline uint32_t Rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }
// A section: tag, flags (0), payload length (u64), payload, FNV-1a of the payload (u64). Payload pieces are hashed as they are written.
struct SecWriter {
    Writer& w;
    uint64_t h = 0;
    bool ok = true;
    explicit SecWriter(Writer& wr, uint32_t tag, uint64_t len) : w(wr) {
        std::vector<uint8_t> hd;
        Le32(hd, tag); Le32(hd, 0); Le32(hd, static_cast<uint32_t>(len)); Le32(hd, static_cast<uint32_t>(len >> 32));
        ok = w.Put(hd.data(), hd.size());
        h = 0xCBF29CE484222325ull;
    }
    void Put(const void* p, size_t n) { if (!n) return; h = Fnv64(p, n, h); ok = ok && w.Put(p, n); }
    bool Finish() {
        std::vector<uint8_t> t;
        Le32(t, static_cast<uint32_t>(h)); Le32(t, static_cast<uint32_t>(h >> 32));
        return ok && w.Put(t.data(), t.size());
    }
};
} // namespace fmt

inline bool Write(const Capture& c, Writer& w) {
    using namespace fmt;
    std::vector<uint8_t> b;
    b.insert(b.end(), kMagic, kMagic + 8);
    Le32(b, kVersion);
    if (!w.Put(b.data(), b.size())) return false;
    { // META
        std::string t;
        for (const auto& kv : c.meta) t += kv.first + "=" + kv.second + "\n";
        SecWriter s(w, kMeta, t.size());
        s.Put(t.data(), t.size());
        if (!s.Finish()) return false;
    }
    { // STAT
        std::vector<uint8_t> o;
        const StateSnap& st = c.state;
        for (uint32_t v : st.bp) Le32(o, v);
        for (int32_t v : st.tevReg) Le32(o, static_cast<uint32_t>(v));
        for (int32_t v : st.tevKonst) Le32(o, static_cast<uint32_t>(v));
        for (uint32_t v : st.xfPos) Le32(o, v);
        for (uint32_t v : st.xfNrm) Le32(o, v);
        for (uint32_t v : st.xfPost) Le32(o, v);
        for (uint32_t v : st.xfLight) Le32(o, v);
        for (uint32_t v : st.xfReg) Le32(o, v);
        for (uint32_t v : st.cpRaw) Le32(o, v);
        Le32(o, st.cpRawValid); Le32(o, st.matIdxA); Le32(o, st.matIdxB);
        for (uint32_t v : st.cpBase) Le32(o, v);
        for (uint32_t v : st.cpStride) Le32(o, v);
        Le32(o, st.efbW); Le32(o, st.efbH);
        Le32(o, static_cast<uint32_t>(st.tlut.size()));
        for (const StateSnap::Run& r : st.tlut) Le32(o, r.slot | (static_cast<uint32_t>(r.pages) << 16));
        SecWriter s(w, kStat, o.size());
        s.Put(o.data(), o.size());
        if (!s.Finish()) return false;
    }
    { // STRM
        std::vector<uint8_t> o;
        Le32(o, static_cast<uint32_t>(c.chunkLen.size()));
        for (uint32_t n : c.chunkLen) Le32(o, n);
        SecWriter s(w, kStrm, o.size() + c.stream.size());
        s.Put(o.data(), o.size());
        s.Put(c.stream.data(), c.stream.size());
        if (!s.Finish()) return false;
    }
    { // RNGS then BLOB
        std::vector<uint8_t> o;
        uint64_t blob = 0;
        Le32(o, static_cast<uint32_t>(c.mem.size()));
        for (const auto& kv : c.mem) {
            const Seg& g = kv.second;
            const uint8_t* p = g.bytes();
            Le32(o, g.addr); Le32(o, g.len); Le32(o, g.kinds); Le32(o, p ? 1u : 0u);
            if (p) blob += g.len;
        }
        SecWriter s(w, kRngs, o.size());
        s.Put(o.data(), o.size());
        if (!s.Finish()) return false;
        SecWriter bl(w, kBlob, blob);
        for (const auto& kv : c.mem) if (const uint8_t* p = kv.second.bytes()) bl.Put(p, kv.second.len);
        if (!bl.Finish()) return false;
    }
    { SecWriter s(w, kEnd, 0); if (!s.Finish()) return false; }
    return true;
}

// Reads a capture. `alloc` (optional) supplies the memory for the ranges' bytes. Returns an empty string on success, else why not.
inline std::string Read(Capture& c, Reader& r, AllocFn alloc = nullptr, void* allocUser = nullptr, uint64_t maxBytes = 1ull << 30) {
    using namespace fmt;
    c = Capture();
    uint8_t hd[12];
    if (!r.Get(hd, 12)) return "short file";
    if (std::memcmp(hd, kMagic, 8) != 0) return "not a frame capture";
    if (Rd32(hd + 8) != kVersion) return "unsupported version " + std::to_string(Rd32(hd + 8));
    bool haveStat = false, haveStrm = false, haveRngs = false, haveBlob = false, end = false;
    std::vector<uint32_t> segFlags;
    while (!end) {
        uint8_t sh[16];
        if (!r.Get(sh, 16)) return "short file (section header)";
        const uint32_t tag = Rd32(sh);
        const uint64_t len = Rd32(sh + 8) | (static_cast<uint64_t>(Rd32(sh + 12)) << 32);
        if (len > maxBytes) return "section too large";
        uint64_t h = 0xCBF29CE484222325ull;
        auto get = [&](void* p, size_t n) { if (!r.Get(p, n)) return false; h = Fnv64(p, n, h); return true; };
        std::vector<uint8_t> pl;
        if (tag != kBlob) {
            pl.resize(static_cast<size_t>(len));
            if (len && !get(pl.data(), pl.size())) return "short file (section)";
        } else {
            if (!haveRngs) return "BLOB before RNGS";
            uint64_t want = 0;
            size_t i = 0;
            for (auto& kv : c.mem) { if (segFlags[i++] & 1u) want += kv.second.len; }
            if (want != len) return "BLOB length does not match RNGS";
            i = 0;
            for (auto& kv : c.mem) {
                Seg& g = kv.second;
                if (segFlags[i++] & 1u) {
                    uint8_t* dst = alloc ? alloc(allocUser, g.addr, g.len) : nullptr;
                    if (dst) g.ext = dst; else { g.data.resize(g.len); dst = g.data.data(); }
                    if (!get(dst, g.len)) return "short file (blob)";
                } else {
                    uint8_t* dst = alloc ? alloc(allocUser, g.addr, g.len) : nullptr;
                    if (dst) { g.ext = dst; std::memset(dst, 0, g.len); } else g.data.assign(g.len, 0);
                }
            }
            haveBlob = true;
        }
        uint8_t tl[8];
        if (!r.Get(tl, 8)) return "short file (section trailer)";
        const uint64_t want = Rd32(tl) | (static_cast<uint64_t>(Rd32(tl + 4)) << 32);
        if (want != h) return "checksum mismatch";
        const uint8_t* p = pl.data();
        if (tag == kMeta) {
            std::string t(pl.begin(), pl.end());
            size_t at = 0;
            while (at < t.size()) {
                size_t nl = t.find('\n', at);
                if (nl == std::string::npos) nl = t.size();
                const std::string line = t.substr(at, nl - at);
                const size_t eq = line.find('=');
                if (eq != std::string::npos) c.meta.emplace_back(line.substr(0, eq), line.substr(eq + 1));
                at = nl + 1;
            }
        } else if (tag == kStat) {
            const size_t fixed = (256 + 16 + 16 + 256 + 96 + 256 + 128 + 0x58 + 26 + 3 + 16 + 16 + 2 + 1) * 4;
            if (pl.size() < fixed) return "short state record";
            StateSnap& st = c.state;
            size_t at = 0;
            auto u = [&]() { const uint32_t v = Rd32(p + at); at += 4; return v; };
            for (uint32_t& v : st.bp) v = u();
            for (int32_t& v : st.tevReg) v = static_cast<int32_t>(u());
            for (int32_t& v : st.tevKonst) v = static_cast<int32_t>(u());
            for (uint32_t& v : st.xfPos) v = u();
            for (uint32_t& v : st.xfNrm) v = u();
            for (uint32_t& v : st.xfPost) v = u();
            for (uint32_t& v : st.xfLight) v = u();
            for (uint32_t& v : st.xfReg) v = u();
            for (uint32_t& v : st.cpRaw) v = u();
            st.cpRawValid = u(); st.matIdxA = u(); st.matIdxB = u();
            for (uint32_t& v : st.cpBase) v = u();
            for (uint32_t& v : st.cpStride) v = u();
            st.efbW = u(); st.efbH = u();
            const uint32_t n = u();
            if (pl.size() < fixed + static_cast<size_t>(n) * 4) return "short state record (palette runs)";
            for (uint32_t i = 0; i < n; ++i) { const uint32_t v = u(); st.tlut.push_back({static_cast<uint16_t>(v & 0xFFFF), static_cast<uint16_t>(v >> 16)}); }
            haveStat = true;
        } else if (tag == kStrm) {
            if (pl.size() < 4) return "short stream record";
            const uint32_t n = Rd32(p);
            if (pl.size() < 4 + static_cast<size_t>(n) * 4) return "short stream record (chunks)";
            uint64_t total = 0;
            for (uint32_t i = 0; i < n; ++i) { c.chunkLen.push_back(Rd32(p + 4 + i * 4)); total += c.chunkLen.back(); }
            if (pl.size() != 4 + static_cast<size_t>(n) * 4 + total) return "stream length does not match its chunks";
            c.stream.assign(pl.begin() + 4 + n * 4, pl.end());
            haveStrm = true;
        } else if (tag == kRngs) {
            if (pl.size() < 4) return "short range record";
            const uint32_t n = Rd32(p);
            if (pl.size() != 4 + static_cast<size_t>(n) * 16) return "range record length";
            for (uint32_t i = 0; i < n; ++i) {
                Seg g;
                g.addr = Rd32(p + 4 + i * 16); g.len = Rd32(p + 8 + i * 16); g.kinds = Rd32(p + 12 + i * 16);
                segFlags.push_back(Rd32(p + 16 + i * 16));
                if (!c.mem.emplace(g.addr, std::move(g)).second) return "duplicate range";
            }
            haveRngs = true;
        } else if (tag == kEnd) {
            end = true;
        }
    }
    if (!haveStat || !haveStrm || !haveRngs || !haveBlob) return "missing section";
    return "";
}

// File helpers (stdio).
struct FileWriter : Writer {
    FILE* f;
    explicit FileWriter(FILE* file) : f(file) {}
    bool Put(const void* p, size_t n) override { return std::fwrite(p, 1, n, f) == n; }
};
struct FileReader : Reader {
    FILE* f;
    explicit FileReader(FILE* file) : f(file) {}
    bool Get(void* p, size_t n) override { return std::fread(p, 1, n, f) == n; }
};
struct VecWriter : Writer {
    std::vector<uint8_t> v;
    bool Put(const void* p, size_t n) override { const uint8_t* b = static_cast<const uint8_t*>(p); v.insert(v.end(), b, b + n); return true; }
};
struct VecReader : Reader {
    const std::vector<uint8_t>& v;
    size_t at = 0;
    explicit VecReader(const std::vector<uint8_t>& vec) : v(vec) {}
    bool Get(void* p, size_t n) override { if (at + n > v.size()) return false; std::memcpy(p, v.data() + at, n); at += n; return true; }
};

// ------------------------------------------------------------------------------------------------ statistics
// Samples of one quantity over the runs (microseconds, or any unit).
struct Series {
    std::vector<double> v;
    void Add(double x) { v.push_back(x); }
    size_t N() const { return v.size(); }
    double Pct(double p) const {
        if (v.empty()) return 0.0;
        std::vector<double> s = v;
        std::sort(s.begin(), s.end());
        const double pos = p * (static_cast<double>(s.size()) - 1.0);
        const size_t lo = static_cast<size_t>(pos);
        const size_t hi = std::min(lo + 1, s.size() - 1);
        return s[lo] + (s[hi] - s[lo]) * (pos - static_cast<double>(lo));
    }
    double Median() const { return Pct(0.5); }
    double P95() const { return Pct(0.95); }
    double Mean() const { double t = 0; for (double x : v) t += x; return v.empty() ? 0.0 : t / static_cast<double>(v.size()); }
    double Min() const { return v.empty() ? 0.0 : *std::min_element(v.begin(), v.end()); }
    double Max() const { return v.empty() ? 0.0 : *std::max_element(v.begin(), v.end()); }
    // "framereplay: stat <name> n=.. med=.. p95=.. mean=.. min=.. max=.." (framelab/compare.py reads these lines)
    std::string Line(const char* name) const {
        char b[200];
        std::snprintf(b, sizeof b, "framereplay: stat %s n=%u med=%.1f p95=%.1f mean=%.1f min=%.1f max=%.1f", name, static_cast<unsigned>(N()), Median(), P95(), Mean(), Min(), Max());
        return b;
    }
};

} // namespace vgx::framecap
