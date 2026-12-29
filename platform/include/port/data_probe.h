#pragma once
// dataprobe: where the prepared game files are, and why they cannot be used (GXV_DATA_FIND, default 1; 0 = the 3.2.4 choice of folder and its one message).
//
// Before, every failure ended in one text, "Game files not found in ux0:data/smg/game": a card that did not answer, a copy without its texts, a table that
// was cut short, another disc and a folder one level too deep all looked the same, and log.txt did not say which one it was. Here:
//   PickRoot  the folder to use: the first complete copy, else the first with a file table, else the first that is there. A partial copy on ux0: no longer
//             hides a complete one on another card. A card that answers with an error (not "no such file") is asked again for a moment.
//   Examine   what is wrong with one folder; "the card did not answer" (NoAnswer) is never reported as "no such file".
//   Misplaced a table in one of the usual wrong places (a folder too deep, a folder too high).
//   Explain   the two lines for the loading screen.
//   Census    files of the disc's table that the copy has not, or has empty or proven cut short: one log line at every start that needs one.
//   OpenLog   log.txt, and where the log goes when that cannot be written (no switch: it acts only when there would be no log at all).
// Nothing here creates, moves or deletes a file (OpenLog apart, which makes the log). Header only; tests/data_probe.cpp runs it on real folders and made-up errors.
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <vector>

namespace port::dataprobe {

// 0 = there, else the errno of the failure. The Vita's start-up passes one that asks the system directly.
using StatFn = int (*)(const char* path, long long* size, bool* isFile);
inline int PosixStat(const char* path, long long* size, bool* isFile) {
    struct stat st;
    errno = 0;
    if (stat(path, &st) != 0) return errno ? errno : EIO;
    if (size) *size = static_cast<long long>(st.st_size);
    if (isFile) *isFile = S_ISREG(st.st_mode);
    return 0;
}

// "There is no such file": the card answered. Everything else means it did not (EIO, ENODEV, EBUSY, ...).
inline bool Absent(int err) { return err == ENOENT || err == ENOTDIR; }
// The same for a card slot that may simply not be there, or that this application may not look into (uma0:, imc0: ...).
inline bool AbsentOrNoCard(int err) { return Absent(err) || err == ENODEV || err == ENXIO || err == EPERM || err == EACCES || err == EINVAL; }

constexpr const char* kMounts[] = {"ux0:", "uma0:", "imc0:", "xmc0:", "ur0:"};  // the order of preference; the app and the saves are always on the first
constexpr int kMountCount = static_cast<int>(sizeof kMounts / sizeof kMounts[0]);
constexpr const char* kGameFolder = "data/smg/game";
constexpr const char* kTable = "sys/fst.bin";
constexpr const char* kTexts[] = {"EuEnglish", "UsEnglish", "JpJapanese", "KrKorean"};  // the first language of each disc (dvd.cpp kDiscs)

// ---- which folder ----------------------------------------------------------------------------------------------------------------
enum Rank { kNothing = 0, kFolder = 1, kHasTable = 2, kComplete = 3 };
inline const char* Name(Rank r) {
    return r == kComplete ? "complete" : r == kHasTable ? "a file table, no texts" : r == kFolder ? "a folder without a file table" : "nothing";
}
struct Rated {
    Rank rank = kNothing;
    int err = 0;  // the first error that was not "no such file" (0: the card answered every question)
};
// `own`: the card the app itself runs from is there, so "no such device" is a failure of it and not an empty slot.
inline Rated Rate(const char* root, StatFn ask, bool own) {
    Rated r;
    char path[256];
    const auto there = [&](const char* p, bool file) {
        bool isFile = false;
        const int e = ask(p, nullptr, &isFile);
        if (e && !(own ? Absent(e) : AbsentOrNoCard(e)) && !r.err) r.err = e;
        return e == 0 && (!file || isFile);
    };
    if (!there(root, false)) return r;
    r.rank = kFolder;
    snprintf(path, sizeof path, "%s/%s", root, kTable);
    if (!there(path, true)) {
        snprintf(path, sizeof path, "%s/sys/main.dol", root);
        if (there(path, true)) r.rank = kHasTable;
        return r;
    }
    r.rank = kHasTable;
    for (const char* t : kTexts) {
        snprintf(path, sizeof path, "%s/files/%s/MessageData/Message.arc", root, t);
        if (there(path, true)) { r.rank = kComplete; break; }
    }
    return r;
}

struct Pick {
    int index = -1;       // into `roots`; -1: none is there
    Rated rated[8];
    int asked = 0;        // rounds
};
// `wait(ms)`: called between two rounds; nullptr = one round. A second round is made only while a card answered with an error and no complete copy was
// found before it: a second copy (perhaps another disc, whose saves are others) must not take over because the first card failed for a moment.
// `nowMs`: the clock of the budget (nullptr: the waits alone count); a card that takes long to fail would otherwise get its 60 rounds all the same.
// The first complete copy ends the search, so a normal start asks a handful of questions of ux0: and none of the other cards.
inline Pick PickRoot(const char* const* roots, int n, StatFn ask, void (*wait)(unsigned) = nullptr, long long (*nowMs)() = nullptr, unsigned budgetMs = 3000,
                     unsigned stepMs = 50) {
    Pick p;
    if (n > 8) n = 8;
    const long long t0 = nowMs ? nowMs() : 0;
    for (unsigned waited = 0;; waited += stepMs) {
        bool error = false, before = false;  // before: a card in front of the chosen one answered with an error
        Rank best = kNothing;
        p.index = -1;
        ++p.asked;
        for (int i = 0; i < n; ++i) {
            p.rated[i] = Rate(roots[i], ask, i == 0);
            if (p.rated[i].rank > best) { best = p.rated[i].rank; p.index = i; before = error; }
            error |= p.rated[i].err != 0;
            if (best == kComplete) break;
        }
        if ((best == kComplete && !before) || !error || !wait || (nowMs ? nowMs() - t0 : waited) >= budgetMs) return p;
        wait(stepMs);
    }
}

// ---- what is wrong with it -------------------------------------------------------------------------------------------------------
enum class What { Ok, NoAnswer, NoFolder, NoTable, BadTable, OtherDisc, NoTexts, BadTexts, NotPrepared };
inline const char* Name(What w) {
    switch (w) {
    case What::Ok: return "complete";
    case What::NoAnswer: return "the card did not answer";
    case What::NoFolder: return "no such folder";
    case What::NoTable: return "no file table";
    case What::BadTable: return "damaged file table";
    case What::OtherDisc: return "another disc";
    case What::NoTexts: return "texts missing";
    case What::BadTexts: return "texts empty";
    case What::NotPrepared: return "the disc's own files, not prepared";
    }
    return "?";
}
struct Finding {
    What what = What::Ok;
    int err = 0;            // errno of the call that decided it
    long long size = -1;    // the table's size, when it was read
    char file[96] = "";     // what it is about, below the root
};

namespace detail {
inline uint32_t Be32(const uint8_t* p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]; }
inline bool TableGood(const std::vector<uint8_t>& t) {
    if (t.size() < 12) return false;
    const uint64_t count = Be32(&t[8]);
    return count >= 1 && count * 12 < t.size();
}
// The disc's root directory has the folder `name` (the walk of dvd.cpp fstHasRootDir).
inline bool HasRootDir(const std::vector<uint8_t>& t, const char* name) {
    const uint32_t count = Be32(&t[8]);
    const char* names = reinterpret_cast<const char*>(&t[size_t(count) * 12]);
    const size_t namesSize = t.size() - size_t(count) * 12, len = strlen(name);
    for (uint32_t i = 1; i < count;) {
        const uint8_t* e = &t[size_t(i) * 12];
        const uint32_t off = Be32(e) & 0xFFFFFFu;
        if (e[0] && off < namesSize && len < namesSize - off && strncasecmp(names + off, name, len + 1) == 0) return true;
        const uint32_t next = Be32(e + 8);
        i = (e[0] && next > i) ? next : i + 1;
    }
    return false;
}
// Reads the whole table; the errno of the failure, 0 when every byte came. (`out` holds what came.)
inline int ReadTable(const char* path, std::vector<uint8_t>& out) {
    errno = 0;
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return errno ? errno : EIO;
    int err = 0;
    uint8_t chunk[4096];
    while (out.size() < (4u << 20)) {
        errno = 0;
        const ssize_t n = read(fd, chunk, sizeof chunk);
        if (n < 0) {
            if (errno == EINTR) continue;
            err = errno ? errno : EIO;
            break;
        }
        if (n == 0) break;
        out.insert(out.end(), chunk, chunk + n);
    }
    close(fd);
    return err;
}
}  // namespace detail

// The first bytes of the texts' archive: an empty file (or one of zeros), or the disc's own archive (big-endian "RARC", plain or packed), cannot be
// used; the game would crash in it. Anything else, also a file that cannot be read now, is left to the game (Ok).
inline What TextsHead(const char* path) {
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return What::Ok;
    uint8_t h[32] = {};
    size_t got = 0;
    ssize_t n = 0;
    while (got < sizeof h && (n = read(fd, h + got, sizeof h - got)) > 0) got += static_cast<size_t>(n);
    close(fd);
    if (n < 0) return What::Ok;
    bool zeros = got == 0 || got == sizeof h;
    for (uint8_t b : h) zeros &= b == 0;
    if (zeros) return What::BadTexts;
    if (memcmp(h, "RARC", 4) == 0 || (memcmp(h, "Yaz0", 4) == 0 && memcmp(h + 17, "RARC", 4) == 0)) return What::NotPrepared;
    return What::Ok;
}

inline Finding Examine(const char* root, StatFn ask = &PosixStat) {
    Finding f;
    char path[256];
    const auto done = [&](What w, int err, const char* file) {
        f.what = w;
        f.err = err;
        snprintf(f.file, sizeof f.file, "%s", file);
        return f;
    };
    int e = ask(root, nullptr, nullptr);
    if (e) return done(Absent(e) ? What::NoFolder : What::NoAnswer, e, "");
    snprintf(path, sizeof path, "%s/%s", root, kTable);
    e = ask(path, nullptr, nullptr);
    if (e) return done(Absent(e) ? What::NoTable : What::NoAnswer, e, kTable);
    std::vector<uint8_t> table;
    e = detail::ReadTable(path, table);
    f.size = static_cast<long long>(table.size());
    if (e) return done(Absent(e) ? What::NoTable : What::NoAnswer, e, kTable);
    if (!detail::TableGood(table)) return done(What::BadTable, 0, kTable);
    bool known = false;
    Finding first;
    for (const char* t : kTexts) {
        if (!detail::HasRootDir(table, t)) continue;
        known = true;
        char file[96];
        snprintf(file, sizeof file, "files/%s/MessageData/Message.arc", t);
        snprintf(path, sizeof path, "%s/%s", root, file);
        bool isFile = false;
        e = ask(path, nullptr, &isFile);
        if (!e && isFile) {
            const What w = TextsHead(path);
            return done(w, 0, w == What::Ok ? "" : file);
        }
        if (first.what == What::Ok) {
            first = done(e && !Absent(e) ? What::NoAnswer : What::NoTexts, e, file);
        }
    }
    if (!known) return done(What::OtherDisc, 0, kTable);
    f = first;
    return f;
}

// ---- a copy in the wrong place ---------------------------------------------------------------------------------------------------
constexpr const char* kWrongPlaces[] = {"data/smg/game/game", "data/smg/game/DATA", "data/smg/game/prepared-game", "data/smg/prepared-game", "data/smg",
                                        "data/smg/smg/game", "data/game", "smg/game", "data"};
// Writes the folder and returns true when one of the usual wrong places on `mounts` ("ux0:", ...) has a file table.
inline bool Misplaced(const char* const* mounts, int n, char* out, size_t size, StatFn ask = &PosixStat) {
    char path[256];
    for (int m = 0; m < n; ++m) {
        for (const char* w : kWrongPlaces) {
            snprintf(path, sizeof path, "%s%s/%s", mounts[m], w, kTable);
            bool isFile = false;
            if (ask(path, nullptr, &isFile) == 0 && isFile) {
                snprintf(out, size, "%s%s", mounts[m], w);
                return true;
            }
        }
    }
    return false;
}

// ---- the text --------------------------------------------------------------------------------------------------------------------
// "line one\nline two", each at most 88 characters (vgx_boot_watch.h WrapTwoLines). `code`: the system's own error code (0: the errno is shown).
// `lookedAt`: the cards that were tried ("ux0: uma0:"), for the case that nothing is there. `misplaced`: "" or where the files were found instead.
inline void Explain(char* out, size_t size, const Finding& f, const char* root, unsigned code, const char* lookedAt, const char* misplaced) {
    char one[160], two[160];
    char err[24];
    if (code) snprintf(err, sizeof err, "0x%08X", code);
    else snprintf(err, sizeof err, "error %d", f.err);
    snprintf(two, sizeof two, "Copy the prepared game folder there again. Your saves are not touched.");
    switch (f.what) {
    case What::NoAnswer:
        snprintf(one, sizeof one, "The memory card did not answer (%s): %s", err, root);
        snprintf(two, sizeof two, "Turn the Vita off and on and try again. Nothing was changed. See log.txt.");
        break;
    case What::NoFolder:
    case What::NoTable:
        if (f.what == What::NoTable) snprintf(one, sizeof one, "Game files not found: there is no sys/fst.bin in %s.", root);
        else if (lookedAt && *lookedAt) snprintf(one, sizeof one, "Game files not found: no folder %s on %s", kGameFolder, lookedAt);
        else snprintf(one, sizeof one, "Game files not found: no folder %s", root);
        if (misplaced && *misplaced) snprintf(two, sizeof two, "They are in %s: move them to %s.", misplaced, root);
        else snprintf(two, sizeof two, "Copy the prepared game folder to %s. See the install guide.", root);
        break;
    case What::BadTable:
        snprintf(one, sizeof one, "The game files are damaged: sys/fst.bin has %lld bytes (%s).", f.size, root);
        break;
    case What::OtherDisc:
        snprintf(one, sizeof one, "The files in %s are not from a disc the game knows.", root);
        snprintf(two, sizeof two, "The game needs your own RMGE01 (USA) disc. See the install guide.");
        break;
    case What::NoTexts:
        snprintf(one, sizeof one, "Not all game files are there. Missing: %s", f.file);
        snprintf(two, sizeof two, "Copy the prepared game folder to %s again. Saves are not touched.", root);
        break;
    case What::BadTexts:
        snprintf(one, sizeof one, "A game file is empty: %s", f.file);
        snprintf(two, sizeof two, "Copy the prepared game folder to %s again. Saves are not touched.", root);
        break;
    case What::NotPrepared:
        snprintf(one, sizeof one, "The files in %s come straight from the disc.", root);
        snprintf(two, sizeof two, "They must be prepared on a computer first, then copied. See the install guide.");
        break;
    case What::Ok:
        snprintf(one, sizeof one, "The game files could not be read at the start, but they are there now.");
        snprintf(two, sizeof two, "Close the game and start it again. Nothing was changed.");
        break;
    }
    snprintf(out, size, "%.88s\n%.88s", one, two);
}

// ---- files that are not there ----------------------------------------------------------------------------------------------------
struct Census {
    unsigned files = 0, missing = 0, empty = 0, cut = 0, optional = 0;  // optional: missing movies and texts of further languages, which a copy may leave out
    unsigned shorter = 0;        // shorter than on the disc, and nothing in the file says that it is not whole: no fault, one line in the log
    char first[3][72] = {};
    char firstShorter[72] = {};
    unsigned named = 0;
    bool bad() const { return missing || empty || cut; }
};
// What a copy may leave out: the movies and the texts of further languages. `path`: below files/.
inline bool Optional(const char* path) {
    if (strncasecmp(path, "MovieData/", 10) == 0) return true;
    return (strncasecmp(path, "Us", 2) == 0 || strncasecmp(path, "Eu", 2) == 0) && strncasecmp(path + 2, "English/", 8) != 0;
}
// The prepared archives are unpacked: most are longer than the disc's, but a few small ones are shorter (Creeper.arc: 2272 bytes, 2400 on the disc). So a
// length below the disc's proves nothing; the archive's own header does.
enum class Length { Unknown, Whole, Cut };
inline Length LengthByHeader(const uint8_t* h, long long size, long long disc) {
    static const uint8_t kZero[32] = {};
    if (memcmp(h, "CRAR", 4) == 0) return static_cast<long long>(h[4] | (h[5] << 8) | (h[6] << 16) | (static_cast<uint32_t>(h[7]) << 24)) > size ? Length::Cut : Length::Whole;
    if (memcmp(h, kZero, sizeof kZero) == 0) return Length::Cut;  // (a card that lost power: the name and zeros)
    if (memcmp(h, "RARC", 4) == 0 || (memcmp(h, "Yaz0", 4) == 0 && memcmp(h + 17, "RARC", 4) == 0)) return size < disc ? Length::Cut : Length::Whole;  // (the disc's own file)
    return Length::Unknown;
}
// The same for a file on the card (its length is taken from the file). Unknown when it cannot be read just now.
inline Length LengthOf(const char* path, long long disc) {
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return Length::Unknown;
    uint8_t h[32] = {};
    size_t got = 0;
    ssize_t n = 0;
    while (got < sizeof h && (n = read(fd, h + got, sizeof h - got)) > 0) got += static_cast<size_t>(n);
    const long long size = static_cast<long long>(lseek(fd, 0, SEEK_END));
    close(fd);
    return n < 0 || size < 0 || got < sizeof h ? Length::Unknown : LengthByHeader(h, size, disc);
}
inline bool NeedsLook(const char* path, long long size, long long disc) {
    const size_t n = strlen(path);
    return size > 0 && size < disc && !Optional(path) && n > 4 && (strcasecmp(path + n - 4, ".arc") == 0 || strcasecmp(path + n - 4, ".szs") == 0);
}
// `size`: on the card, -1 = not found in its folder's listing. `disc`: the disc's own size. `length`: what LengthOf said of a file that NeedsLook.
inline void Count(Census& c, const char* path, long long size, long long disc, Length length = Length::Unknown) {
    ++c.files;
    if (Optional(path)) { c.optional += size < 0; return; }  // (movies may also have been made smaller)
    if (size >= 0 && size >= disc) return;
    if (size < 0) ++c.missing;
    else if (size == 0) ++c.empty;
    else if (length == Length::Whole) return;
    else if (length == Length::Cut) ++c.cut;
    else {
        if (!c.shorter++) snprintf(c.firstShorter, sizeof c.firstShorter, "%s", path);
        return;
    }
    if (c.named < 3) snprintf(c.first[c.named++], sizeof c.first[0], "%s", path);
}

// The same for the loading screen, two lines of at most 88 characters; "" when the copy is whole.
inline void Notice(char* out, size_t size, const Census& c) {
    if (size) out[0] = 0;
    const unsigned n = c.missing + c.empty + c.cut;
    if (!n) return;
    char one[160];
    snprintf(one, sizeof one, "%u game file%s missing or damaged: %s", n, n == 1 ? " is" : "s are", c.first[0]);
    snprintf(out, size, "%.88s\n%s", one, "The game stops where it needs them. Copy the prepared game folder again; saves are safe.");
}

// ---- the log ---------------------------------------------------------------------------------------------------------------------
// Opens `path` for writing, trying again for a moment, then the other places in turn. `used` = the one that opened, `err` = why `path` did not.
inline FILE* OpenLog(const char* path, const char* const* others, int n, const char** used, int* err, void (*wait)(unsigned) = nullptr) {
    *used = path;
    *err = 0;
    for (int tries = 0; tries < 5; ++tries) {
        errno = 0;
        if (FILE* f = fopen(path, "w")) return f;
        *err = errno ? errno : EIO;
        if (!wait) break;
        wait(50);
    }
    for (int i = 0; i < n; ++i) {
        if (FILE* f = fopen(others[i], "w")) { *used = others[i]; return f; }
    }
    return nullptr;
}

}  // namespace port::dataprobe
