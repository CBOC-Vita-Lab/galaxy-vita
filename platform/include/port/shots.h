// GXV_SHOTS=<s>,<s>,...: pictures of the display buffer written to the card, for console tests with the screen dark (test only,
// default unset). GXV_SHOTS_CLOCK=play (default): seconds on the input script's play clock (PETARI_SCRIPT_ANCHOR=play or scene),
// armed again for every new scene. GXV_SHOTS_CLOCK=wall: seconds from the first game picture. GXV_SHOTS_BURST=<n>: n pictures
// in a row at each time. This header is the schedule only (no Vita calls), so a host test can run it.
#pragma once

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace port {
namespace shots {

constexpr int kMaxTimes = 64;
constexpr int kMaxBurst = 8;      // (8 pictures of 960x544 RGB are 12 MB, held in memory until the last one)
constexpr int kMaxPictures = 160;  // (in one run: about 250 MB of card)

struct Plan {
    std::vector<int> times;  // ms, ascending
    int burst = 1;
    size_t next = 0;
    int scene = 1;      // 1 for the first scene that ran the clock
    int lastMs = -1;    // -1: the clock has not run yet
    int left = 0;       // pictures still to take of the time being taken
    int taken = 0;

    bool Parse(const char* spec, int burstWanted) {
        times.clear();
        for (const char* p = spec; p && *p && times.size() < static_cast<size_t>(kMaxTimes);) {
            char* end = nullptr;
            const double s = std::strtod(p, &end);
            if (end == p) {
                ++p;
                continue;
            }
            if (s >= 0.0 && s < 100000.0) times.push_back(static_cast<int>(s * 1000.0 + 0.5));
            p = end;
        }
        std::sort(times.begin(), times.end());
        burst = std::min(std::max(burstWanted, 1), kMaxBurst);
        return !times.empty();
    }

    // One presented picture. `ms` < 0: the clock is stopped (no scene). Returns true when this picture is to be taken;
    // *index is its place in the burst (0..burst-1) and *timeMs the time it belongs to.
    bool Due(int ms, int* index, int* timeMs) {
        if (ms < 0) {
            left = 0;  // (a burst does not run on into the next scene)
            if (lastMs >= 0) lastMs = -2;
            return false;
        }
        if (lastMs == -2 || (lastMs >= 0 && ms < lastMs)) {  // the clock started again: a new scene
            ++scene;
            next = 0;
            left = 0;
        }
        lastMs = ms;
        if (left == 0) {
            if (next >= times.size() || ms < times[next] || taken >= kMaxPictures) return false;
            // Times already passed by more than one are one picture, not several.
            while (next + 1 < times.size() && ms >= times[next + 1]) ++next;
            left = burst;
            ++next;
        }
        *index = burst - left;
        *timeMs = times[next - 1];
        --left;
        ++taken;
        return true;
    }
};

}  // namespace shots
}  // namespace port
