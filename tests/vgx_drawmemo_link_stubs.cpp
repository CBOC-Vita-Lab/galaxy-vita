#include <cstddef>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include "vgx_drawmemo.h"

namespace {
std::atomic<unsigned> g_drawMemoAllocCalls{0};
}

extern "C" {
uint32_t port_camera_cut_count() { return 0; }
int port_card_write_async(const char*, int, const void*, unsigned) { return 0; }
void port_core3_finisher(int) {}
#ifndef VGX_NATIVE_HOST_HEAP
// Draw-memo fixtures count explicit host allocations. For the cache
// sanitizer fixtures leave the weak hooks unbound: a native vector will
// delete the block adopted from arena::TryAlloc with operator delete.
void* port_host_alloc(size_t size, int align) {
    if (size == sizeof(vgx::drawmemo::Cache)) g_drawMemoAllocCalls.fetch_add(1);
    void* p = nullptr;
    return posix_memalign(&p, static_cast<size_t>(align), size) == 0 ? p : nullptr;
}
void port_host_free(void* p) { std::free(p); }
#endif
void port_host_alloc_scope_enter() {}
void port_host_alloc_scope_leave() {}
int port_hrw_indcap_exact() { return 0; }
const char* port_layoutwarm_name(unsigned) { return nullptr; }
int port_perf_mode_60() { return 0; }
#ifndef VGX_STUBS_NO_SCENE  // (tests/vgx_prewarm312.cpp has a stage and a screen of its own)
uint32_t port_scene_key() { return 0; }
int port_scene_loading_active() { return 0; }
uint32_t port_scene_loading_key() { return 0; }
int port_screen_quiet() { return 0; }
#endif
uint32_t port_scene_serial() { return 0; }
const char* port_stream_census_model_name(unsigned) { return nullptr; }
int port_vgx_efb_samples() { return 1; }
int port_vita_thread_class(int) { return 0; }
int port_vita_thread_core3(int, int) { return 0; }
void vgx2_b_picture_state(const void*, uint32_t, const void*, uint32_t, uint64_t) {}
int vgx2_b_state_objs(void*) { return 0; }
void vgx2_b_thread_main() {}
int vgx_be_tex_totals(uint64_t*, double*) { return 0; }
void vgx_res_tex_note(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {}
int vgx_smooth_hold_active() { return 0; }
void port_log_summary(const char* format, ...) {
    va_list args;
    va_start(args, format);
    std::vfprintf(stderr, format, args);
    std::fputc('\n', stderr);
    va_end(args);
}

__attribute__((destructor)) static void ReportDrawMemoAllocations() {
    std::fprintf(stderr, "drawmemo-host: cache allocations %u\n", g_drawMemoAllocCalls.load());
}
}
