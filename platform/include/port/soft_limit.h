// The vgx front end's CPU-transform limit (GXV_SOFTXFORM: a primitive of up to this many vertices is transformed on the CPU and may
// merge with its neighbours; a longer one goes through the vertex shader), for the game-side writers that choose how many vertices a
// primitive holds and must not move a draw from one side of the limit to the other (MarineSnow's batches, the ocean grid's cut).
// The front end's own value when it is linked (it reads the switch once); the switch's value otherwise (host tests).
#pragma once

#include <cstdlib>

extern "C" unsigned port_vgx_softxform_limit(void) __attribute__((weak));

namespace port {
inline unsigned FrontSoftLimit() {
    if (port_vgx_softxform_limit) return port_vgx_softxform_limit();
    const char* v = std::getenv("GXV_SOFTXFORM");
    const long n = v && *v ? std::atol(v) : 128;
    return n < 0 ? 0u : static_cast<unsigned>(n);
}
} // namespace port
