// Host test of vgx_indflat.h (GXV_IND_FLAT): the eligibility of an indirect stage and the memo salt.
#include "vgx_indflat.h"
#include <cstdio>
#include <set>
using namespace vgx::indflat;
static int bad = 0;
#define CHECK(c) do { if (!(c)) { ++bad; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
int main() {
    // mode 0: never; every possible 21-bit word
    for (uint32_t w = 0; w < (1u << 21); w += 1) {
        CHECK(!Eligible(0, w, true) && !Eligible(0, w, false));
        const bool direct = (w & (kMatrixMask | kBiasMask)) == 0;
        const bool simple = (w & (kWrapMask | kAddPrev | kBumpAlpha)) == 0;
        CHECK(Eligible(2, w, false) == (!direct && simple));
        CHECK(Eligible(1, w, true) == Eligible(2, w, true));
        CHECK(!Eligible(1, w, false));
        if (bad > 20) return 1;
    }
    CHECK(Eligible(1, 1u << 9, true));          // matrix only
    CHECK(Eligible(1, 1u << 4, true));          // bias only
    CHECK(!Eligible(1, (1u << 9) | (1u << 13), true)); // wrap kept
    CHECK(!Eligible(1, (1u << 9) | (1u << 20), true)); // add-previous kept
    CHECK(!Eligible(1, (1u << 9) | (1u << 7), true));  // bump alpha kept
    CHECK(!Eligible(1, 0, true));                      // already direct
    CHECK(Salt(0) == 0 && Salt(-3) == 0);
    CHECK(ModeFor(1, 1, true, true) == 0 && ModeFor(1, 1, true, false) == 1 && ModeFor(1, 1, false, true) == 1 && ModeFor(1, 0, true, true) == 1); // GXV_IND_FLAT_BACK
    CHECK(ModeFor(1, 2, true, false) == 0 && ModeFor(2, 1, true, true) == 2 && ModeFor(0, 2, true, true) == 0);
    // GXV_IND_FLAT_KEEP: matrices, textures and wrap modes as the game's models have them
    {
        const uint32_t glass[3] = {0xC00200, 0xDB3800, 0x000000}; // Good Egg's glass capsule: (0.5, 0) (0, 0.85) (0, 0), exponent 15 - 17
        const uint32_t ind = 0x270;                               // matrix 0, bias on all three
        CHECK(MaxShift(glass, ind, false) == 16.0f);
        CHECK(MaxShift(glass, ind, true) > 27.0f && MaxShift(glass, ind, true) < 27.5f);
        CHECK(Places(glass, ind, true, true, 128, 128));   // the highlight: 21 % of its height
        CHECK(!Places(glass, ind, true, true, 256, 256));  // the rim shade under it: 11 %
        CHECK(Places(glass, ind, false, true, 128, 128) && !Places(glass, ind, true, false, 128, 128) && !Places(glass, ind, false, false, 128, 128)); // only a clamped axis counts
        CHECK(!Places(glass, ind, true, true, 640, 456));  // a screen-size texture
        CHECK(!Places(glass, 0x070, true, true, 8, 8));    // no matrix
        CHECK(!Places(glass, 0x270 | 5u << 9, true, true, 8, 8)); // a dynamic matrix
        CHECK(!Places(glass, 0x274, true, true, 8, 8));    // 5-bit offsets
        const uint32_t unit[3] = {0x400000 | 0x400, 0x400000, 0x400000}; // -1 at S, exponent 21 - 17: 16 x 128
        CHECK(MaxShift(unit, ind, false) == 2048.0f && MaxShift(unit, ind, true) == 0.0f);
        CHECK(S11(0x7FF) == -1 && S11(0x400) == -1024 && S11(0x3FF) == 1023);
    }
    std::set<uint64_t> s{Salt(0), Salt(1), Salt(2)};
    CHECK(s.size() == 3 && Salt(7) == Salt(2));
    std::printf(bad ? "indflat: FAILED\n" : "indflat: ok\n");
    return bad ? 1 : 0;
}
