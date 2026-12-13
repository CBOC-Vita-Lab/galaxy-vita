// robust-io: host proof of port/safe_replace.h (a file is never lost to a failing write, a full card or a rename that will not replace) and of card_queue.h's use of it.
// g++ -std=c++17 -Iplatform/include tests/safe_replace.cpp -pthread -o /tmp/safe_replace && /tmp/safe_replace
#include "port/card_queue.h"
#include "port/safe_replace.h"

#include <cerrno>
#include <string>
#include <unistd.h>

using namespace port::fsafe;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

static std::string ReadAll(const std::string& p) {
    std::string s;
    FILE* f = std::fopen(p.c_str(), "rb");
    if (!f) return "<none>";
    char b[256];
    size_t n;
    while ((n = std::fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
    std::fclose(f);
    return s;
}
static void Put(const std::string& p, const char* t) { FILE* f = std::fopen(p.c_str(), "wb"); std::fputs(t, f); std::fclose(f); }

// Fault switches
static int gRenameFail = 0;        // fail the Nth..: 1 = every rename onto an existing dest, 2 = every rename whose source is the .tmp, 3 = all renames
static bool gWriteFail = false, gSyncFail = false;
static int Rename(const char* a, const char* b) {
    const std::string sa = a;
    if (gRenameFail == 3) return -1;
    if (gRenameFail == 2 && sa.size() > 4 && sa.compare(sa.size() - 4, 4, ".tmp") == 0) return -1;
    if (gRenameFail == 1 && Exists(b)) { errno = EEXIST; return -1; }  // (a Vita-style rename: refuses to replace)
    return std::rename(a, b);
}
static size_t Write(const void* d, size_t s, size_t n, FILE* f) {
    if (gWriteFail) { std::fwrite(d, s, n / 2 ? n / 2 : 0, f); return 0; }  // (a card that fills up: a short write)
    return std::fwrite(d, s, n, f);
}
static int Sync(FILE* f) { return gSyncFail ? -1 : std::fflush(f); }
static Ops Faulty() { Ops o; o.rename = Rename; o.write = Write; o.sync = Sync; return o; }

int main() {
    char dir[] = "/tmp/safe_replace_XXXXXX";
    if (!mkdtemp(dir)) return 2;
    const std::string P = std::string(dir) + "/player-settings.cfg", T = P + ".tmp", B = P + ".bak";
    const Ops real;

    // 1. plain replace, no old file, then over an old file (real rename replaces)
    CHECK(ReplaceFile(P.c_str(), "one", 3, real));
    CHECK(ReadAll(P) == "one");
    CHECK(ReplaceFile(P.c_str(), "two", 3, real));
    CHECK(ReadAll(P) == "two" && ReadAll(T) == "<none>");

    // 2. a failing write (the card fills up): the old file is untouched and no tmp is left
    gWriteFail = true;
    CHECK(!ReplaceFile(P.c_str(), "three-three", 11, Faulty()));
    gWriteFail = false;
    CHECK(ReadAll(P) == "two" && ReadAll(T) == "<none>");

    // 3. a failing fsync: same
    gSyncFail = true;
    CHECK(!ReplaceFile(P.c_str(), "three", 5, Faulty()));
    gSyncFail = false;
    CHECK(ReadAll(P) == "two" && ReadAll(T) == "<none>");

    // 4. a rename that will not replace an existing file: the old file goes to .bak, the new one takes its place
    gRenameFail = 1;
    CHECK(ReplaceFile(P.c_str(), "four", 4, Faulty()));
    gRenameFail = 0;
    CHECK(ReadAll(P) == "four" && ReadAll(B) == "two" && ReadAll(T) == "<none>");
    gRenameFail = 1;  // (an older .bak is replaced, not a reason to fail)
    CHECK(ReplaceFile(P.c_str(), "five", 4, Faulty()));
    gRenameFail = 0;
    CHECK(ReadAll(P) == "five" && ReadAll(B) == "four");

    // 5. every rename from the .tmp fails (card pulled): the old file is back in place, never missing
    gRenameFail = 2;
    CHECK(!ReplaceFile(P.c_str(), "six", 3, Faulty()));
    gRenameFail = 0;
    CHECK(ReadAll(P) == "five");
    CHECK(ReadAll(T) == "<none>");

    // 6. all renames fail: the old file is not touched and no tmp is left behind
    gRenameFail = 3;
    CHECK(!ReplaceFile(P.c_str(), "seven", 5, Faulty()));
    gRenameFail = 0;
    CHECK(ReadAll(P) == "five");

    // 7. a destination that does not exist and a failing rename: false, nothing left
    const std::string Q = std::string(dir) + "/new.cfg";
    gRenameFail = 3;
    CHECK(!ReplaceFile(Q.c_str(), "x", 1, Faulty()));
    gRenameFail = 0;
    CHECK(ReadAll(Q) == "<none>" && ReadAll(Q + ".tmp") == "<none>");

    // 8. the card queue's replace goes through the same helper
    Put(P, "old");
    port::card::Queue::Job j{};
    j.path = P.c_str();
    j.mode = port::card::kReplace;
    uint8_t buf[4] = {'n', 'e', 'w', '!'};
    j.data = buf;
    j.len = 4;
    gRenameFail = 1;
    CHECK(port::card::Queue::Write(j, Faulty()));
    gRenameFail = 0;
    CHECK(ReadAll(P) == "new!");
    gWriteFail = true;
    buf[0] = 'X';
    CHECK(!port::card::Queue::Write(j, Faulty()));
    gWriteFail = false;
    CHECK(ReadAll(P) == "new!");

    // 9. the Vita's rename (remove the destination, then rename): the old file goes to .bak first, so no rename lands on an existing file
    {
        Ops v = Faulty();
        v.renameRemovesDest = true;
        v.rename = [](const char* a, const char* b) -> int {
            const std::string sa = a;
            std::remove(b);  // (newlib on the Vita: the destination is removed first, whatever happens next)
            if (gRenameFail == 2 && sa.size() > 4 && sa.compare(sa.size() - 4, 4, ".tmp") == 0) return -1;
            return std::rename(a, b);
        };
        Put(P, "vold");
        std::remove(B.c_str());
        CHECK(ReplaceFile(P.c_str(), "vnew", 4, v));
        CHECK(ReadAll(P) == "vnew" && ReadAll(B) == "vold" && ReadAll(T) == "<none>");
        // the rename of the complete tmp is refused after its remove: the old file is put back, never neither
        gRenameFail = 2;
        CHECK(!ReplaceFile(P.c_str(), "vlost", 5, v));
        gRenameFail = 0;
        CHECK(ReadAll(P) == "vnew");
        // a first file (nothing to move aside) on the Vita's rename
        const std::string R = std::string(dir) + "/first.cfg";
        CHECK(ReplaceFile(R.c_str(), "f1", 2, v));
        CHECK(ReadAll(R) == "f1" && ReadAll(R + ".tmp") == "<none>");
        // a first file whose rename is refused: the complete tmp stays (nothing else holds the bytes), false
        const std::string S = std::string(dir) + "/second.cfg";
        gRenameFail = 2;
        CHECK(!ReplaceFile(S.c_str(), "s1", 2, v));
        gRenameFail = 0;
        CHECK(ReadAll(S) == "<none>" && ReadAll(S + ".tmp") == "s1");
    }

    std::printf(fails ? "safe_replace: %d FAILED\n" : "safe_replace: all passed\n", fails);
    return fails ? 1 : 0;
}
