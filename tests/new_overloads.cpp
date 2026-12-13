// mem312: port/new_overloads.h with stub host hooks: over-aligned and nothrow `new` reach port_host_alloc, a refusal is explicit
// (port_host_alloc_failed for the throwing forms, null for the nothrow forms), and every delete goes to the matching free.
#include "port/new_overloads.h"
#include <csetjmp>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

namespace {
int gFail = 0;
bool gRefuse = false, gGameThread = false;
int gHostAllocs = 0, gHostFrees = 0, gGameAllocs = 0, gGameFrees = 0, gFailedCalls = 0;
int gLastAlign = 0;
std::jmp_buf gJmp;
bool gArmed = false;
void Require(bool ok, const char* what) { if (!ok) { std::printf("FAIL: %s\n", what); ++gFail; } }
struct alignas(64) Wide { uint64_t v[8]; };
struct alignas(32) Mid { float f[4]; };
}

extern "C" {
void* port_host_alloc(size_t size, int align) {
    if (gRefuse) return nullptr;
    ++gHostAllocs; gLastAlign = align;
    void* p = nullptr;
    if (posix_memalign(&p, align < 16 ? 16 : align, size ? size : 1) != 0) return nullptr;
    return p;
}
void port_host_free(void* p) { if (p) ++gHostFrees; std::free(p); }
void port_host_alloc_failed(size_t, int) { ++gFailedCalls; if (gArmed) std::longjmp(gJmp, 1); std::abort(); }
int port_use_game_heap(void) { return gGameThread; }
void* port_new_game_nothrow(size_t size) { ++gGameAllocs; return std::malloc(size ? size : 1); }
void port_new_game_free(void* p) { if (p) ++gGameFrees; std::free(p); }
}

int main() {
    // over-aligned: aligned, from the host hook, freed through it
    {
        Wide* w = new Wide;
        Require(reinterpret_cast<uintptr_t>(w) % 64 == 0, "alignas(64) object is 64-aligned");
        Require(gHostAllocs == 1 && gLastAlign == 64, "alignas(64) new goes to port_host_alloc with its alignment");
        delete w;
        Require(gHostFrees == 1, "alignas(64) delete goes to port_host_free");
        Mid* m = new Mid[5];
        Require(reinterpret_cast<uintptr_t>(m) % 32 == 0 && gLastAlign == 32, "alignas(32) array");
        delete[] m;
        Require(gHostFrees == 2, "array delete");
        { std::vector<Wide> v; v.resize(100); v.resize(1000); }
        Require(gHostAllocs == 4 && gHostFrees == 4, "std::vector<alignas(64)> growth: two blocks, both freed through the host hooks");
        { auto u = std::make_unique<Wide>(); (void)u; }
        Require(gHostAllocs == 5 && gHostFrees == 5, "make_unique<alignas(64)>");
    }
    // refusal of a throwing over-aligned form: the explicit hook, not a throw
    {
        gRefuse = true; gArmed = true;
        int before = gFailedCalls;
        if (setjmp(gJmp) == 0) {
            volatile Wide* w = new Wide;
            (void)w;
            Require(false, "refused over-aligned new must not return");
        }
        gArmed = false; gRefuse = false;
        Require(gFailedCalls == before + 1, "refused over-aligned new calls port_host_alloc_failed");
    }
    // nothrow, host thread: null on refusal, a block otherwise
    {
        gGameThread = false;
        gRefuse = true;
        Require(::operator new(64, std::nothrow) == nullptr && ::operator new[](64, std::nothrow) == nullptr, "nothrow new on a host thread returns null on refusal");
        Require(::operator new(64, std::align_val_t(64), std::nothrow) == nullptr, "over-aligned nothrow returns null on refusal");
        gRefuse = false;
        const int a = gHostAllocs;
        void* p = ::operator new(64, std::nothrow);
        Require(p && gHostAllocs == a + 1, "nothrow new on a host thread takes host memory");
        ::operator delete(p, std::nothrow);
        Require(gGameFrees == 1, "nothrow delete is the game's delete (it sorts the pointer)");
        void* q = ::operator new(64, std::align_val_t(64), std::nothrow);
        Require(q && reinterpret_cast<uintptr_t>(q) % 64 == 0, "over-aligned nothrow aligned");
        const int f = gHostFrees;
        ::operator delete(q, std::align_val_t(64), std::nothrow);
        Require(gHostFrees == f + 1, "over-aligned nothrow delete");
    }
    // nothrow, game thread: the game's `new` (game heap) as before
    {
        gGameThread = true;
        const int g = gGameAllocs, h = gHostAllocs;
        void* p = ::operator new[](32, std::nothrow);
        Require(p && gGameAllocs == g + 1 && gHostAllocs == h, "nothrow new on a game thread keeps the game path");
        ::operator delete[](p, std::nothrow);
        gGameThread = false;
    }
    // sized over-aligned deletes
    {
        void* p = ::operator new(128, std::align_val_t(32));
        const int f = gHostFrees;
        ::operator delete(p, size_t(128), std::align_val_t(32));
        Require(gHostFrees == f + 1, "sized over-aligned delete");
        void* r = ::operator new[](128, std::align_val_t(32));
        ::operator delete[](r, size_t(128), std::align_val_t(32));
        Require(gHostFrees == f + 2, "sized over-aligned delete[]");
    }
    std::printf(gFail ? "new_overloads: %d FAILED\n" : "new_overloads: all passed\n", gFail);
    return gFail ? 1 : 0;
}
