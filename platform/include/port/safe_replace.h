// robust-io: replace a file with new bytes so that the player is never left without the old file (header-only; host proof tests/safe_replace.cpp).
//
// The old pattern was write <path>.tmp, remove <path>, rename the tmp onto it (a rename onto an existing file can be refused by some of the console's file systems).
// A card that fills up or is pulled between the remove and the rename left no file at all, and the tmp was deleted too. Here:
//   1. the bytes go to <path>.tmp, are flushed and fsynced (where the C library has fsync) and the tmp is closed; any failure removes only the tmp, the old file is untouched;
//   2. rename(tmp, path) is tried first (an atomic replace where the file system allows it);
//   3. when that is refused and <path> exists: <path> is renamed to <path>.bak (an older .bak is removed first), then the tmp is renamed to <path>; if that fails the
//      .bak is renamed back. The old file is only ever moved aside after the new one is complete, and the .bak stays (readers fall back to it).
// On the Vita newlib's rename(a, b) is remove(b) then sceIoRename (platform/src/os/nand.cpp), so step 2 is not atomic there: a rename refused after
// the remove would leave neither file. There (Ops::renameRemovesDest) step 2 is left out and step 3 runs for every replace: the old file goes to .bak
// first, so no rename ever lands on an existing file, and the complete .tmp is never removed while <path> is missing.
// Standard C file calls only. Ops can be swapped by a host test to inject failures.
#pragma once
#include <cerrno>
#include <cstdio>
#include <cstring>
#if defined(__unix__) || defined(__APPLE__) || defined(__vita__)
#include <unistd.h>
#define PORT_SAFE_REPLACE_FSYNC 1
#endif

namespace port {
namespace fsafe {

struct Ops {
    FILE* (*open)(const char*, const char*) = std::fopen;
    size_t (*write)(const void*, size_t, size_t, FILE*) = std::fwrite;
    int (*sync)(FILE*) = [](FILE* f) -> int {
        if (std::fflush(f) != 0) return -1;
#ifdef PORT_SAFE_REPLACE_FSYNC
        if (::fsync(fileno(f)) != 0) {
#if defined(__vita__)
            // (review311: sceIoSyncByFd can answer EINVAL / ENOSYS / ENOTSUP on the card's file system, as mp_keepsafe.cpp notes; the bytes are
            // flushed and the close commits them. Only a real write error fails the save.)
            const int err = errno;
            if (err == EINVAL || err == ENOSYS || err == ENOTSUP) return 0;
#endif
            return -1;
        }
#endif
        return 0;
    };
    int (*close)(FILE*) = std::fclose;
    int (*rename)(const char*, const char*) = std::rename;
    int (*remove)(const char*) = std::remove;
#if defined(__vita__)
    bool renameRemovesDest = true;   // (newlib on the Vita: remove(dest) + sceIoRename)
#else
    bool renameRemovesDest = false;  // (POSIX rename: an atomic replace)
#endif
};

inline bool Exists(const char* p) {
    FILE* f = std::fopen(p, "rb");
    if (!f) return false;
    std::fclose(f);
    return true;
}

// True when <path> now holds exactly the new bytes. False: <path> is as it was (or, when only the last rename was refused and put-back also failed, <path>.bak holds it).
inline bool ReplaceFile(const char* path, const void* data, size_t len, const Ops& o = Ops()) {
    char tmp[260], bak[260];
    if (std::snprintf(tmp, sizeof tmp, "%s.tmp", path) >= static_cast<int>(sizeof tmp)) return false;
    if (std::snprintf(bak, sizeof bak, "%s.bak", path) >= static_cast<int>(sizeof bak)) return false;
    FILE* f = o.open(tmp, "wb");
    if (!f) return false;
    const bool wrote = len == 0 || o.write(data, 1, len, f) == len;
    const bool synced = wrote && o.sync(f) == 0;
    const bool closed = o.close(f) == 0;
    if (!wrote || !synced || !closed) {
        o.remove(tmp);
        return false;
    }
    if (!o.renameRemovesDest && o.rename(tmp, path) == 0) return true;
    const bool had = Exists(path);
    if (!had && !o.renameRemovesDest) {  // (nothing to move aside: the destination itself was the trouble; nothing old is lost)
        o.remove(tmp);
        return false;
    }
    if (had) {
        o.remove(bak);
        if (o.rename(path, bak) != 0) {  // (the old file is still in place, unless a remove-first rename took it: then keep the tmp)
            if (Exists(path)) o.remove(tmp);
            return false;
        }
    }
    if (o.rename(tmp, path) != 0) {
        if (had && !Exists(path)) o.rename(bak, path);  // (put the old one back; if even that fails the .bak and the complete .tmp are both left on the card)
        if (Exists(path)) o.remove(tmp);                // (the complete .tmp is never removed while <path> is missing)
        return false;
    }
    return true;
}

}  // namespace fsafe
}  // namespace port
