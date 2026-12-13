#pragma once

#include "port/hot_knob.h"
#include "port/lockstep.h"

extern "C" int port_turn_skipped_raw(void) __attribute__((weak));
extern "C" unsigned port_vgx_pace_divisor(void) __attribute__((weak));
extern "C" int port_drawpipe_mode(void) __attribute__((weak));

namespace port::ocean {
inline bool DeferEnabled() {
    return PORT_HOT_KNOB(bool, [] {
        const char* v = std::getenv("GXV_OCEAN_DEFER");
        return v && v[0] == '1' && v[1] == '\0';
    }());
}

// GameSystem draws BEFORE movement. In a 30 Hz pair the next (undrawn)
// movement overwrites this one's render positions before anyone reads them.
// Keep that next update on the lighter turn, not in the draw. Never defer
// with an overlapping draw thread or without the running pacer's signal.
template <class Bowl>
inline void PointsMoved(Bowl& bowl) {
    if (DeferEnabled() && !port::lockstep::On() && port_drawpipe_mode && port_vgx_pace_divisor && port_turn_skipped_raw &&
        port_vgx_pace_divisor() == 2 && !port_turn_skipped_raw() && port_drawpipe_mode() == 0) {
        bowl.mPointsPending = true;
        return;
    }
    bowl.mPointsPending = false;
    bowl.updatePoints();
}

// Consecutive draws, paused movement, and warm-up can all break a pair.
// The surface and bloom material loads precede every read of the vertices.
template <class Bowl>
inline void PointsForDraw(const Bowl& bowl) {
    if (!bowl.mPointsPending) return;
    bowl.updatePoints();
    bowl.mPointsPending = false;
}
} // namespace port::ocean
