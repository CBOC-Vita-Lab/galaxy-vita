// GXV_SEG_IDLE (platform/src/gx/vgx_galaxy.cpp, port_vgx_publish flag 4): the staging segment changes at the game's idle points.
// The real publisher, player thread and sleep handshake (as tests/vgx_player_handoff.cpp); only the FIFO parser is substituted: it checks
// that every byte arrives once, in order, whatever segment it was written to or copied into, and keeps incomplete packets back.
//   Phase 0: the GXV_SEG_TRYDRAW probe on a busy, idle, or partially published stream, before a picture.
//   Phase 1: idle points made right after the player caught up: every segment change is made there, none after a full segment.
//   Phase 2: idle points at random moments, the player busy or not (a slow parser): bytes stay ordered, full waits still work.
//   Phase 3: GXV_SEG_IDLE's limit: no change at an idle point while the segment holds less than it.
// Host build (g++; ThreadSanitizer optional):
//   g++ -std=c++20 -O1 -g -DTARGET_PC=1 -DNDEBUG=1 -DPORT_GX_VGX=1 -DPORT_GX_VGX_ONLY=1 -DPORT_RUNTIME_DIAGNOSTICS=0 -DPORT_LOGGING=0 \
//     -ffunction-sections -fdata-sections -Wl,--gc-sections -Iplatform/include -Ivita/runtime -Iplatform/vgx/include -Iplatform/vgx/src \
//     -Idecomp/libs/RVL_SDK/include -Wno-register -Wno-unknown-pragmas -Wno-deprecated-declarations tests/vgx_seg_idle.cpp -pthread \
//     [-fsanitize=thread] -o /tmp/seg_idle && /tmp/seg_idle && GXV_SEG_TRYDRAW=1 /tmp/seg_idle
// On macOS replace --gc-sections with -dead_strip.
#include <cstdlib>
#include "../platform/src/gx/vgx_galaxy.cpp"

namespace {
std::atomic<uint64_t> consumed{0};
std::atomic<int> slowParse{0};
std::atomic<bool> freezeParser{false}, inParser{false}, irregular{false};
std::atomic<unsigned> settled{0};
uint64_t readBytes = 0;
void Require(bool ok, const char* why) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", why); std::exit(1); }
}
void CaughtUp() {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (sPlDone.load(std::memory_order_acquire) != sPubState.load(std::memory_order_acquire)) {
        Require(std::chrono::steady_clock::now() < deadline, "published bytes eventually reach the real player");
        std::this_thread::sleep_for(std::chrono::microseconds(20));
    }
}
void Blocked() {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!inParser.load())
        Require(std::chrono::steady_clock::now() < deadline, "consumer entered parser");
}
unsigned Packet(uint64_t start) { return 3u + (start * 13u + start / 17u) % 29u; }
}

extern "C" int64_t port_host_time_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
extern "C" int port_vita_thread_class(int) { return 0; }
extern "C" int port_vita_pin_core(int) { return 0; }
extern "C" int64_t port_thread_cpu_us() { return 0; }
extern "C" void port_log_summary(const char*, ...) {}
extern "C" void port_host_free(void* p) { std::free(p); }
extern "C" void port_heap_guard_register(const char*, PortHeapGuardFn, void*) {}

namespace vgx {
// No scene transition or deferred decoder in this fixture. PlayerMain still links their hand-off hooks.
namespace fepar { void SettleSources() { ++settled; } }
namespace backend {
unsigned TextureSlots() { return 0; }
void NoteSceneGone() {}
}
namespace hdtex { bool SceneLine(char*, size_t) { return false; } }
void TexMagSceneEnd() {}
uint32_t TextureIdsMade() { return 0; }
unsigned CopyTextureCount() { return 0; }
int TexSceneDropMode() { return 0; }
void DlCacheListCounts(size_t& lists, size_t& bypassed) { lists = bypassed = 0; }
unsigned CopyTexturesInRange(const void*, const void*, bool) { return 0; }
StateListStore StateListsSceneGone(const void* const*, const void* const*, int, int) { return {}; }
TexSceneDrop TextureCacheSceneGone(const void* const*, const void* const*, int, int) { return {}; }

uint32_t ProcessStream(const uint8_t* bytes, uint32_t count, bool) {
    if (freezeParser.load()) {
        inParser = true;
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (freezeParser.load()) {
            Require(std::chrono::steady_clock::now() < limit, "publisher must not wait on the active batch");
            std::this_thread::yield();
        }
        inParser = false;
    }
    uint32_t complete = 0;
    if (irregular.load()) {
        while (Packet(readBytes + complete) <= count - complete) complete += Packet(readBytes + complete);
    } else complete = count / 8 * 8;
    for (uint32_t i = 0; i != complete; ++i)
        Require(bytes[i] == static_cast<uint8_t>((readBytes + i) % 251), "no bytes lost, reordered or overwritten across segments");
    readBytes += complete;
    if (slowParse.load(std::memory_order_relaxed)) std::this_thread::sleep_for(std::chrono::microseconds(complete % 3 == 0 ? 30 : 1));
    consumed.store(readBytes, std::memory_order_release);
    return complete; // (an incomplete packet stays for a later publish / segment)
}
}

int main() {
    setenv("GXV_SEG_IDLE", "1", 1); // (1 KiB: the segments of this test are 4 KiB)
    static uint8_t segments[2][4096];
    port_vgx_stream_setup(segments[0], segments[1], sizeof(segments[0]));
    uint8_t* wr = segments[0];
    uint64_t sent = 0;
    auto write = [&](size_t count) { for (size_t j = 0; j != count; ++j) *wr++ = static_cast<uint8_t>(sent++ % 251); };
    auto fullNow = [&] { return wr - sSegBase[sGmEpoch & 1] > static_cast<ptrdiff_t>(sizeof(segments[0]) - 64); };
    const bool tryDraw = std::getenv("GXV_SEG_TRYDRAW") && !std::strcmp(std::getenv("GXV_SEG_TRYDRAW"), "1");
    // No consumer yet: a probe must return without waiting for the outstanding publication.
    write(1027);
    wr = port_vgx_publish(wr, 2);
    const uint64_t published = sPubState.load();
    Require(port_vgx_publish(wr, PORT_VGX_TRY_DRAW) == wr && sGmEpoch == 0, "busy reader: no switch");
    std::thread([] { PlayerMain(nullptr); }).detach();
    CaughtUp();
    write(5); // A five-byte BP stamp completes the cut packet but is not yet published.
    wr = port_vgx_publish(wr, PORT_VGX_TRY_DRAW);
    if (tryDraw) {
        Require(wr == segments[1] + 8 && sGmPubOff == 3, "preserve public and private portions of the tail");
        CaughtUp();
        Require(consumed.load() == 1024, "stamp stays private, no early packet");
    } else Require(sPubState.load() == published, "off: does not publish the stamp");
    wr = port_vgx_publish(wr, 2);
    CaughtUp();
    wr = port_vgx_publish(wr, PORT_VGX_TRY_DRAW);
    Require(sGmEpoch == unsigned(tryDraw) && sTryDraw.moved == unsigned(tryDraw), "idle: switch only when enabled");
    if (tryDraw) {
        Require(wr == segments[1] + 8 && consumed.load() == 1032, "packet completed by normal publication");
        CaughtUp();
        Require(port_vgx_publish(wr, PORT_VGX_TRY_DRAW) == wr && sGmEpoch == 1, "below threshold: no switch");
        // Reuse both slots many times, covering every possible length of the incomplete command.
        for (unsigned i = 0; i < 128; ++i) {
            write(1027);
            wr = port_vgx_publish(wr, 2);
            CaughtUp();
            wr = port_vgx_publish(wr, PORT_VGX_TRY_DRAW);
            Require(sGmEpoch == i + 2 && wr == segments[sGmEpoch & 1] + (sent % 8), "try-draw rotates and preserves carry");
        }
        Require(sTryDraw.moved == 129 && sTryDraw.eligible == 130 && sTryDraw.probes == 132, "probe counts include the busy reader");
    }
    Require(sSegPre.n == 0 && sSeg.pre == 0 && sSeg.preMiss == 0 && sSeg.idle == 0, "no extra pre-wait or turn history");
    const unsigned probeMoves = sTryDraw.moved;
    unsigned idleChanges = 0, otherChanges = 0;
    // ---- phase 1: an idle point after each "picture" (the player has parsed everything published)
    for (unsigned pic = 0; pic != 3000; ++pic) {
        for (unsigned k = 0; k != 6; ++k) {
            write(3 + (pic * 7 + k) % 61);
            const uint32_t before = sGmEpoch;
            wr = port_vgx_publish(wr, fullNow() ? 1 : (k == 5 ? 2 : 0));
            otherChanges += sGmEpoch != before;
        }
        write(pic % 5); // (bytes not published yet at the idle point: they go along to the other segment)
        CaughtUp();
        const uint32_t before = sGmEpoch;
        wr = port_vgx_publish(wr, 4);
        idleChanges += sGmEpoch != before;
    }
    Require(idleChanges > 300, "phase 1: segments change at idle points");
    Require(otherChanges == 0 && sSeg.full == 0, "phase 1: no segment fills up while the game has idle points after the player caught up");
    Require(sSeg.idle == idleChanges, "phase 1: counted");
    // ---- phase 2: idle points at any moment, a slow parser: changes only while the player is idle, ordering kept, full waits still work
    slowParse.store(1);
    unsigned idle2 = 0, full2 = 0;
    // Force a full publication once: a fast host can otherwise rotate at every idle point.
    while (!fullNow()) write(1);
    const uint32_t beforeFull = sGmEpoch;
    wr = port_vgx_publish(wr, 1);
    Require(sGmEpoch == beforeFull + 1 && sSeg.full == 1, "phase 2: full wait rotates the segment");
    ++full2;
    for (unsigned i = 0; i != 40000; ++i) {
        write(3 + i % 17);
        if (i % 61 == 0) std::this_thread::sleep_for(std::chrono::microseconds(300)); // (now and then the player catches up)
        const uint32_t before = sGmEpoch;
        const bool full = fullNow();
        const bool idle = !full && i % 5 == 0;
        wr = port_vgx_publish(wr, full ? 1 : idle ? (i % 10 == 0 ? 6 : 4) : (i % 7 == 0 ? 2 : 0));
        if (sGmEpoch != before) (idle ? idle2 : full2) += 1;
        if (i % 3 == 0) wr = port_vgx_publish(wr, PORT_VGX_TRY_DRAW);
    }
    slowParse.store(0);
    Require(idle2 > 50, "phase 2: idle-point changes happen while the parser keeps up now and then");
    // ---- phase 3: below the limit, no change at an idle point
    write(8);
    wr = port_vgx_publish(wr, 2);
    CaughtUp();
    {
        const uint32_t before = sGmEpoch;
        const size_t used = static_cast<size_t>(wr - sSegBase[sGmEpoch & 1]);
        wr = port_vgx_publish(wr, 4);
        Require((used >= 1024) == (sGmEpoch != before), "phase 3: an idle point changes segments exactly when at least GXV_SEG_IDLE is used");
    }
    // ---- the end: everything complete arrives
    while (sent % 8) write(1);
    wr = port_vgx_publish(wr, 2);
    CaughtUp();
    Require(consumed.load(std::memory_order_acquire) == sent, "all complete packets parsed, once and in order");
    // Phase 4: the real consumer is deliberately stopped *inside* the old
    // batch. Its cursor advances after the copy; it must not replay that work.
    const char* carry = std::getenv("GXV_SEG_CARRY");
    if (carry && (*carry == '1' || *carry == '2') && !std::getenv("GXV_FE_TWOCORE")) {
        irregular = true;
        for (unsigned i = 0; i < 300; ++i) {
            wr = port_vgx_publish(wr, 1);
            CaughtUp();
            auto offset = [&] { return static_cast<unsigned>(wr - sSegBase[sGmEpoch & 1]); };
            const uint32_t e = sGmEpoch;
            freezeParser = true;
            write(3328 + i % 31 - offset());
            wr = port_vgx_publish(wr, 2);
            Blocked();
            freezeParser = false;
            CaughtUp();
            Require(sGmEpoch == e && sPlRd.load() >= 3298, "known consumed prefix");
            freezeParser = true;
            write(252 + i % 91);
            wr = port_vgx_publish(wr, 2);
            Blocked();
            write(4096 - offset());
            const unsigned prior = settled.load();
            wr = port_vgx_publish(wr, 1 | PORT_VGX_CAN_CARRY | (i & 1 ? 2 : 0));
            Require(sGmEpoch == e + 1 && offset() <= 1024, "busy hard overflow returned without waiting for a batch");
            Require(CarryBusyTail(sSegBase[sGmEpoch & 1], sizeof(segments[0])) == nullptr, "cannot lap reader");
            freezeParser = false;
            CaughtUp();
            Require(settled.load() == prior + 1 && sReaderEpoch.load() == e + 1, "old sources retired on entry");
            const uint64_t rd = consumed.load();
            Require(rd <= sent && sent - rd < Packet(rd), "only a partial packet remains");
        }
        Require(sTryDraw.carried == 300, "all forced busy moves executed");
        Require(sTryDraw.checked == (*carry == '2' ? 300u : 0u) && !sTryDraw.bad, "verification controls and byte identity");
        const uint64_t rd = consumed.load();
        if (sent != rd) write(Packet(rd) - (sent-rd));
        wr = port_vgx_publish(wr, 2);
        CaughtUp();
        Require(consumed.load() == sent, "irregular stream finished exactly once");
        std::printf("busy-carry: %u forced moves, %u refused laps, %llu bytes copied\n",
                    sTryDraw.carried, sTryDraw.declined, static_cast<unsigned long long>(sTryDraw.carryBytes));
    }
    std::printf("PASS: seg-idle: phase 1 %u changes at idle points, 0 full; phase 2 %u at idle points, %u after full waits; phase 0 try-draw %u moved; %llu ordered bytes\n",
                idleChanges, idle2, full2, probeMoves, static_cast<unsigned long long>(sent));
    std::fflush(stdout);
    std::_Exit(0);
}
