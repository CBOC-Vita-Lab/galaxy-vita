// robust-io: a few retries with a growing pause before a card file is given up for the session (header-only; host proof tests/io_retry.cpp).
//
// The stage warm-up file and the texture-compression cache used to switch themselves off for the rest of the session on the first failed open or write (an SD2Vita remount after
// sleep gives ENODEV / EIO for a moment). That only costs learning, but it cost all of it. Same schedule as the compact seed's reopen: 3 tries after the first, 5/10/15 ms apart,
// only for the errors that mean "the card is not there for a moment". A caller counts failed rounds in Strikes and gives up after kStrikeMax rounds in a row.
#pragma once
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <thread>

namespace port {
namespace ioretry {

constexpr int kStrikeMax = 3;

struct Ops {
    FILE* (*open)(const char*, const char*) = std::fopen;
    void (*sleepMs)(unsigned) = [](unsigned ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };
};

inline bool Transient(int err) { return err == ENODEV || err == EIO || err == ENXIO; }

inline FILE* OpenRetry(const char* path, const char* mode, const Ops& o = Ops()) {
    for (unsigned i = 0;; ++i) {
        errno = 0;
        FILE* f = o.open(path, mode);
        if (f) return f;
        if (i >= 3 || !Transient(errno)) return nullptr;
        o.sleepMs(5u * (i + 1));
    }
}

// Failed rounds in a row; a success clears it. Fail() is true when the caller should give up for the session.
struct Strikes {
    int n = 0;
    bool Fail() { return ++n >= kStrikeMax; }
    void Ok() { n = 0; }
};

}  // namespace ioretry
}  // namespace port
