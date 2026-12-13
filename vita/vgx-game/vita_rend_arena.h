#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Initializes the 3-owner lock-free slab malloc arena (gated by GXV_MALLOC_ARENA=1)
// and installs the 512 KiB emergency std::new_handler reserve.
void port_vita_rend_arena_init(void);

// Registers the calling thread (via TPIDRURO + SceUID) as one of the 3 arena owners
// (safe to call from any thread startup hook; 0 = game, 1 = player, 2 = render).
void port_vita_rend_arena_register_game(void);
void port_vita_rend_arena_register_player(void);
void port_vita_rend_arena_register_render(void);
// Clears the calling thread's owner binding if it ever exits, preventing TPIDRURO reuse races.
void port_vita_rend_arena_unregister_current(void);

// Per-thread bypass push/pop so libc FILE* allocations bypass arena slabs.
void port_vita_arena_bypass_push(void);
void port_vita_arena_bypass_pop(void);

// Returns 1 if the 3-owner arena slabs are active, 0 otherwise.
int port_vita_rend_arena_active(void);

#ifdef __cplusplus
}
#endif
