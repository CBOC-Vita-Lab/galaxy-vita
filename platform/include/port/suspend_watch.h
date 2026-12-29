// What happened to a run around the PS button: the lines that tell "came back" from "was closed" in a player's log.
//
//  - SuspendWatch: a look every 100 ms (vita/runtime/audio.cpp, the power thread). A suspended process stands still, so the wall clock of the next look
//    is seconds ahead. With a resume report of the system it was a suspend; without one it may also be the console setting its clock.
//  - EndOfRun: how the previous run ended, from the last lines of its log. A run that the system or the player closes from the home screen writes nothing.
// No console calls: tests/suspend_watch.cpp.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace port {

class SuspendWatch {
public:
    enum class Seen { Nothing, Resumed, ClockOnly };
    static constexpr int64_t kGapUs = 1500000;  // (a slow card write on this thread stays far below)
    static constexpr int kWaitLooks = 10;       // the resume report may come a few looks after the gap

    // wallUs: the console's clock; resumeTold: the system reported a resume since the last look
    Seen Look(uint64_t wallUs, bool resumeTold) {
        const int64_t gap = last_ && wallUs ? static_cast<int64_t>(wallUs - last_) : 0;
        if (wallUs) last_ = wallUs;
        if (gap >= kGapUs) { gapUs_ = gap; wait_ = kWaitLooks; }
        if (!wait_) return Seen::Nothing;
        if (resumeTold) { wait_ = 0; return Seen::Resumed; }
        return --wait_ ? Seen::Nothing : Seen::ClockOnly;
    }
    unsigned Seconds() const { return static_cast<unsigned>((gapUs_ + 500000) / 1000000); }

private:
    uint64_t last_ = 0;
    int64_t gapUs_ = 0;
    int wait_ = 0;
};

enum class RunEnd { Unknown, Exit, Restart, Fatal, WhileAway, Cut };

// tail: the last bytes of the previous run's log (it may begin in the middle of a line)
inline RunEnd EndOfRun(const char* tail, size_t size) {
    RunEnd end = RunEnd::Unknown;
    unsigned after = 0;  // lines since the suspend line: a suspended process writes hardly any, so many mean that the game went on
    auto has = [](const char* line, size_t n, const char* word) {
        const size_t w = std::strlen(word);
        for (size_t i = 0; i + w <= n; ++i) if (!std::memcmp(line + i, word, w)) return true;
        return false;
    };
    for (size_t at = 0; at < size;) {
        size_t n = 0;
        while (at + n < size && tail[at + n] != '\n') ++n;
        const char* line = tail + at;
        if (has(line, n, " FATAL")) end = RunEnd::Fatal;
        else if (end == RunEnd::Fatal) {}  // (what is logged after it is part of the crash)
        else if (has(line, n, " exit: ")) end = RunEnd::Exit;
        else if (has(line, n, " settings: restarting the game")) end = RunEnd::Restart;
        else if (has(line, n, " settings: restart returned")) end = RunEnd::Cut;  // (refused: the run went on)
        else if (has(line, n, " power: suspend callback")) { end = RunEnd::WhileAway; after = 0; }
        else if (has(line, n, " power: suspended for") || has(line, n, " power: app resume") || has(line, n, " power: system resume")) end = RunEnd::Cut;
        else if (n && (end == RunEnd::Unknown || (end == RunEnd::WhileAway && ++after > 40))) end = RunEnd::Cut;
        at += n + 1;
    }
    return end;
}

inline const char* EndOfRunText(RunEnd end) {
    switch (end) {
    case RunEnd::Exit: return "left by itself (its last lines say why)";
    case RunEnd::Restart: return "restarted by the Settings menu";
    case RunEnd::Fatal: return "crashed (its FATAL line says where)";
    case RunEnd::WhileAway: return "closed while suspended (PS button or sleep): it never came back; by the player, for another app, or by the system";
    case RunEnd::Cut: return "stopped with no exit or crash line: closed from the home screen or by the system, a hard crash (ux0:data/psp2core-*), or no power";
    default: return "not known (no log)";
    }
}

}  // namespace port
