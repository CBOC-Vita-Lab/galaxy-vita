// Host unit test for Melee 8bc19e2 NEON 16-bit indexed DecodeAttr (IDX=2, N=2/3, C_S16/C_F32, BE/LE)
// + FEGX-O1 FxMergeRun native-LE 0x5D vs BE 0x10 parity + q30lock build-version stamp reset.
// Compares NEON=true vs NEON=false bit-for-bit across odd/even counts, OOB indices, unaligned strides, and scales 0..15.
#include "../platform/vgx/src/vgx_state.cpp"
#include "port/q30lock.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace vgx;
extern "C" int64_t port_host_time_ns() { return 0; }
extern "C" int64_t port_thread_cpu_us() { return 0; }
extern "C" void port_log(const char*, ...) {}
namespace vgx {
bool LogEnabled() { return false; }
void SubmitToBackend(CmdBuf& b) { backend::Execute(b); }
}

namespace {

uint32_t g_rng = 0xC0FFEE17u;
uint32_t Rnd() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return g_rng >> 8;
}

uint64_t g_cases = 0;
uint64_t g_verts = 0;
uint64_t g_failures = 0;

void FillArray(std::vector<uint8_t>& buf, int flavour) {
    static const uint8_t edge[] = {0x00, 0xFF, 0x80, 0x7F, 0x01, 0xFE, 0x3F, 0xBF};
    for (size_t i = 0; i < buf.size(); ++i) {
        switch (flavour & 3) {
        case 0: buf[i] = static_cast<uint8_t>(Rnd()); break;
        case 1: buf[i] = edge[Rnd() & 7]; break;
        case 2: buf[i] = (i & 1) ? 0xFF : 0x7F; break;
        default: buf[i] = (i & 1) ? 0x00 : 0x80; break;
        }
    }
}

template <int TYPE, int N, bool LE>
void TestIdx16Case(float scale, uint32_t count, uint32_t ss, uint32_t os, uint32_t astride, int oobMode, int flavour) {
    const uint32_t elemBytes = static_cast<uint32_t>((TYPE == C_F32 ? 4 : 2) * N);
    if (astride < elemBytes || ss < 2 || os < static_cast<uint32_t>(4 * N)) return;
    const uint32_t numElems = 37;
    const uint32_t arrayBytes = (numElems - 1) * astride + elemBytes;
    const uint32_t maxOff = arrayBytes - elemBytes;

    std::vector<uint8_t> adata(arrayBytes + 16, 0xCC);
    FillArray(adata, flavour);
    // Offset adata by 1 byte in half the flavours to exercise unaligned array base pointers.
    const uint32_t aMis = (flavour & 1) ? 1u : 0u;
    const uint8_t* aPtr = adata.data() + aMis;

    std::vector<uint8_t> stream(static_cast<size_t>(count) * ss + 16, 0x5A);
    const uint32_t sMis = (flavour & 2) ? 1u : 0u;
    uint8_t* sPtr = stream.data() + sMis;

    for (uint32_t v = 0; v < count; ++v) {
        uint16_t idx = static_cast<uint16_t>(Rnd() % numElems);
        if (oobMode == 1 && (v == 0 || v == 3 || v + 1 == count)) idx = static_cast<uint16_t>(numElems + (Rnd() % 10));
        else if (oobMode == 2 && (v & 1)) idx = 0xFFFFu;
        else if (oobMode == 3 && !(v & 1)) idx = static_cast<uint16_t>(numElems);
        else if (oobMode == 4) idx = static_cast<uint16_t>(numElems + (v % 5));
        else if (oobMode == 5 && v == 1) idx = static_cast<uint16_t>(numElems - 1); // exact boundary maxOff
        sPtr[v * ss + 0] = static_cast<uint8_t>(idx >> 8);
        sPtr[v * ss + 1] = static_cast<uint8_t>(idx & 0xFFu);
    }

    const size_t outBytes = static_cast<size_t>(count) * os;
    const uint32_t oMis = (flavour & 1) ? 3u : 0u;
    std::vector<uint8_t> outNeon(outBytes + 32, 0xA5);
    std::vector<uint8_t> outScalar(outBytes + 32, 0xA5);

    const uint32_t oobNeon = vgx::DecodeAttr<2, TYPE, N, false, LE, false, true>(
        sPtr, outNeon.data() + 16 + oMis, count, ss, os, aPtr, astride, maxOff, scale);
    const uint32_t oobScalar = vgx::DecodeAttr<2, TYPE, N, false, LE, false, false>(
        sPtr, outScalar.data() + 16 + oMis, count, ss, os, aPtr, astride, maxOff, scale);

    if (outNeon != outScalar || oobNeon != oobScalar) {
        if (g_failures < 16) {
            std::fprintf(stderr, "FAIL idx16: TYPE=%d N=%d LE=%d scale=%g count=%u ss=%u os=%u astride=%u oobMode=%d (oob %u vs %u)\n",
                         TYPE, N, LE ? 1 : 0, scale, count, ss, os, astride, oobMode, oobNeon, oobScalar);
        }
        ++g_failures;
    }
    ++g_cases;
    g_verts += count;
}

template <int TYPE, int N, bool LE>
void RunIdx16Suite() {
    std::vector<float> scales;
    for (int frac = 0; frac <= 15; ++frac) scales.push_back(std::ldexp(1.0f, -frac));
    scales.push_back(std::ldexp(1.0f, -31));
    scales.push_back(std::ldexp(1.0f, -32)); // NeonScaleOk == false -> must fall back to scalar cleanly
    scales.push_back(0.3f);                  // non-pow2 -> NeonScaleOk == false

    const uint32_t counts[] = {0, 1, 2, 3, 4, 5, 7, 8, 17, 63, 130};
    const uint32_t sstrides[] = {2, 3, 7};
    const uint32_t ostrides[] = {static_cast<uint32_t>(4 * N), static_cast<uint32_t>(4 * N + 4), static_cast<uint32_t>(4 * N + 5)};
    const uint32_t elemBytes = static_cast<uint32_t>((TYPE == C_F32 ? 4 : 2) * N);
    const uint32_t astrides[] = {elemBytes, elemBytes + 1, elemBytes + 4};

    for (size_t si = 0; si < scales.size(); ++si) {
        // C_F32 ignores scale, so only run 1 scale value for F32 to keep test snappy while still sweeping everything else.
        if constexpr (TYPE == C_F32) {
            if (si > 0) break;
        }
        for (uint32_t count : counts) {
            for (uint32_t ss : sstrides) {
                for (uint32_t os : ostrides) {
                    const uint32_t astride = astrides[(count + ss + si) % 3];
                    for (int oobMode = 0; oobMode <= 5; ++oobMode) {
                        TestIdx16Case<TYPE, N, LE>(scales[si], count, ss, os, astride, oobMode, static_cast<int>((si + count + oobMode) & 3));
                    }
                }
            }
        }
    }
}

void TestFxMergeNativeXfParity() {
    // Verify FxMergeRun produces identical State for BE 0x10 vs native-LE 0x5D payloads.
    float mtxPos[12];
    for (int i = 0; i < 12; ++i) mtxPos[i] = static_cast<float>(i + 1) * 0.25f - 1.5f;
    float mtxPost[8];
    for (int i = 0; i < 8; ++i) mtxPost[i] = static_cast<float>(i - 3) * 0.125f;

    auto buildPayload = [&](bool nativeLe) {
        std::vector<uint8_t> buf;
        auto pushBe16 = [&](uint16_t v) { buf.push_back(static_cast<uint8_t>(v >> 8)); buf.push_back(static_cast<uint8_t>(v)); };
        auto pushLe16 = [&](uint16_t v) { buf.push_back(static_cast<uint8_t>(v)); buf.push_back(static_cast<uint8_t>(v >> 8)); };
        auto pushBe32 = [&](uint32_t v) {
            buf.push_back(static_cast<uint8_t>(v >> 24)); buf.push_back(static_cast<uint8_t>(v >> 16));
            buf.push_back(static_cast<uint8_t>(v >> 8)); buf.push_back(static_cast<uint8_t>(v));
        };
        auto emitXf = [&](uint16_t addr, const float* words, uint16_t n) {
            if (nativeLe) {
                buf.push_back(0x5Du);
                pushLe16(addr);
                pushLe16(n);
                const uint8_t* raw = reinterpret_cast<const uint8_t*>(words);
                buf.insert(buf.end(), raw, raw + n * 4u);
            } else {
                buf.push_back(0x10u);
                pushBe16(static_cast<uint16_t>(n - 1));
                pushBe16(addr);
                for (uint16_t i = 0; i < n; ++i) {
                    uint32_t w;
                    std::memcpy(&w, &words[i], 4);
                    pushBe32(w);
                }
            }
        };
        emitXf(0x000C, mtxPos, 12);   // pos mtx slot 3
        emitXf(0x0508, mtxPost, 8);   // post tex mtx
        return buf;
    };

    const std::vector<uint8_t> beBuf = buildPayload(false);
    const std::vector<uint8_t> leBuf = buildPayload(true);

    ResetState();
    FxMergeRun(beBuf.data(), static_cast<uint32_t>(beBuf.size()));
    const State stBe = g;
    const uint64_t posDirtyBe = g_mtxPosUnsent;
    const uint64_t postDirtyBe = g_mtxPostUnsent;

    ResetState();
    FxMergeRun(leBuf.data(), static_cast<uint32_t>(leBuf.size()));
    const State stLe = g;
    const uint64_t posDirtyLe = g_mtxPosUnsent;
    const uint64_t postDirtyLe = g_mtxPostUnsent;

    assert(std::memcmp(stBe.xfPos, stLe.xfPos, sizeof(stBe.xfPos)) == 0);
    assert(std::memcmp(stBe.xfNrm, stLe.xfNrm, sizeof(stBe.xfNrm)) == 0);
    assert(std::memcmp(stBe.xfPost, stLe.xfPost, sizeof(stBe.xfPost)) == 0);
    assert(stBe.xfPosRowsDirty == stLe.xfPosRowsDirty);
    assert(stBe.xfMtxDirty == stLe.xfMtxDirty);
    assert(posDirtyBe == posDirtyLe);
    assert(postDirtyBe == postDirtyLe);
}

void TestQ30LockBuildStamp() {
    port::q30lock::Memory m;
    m.Store("HoneyBeeKingdomGalaxy:1", 0x001Fu);
    char txt[2048];
    const int n = m.Format(txt, sizeof txt, "3.2.3");
    assert(n > 0);
    assert(std::strstr(txt, "# q30lock v5 build=3.2.3:") == txt);

    port::q30lock::Memory mMatch, mOld, mUnstamped;
    bool mismatch = true;
    assert(mMatch.Parse(txt, static_cast<size_t>(n), "3.2.3", &mismatch) == 1);
    assert(!mismatch);

    // Different build version -> resets cleanly & marks dirty
    assert(mOld.Parse(txt, static_cast<size_t>(n), "3.2.4", &mismatch) == 0);
    assert(mismatch);
    assert(mOld.dirty);

    // Unstamped v5 file from older build -> resets cleanly & marks dirty
    const char* legacy = "# q30lock v5: stage, steps\nHoneyBeeKingdomGalaxy:1 001f 2\n";
    assert(mUnstamped.Parse(legacy, std::strlen(legacy), "3.2.3", &mismatch) == 0);
    assert(mismatch);
    assert(mUnstamped.dirty);
}

}  // namespace

int main() {
    setenv("GXV_DECODE_NEON", "1", 1);
    assert(vgx::NeonDecodeMode() == 1);

    RunIdx16Suite<C_S16, 2, false>();
    RunIdx16Suite<C_S16, 2, true>();
    RunIdx16Suite<C_S16, 3, false>();
    RunIdx16Suite<C_S16, 3, true>();
    RunIdx16Suite<C_F32, 2, false>();
    RunIdx16Suite<C_F32, 2, true>();
    RunIdx16Suite<C_F32, 3, false>();
    RunIdx16Suite<C_F32, 3, true>();

    TestFxMergeNativeXfParity();
    TestQ30LockBuildStamp();

#if (defined(__ARM_NEON) || defined(__ARM_NEON__)) && !defined(VGX_NO_NEON)
    const int neonActive = 1;
#else
    const int neonActive = 0;
#endif
    std::printf("PASS: vgx_decode_idx16_neon (neon_active=%d cases=%llu verts=%llu failures=%llu, fxmerge_0x5d=ok, q30lock_stamp=ok)\n",
                neonActive, static_cast<unsigned long long>(g_cases), static_cast<unsigned long long>(g_verts),
                static_cast<unsigned long long>(g_failures));
    return g_failures ? 1 : 0;
}
