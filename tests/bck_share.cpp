// GXV_BCK_SHARE host proof (tools/test_bck_share.sh): J3DAnmTransformKey::calcTransform answered through port/bck_share.h gives the bytes of
// calcTransformRaw (the evaluation itself), for random key animations (both table layouts, constant and empty channels, frames before,
// inside and after the keys, repeated frames, +0 / -0 / NaN frames), over several turns, with an animation object destroyed and rebuilt at
// the same address between turns (the epoch must keep the old answers from being given), and from a thread that is not the game thread
// (always computed, the table untouched). Mode 2 must count 0 differences; the pause must engage on a stream with no repeats.
// Negative controls: -DNEG_EPOCH (the epoch is not advanced between turns: the rebuilt animation is answered with the old one's
// values) must fail.
#include <JSystem/J3DGraphAnimator/J3DAnimation.hpp>
#include "port/bck_share.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <thread>
#include <vector>

int port_logic_prof_flag = 0;
static thread_local bool tlsGame = false;
extern "C" int port_on_frame_thread(void) { return tlsGame ? 1 : 0; }

namespace {
u32 gSeed = 1;
u32 Rand() { gSeed ^= gSeed << 13; gSeed ^= gSeed >> 17; gSeed ^= gSeed << 5; return gSeed; }
f32 RandF(f32 lo, f32 hi) { return lo + (hi - lo) * static_cast< f32 >(Rand() & 0xFFFFFF) / static_cast< f32 >(0x1000000); }
bool Chance(u32 p) { return Rand() % 100 < p; }

struct Bck {
    J3DAnmTransformKey anm;
    std::vector< f32 > scale, trans;
    std::vector< s16 > rot;
    std::vector< J3DAnmTransformKeyTable > table;
};
template < typename T >
void MakeChannel(J3DAnmKeyTableBase& info, std::vector< T >& data, f32 lo, f32 hi, s16 frameMax, bool isScale) {
    const u32 r = Rand() % 10;
    info.mOffset = static_cast< u16 >(data.size());
    if (r == 0) { info.mMaxFrame = 0; info.mType = 0; return; }
    if (r <= 2) {
        info.mMaxFrame = 1; info.mType = 0;
        data.push_back(isScale && Chance(50) ? static_cast< T >(1) : static_cast< T >(RandF(lo, hi)));
        return;
    }
    const u16 keys = static_cast< u16 >(2 + Rand() % 5);
    const u16 type = static_cast< u16 >(Rand() % 2);
    info.mMaxFrame = keys; info.mType = type;
    f32 t = static_cast< f32 >(Rand() % 3);
    for (u16 k = 0; k < keys; k++) {
        data.push_back(static_cast< T >(t));
        data.push_back(isScale && Chance(30) ? static_cast< T >(1) : static_cast< T >(RandF(lo, hi)));
        data.push_back(static_cast< T >(RandF(-0.5f, 0.5f) * (hi - lo)));
        if (type == 1) data.push_back(static_cast< T >(RandF(-0.5f, 0.5f) * (hi - lo)));
        t += static_cast< f32 >(1 + Rand() % (frameMax / keys + 1));
    }
}
void Fill(Bck* b, u16 joints) {
    const s16 frameMax = static_cast< s16 >(10 + Rand() % 80);
    b->anm.mFrameMax = frameMax;
    b->anm.mDecShift = static_cast< int >(Rand() % 2);
    b->table.resize(joints * 3);
    for (u32 i = 0; i < b->table.size(); i++) {
        MakeChannel(b->table[i].mScaleInfo, b->scale, 0.5f, 1.8f, frameMax, true);
        MakeChannel(b->table[i].mRotationInfo, b->rot, -16000.0f, 16000.0f, frameMax, false);
        MakeChannel(b->table[i].mTranslateInfo, b->trans, -200.0f, 200.0f, frameMax, false);
    }
    b->scale.push_back(1.0f); b->rot.push_back(0); b->trans.push_back(0.0f);
    b->anm.mScaleData = b->scale.data();
    b->anm.mRotData = b->rot.data();
    b->anm.mTransData = b->trans.data();
    b->anm.mAnmTable = b->table.data();
}
struct Pair { J3DTransformInfo a, b; };
bool Same(const J3DTransformInfo& x, const J3DTransformInfo& y) {
    return std::memcmp(&x.mScale, &y.mScale, 12) == 0 && std::memcmp(&x.mRotation, &y.mRotation, 6) == 0 && std::memcmp(&x.mTranslate, &y.mTranslate, 12) == 0;
}
float PickFrame(float maxf) {
    switch (Rand() % 12) {
    case 0: return 0.0f;
    case 1: return -0.0f;
    case 2: return maxf + 5.0f;
    case 3: return -3.0f;
    case 4: return std::nanf("");
    case 5: return static_cast< float >(Rand() % 8);  // (few distinct values: repeats)
    case 6: return static_cast< float >(Rand() % 8);
    case 7: return static_cast< float >(Rand() % 8) + 0.5f;
    default: return RandF(0.0f, maxf);
    }
}
}  // namespace

int main(int argc, char** argv) {
    const int rounds = argc > 1 ? atoi(argv[1]) : 200;
    gSeed = argc > 2 ? static_cast< u32 >(atoi(argv[2])) : 12345;
    const int mode = port::bckshare::Mode();
    port::bckshare::Table& t = port::bckshare::gTable;
    tlsGame = true;
    unsigned long long calls = 0, bad = 0;
    for (int round = 0; round < rounds; round++) {
        // a few animations, one of them rebuilt in place in a later turn
        alignas(Bck) static unsigned char store[3][sizeof(Bck)];
        Bck* b[3];
        for (int i = 0; i < 3; i++) { b[i] = new (store[i]) Bck; Fill(b[i], static_cast< u16 >(1 + Rand() % 20)); }
        for (int turn = 0; turn < 6; turn++) {
#ifndef NEG_EPOCH
            port::bckshare::TurnBegin(t);
#endif
            if (turn == 3) {  // the object at the same address, other tables
                b[1]->~Bck();
                b[1] = new (store[1]) Bck;
                Fill(b[1], static_cast< u16 >(1 + Rand() % 20));
#ifdef NEG_EPOCH
                // (the stale entries for store[1] stay valid: the test must see the old values come back)
#endif
            }
            for (int k = 0; k < 400; k++) {
                Bck* x = b[Rand() % 3];
                const u16 joints = static_cast< u16 >(x->table.size() / 3);
                const u16 j = static_cast< u16 >(Rand() % joints);
                const float f = PickFrame(static_cast< float >(x->anm.mFrameMax));
                Pair p;
                std::memset(&p, 0x5A, sizeof p);
                x->anm.calcTransform(f, j, &p.a);
                x->anm.calcTransformRaw(f, j, &p.b);
                ++calls;
                if (!Same(p.a, p.b)) {
                    if (bad < 5) fprintf(stderr, "bck_share: round %d turn %d joint %u frame %g differs\n", round, turn, j, f);
                    ++bad;
                }
                // (the pad word is never written, in either path)
                if (p.a._12 != 0x5A5A) { fprintf(stderr, "bck_share: the pad word was written\n"); ++bad; }
            }
        }
        for (int i = 0; i < 3; i++) b[i]->~Bck();
    }
    // a thread that is not the game thread never touches the table
    {
        const unsigned long long before = t.lookups;
        Bck* x = new Bck; Fill(x, 8);
        bool ok = true;
        std::thread th([&] {
            tlsGame = false;
            for (int k = 0; k < 2000; k++) {
                J3DTransformInfo a, r;
                const float f = static_cast< float >(Rand() % 5);
                x->anm.calcTransform(f, static_cast< u16 >(k % 8), &a);
                x->anm.calcTransformRaw(f, static_cast< u16 >(k % 8), &r);
                if (!Same(a, r)) ok = false;
            }
        });
        th.join();
        if (!ok || t.lookups != before) { fprintf(stderr, "bck_share: the other thread touched the table or differed\n"); ++bad; }
        delete x;
    }
    // no repeats at all: the table pauses, answers stay right
    if (mode != 0) {
        Bck* x = new Bck; Fill(x, 16);
        const unsigned long long p0 = t.pauses;
        for (int turn = 0; turn < 40; turn++) {
            port::bckshare::TurnBegin(t);
            for (int k = 0; k < 300; k++) {
                J3DTransformInfo a, r;
                const float f = RandF(0.0f, 70.0f) + static_cast< float >(turn) * 0.001f;
                const u16 j = static_cast< u16 >(Rand() % 16);
                x->anm.calcTransform(f, j, &a);
                x->anm.calcTransformRaw(f, j, &r);
                if (!Same(a, r)) ++bad;
            }
        }
        if (t.pauses == p0) { fprintf(stderr, "bck_share: no pause on a stream without repeats\n"); ++bad; }
        delete x;
    }
    printf("bck_share: mode %d, %llu calls, table lookups %llu, hits %llu (%.1f %%), stores %llu, pauses %llu, checked %llu, table differences %llu, mismatches: %llu\n", mode, calls,
           static_cast< unsigned long long >(t.lookups), static_cast< unsigned long long >(t.hits), t.lookups ? 100.0 * t.hits / t.lookups : 0.0,
           static_cast< unsigned long long >(t.stores), static_cast< unsigned long long >(t.pauses), static_cast< unsigned long long >(t.checked),
           static_cast< unsigned long long >(t.bad), bad);
    if (mode != 0 && t.hits == 0) { fprintf(stderr, "bck_share: no hits at all: the test does not exercise the table\n"); return 1; }
    return (bad == 0 && t.bad == 0) ? 0 : 1;
}
