// mem312: the global `new` forms that decomp/src/JSystem/JKernel/JKRHeap.cpp does not define itself.
//
// The game's own operator new (plain, `int` alignment, JKRHeap*) never returns null: when the host heap has no room it logs and ends the
// program (port_host_alloc_failed). The standard library's remaining forms did not: each threw std::bad_alloc, and since the port builds
// without exceptions the throw reached std::terminate with no line in the log (an uncaught std::bad_alloc killed an experimental build):
//   * over-aligned new / new[] (std::align_val_t): reached by `new`, std::vector, std::make_unique of any type with alignof > 8
//     (alignas(16) / alignas(64) members, NEON vectors in a container). Such a block is never a game-heap block (the game heap is
//     4-aligned), it comes from the host heap through port_host_alloc, which has the GXV_HEAP_BIG last resort, and on failure the same
//     logged FATAL as every other host `new`.
//   * nothrow new / new[]: a game thread keeps the game heap (as the stock form did, through the replaced operator new); any other
//     thread gets null when the host heap has no room, so a caller that checks (vita_efb, vita_xfb, gx_copy_pixels, the fonts) really
//     reaches its fallback instead of the abort.
// Every matching delete is here too, so no block meets a different allocator's free.
// Included once, by JKRHeap.cpp (and by tests/new_overloads.cpp with stub hooks).
#pragma once
#include <new>
#include <stddef.h>
#include "port/heap_routing.h"

extern "C" void* port_new_game_nothrow(size_t size);  // the game's `new` (game heap on a game thread), never null
extern "C" void port_new_game_free(void* p);          // the game's delete (sorts game-heap and host pointers)

void* operator new(size_t size, std::align_val_t al) {
    void* p = port_host_alloc(size, static_cast<int>(al));
    if (p == nullptr) port_host_alloc_failed(size, static_cast<int>(al));  // (never returns)
    return p;
}
void* operator new[](size_t size, std::align_val_t al) { return ::operator new(size, al); }
void* operator new(size_t size, std::align_val_t al, const std::nothrow_t&) noexcept { return port_host_alloc(size, static_cast<int>(al)); }
void* operator new[](size_t size, std::align_val_t al, const std::nothrow_t&) noexcept { return port_host_alloc(size, static_cast<int>(al)); }
void* operator new(size_t size, const std::nothrow_t&) noexcept { return port_use_game_heap() ? port_new_game_nothrow(size) : port_host_alloc(size, 16); }
void* operator new[](size_t size, const std::nothrow_t&) noexcept { return port_use_game_heap() ? port_new_game_nothrow(size) : port_host_alloc(size, 16); }
void operator delete(void* p, std::align_val_t) noexcept { port_host_free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { port_host_free(p); }
void operator delete(void* p, size_t, std::align_val_t) noexcept { port_host_free(p); }
void operator delete[](void* p, size_t, std::align_val_t) noexcept { port_host_free(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept { port_host_free(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept { port_host_free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { port_new_game_free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { port_new_game_free(p); }
