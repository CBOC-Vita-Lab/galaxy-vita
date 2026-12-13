// bash tools/test_ocean_pending.sh
#include <algorithm>
#include <cassert>
#include <cstring>
#include <vector>
#include "Game/Map/OceanBowlPoint.hpp"
#include "port/frame_pace.h"
#include "port/ocean_pending.h"

static unsigned divisor;
static int skipped, pipeMode;
#ifndef NO_PACER
extern "C" unsigned port_vgx_pace_divisor() { return divisor; }
extern "C" int port_turn_skipped_raw() { return skipped; }
extern "C" int port_drawpipe_mode() { return pipeMode; }
#endif

struct Bowl {
    mutable bool mPointsPending = false;
    mutable unsigned updates = 0;
    mutable std::vector<OceanBowlPoint> points;
    float wave = 0;

    Bowl() {
        points.reserve(625);
        for (int i = 0; i < 625; ++i)
            points.emplace_back(TVec3f((i / 25 - 12) * 200.f, 13.f, (i % 25 - 12) * 200.f));
    }

    void move(unsigned turn) {
        // Recycle rows across skipped updates, including points that become
        // flat: updatePos() will leave those at the position reset() wrote.
        if (turn % 3 == 0) {
            const bool forward = points[0].mPosition.x < -2300.f;
            std::rotate(points.begin(), points.begin() + (forward ? 25 : 600), points.end());
            for (int i = 0; i < 25; ++i) {
                auto& p = points[(forward ? 600 : 0) + i];
                TVec3f pos = p.mPosition;
                pos.x += forward ? 5000.f : -5000.f;
                p.reset(pos, (i % 5) * 0.25f);
            }
        }
        // Keep the legacy sine table's float-to-u16 index representable.
        wave = wave < -7.9f ? 0.f : wave - 0.04f;
    }
    void updatePoints() const {
        ++updates;
        for (auto& p : points) p.updatePos(wave, wave);
    }
};

static void Observe(const Bowl& reference, const Bowl& trial) {
    port::ocean::PointsForDraw(trial);
    assert(!trial.mPointsPending);
    for (unsigned i = 0; i < trial.points.size(); ++i) {
        const auto& a = reference.points[i];
        const auto& b = trial.points[i];
        assert(!std::memcmp(&a.mVertexPosition, &b.mVertexPosition, sizeof(TVec3f)));
        assert(a.mAlpha == b.mAlpha);
    }
    const unsigned before = trial.updates;
    port::ocean::PointsForDraw(trial); // A second material in the same picture.
    assert(before == trial.updates);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const bool enabled = argv[1][0] == '1';
    assert(port::ocean::DeferEnabled() == enabled);
#ifdef NO_PACER
    const bool active = false;
#else
    const bool active = enabled;
#endif
    Bowl reference, trial;
    auto movement = [&](unsigned turn) {
        reference.move(turn);
        trial.move(turn);
        reference.updatePoints();
        port::ocean::PointsMoved(trial);
        assert(trial.mPointsPending == (active && !port::lockstep::On() && !pipeMode && divisor == 2 && !skipped));
    };

    port::pace::Controller pace(false, port::pace::Policy::Fixed30);
    for (unsigned turn = 0; turn < 600; ++turn) {
        skipped = pace.Turn(turn * 16683ull, true, false, 0, 0);
        divisor = pace.Divisor();
        if (!skipped) {
            assert(!trial.mPointsPending); // Normal pairs never shift work into draw.
            Observe(reference, trial);
        }
        movement(turn);
    }
    assert(trial.updates == (active ? 300u : 600u));

    // Consecutive draws, skipped runs, clipping and rehearsal between turns.
    for (unsigned turn = 600; turn < 1250; ++turn) {
        skipped = pace.Turn(turn * 16683ull, turn % 7 != 0, false, turn % 9 == 0 ? 3 : 0, 0);
        if (!skipped) Observe(reference, trial);
        if (turn % 11 != 0) movement(turn);
        if (turn % 13 == 0) Observe(reference, trial);
    }
    Observe(reference, trial);

    // 60 Hz/unpaced, 20 Hz and the overlapping experimental draw paths.
    skipped = 0;
    divisor = 2;
    port::lockstep::gTurn = 1;
    movement(1251);
    Observe(reference, trial);
    port::lockstep::gTurn = 0;
    for (unsigned rate : {0u, 1u, 2u, 3u}) {
        divisor = rate;
        for (pipeMode = rate == 2 ? 1 : 0; pipeMode <= 5; ++pipeMode) {
            const unsigned before = trial.updates;
            movement(1260 + pipeMode);
            assert(trial.updates == before + 1 && !trial.mPointsPending);
            Observe(reference, trial);
        }
    }
}
