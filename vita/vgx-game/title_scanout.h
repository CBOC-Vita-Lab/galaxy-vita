#pragma once
#include <atomic>

// One settings owner and one title-art reader. Zero means "start a new
// capture", never a live ticket. A menu transition invalidates all old slices.
struct TitleScanout {
    std::atomic<bool> menu{false}, reading{false};
    std::atomic<unsigned> generation{1};

    void MenuBegin() {
        menu.store(true);
        generation.fetch_add(1);
    }
    void MenuEnd() {
        generation.fetch_add(1);
        menu.store(false);
    }
    bool Enter(unsigned& ticket) {
        reading.store(true);
        const unsigned now = generation.load();
        if (menu.load() || !now || (ticket && ticket != now)) {
            reading.store(false);
            return false;
        }
        ticket = now;
        return true;
    }
    void Leave() { reading.store(false); }
};
