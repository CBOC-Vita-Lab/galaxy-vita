// Cheap clock and an accurate short sleep for the console build (PS Vita, 500 MHz Cortex-A9).
// Measured on hardware (GTA VCS port, 7 Dec 2026): newlib's std::chrono::steady_clock::now() / gettimeofday / clock_gettime cost ~5.8 us a
// call, sceKernelGetProcessTimeWide() a fraction of that; std::this_thread::sleep_for(50 us) sleeps ~378 us, sceKernelDelayThread(50) does not.
// Off the console both fall back to the standard calls, so host builds and tests behave as before.
#pragma once
#include <chrono>
#include <cstdint>
#include <thread>
#if defined(__vita__)
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#endif

namespace port {

// A steady_clock::time_point (so existing time_point/duration code keeps compiling) read from the process timer on the console.
// All time_points that are compared with one another must come from this function (or all from steady_clock::now()), never a mix.
inline std::chrono::steady_clock::time_point SteadyNow() {
#if defined(__vita__)
    return std::chrono::steady_clock::time_point(std::chrono::steady_clock::duration(static_cast<std::chrono::steady_clock::rep>(sceKernelGetProcessTimeWide()) * 1000));
#else
    return std::chrono::steady_clock::now();
#endif
}

// A real sleep of about `us` microseconds (never 0: sceKernelDelayThread(0) is a bare yield).
inline void NapUs(uint32_t us) {
#if defined(__vita__)
    sceKernelDelayThread(us ? us : 1);
#else
    std::this_thread::sleep_for(std::chrono::microseconds(us));
#endif
}

}  // namespace port
