// GXV_FRAMESP (core0, 11 Dec; default 0; platform/src/port/perf.cpp port_on_frame_thread): "is this the thread that runs the game's main
// loop?" answered from the stack pointer instead of a kernel call.
//
// port_on_frame_thread is asked several times a model a turn (ModelManager, LiveActor::calcAnim, the area and gravity memos, the rail
// riders, the HUD's text writer). With GXV_LC_FRAMETID it costs a call into the system's library for the thread id every time; in the
// Beach Bowl sampling profile of 11 Dec the function and that call are 0.6 % of the game thread. A thread's stack is its own: an
// address inside the frame thread's stack range can only be a local of the frame thread. The range (base and size, from the kernel
// when the frame thread marks itself) is kept as ONE word, base | pages, so a reader on another thread never sees half of a change:
// the base is page aligned (the low 12 bits are free) and the size is a whole number of pages below 4096 (16 MiB). A range that does
// not fit that form is not kept (word 0) and the caller answers the old way.
//
//   0 off: the old test. 1 on. 2 verify: both, the old answer used, differences counted (the "framesp:" line).
// Header-only and free of the platform, so tests/frame_sp.cpp runs it with real threads on a PC.
#pragma once

#include <atomic>
#include <cstdint>

namespace port {
namespace framesp {

constexpr uintptr_t kPage = 4096, kPageMask = kPage - 1;

// base | pages, or 0 when the range cannot be kept in that form.
inline uintptr_t Pack(uintptr_t base, uintptr_t size) {
    if (base == 0 || size == 0 || (base & kPageMask) != 0 || (size & kPageMask) != 0) return 0;
    const uintptr_t pages = size / kPage;
    if (pages == 0 || pages > kPageMask) return 0;
    if (base + size < base) return 0;  // (wraps: not a range)
    return base | pages;
}
// true: `addr` lies in the packed range (word != 0).
inline bool Inside(uintptr_t word, uintptr_t addr) {
    const uintptr_t base = word & ~kPageMask;
    const uintptr_t size = (word & kPageMask) * kPage;
    return addr - base < size;  // (one unsigned compare: below the base wraps to a huge value)
}
// The address the test looks at: a local of the caller's frame.
#define PORT_FRAMESP_HERE() (reinterpret_cast<uintptr_t>(__builtin_frame_address(0)))

struct Stats {
    std::atomic<uint32_t> checks{0}, bad{0};
};

}  // namespace framesp
}  // namespace port
