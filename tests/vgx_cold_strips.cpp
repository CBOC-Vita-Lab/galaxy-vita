// First-use path only. Hash ordered indexed vertex bytes and draw state,
// not the representation of the work passed to the finishing thread.
#include "vgx_state.h"
#include "vgx_fesplit.h"
#include "vgx_guestmem.h"
#include "vgx_hle.h"
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" int64_t port_host_time_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
extern "C" int64_t port_thread_cpu_us() { return port_host_time_ns()/1000; }
extern "C" void port_vgx2_boost(int) {}
extern "C" void port_log(const char* fmt, ...) {
    va_list args;
    va_start(args,fmt);
    std::vfprintf(stderr,fmt,args);
    va_end(args);
}

namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
}

namespace {
using namespace vgx;
alignas(4096) uint8_t ram[1024*1024];
size_t indexedBytes = 0;
uint64_t digest = 14695981039346656037ull;
unsigned pictures = 0, triangles = 0;
void Check(bool ok) {
    if (!ok) std::abort();
}
void Hash(const void* p, size_t n) {
    const auto* bytes = static_cast<const uint8_t*>(p);
    while (n--) digest = (digest ^ *bytes++) * 1099511628211ull;
}
void Observe(CmdBuf& b) {
    ++pictures;
    for (const auto& cmd : b.cmds) {
        if (cmd.type != CMD_DRAW) continue;
        const auto& d = b.draws.at(cmd.arg);
        Check(d.prim == PRIM_TRIANGLES && !d.vbuf && d.idxCount % 3 == 0);
        const auto layout = MakeLayout(d.layoutMask);
        const size_t base = (b.vtxChunks.empty() ? 0 : b.vtxChunks.at(d.vchunk)) + d.vtxOffset;
        triangles += d.idxCount / 3;
        if (pictures > 3) continue;
        Hash(&d.vsId,sizeof d.vsId);
        Hash(&d.fsId,sizeof d.fsId);
        Hash(&d.rs,sizeof d.rs);
        Hash(&d.layoutMask,sizeof d.layoutMask);
        Hash(&d.joined,sizeof d.joined);
        for (uint32_t i = 0; i < d.idxCount; ++i) {
            const size_t p = base + size_t(b.idx.at(d.idxOffset + i)) * layout.stride;
            Check(p + layout.stride <= b.vtx.size());
            Hash(b.vtx.data() + p,layout.stride);
            indexedBytes += layout.stride;
        }
    }
    if (pictures <= 3) Hash(b.uni.data(),b.uni.size()*sizeof(float));
    backend::Execute(b);
}
}

int main(int argc, char** argv) {
    Check(argc == 2);
    const std::string mode = argv[1];
    const bool visible = mode == "visible";
    const bool skinned = mode == "skin";
    const bool alpha = mode == "alpha" || mode == "untracked" || mode == "zero" || mode == "constant";
    const bool depth = mode != "hud";
    const bool bench = std::getenv("BENCH") != nullptr;
    const unsigned mult = bench ? 11 : 4;
    const unsigned n = 700;
    auto* pos = ram + 128*1024;
    auto* nrm = pos + 96*1024;
    auto* col = nrm + 96*1024;
    auto* uv = col + 64*1024;
    unsigned size = 0, v = 0, expected = 0, inside = 0;
    for (unsigned s = 0; s < n; ++s) {
        const unsigned count = s % 29 == 0 ? 32 : 3 + ((s*113u + (s>>3)) % 7u);
        const bool outside = !visible && s%3 == 0;
        ram[size++] = mode == "mixed" && !(s%8) ? 0xa0 : 0x98;
        ram[size++] = 0;
        ram[size++] = count;
        expected += count - 2;
        if (!outside) inside += count - 2;
        for (unsigned i=0; i<count; ++i,++v) {
            if (skinned) ram[size++] = 0;
            for (unsigned a=0; a<4; ++a) {
                ram[size++] = static_cast<uint8_t>(v >> 8);
                ram[size++] = static_cast<uint8_t>(v);
            }
            const int16_t p[] = {int16_t(outside ? 64 : int(i%7)-3), int16_t(int(v%5)-2), -2};
            const int16_t normal[] = {0,0,16384};
            const int16_t tex[] = {int16_t(v),int16_t(v*3)};
            const uint32_t rgba = (v*131u)|0xff000000u;
            std::memcpy(pos+6*v,p,sizeof p);
            std::memcpy(nrm+6*v,normal,sizeof normal);
            std::memcpy(col+4*v,&rgba,4);
            std::memcpy(uv+4*v,tex,sizeof tex);
        }
    }
    Check(size < 128*1024 && v < 16384);
    // Use distinct addresses so a deliberately edited list doesn't
    // enter the cache's volatile-source bypass after its third rebuild.
    if (bench) {
        Check(size <= 48*1024);
        for (unsigned i=1; i<mult; ++i) std::memcpy(ram + 512*1024 + (i-1)*48*1024,ram,size);
    }
    hle::RegisterGuestRam(ram,sizeof ram);
    SetFrameSink(Observe);
    ResetState();
    split::FrameBegin();
    g.cpArrayStale=0;
    if (skinned) SetVcd(0,1);
    for (int attr : {9,10,11,13}) SetVcd(attr,3);
    SetVat(0,9,1,3,2); SetVat(0,10,0,3,14); SetVat(0,11,1,5,0); SetVat(0,13,1,3,9);
    g.arrays[9] = {pos,6*v,6,true}; g.arrays[10] = {nrm,6*v,6,true};
    g.arrays[11] = {col,4*v,4,true}; g.arrays[13] = {uv,4*v,4,true};
    g.efbW = 640; g.efbH = 480;
    WriteBP(0x59000000 | (171u<<10) | 171u);
    WriteBP(0x20000000 | (342u<<12) | 342u);
    WriteBP(0x21000000 | (981u<<12) | 821u);
    WriteBP(0x40000000 | (depth ? 0x17u : 0u));
    WriteBP(0x41000000 | (alpha ? 24u : 8u));
    if (mode == "zero" || mode == "constant") WriteBP(0x42000100 | (mode == "constant" ? 127u : 0u));
    WriteBP(0x43000000 | unsigned(alpha));
    const auto start = std::chrono::steady_clock::now();
    for (unsigned frame = 0; frame < mult; ++frame) {
        if (frame && !bench) {
            col[1] ^= 1;
            hle::NotifyGuestWrite(col,4);
        }
        CallList(frame && bench ? ram + 512*1024 + (frame-1)*48*1024 : ram,size);
        FrontPresent(true,nullptr);
    }
    const auto us = std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    Check(pictures == mult && indexedBytes && triangles && triangles <= expected*mult);
    Check(triangles == inside*mult);
    std::printf("%s hash=%016llx bytes=%zu triangles=%u frames=%u\n",argv[1],
                static_cast<unsigned long long>(digest),indexedBytes,triangles,pictures);
    std::fprintf(stderr,"us/first-use=%.3f\n",us/mult);
}
