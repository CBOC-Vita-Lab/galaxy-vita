// prewarm312 (GXV_PREWARM312): the pure parts of platform/include/port/prewarm312.h. tools/test_prewarm312.sh builds and runs it.
#include "port/prewarm312.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

using namespace port::prewarm312;
static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); ++fails; } } while (0)

int main() {
    // the mode
    CHECK(ModeFromText(nullptr) == 0 && ModeFromText("") == 0 && ModeFromText("0") == 0 && ModeFromText("1") == 1 && ModeFromText("2") == 2);
    CHECK(ModeFromText("7") == 2 && ModeFromText("-3") == 0 && ModeFromText("x") == 0);
    // the fan-out: nothing at 0; only unset members; a member set to 0 stays
    {
        std::map<std::string, std::string> env{{"GXV_TEXWARM", "0"}};
        auto has = [&](const char* n) { return env.count(n) != 0; };
        auto set = [&](const char* n, const char* v) { env[n] = v; };
        CHECK(FanOut(0, has, set) == 0 && env.size() == 1);
        CHECK(FanOut(1, has, set) == kMemberCount - 1);
        CHECK(env["GXV_TEXWARM"] == "0" && env["GXV_TEXWARM_ENUM"] == "1" && env["GXV_DL_KEEP_MIB"] == "6");
        CHECK(FanOut(2, has, set) == 0);
    }
    // the markers: every address / size pattern survives the four words; the word keeps the kind in its low byte
    {
        Assembler a;
        const uint32_t addrs[] = {1u, 0x80001234u, 0x9FFFFFE0u, 0x00010000u, 0xFFFFFFFFu, 0x12345678u};
        const uint32_t sizes[] = {32u, 173728u, 45824u, 0x10000u, 0xFFFFFFu, 0x01000020u};
        for (uint32_t ad : addrs)
            for (uint32_t sz : sizes) {
                uint32_t w[4], oa = 0, os = 0;
                Encode(ad, sz, w);
                bool done = false;
                for (int i = 0; i < 4; ++i) {
                    CHECK((w[i] & 0xFFu) == kMarkAddrHi + static_cast<uint32_t>(i) && (w[i] >> 24) == 0);
                    done = a.Feed(w[i] & 0xFFu, (w[i] >> 8) & 0xFFFFu, oa, os);
                    CHECK(done == (i == 3));
                }
                CHECK(oa == ad && os == sz);
            }
        CHECK(a.dropped == 0);
        // a lost marker loses that list only; the next list is whole
        uint32_t w[4], oa = 0, os = 0;
        Encode(0x80400000u, 640u, w);
        CHECK(!a.Feed(w[0] & 0xFFu, w[0] >> 8, oa, os));
        CHECK(!a.Feed(w[2] & 0xFFu, w[2] >> 8, oa, os));   // (the second is missing)
        CHECK(!a.Feed(w[3] & 0xFFu, w[3] >> 8, oa, os));
        CHECK(a.dropped == 1);
        Encode(0x80500000u, 96u, w);
        bool done = false;
        for (int i = 0; i < 4; ++i) done = a.Feed(w[i] & 0xFFu, w[i] >> 8, oa, os);
        CHECK(done && oa == 0x80500000u && os == 96u);
        // a new first marker in the middle starts over
        Encode(0x80600000u, 64u, w);
        a.Feed(w[0] & 0xFFu, w[0] >> 8, oa, os);
        a.Feed(w[1] & 0xFFu, w[1] >> 8, oa, os);
        Encode(0x80700000u, 128u, w);
        for (int i = 0; i < 4; ++i) done = a.Feed(w[i] & 0xFFu, w[i] >> 8, oa, os);
        CHECK(done && oa == 0x80700000u && os == 128u && a.dropped == 2);
        // a zero address or size never completes
        Encode(0u, 64u, w);
        for (int i = 0; i < 4; ++i) done = a.Feed(w[i] & 0xFFu, w[i] >> 8, oa, os);
        CHECK(!done);
        Encode(0x80000000u, 0u, w);
        for (int i = 0; i < 4; ++i) done = a.Feed(w[i] & 0xFFu, w[i] >> 8, oa, os);
        CHECK(!done);
        CHECK(!IsMarker(42) && IsMarker(43) && IsMarker(46) && !IsMarker(47) && !IsMarker(14));
    }
    // the caps
    {
        Caps c;
        c.maxBytes = 1000;
        c.maxLists = 3;
        Tally t;
        t.Reset(0x4aa29ec8u);
        CHECK(Gate(c, t) == kBuilt && !t.Any());
        t.bytes = 999; t.n[kBuilt] = 2;
        CHECK(Gate(c, t) == kBuilt);
        t.bytes = 1000;
        CHECK(Gate(c, t) == kCapBytes);
        t.bytes = 10; t.n[kBuilt] = 3;
        CHECK(Gate(c, t) == kCapLists && t.Any());
    }
    // the walk's frame share: one list always, then within the KiB and the count
    {
        WalkBudget b;
        b.maxKiB = 4; b.maxLists = 3;
        b.NewFrame();
        CHECK(b.Allow(1u << 20));
        b.Spend(1u << 20);
        CHECK(!b.Allow(1));
        b.NewFrame();
        b.Spend(1024); b.Spend(1024);
        CHECK(b.Allow(2048) && !b.Allow(2049));
        b.Spend(16);
        CHECK(!b.Allow(1));
    }
    // verify
    {
        Sig a, b;
        a.content = b.content = 5; a.decoded = b.decoded = 6; a.shape = b.shape = 7; a.verts = b.verts = 8; a.segs = b.segs = 2; a.promotable = b.promotable = 1;
        CHECK(a == b && std::string(SigDiff(a, b)) == "nothing");
        b.decoded = 9;
        CHECK(a != b && std::string(SigDiff(a, b)) == "the decoded vertices");
        b = a; b.content = 1;
        CHECK(a != b && std::string(SigDiff(a, b)).find("source bytes") != std::string::npos);
        b = a; b.rigidCopy = 1;
        CHECK(a != b);
    }
    // the lines
    {
        Tally t;
        t.Reset(0x4aa29ec8u);
        t.n[kBuilt] = 310; t.promoted = 300; t.bytes = 5u << 20; t.ms = 612.4; t.checked = 78; t.differ = 0; t.playBuilds = 0;
        char line[1400];
        Caps c;
        CHECK(FormatOpen(line, sizeof line, t, 1, c, 400, 520, true, 120, 4100, 61.0, 180) > 0);
        CHECK(std::string(line).find("prewarm312: stage 4aa29ec8 screen open (GXV_PREWARM312=1): display lists prewarmed 310 (300 promoted") == 0);
        CHECK(std::string(line).find("5120 KiB held (cap 6144 KiB)") != std::string::npos && std::string(line).find("612.4 ms") != std::string::npos);
        CHECK(FormatPlay(line, sizeof line, t, 1, "+30 s") > 0);
        CHECK(std::string(line).find("display lists first built in play 0 (") != std::string::npos && std::string(line).find("[target 0]") != std::string::npos);
        CHECK(FormatVerify(line, sizeof line, t, "") > 0 && std::string(line) == "prewarm312: 78 checked, 0 differ");
        t.differ = 2;
        FormatVerify(line, sizeof line, t, "(MISMATCH)");
        CHECK(std::string(line) == "prewarm312: 78 checked, 2 differ (MISMATCH)");
    }
    // the manifest
    {
        Manifest m;
        const uint32_t st = 0x4aa29ec8u;
        CHECK(!m.Has(st, 7, 64) && m.Count(st) == 0 && !m.StageDirty(st));
        CHECK(m.Note(st, 7, 64, 0) && m.Has(st, 7, 64) && !m.Has(st, 7, 96) && !m.Has(st + 1, 7, 64) && m.StageDirty(st));
        CHECK(m.Note(st, 8, 128, 24100));
        CHECK(m.Note(st, 8, 128, 9000, false));           // an earlier first use is kept
        CHECK(!m.Note(st, 8, 128, 30000, false));         // a later one is not, and nothing else changed
        CHECK(!m.Note(0, 9, 64, 0) && !m.Note(st, 0, 64, 0) && !m.Note(st, 9, 0, 0));
        const std::string text = m.SerializeStage(st);
        CHECK(text.find("prewarm312-manifest 1\n4aa29ec8 0000000000000007 64 0 1\n4aa29ec8 0000000000000008 128 9000 1\n") == 0);
        Manifest r;
        CHECK(r.Parse(text.data(), text.size()) == 2 && r.Has(st, 7, 64) && r.Has(st, 8, 128) && !r.StageDirty(st));
        CHECK(r.SerializeStage(st) == text);
        // two stage files joined are a seed; a cut-short last line and a bad line lose only themselves and what follows
        Manifest two;
        two.Note(0x11112222u, 5, 320, 100);
        const std::string seed = text + two.SerializeStage(0x11112222u) + "4aa29ec8 00000000000000";
        Manifest s2;
        CHECK(s2.Parse(seed.data(), seed.size()) == 3 && s2.Has(0x11112222u, 5, 320) && s2.Count(st) == 2);
        Manifest bad;
        CHECK(bad.Parse("texwarm 2\n4aa29ec8 7 64 0 1\n", 28) == 0 && bad.Count(st) == 0);
        // a full stage: an entry seen once makes room, entries seen twice do not
        Manifest full;
        for (unsigned i = 1; i <= kManMaxItems; ++i) full.Note(st, i, 64, i);
        CHECK(full.Count(st) == kManMaxItems);
        CHECK(full.Note(st, 5000, 64, 1) && full.Count(st) == kManMaxItems && !full.Has(st, kManMaxItems, 64));   // the one first drawn latest went
        for (unsigned i = 1; i < kManMaxItems; ++i) full.Note(st, i, 64, 0, true);
        full.Note(st, 5000, 64, 0, true);
        CHECK(!full.Note(st, 6000, 64, 1) && !full.Has(st, 6000, 64));
        // the unlisted lists' share of the cap
        Caps c;
        c.maxBytes = 1000;
        Tally t;
        t.bytes = 499;
        CHECK(UnlistedAllowed(c, t));
        t.bytes = 500;
        CHECK(!UnlistedAllowed(c, t) && Gate(c, t) == kBuilt);
    }
    if (fails) { std::fprintf(stderr, "prewarm312_model: %d FAILED\n", fails); return 1; }
    std::printf("PASS: prewarm312 model (mode, fan-out, markers, caps, walk share, manifest, verify signature, lines)\n");
    return 0;
}
