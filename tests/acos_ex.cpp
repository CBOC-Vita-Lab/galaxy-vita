// MR::acosEx (MathUtil.cpp, the shipped text): bit for bit the original for every value the original could answer from its table, and no read behind the
// table for the rest (dot products of vectors that are not quite unit). Built with the address sanitizer, which stops the old text at the first such read.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#define TARGET_PC 1
using f32 = float; using f64 = double; using u32 = uint32_t;
namespace { static f32* gAcosTable; }
static f32 JMAAcosRadian(f32 x) { return std::acos(x); }
namespace MR {
static f32 abs(f32 x) { return std::fabs(x); }
static f32 pi() { return 3.1415926535897932f; }
#include "acos.inc"
}
static f32 original(f32 x) {  // (|x| >= 0.98)
    if (x < 0.0f) return MR::pi() - gAcosTable[static_cast<u32>((-x - 0.98f) * 50.0f * 255.0f)];
    return gAcosTable[static_cast<u32>((x - 0.98f) * 50.0f * 255.0f)];
}
int main() {
    MR::initAcosTable();
    unsigned compared = 0, wrong = 0;
    u32 bits;
    f32 x = 0.98f;
    std::memcpy(&bits, &x, 4);
    for (;; ++bits) {  // every float from 0.98 to the last one inside the table
        std::memcpy(&x, &bits, 4);
        if (static_cast<u32>((x - 0.98f) * 50.0f * 255.0f) > 255) break;
        for (f32 v : {x, -x}) {
            const f32 a = MR::acosEx(v), b = original(v);
            wrong += std::memcmp(&a, &b, 4) != 0;
            ++compared;
        }
    }
    const f32 last = x;
    bool ok = wrong == 0 && last > 1.0f;
    for (f32 v : {last, 1.0001f, 1.01f, 2.0f, 300.0f, 1e9f, 1e30f, HUGE_VALF}) ok &= MR::acosEx(v) == gAcosTable[255] && MR::acosEx(-v) == MR::pi() - gAcosTable[255];
    std::printf("%s: %u values as the original (%u differ); from %.7f on the last entry\n", ok ? "PASS" : "FAIL", compared, wrong, last);
    return !ok;
}
