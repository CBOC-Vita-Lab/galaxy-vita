// GXV_DATA_FIND (port/data_probe.h): which folder holds the game files, what is wrong with it, what the player reads, what the log counts.
// Real folders in a temporary directory plus made-up card errors. "old:" lines run the rule of 3.2.4, to show what it did with the same cards.
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "port/data_probe.h"
namespace fs = std::filesystem;
using namespace port::dataprobe;

static int sFailed = 0, sChecks = 0;
static void check(bool ok, const char* what) {
    ++sChecks;
    if (!ok) { ++sFailed; std::printf("FAIL: %s\n", what); }
}

static std::map<std::string, int> sErrors;  // path prefix -> errno, for `sErrorRounds` more questions (-1: for ever)
static int sErrorRounds = -1, sWaited = 0;
static int Ask(const char* path, long long* size, bool* isFile) {
    for (const auto& [prefix, err] : sErrors) {
        if (std::string(path).compare(0, prefix.size(), prefix) == 0) {
            if (sErrorRounds == 0) break;
            if (sErrorRounds > 0) --sErrorRounds;
            return err;
        }
    }
    return PosixStat(path, size, isFile);
}
static void Wait(unsigned ms) { sWaited += static_cast<int>(ms); }

static void put(const fs::path& p, const std::string& bytes) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << bytes;
}
static std::string be(uint32_t v) { return {char(v >> 24), char(v >> 16), char(v >> 8), char(v)}; }
// A file table with one folder of the given name at the top.
static std::string table(const std::string& lang) {
    const std::string names = lang + '\0' + "a.arc" + '\0';
    return be(0x01000000) + be(0) + be(3) + be(0x01000000) + be(0) + be(3) + be(uint32_t(lang.size() + 1)) + be(0x100) + be(64) + names;
}
static void copyOf(const fs::path& root, const char* lang = "UsEnglish", bool texts = true) {
    put(root / "sys/fst.bin", table(lang));
    if (texts) put(root / ("files/" + std::string(lang)) / "MessageData/Message.arc", "CRAR");
}

// 3.2.4's choice (entry.cpp port_vita_asset_root): the first of two folders with a table, else the first there; any error = not there.
static int oldPick(const char* const* roots) {
    for (int i = 0; i < 2; ++i)
        for (const char* f : {"/sys/fst.bin", "/sys/main.dol"}) if (!Ask((std::string(roots[i]) + f).c_str(), nullptr, nullptr)) return i;
    for (int i = 0; i < 2; ++i) if (!Ask(roots[i], nullptr, nullptr)) return i;
    return 0;
}

static std::string text(const Finding& f, const char* root, unsigned code = 0, const char* looked = "", const char* misplaced = "") {
    char out[200];
    Explain(out, sizeof out, f, root, code, looked, misplaced);
    const std::string s = out;
    const size_t nl = s.find('\n');
    check(nl != std::string::npos && nl <= 88 && s.size() - nl - 1 <= 88, "two lines of at most 88 characters");
    check(s.find('\n', nl + 1) == std::string::npos, "exactly two lines");
    return s;
}
static bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

int main() {
    const fs::path t = fs::path(std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/tmp") / ("data_probe." + std::to_string(getpid()));
    fs::remove_all(t);
    std::string r[5];
    const char* roots[5];
    for (int i = 0; i < 5; ++i) { r[i] = (t / std::to_string(i) / "game").string(); roots[i] = r[i].c_str(); fs::create_directories(t / std::to_string(i)); }

    // ---- the folder
    check(PickRoot(roots, 5, &Ask).index == -1, "nothing anywhere");
    copyOf(r[0]);
    Pick p = PickRoot(roots, 5, &Ask, &Wait);
    check(p.index == 0 && p.asked == 1 && p.rated[1].rank == kNothing && sWaited == 0, "a complete copy on the first card: chosen in one round");
    copyOf(r[1]);
    check(PickRoot(roots, 5, &Ask).index == 0, "two complete copies: the first card");
    fs::remove_all(fs::path(r[0]) / "files");
    check(oldPick(roots) == 0, "old: the partial copy on the first card hid the complete one");
    check(PickRoot(roots, 5, &Ask).index == 1, "a copy without its texts does not hide a complete one");
    fs::remove_all(r[1]);
    check(PickRoot(roots, 5, &Ask).index == 0, "a partial copy is still named when it is all there is");
    fs::remove_all(r[0]);
    fs::create_directories(r[0]);
    copyOf(r[3], "EuEnglish");
    check(oldPick(roots) == 0, "old: a copy on the internal card was not looked for");
    check(PickRoot(roots, 5, &Ask).index == 3, "a copy on another slot is found past an empty folder");
    fs::remove_all(r[3]);

    // every pair of states of the two cards 3.2.4 knew, with copies on the other slots too: an install that worked there is still the one that is used
    for (int others = 0; others < 2; ++others) {
        for (int a = 0; a < 25; ++a) {
            for (int i = 0; i < 5; ++i) fs::remove_all(r[i]);
            const auto make = [&](int i, int state) {
                if (state >= 1) fs::create_directories(r[i]);
                if (state == 2) put(fs::path(r[i]) / "sys/main.dol", "x");
                if (state == 3) copyOf(r[i], "UsEnglish", false);
                if (state == 4) copyOf(r[i]);
            };
            make(0, a / 5);
            make(1, a % 5);
            for (int i = 2; others && i < 5; ++i) make(i, 4);
            const int old = oldPick(roots);
            const bool worked = Rate(roots[old], &Ask, true).rank == kComplete;
            if (worked) check(PickRoot(roots, 5, &Ask).index == old, "an install that works in 3.2.4 is the one that is used");
        }
    }
    for (int i = 0; i < 5; ++i) fs::remove_all(r[i]);

    // ---- a card that answers with an error
    copyOf(r[0]);
    sErrors = {{r[0], EIO}};
    sErrorRounds = 6;
    sWaited = 0;
    p = PickRoot(roots, 5, &Ask, &Wait);
    check(p.index == 0 && p.rated[0].rank == kComplete && p.asked > 1 && sWaited > 0 && sWaited < 3000, "a card that fails for a moment is asked again");
    sErrorRounds = -1;
    sWaited = 0;
    p = PickRoot(roots, 5, &Ask, &Wait);
    check(p.index == -1 && p.rated[0].err == EIO && sWaited == 3000, "a card that keeps failing: given up after 3 s, with its error");
    sErrors = {{r[0], ENODEV}};
    p = PickRoot(roots, 5, &Ask);
    check(p.rated[0].err == ENODEV, "the app's own card 'not there' is an error");
    sErrors = {{r[1], ENODEV}, {r[2], ENXIO}};
    fs::remove_all(r[0]);
    sWaited = 0;
    p = PickRoot(roots, 5, &Ask, &Wait);
    check(p.index == -1 && p.asked == 1 && sWaited == 0, "an empty slot is not an error and costs no wait");
    // two complete copies, and the first card fails for a moment: never the second one, which may be another disc
    copyOf(r[0]);
    copyOf(r[1], "EuEnglish");
    for (const char* where : {"", "/sys/fst.bin", "/files/UsEnglish/MessageData/Message.arc"}) {
        sErrors = {{r[0] + where, EIO}};
        sErrorRounds = 6;
        p = PickRoot(roots, 5, &Ask, &Wait);
        check(p.index == 0 && p.rated[0].rank == kComplete, "a first card that fails for a moment does not hand over to a second copy");
    }
    sErrorRounds = -1;
    sErrors = {{r[0], EIO}};
    sWaited = 0;
    p = PickRoot(roots, 5, &Ask, &Wait);
    check(p.index == 1 && sWaited == 3000, "a first card that keeps failing: the second copy after 3 s");
    // a card that takes 400 ms for each error: the budget is time, not rounds
    static long long sClock = 0;
    p = PickRoot(roots, 5, [](const char* path, long long* size, bool* isFile) { const int e = Ask(path, size, isFile); if (e == EIO) sClock += 400; return e; },
                 [](unsigned ms) { sClock += ms; }, []() { return sClock; });
    check(p.index == 1 && sClock >= 3000 && sClock < 3500, "a slow silent card costs 3 s, not 60 rounds");
    fs::remove_all(r[0]);
    fs::remove_all(r[1]);
    sErrors = {{r[1], ENODEV}, {r[2], EACCES}, {r[3], EPERM}, {r[4], EINVAL}};
    sWaited = 0;
    check(PickRoot(roots, 5, &Ask, &Wait).asked == 1 && sWaited == 0, "slots this application may not look into cost no wait");
    sErrors = {{r[0], EACCES}};
    check(PickRoot(roots, 5, &Ask).rated[0].err == EACCES, "on the app's own card that is an error");
    sErrors.clear();

    // ---- what is wrong
    const char* root = roots[0];
    Finding f = Examine(root, &Ask);
    check(f.what == What::NoFolder, "no folder");
    std::string s = text(f, "ux0:data/smg/game", 0, "ux0: uma0: imc0: xmc0: ur0:");
    check(has(s, "not found") && has(s, "ur0:") && has(s, "install guide"), "no folder: where it looked, what to do");
    s = text(f, "ux0:data/smg/game", 0, "ux0: uma0: imc0: xmc0: ur0:", "ux0:data/smg/smg/game");
    check(has(s, "They are in ux0:data/smg/smg/game"), "a copy in the wrong place is named");
    fs::create_directories(r[0]);
    f = Examine(root, &Ask);
    check(f.what == What::NoTable && has(text(f, "uma0:data/smg/game"), "no sys/fst.bin in uma0:"), "folder without a table");
    put(fs::path(r[0]) / "sys/fst.bin", table("UsEnglish").substr(0, 30));
    f = Examine(root, &Ask);
    check(f.what == What::BadTable && f.size == 30 && has(text(f, "ux0:data/smg/game"), "damaged"), "a table that was cut short");
    put(fs::path(r[0]) / "sys/fst.bin", "");
    check(Examine(root, &Ask).what == What::BadTable, "an empty table");
    put(fs::path(r[0]) / "sys/fst.bin", table("SomethingElse"));
    f = Examine(root, &Ask);
    check(f.what == What::OtherDisc && has(text(f, "xmc0:data/smg/game"), "not from a disc"), "another disc");
    copyOf(r[0], "UsEnglish", false);
    f = Examine(root, &Ask);
    check(f.what == What::NoTexts && has(text(f, "ux0:data/smg/game"), "Missing: files/UsEnglish/MessageData/Message.arc"), "the missing file is named");
    copyOf(r[0]);
    check(Examine(root, &Ask).what == What::Ok, "a complete copy");
    text(Examine(root, &Ask), "ux0:data/smg/game");
    for (const char* where : {"", "/sys/fst.bin", "/files/UsEnglish/MessageData/Message.arc"}) {
        for (int err : {EIO, ENODEV, EBUSY, EMFILE}) {
            sErrors = {{r[0] + where, err}};
            f = Examine(root, &Ask);
            check(f.what == What::NoAnswer && f.err == err, "an error of the card is never 'no such file'");
            s = text(f, "ux0:data/smg/game", err == EIO ? 0x80010005u : 0);
            check(has(s, "did not answer") && !has(s, "not found") && !has(s, "Missing"), "and the player does not read 'not found'");
        }
    }
    sErrors.clear();

    // ---- the usual wrong places
    const std::string m0 = (t / "0").string() + "/", m1 = (t / "1").string() + "/";
    const char* mounts[] = {m0.c_str(), m1.c_str()};
    char where[256];
    check(!Misplaced(mounts, 2, where, sizeof where), "nothing misplaced");
    copyOf(m1 + "data/smg/smg/game");
    check(Misplaced(mounts, 2, where, sizeof where) && where == m1 + "data/smg/smg/game", "one folder too deep is found");
    copyOf(m0 + "data/smg/game/DATA");
    check(Misplaced(mounts, 2, where, sizeof where) && where == m0 + "data/smg/game/DATA", "the folder Dolphin makes is found (named in the install guide)");

    // ---- the count of missing files
    Census c;
    Count(c, "ObjectData/A.arc", 900, 400);
    // the lengths of a good copy (Creeper.arc, AllCompleteImage.arc): shorter than the disc's packed file, and the header says so itself
    const auto head = [](const char* magic, uint32_t size) {
        std::string h = std::string(magic) + char(size) + char(size >> 8) + char(size >> 16) + char(size >> 24) + '\x20';
        h.resize(32);
        return h;
    };
    const auto by = [](const std::string& h, long long size, long long disc) { return LengthByHeader(reinterpret_cast<const uint8_t*>(h.data()), size, disc); };
    check(by(head("CRAR", 0x8E0), 2272, 2400) == Length::Whole && by(head("CRAR", 142560), 142560, 156064) == Length::Whole, "a prepared archive that is shorter than the packed one is whole");
    check(by(head("CRAR", 2272), 2271, 2400) == Length::Cut && by(head("CRAR", 142560), 65536, 156064) == Length::Cut, "one that is shorter than its own header says is cut");
    check(by(std::string(32, 0), 2272, 2400) == Length::Cut && by(head("RARC", 0), 100, 2400) == Length::Cut, "zeros, and the disc's own archive cut");
    check(by(std::string("Yaz0") + std::string(12, 0) + "\xff" + "RARC" + std::string(11, 1), 100, 2400) == Length::Cut, "the disc's packed archive cut");
    check(by(head("<_AA", 5), 100, 2400) == Length::Unknown && by(std::string("Yaz0") + std::string(12, 0) + "\xff" + "CRAR" + std::string(11, 1), 100, 2400) == Length::Unknown,
          "a header that does not tell proves nothing");
    check(NeedsLook("ObjectData/_bk49/Creeper.arc", 2272, 2400) && !NeedsLook("ObjectData/A.arc", 2400, 2400) && !NeedsLook("ObjectData/A.arc", 0, 2400) &&
          !NeedsLook("ObjectData/A.arc", -1, 2400) && !NeedsLook("AudioRes/Stream/a.ast", 5, 9) && !NeedsLook("UsFrench/MessageData/Message.arc", 5, 9), "which files are opened for it");
    put(t / "short.arc", head("CRAR", 2272) + std::string(2272 - 32, 1));
    check(LengthOf((t / "short.arc").c_str(), 2400) == Length::Whole && LengthOf((t / "none.arc").c_str(), 2400) == Length::Unknown, "the file itself");
    fs::resize_file(t / "short.arc", 2000);
    check(LengthOf((t / "short.arc").c_str(), 2400) == Length::Cut, "and cut");
    fs::resize_file(t / "short.arc", 20);
    check(LengthOf((t / "short.arc").c_str(), 2400) == Length::Unknown, "too short for a header: not proven, the log only");
    Count(c, "ObjectData/_bk49/Creeper.arc", 2272, 2400, Length::Whole);
    Count(c, "AudioRes/Waves/B109take_0.aw", 0, 0);
    Count(c, "MovieData/PrologueA.thp", -1, 100);
    Count(c, "MovieData/PrologueB.thp", 10, 100);
    check(!c.bad() && c.files == 5 && c.optional == 1, "a normal copy: larger archives, the disc's own empty file, movies left out or made smaller");
    Count(c, "AudioRes/Stream/_bk01/D.ast", 99, 100);
    Count(c, "ObjectData/Strange.arc", 99, 100, Length::Unknown);
    check(!c.bad() && c.shorter == 2 && !strcmp(c.firstShorter, "AudioRes/Stream/_bk01/D.ast"), "shorter without proof: counted for the log, no fault");
    Count(c, "UsSpanish/MessageData/Message.arc", -1, 100);
    check(!c.bad() && c.optional == 2, "texts of a further language may be left out");
    char note[200];
    Notice(note, sizeof note, c);
    check(!note[0], "no note about a whole copy");
    Count(c, "StageData/B.arc", -1, 100);
    Notice(note, sizeof note, c);
    check(!strncmp(note, "1 game file is missing or damaged: StageData/B.arc\n", 51) && strlen(strchr(note, '\n') + 1) <= 88, "the note names the file in two lines");
    Count(c, "StageData/C.arc", 0, 100);
    Count(c, "StageData/D.arc", 99, 100, Length::Cut);
    Count(c, "StageData/E.arc", -1, 0);
    check(c.missing == 2 && c.empty == 1 && c.cut == 1 && c.named == 3 && !strcmp(c.first[0], "StageData/B.arc") && !strcmp(c.first[2], "StageData/D.arc"), "missing, empty and cut files are counted and the first three named");

    // ---- the log
    const std::string log = (t / "log.txt").string(), other = (t / "log.txt.new.txt").string();
    const std::string none = (t / "nowhere/x.txt").string();
    const char* others[] = {none.c_str(), other.c_str()};
    const char* used = nullptr;
    int err = -1;
    FILE* o = OpenLog(log.c_str(), others, 2, &used, &err, &Wait);
    check(o && used == log.c_str() && err == 0, "log.txt opens");
    if (o) fclose(o);
    fs::remove(log);
    fs::create_directories(log);  // (something that cannot be opened for writing under that name)
    o = OpenLog(log.c_str(), others, 2, &used, &err, &Wait);
    check(o && used == others[1] && err == EISDIR, "a log.txt that cannot be written: the log goes to the next place that takes it");
    if (o) fclose(o);
    o = OpenLog(log.c_str(), others, 1, &used, &err);
    check(!o && err == EISDIR, "no place takes it: no log, no crash");

    fs::remove_all(t);
    std::printf("%s: %d checks, %d failed\n", sFailed ? "FAIL" : "PASS", sChecks, sFailed);
    return sFailed != 0;
}
