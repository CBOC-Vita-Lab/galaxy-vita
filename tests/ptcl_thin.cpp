// GXV_PTCL_THIN host test (gamecpu25): port/ptcl_thin.h. Checks: (1) off / near / ortho-free cases keep everything; (2) the fraction is continuous and
// monotone in distance; (3) NESTED sets: a particle kept at distance d is kept at every nearer distance (so the picture thins one particle at a time,
// never a whole emitter at once, and never flickers as the camera moves back and forth); (4) the kept share matches the fraction (+-3 %) over many
// addresses; (5) CamPos is the camera's world position; (6) a selection by list index (negative control, PORT_THIN_NEG=1) is NOT stable when a particle
// dies: it must FAIL check 3b. (7) GXV_PTCL_SMALLKEEP's steady size (SmallSteady): a lamp glow is small, a slow long-lived emitter is not; mode 5's ramp
// (SmallKeepFraction); mode 2's whole-emitter choice (EmitterKeep): share, nesting, independence of the draw's and the emission's.
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "port/ptcl_thin.h"
using namespace port::ptclthin;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; if (fails < 6) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)
int main() {
    const bool neg = std::getenv("PORT_THIN_NEG") != nullptr;
    Cfg off = {0.0f, 2500, 7000}, one = {1.0f, 2500, 7000}, c = {0.3f, 2500, 7000};
    CHECK(!On(off) && !On(one) && On(c), "On");
    CHECK(KeepFraction(1e12f, off) == 1.0f && KeepFraction(1e12f, one) == 1.0f, "off keeps all");
    CHECK(KeepFraction(2500.0f * 2500.0f, c) == 1.0f && KeepFraction(100.0f, c) == 1.0f, "near keeps all");
    CHECK(KeepFraction(7000.0f * 7000.0f, c) == 0.3f && KeepFraction(1e9f, c) == 0.3f, "far keeps fmin");
    float prev = 1.0f;
    for (float d = 0; d < 9000; d += 7.0f) {  // continuous and monotone
        const float f = KeepFraction(d * d, c);
        CHECK(f <= prev + 1e-6f && f >= 0.3f - 1e-6f && prev - f < 0.002f, "monotone/continuous at %f: %f -> %f", d, prev, f);
        prev = f;
    }
    // nested sets over a few thousand particle addresses
    std::vector<uintptr_t> ids;
    for (int i = 0; i < 4000; ++i) ids.push_back(0x90000000u + static_cast<uintptr_t>(i) * 0x58u);
    std::vector<char> keptPrev(ids.size(), 1);
    int pops = 0;
    for (float d = 2400; d <= 7200; d += 40.0f) {
        const float f = KeepFraction(d * d, c);
        int kept = 0, droppedNow = 0;
        for (size_t i = 0; i < ids.size(); ++i) {
            const bool k = Keep(ids[i], f);
            if (k && !keptPrev[i]) ++pops;     // a particle that returned while moving AWAY: must not happen
            if (!k && keptPrev[i]) ++droppedNow;
            keptPrev[i] = k; kept += k;
        }
        CHECK(droppedNow <= 40 + 2 * 4000 / 100, "step at %f dropped %d at once", d, droppedNow);  // thinning is gradual: at most a few % a 40-unit step
        if (d >= 7000) { const double share = static_cast<double>(kept) / 4000.0; CHECK(share > 0.27 && share < 0.33, "share %f", share); }
    }
    CHECK(pops == 0, "%d particles returned while the camera moved away (sets not nested)", pops);
    // 3b: a death of one particle must not change the others' fate (index selection does: negative control)
    {
        const float f = 0.5f;
        int changed = 0;
        for (size_t i = 1; i < ids.size(); ++i) {
            const bool before = neg ? ((i % 2) == 0) : Keep(ids[i], f);          // by list index with the list as it is
            const bool after = neg ? (((i - 1) % 2) == 0) : Keep(ids[i], f);     // particle 0 died: every later index shifts down by one
            if (before != after) ++changed;
        }
        CHECK(changed == 0, "3b: %d particles changed fate when one died", changed);
    }
    // CamPos: camera at (100, 200, -300), looking along +x (rotation about z by 90 deg): view = R^T (p - cam)
    {
        const float R[3][3] = {{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}};  // rows of the view rotation
        const float cam[3] = {100, 200, -300};
        float m[3][4];
        for (int r = 0; r < 3; ++r) { for (int k = 0; k < 3; ++k) m[r][k] = R[r][k]; m[r][3] = -(R[r][0] * cam[0] + R[r][1] * cam[1] + R[r][2] * cam[2]); }
        float out[3]; CamPos(m, out);
        CHECK(std::fabs(out[0] - 100) < 1e-3f && std::fabs(out[1] - 200) < 1e-3f && std::fabs(out[2] + 300) < 1e-3f, "CamPos %f %f %f", out[0], out[1], out[2]);
    }
    // GXV_PTCL_SMALLKEEP (lights56, 3.2.2): the steady size rate x life / (rateStep + 1) against N
    {
        CHECK(SmallSteady(0.1f, 0, 60, 16.0f), "a lamp glow (0.1 a turn, 60 frames: 6) is small");
        CHECK(SmallSteady(1.0f, 0, 16, 16.0f) && !SmallSteady(1.0f, 0, 17, 16.0f), "1 a turn x 16 frames is the edge");
        CHECK(!SmallSteady(1.0f, 0, 120, 16.0f), "a slow but long-lived emitter (1 a turn, 120 frames) is not small");
        CHECK(!SmallSteady(1.5f, 0, 200, 16.0f), "rc3's rule spared this one (under 2 a turn); the steady size does not (300)");
        CHECK(SmallSteady(1.0f, 7, 120, 16.0f) && !SmallSteady(1.0f, 6, 120, 16.0f), "every 8th turn: 120 / 8 = 15 is small; every 7th: 17 is not");
        CHECK(!SmallSteady(5.0f, 0, 2, 8.0f) && SmallSteady(4.0f, 0, 2, 8.0f), "a fast, short-lived one is judged by its product too");
        CHECK(!SmallSteady(0.5f, 0, 0, 16.0f) && !SmallSteady(0.5f, 0, -3, 16.0f) && !SmallSteady(-1.0f, 0, 10, 16.0f), "no or nonsense life / rate: not small");
        CHECK(!SmallSteady(0.0f / 0.0f, 0, 10, 16.0f), "a NaN rate is not small");
        CHECK(SmallSteady(0.0f, 0, 10, 16.0f), "an emitter that makes nothing is small (nothing to thin)");
        // rc5: a small emitter is whole out to far x D1, then thinned over the stage's own ramp length; never below the normal fraction
        const Cfg o = {0.2f, 1500.0f, 4000.0f};
        CHECK(SmallKeepFraction(1e12f, o, 0.0f) == 1.0f, "far 0: whole everywhere");
        CHECK(SmallKeepFraction(3999.0f * 3999.0f, o, 1.0f) == 1.0f && SmallKeepFraction(4000.0f * 4000.0f, o, 1.0f) == 1.0f, "far 1: whole to D1");
        CHECK(SmallKeepFraction(6500.0f * 6500.0f, o, 1.0f) == 0.2f && SmallKeepFraction(1e10f, o, 1.0f) == 0.2f, "far 1: FMIN from D1 + (D1 - D0)");
        CHECK(SmallKeepFraction(1600.0f * 1600.0f, o, 0.1f) == KeepFraction(1600.0f * 1600.0f, o), "far x D1 under D0: the normal ramp");
        float prevS = 1.0f;
        for (float d = 0; d < 12000; d += 9.0f) {
            const float s = SmallKeepFraction(d * d, o, 1.0f), k = KeepFraction(d * d, o);
            CHECK(s >= k - 1e-6f, "small below the normal fraction at %f: %f < %f", d, s, k);
            CHECK(s <= prevS + 1e-6f && prevS - s < 0.004f, "small ramp not monotone/continuous at %f", d);
            prevS = s;
        }
        // rc6 (mode 2): a small emitter is kept or left out whole by a hash of its pool slot: the share matches the fraction, the kept sets are
        // nested in the fraction (each emitter switches once as the camera moves away), and the draw's and the emission's choices are
        // independent (both kept: about the product, the share 3.2.1 drew of such an emitter's particles)
        std::vector<uint32_t> em;
        for (uint32_t i = 0; i < 3000; ++i) em.push_back(i);  // (pool slots)
        int keptD = 0, keptE = 0, both = 0, unnested = 0;
        for (uint32_t id : em) {
            const bool d = EmitterKeep(id, 0.35f, kSaltDraw), e = EmitterKeep(id, 0.4f, kSaltEmit);
            keptD += d; keptE += e; both += d && e;
            if (EmitterKeep(id, 0.2f, kSaltDraw) && !d) ++unnested;
            if (d && !EmitterKeep(id, 0.6f, kSaltDraw)) ++unnested;
        }
        CHECK(keptD > 3000 * 0.32 && keptD < 3000 * 0.38, "draw share %d of 3000 at 0.35", keptD);
        CHECK(keptE > 3000 * 0.37 && keptE < 3000 * 0.43, "emission share %d of 3000 at 0.4", keptE);
        CHECK(both > 3000 * 0.12 && both < 3000 * 0.16, "both kept %d of 3000: not about 0.35 x 0.4 (dependent hashes)", both);
        CHECK(unnested == 0, "%d emitters not nested in the fraction", unnested);
        CHECK(!EmitterKeep(em[7], 0.0f, kSaltDraw) && EmitterKeep(em[7], 1.0f, kSaltDraw), "0 keeps none, 1 keeps all");
        // GXV_PTCL_SMALLFADE: no emitter's brightness steps as the camera moves (15 units a picture), the far set is the one EmitterKeep gives, all whole near
        {
            float worst = 0;
            int farFade = 0, farKeep = 0, dim = 0;
            for (uint32_t id : em) {
                float p = 1.0f;
                for (float d = 1000; d <= 5000; d += 15.0f) {
                    const float v = EmitterFade(id, KeepFraction(d * d, o), o.fmin, kSaltDraw, 0.15f);
                    CHECK(v <= p + 1e-6f, "slot %u grew brighter while the camera moved away (%f)", id, d);
                    if (p - v > worst) worst = p - v;
                    p = v;
                }
                if (p > 0.0f) { ++farFade; if (p < 1.0f) ++dim; }
                farKeep += EmitterKeep(id, 0.2f, kSaltDraw);
                CHECK(EmitterFade(id, 1.0f, 0.2f, kSaltDraw, 0.15f) == 1.0f, "slot %u is not whole at the full fraction", id);
                CHECK(EmitterFade(id, 0.4f, 0.2f, kSaltDraw, 0.0f) == (EmitterKeep(id, 0.4f, kSaltDraw) ? 1.0f : 0.0f), "band 0 is the old rule");
            }
            CHECK(worst < 0.05f, "largest brightness step of a glow in one picture: %f", worst);
            CHECK(farFade == farKeep && dim == 0, "past D1: %d drawn (%d dimmed), before %d", farFade, dim, farKeep);
        }
    }
    if (fails) { printf("ptcl_thin: FAILED (%d)\n", fails); return 1; }
    printf("ptcl_thin: PASS\n");
    return 0;
}
