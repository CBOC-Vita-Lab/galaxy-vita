// GXV_FE_KEEP (front end): a J3D shape's retained call kept whole, in one place. Included by vgx_dlcache.cpp (namespace vgx) after the retained records and
// vgx_direct_dl.inc. The idea is Melee's kept draw (its GXV_FE_FAST), cut to what holds for J3D here: Melee's packets name their material and geometry, so a
// whole draw could be kept; a J3D draw is a stream of register writes, and keeping that was tried (GXV_J3DNATIVE=5) and costs more than it saves.
//
// A retained call that is a hit (GXV_RETAINED) reads its record (five lines of the console's 32 bytes), the cache entry (three or four, in no order), the entry's
// run and its bounds (two or three each, from the heap): some thirteen lines for about 200 bytes. All of it is the same picture after picture. Here the bytes a
// hit uses lie together (ShapeCard: seven or eight lines, made in drawing order), and the entry is not touched at all.
//
// What a card depends on, and how a change is seen:
//   the list, its size, the handle        compared
//   the vertex state                      the raw CP words and the array bases / strides, compared (as RtSameVertexState)
//   the list's and the arrays' bytes      their write generations (as RtTest), asked again only when the guest write epoch moved (as StateListFastHit)
//   the entry: built again, no longer     StampMove, the one way rpStamp moves, ends the card
//     the list's first variant ...
//   the entry freed                       ShapeCardDrop, in Free
//   its age (lastUse)                     kept in the card; LastUseOf and every sweep read it back
// The draw itself is EmitStaticRun's, unchanged: culling, resolution (the card has the shape's key template, GXV_DIRECT_J3D), the job.
// Not kept: lists with more than one run or four indexed arrays, copies into the arena, and any of the switches that put more than a run and its bounds behind
// a call (instances, clusters, view lists, occluders, packed vertices, reordered indices).
//
//   GXV_FE_KEEP=0  off (default until a console run with =2 is clean)   =1  on    =2  check: a would-be hit is compared with the entry the ordinary path ends at, field by field; the ordinary path draws
// Log: "fe-keep:" every 600 pictures while on ("WRONG" must be 0).
#if defined(VGX_CLONE_B)
namespace {
__attribute__((noinline)) void StampMove(Entry& e) { ++e.rpStamp; }
__attribute__((noinline)) void ShapeCardDrop(Entry&) {}
__attribute__((noinline)) uint64_t LastUseOf(const Entry& e) { return e.lastUse; }
__attribute__((noinline)) void ShapeCardsSweep(uint64_t) {}
}
void CallListKept(const uint8_t* list, uint32_t nbytes, uint32_t handle) { CallListRetained(list, nbytes, handle); }
void ShapeKeepCounters(uint64_t out[8]) { for (int i = 0; i < 8; ++i) out[i] = 0; }
#else
namespace {
constexpr uint32_t kCardArr = 4, kCardMax = 768; // (a busy picture calls 300 to 450 shapes)
struct alignas(32) ShapeCard {
    // who
    const uint8_t* list;
    uint32_t handle, nbytes;
    uint32_t vcd[2], vat[3];
    // still the same?
    uint64_t checkedEpoch, genList;
    uint32_t rawNeed;             // the CP words that must be known (State::cpRawValid)
    uint8_t fmt, nArr, nBox, live;
    uint8_t arrAt[kCardArr];      // the arrays' numbers
    uint32_t totalVerts;
    // the run, as EmitStaticRun takes it
    uint32_t bufId, layoutMask, vtxByteOffset, vtxFirst, vtxCount, idxOffset, idxCount, prims;
    uint32_t posMtxMax;
    uint8_t primKind, spare;
    uint16_t slot;                // the retained record's
    uint64_t use;                 // the entry's lastUse
    dj::Keys dj;
    RtArr arr[kCardArr];
    RowBox box[2];                // the bounds of a rigid list; one with matrix rows keeps them in its entry (`boxes`)
    RowBox* boxes;
    Entry* e;
};
static_assert(sizeof(void*) != 4 || (offsetof(ShapeCard, bufId) == 64 && offsetof(ShapeCard, arr) == 128), "ShapeCard: whole lines on the console");
ShapeCard* g_cards = nullptr;       // [0] is nobody's
uint16_t g_cardAt[kRtSlots];        // by the retained record's slot: the card, 0 none
uint16_t g_cardFree[kCardMax];
uint32_t g_cardFreeN = 0, g_cardN = 1;
uint8_t g_cardNo[kRtSlots]; // by slot: calls that were no hit since the last sweep; kCardNo: no card before the next one
constexpr uint8_t kCardNo = 8;
struct CardStats { uint64_t calls = 0, hits = 0, made = 0, ended = 0, refused = 0, full = 0, checked = 0, wrong = 0; } g_cardStats;
bool g_cardOff = false;             // (no memory)

void CardEnd(uint32_t at) {
    ShapeCard& c = g_cards[at];
    if (!c.live) return;
    if (c.e->lastUse < c.use) c.e->lastUse = c.use;
    c.e->card = 0;
    if (g_cardAt[c.slot] == at) g_cardAt[c.slot] = 0;
    c.live = 0;
    g_cardFree[g_cardFreeN++] = static_cast<uint16_t>(at);
    ++g_cardStats.ended;
}
__attribute__((noinline)) void StampMove(Entry& e) {
    ++e.rpStamp;
    if (__builtin_expect(e.card != 0, 0)) CardEnd(e.card);
}
__attribute__((noinline)) void ShapeCardDrop(Entry& e) { if (e.card) CardEnd(e.card); }
__attribute__((noinline)) uint64_t LastUseOf(const Entry& e) { return e.card ? std::max(e.lastUse, g_cards[e.card].use) : e.lastUse; }
__attribute__((noinline)) void ShapeCardsSweep(uint64_t age) {
    if (!g_cards) return;
    for (uint32_t i = 1; i < g_cardN; ++i) {
        ShapeCard& c = g_cards[i];
        if (!c.live) continue;
        if (c.e->lastUse < c.use) c.e->lastUse = c.use;
        if (age - c.use > 120) CardEnd(i);
    }
    std::memset(g_cardNo, 0, sizeof g_cardNo);
}

// Whether the call would end at c's entry (nothing is changed but the epoch it was last found current at, and SyncVertexArrays).
inline bool CardCurrent(ShapeCard& c, const uint8_t* list, uint32_t nbytes, uint32_t handle) {
    if (c.list != list || c.handle != handle || c.nbytes != nbytes) return false;
    const uint32_t f = c.fmt;
    if ((g.cpRawValid & c.rawNeed) != c.rawNeed || g.cpRaw[0] != c.vcd[0] || g.cpRaw[1] != c.vcd[1] || g.cpRaw[2 + f] != c.vat[0] || g.cpRaw[10 + f] != c.vat[1] ||
        g.cpRaw[18 + f] != c.vat[2]) return false;
#if !(defined(GXV_FE_KEEP_MUTANT) && GXV_FE_KEEP_MUTANT == 1)
    for (uint32_t k = 0; k < c.nArr; ++k)
        if (g.cpBase[c.arrAt[k]] != c.arr[k].base || g.cpStride[c.arrAt[k]] != c.arr[k].stride) return false;
#endif
    SyncVertexArrays();
    const uint64_t epoch = GuestWriteEpochFe();
    if (c.checkedEpoch != epoch) {
        GuestFenceAfterEpoch(); // (the epoch is read before the generations it vouches for)
#if !(defined(GXV_FE_KEEP_MUTANT) && GXV_FE_KEEP_MUTANT == 2)
        if (GuestWriteGenerationFe(list, nbytes) != c.genList) return false;
        for (uint32_t k = 0; k < c.nArr; ++k)
            if (GuestWriteGenerationFe(c.arr[k].p, c.arr[k].n) != c.arr[k].gen) return false;
#endif
        c.checkedEpoch = epoch;
    }
    return true;
}
// Emit's static branch for the card's one run, inside DjEmit's use of the key template.
inline void CardEmit(ShapeCard& c, const uint8_t* list) {
    stats::Frame& fr = stats::Cur();
    ++fr.streams;
    fr.streamBytes += c.nbytes;
    const uint32_t before = dj::Resolves();
    const uint64_t other = dj::OtherRuns();
    const bool dj = dj::Mode() != 0 && dj::Usable(), had = c.dj.valid;
    if (dj && had) {
        dj::g_armed = &c.dj;
        if (dj::Mode() == 2) { dj::g_armedHandle = c.handle; dj::g_armedList = list; }
        dj::CountArmed();
    }
    SetPendingPosMtxMax(c.posMtxMax);
    if (c.nBox) SetPendingBounds(c.boxes, c.nBox);
    EmitStaticRun(c.primKind, c.layoutMask, c.vtxCount, c.idxCount, c.prims, c.bufId, c.vtxByteOffset, c.idxOffset, c.vtxFirst);
    SetPendingBounds(nullptr, 0);
    fr.primsDL += c.prims;
    fr.vertsDL += c.vtxCount;
    if (dj) {
        dj::g_armed = nullptr;
        if ((!had || dj::OtherRuns() != other) && dj::Capture(c.dj, before)) dj::CountCapture();
    }
}
// The fields a hit uses, from the entry; false: a call of it is more than a run and its bounds.
bool CardFill(ShapeCard& c, Entry& e) {
    if (!e.bufId || e.raced || e.fails || e.runs.size() != 1 || e.copyable || e.rowBoxes.size() > 255 || !e.face.empty() || !e.t27.empty() || !e.clusters.empty() || __builtin_popcount(e.fmtMask) != 1) return false;
    if (!e.rowBoxes.empty() && !e.rowBoxes[0].drawn) return false; // (its first use is still to come, GXV_STATICCULL)
    const Run& r = e.runs[0];
    if (r.occ || r.idxAlt != ~0u || r.instBuf || r.vqK || r.clN) return false;
    c.nArr = 0;
    for (uint32_t m = (e.idxMask >> 9) & 0xFFFu; m; m &= m - 1) {
        if (c.nArr == kCardArr) return false;
        const uint32_t i = static_cast<uint32_t>(__builtin_ctz(m));
        const ArrUse& a = e.arr[i];
        if (a.gen == ~0ull) return false;
        c.arrAt[c.nArr] = static_cast<uint8_t>(i);
        c.arr[c.nArr++] = RtArr{g.cpBase[i], g.cpStride[i], a.p + a.lo, a.hi - a.lo, a.gen};
    }
    if (e.genList == ~0ull) return false;
    const uint32_t f = static_cast<uint32_t>(__builtin_ctz(e.fmtMask));
    c.list = e.list;
    c.nbytes = e.nbytes;
    c.rawNeed = kRtRawVcd | RtRawFmt(f);
    c.fmt = static_cast<uint8_t>(f);
    c.vcd[0] = g.cpRaw[0]; c.vcd[1] = g.cpRaw[1];
    c.vat[0] = g.cpRaw[2 + f]; c.vat[1] = g.cpRaw[10 + f]; c.vat[2] = g.cpRaw[18 + f];
    c.genList = e.genList;
    c.totalVerts = e.totalVerts;
    c.bufId = e.bufId;
    c.layoutMask = r.layoutMask;
    c.vtxByteOffset = AbsoluteIndices() ? 0 : r.vtxByteOffset;
    c.vtxFirst = r.vtxFirst; c.vtxCount = r.vtxCount;
    c.idxOffset = r.idxOffset; c.idxCount = r.idxCount;
    c.prims = r.prims; c.posMtxMax = r.posMtxMax; c.primKind = r.primKind;
    c.nBox = static_cast<uint8_t>(e.rowBoxes.size());
    c.boxes = e.rowBoxes.data();
    if (c.nBox && c.nBox <= 2) { std::memcpy(static_cast<void*>(c.box), e.rowBoxes.data(), c.nBox * sizeof(RowBox)); c.boxes = c.box; }
    c.e = &e;
    return true;
}
// After the ordinary path: a card, when it left a retained record that is current.
__attribute__((noinline)) void CardMake(uint32_t slot, const uint8_t* list, uint32_t nbytes, uint32_t handle) {
    const RtSlot& s = g_rtSlots[slot];
    if (s.handle != handle || s.list != list || s.nbytes != nbytes || !s.e || s.epoch != g_rpEpoch || s.e->rpStamp != s.stamp || s.inst || !RtSameVertexState(s)) return;
    Entry& e = *s.e;
    if (!e.bufId) { // (copied into the arena at every use: no card; or its next use promotes it: asked again then)
        if (!e.promotable) { ++g_cardStats.refused; g_cardNo[slot] = kCardNo; }
        return;
    }
    if (!e.rowBoxes.empty() && !e.rowBoxes[0].drawn) return;
    if (e.card) CardEnd(e.card); // (another handle's, or this one's with older generations)
    if (g_cardAt[slot]) CardEnd(g_cardAt[slot]);
    const uint32_t at = g_cardFreeN ? g_cardFree[g_cardFreeN - 1] : g_cardN;
    if (at >= kCardMax) { ++g_cardStats.full; return; }
    ShapeCard& c = g_cards[at];
    if (!CardFill(c, e)) { ++g_cardStats.refused; g_cardNo[slot] = kCardNo; return; }
    if (g_cardFreeN) --g_cardFreeN; else ++g_cardN;
    c.handle = handle;
    c.slot = static_cast<uint16_t>(slot);
    c.checkedEpoch = ~0ull;
    c.use = e.lastUse;
    c.dj = s.dj;
    c.live = 1;
    e.card = static_cast<uint16_t>(at);
    g_cardAt[slot] = static_cast<uint16_t>(at);
    ++g_cardStats.made;
}
// (GXV_FE_KEEP=2) the card c would be drawn; the ordinary path ended at `out` (null: it did not end at a hit of the list's first variant).
__attribute__((noinline, cold)) void CardCheck(const ShapeCard& c, Entry* out) {
    ++g_cardStats.checked;
    static ShapeCard t;
    const char* why = nullptr;
    if (!out) why = "the ordinary path is no hit";
    else if (out != c.e) why = "another entry";
    else if (!CardFill(t, *out)) why = "an entry that is not kept";
    else if (t.list != c.list || t.nbytes != c.nbytes || t.genList != c.genList || t.totalVerts != c.totalVerts || t.rawNeed != c.rawNeed || t.fmt != c.fmt) why = "list";
    else if (std::memcmp(t.vcd, c.vcd, sizeof t.vcd) || std::memcmp(t.vat, c.vat, sizeof t.vat)) why = "vertex state";
    else if (std::memcmp(&t.bufId, &c.bufId, offsetof(ShapeCard, spare) - offsetof(ShapeCard, bufId))) why = "run";
    else if (t.nBox != c.nBox || (c.nBox && std::memcmp(t.boxes, c.boxes, c.nBox * sizeof(RowBox)))) why = "bounds";
    else if (t.nArr != c.nArr) why = "arrays";
    else for (uint32_t k = 0; k < c.nArr && !why; ++k)
        if (t.arrAt[k] != c.arrAt[k] || t.arr[k].base != c.arr[k].base || t.arr[k].stride != c.arr[k].stride || t.arr[k].p != c.arr[k].p || t.arr[k].n != c.arr[k].n || t.arr[k].gen != c.arr[k].gen) why = "arrays";
    if (!why) return;
    ++g_cardStats.wrong;
    static unsigned said = 0;
    if (said++ < 12 && port_log_summary) port_log_summary("[WARN] fe-keep: WRONG card: handle %u, list %p (%u bytes): %s", c.handle, static_cast<const void*>(c.list), c.nbytes, why);
}
__attribute__((noinline, cold)) void CardReport() {
    static CardStats p;
    const CardStats& s = g_cardStats;
    if (port_log_summary)
        port_log_summary("fe-keep: GXV_FE_KEEP=%d, 600 pictures; a picture: retained shape calls %.1f, kept %.1f; cards made %.2f, ended %.2f, lists not kept %.2f; live %u of %u (%u KiB), no room %llu; checked %llu, WRONG %llu",
                         static_cast<int>(EnvInt("GXV_FE_KEEP", 0)), (s.calls - p.calls) / 600.0, (s.hits - p.hits) / 600.0, (s.made - p.made) / 600.0, (s.ended - p.ended) / 600.0, (s.refused - p.refused) / 600.0,
                         g_cardN - 1u - g_cardFreeN, kCardMax - 1u, static_cast<unsigned>(kCardMax * sizeof(ShapeCard) >> 10), static_cast<unsigned long long>(s.full), static_cast<unsigned long long>(s.checked),
                         static_cast<unsigned long long>(s.wrong));
    p = s;
}
int CardModeInit() {
    const int m = static_cast<int>(std::clamp<long>(EnvInt("GXV_FE_KEEP", 0), 0, 2));
    // (what only the ordinary path knows; all of these are read once as well)
    if (!m || RtMode() != 1 || RtInstMode() != 0 || g_mode != 1 || g_learnMax != 0 || StaticInstSlots() != 0 || vgx2_mode != 0 || J3nMode() != 0 || Cache24Pf()) return 0;
    void* const mem = std::malloc(kCardMax * sizeof(ShapeCard) + 32u); // (never freed)
    if (!mem) return 0;
    g_cards = reinterpret_cast<ShapeCard*>((reinterpret_cast<uintptr_t>(mem) + 31u) & ~static_cast<uintptr_t>(31u));
    std::memset(static_cast<void*>(g_cards), 0, kCardMax * sizeof(ShapeCard));
    return m;
}
} // namespace

void ShapeKeepCounters(uint64_t out[8]) {
    const CardStats& s = g_cardStats;
    out[0] = s.calls; out[1] = s.hits; out[2] = s.made; out[3] = s.ended; out[4] = s.refused; out[5] = s.full; out[6] = s.checked; out[7] = s.wrong;
}

// ProcessStream's call for a J3D shape with a handle.
__attribute__((hot)) void CallListKept(const uint8_t* list, uint32_t nbytes, uint32_t handle) {
    static int mode = -1; // (the front end's thread)
    if (__builtin_expect(mode < 0, 0)) { Init(); mode = CardModeInit(); }
    const uint32_t slot = handle & (kRtSlots - 1u);
    if (mode == 0 || handle == 0 || nbytes <= TinyListBytes() || TraceFrame() || g_shvJoin) { CallListRetained(list, nbytes, handle); return; }
    ++g_cardStats.calls;
    const uint64_t frame = CurrentFrame();
    {
        static uint64_t said = 0;
        if (__builtin_expect(frame - said >= 600, 0)) { if (said) CardReport(); said = frame; }
    }
    if (const uint32_t at = g_cardAt[slot]) {
        ShapeCard& c = g_cards[at];
        if (__builtin_expect(CardCurrent(c, list, nbytes, handle), 1)) {
            const uint64_t age = AgeAndSweep(frame);
            if (__builtin_expect(c.live && g_cardAt[slot] == at, 1)) { // (the sweep did not end it)
                if (__builtin_expect(mode == 2, 0)) {
                    g_rpOutE = nullptr;
                    CallList(list, nbytes);
                    if (c.live && g_cardAt[slot] == at) CardCheck(c, g_rpOutE); // (else the ordinary path built the entry again: counted below)
                    else { ++g_cardStats.checked; ++g_cardStats.wrong; }
                    return;
                }
                workload::FeScope cls(workload::FeGeomHit);
                c.use = age;
                ++g_cardStats.hits;
                ++g_ctr.hits;
                ++stats::Cur().dlHit;
                g_ctr.hitVerts += c.totalVerts;
                CardEmit(c, list);
                ++g_rt.calls;
                ++g_rt.hits;
                return;
            }
        } else if (g_cardNo[slot] < kCardNo && ++g_cardNo[slot] == kCardNo) CardEnd(at); // (its arrays or its vertex state change all the time, or instances with arrays of their own take turns)
    }
    CallListRetained(list, nbytes, handle);
    if (g_cardNo[slot] < kCardNo) CardMake(slot, list, nbytes, handle);
}
#endif
