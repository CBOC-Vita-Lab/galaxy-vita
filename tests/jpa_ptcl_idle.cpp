// GXV_PTCL_IDLE and GXV_PTCL_CULLCB host check (JPAResource.cpp): groups of emitters of random resources, their function lists built by the real
// JPAResource::init, are calculated by the real JPA units and drawn through port_jpa_idle_draw_group with the switch off (the plain loop here), on,
// without the off-screen test, and in verify mode. GX is a recorder of every register the JPA units write (tests/jpa_ptcl_idle_stubs.cpp).
// Checked: the same list calls and primitives in the same order, each with the same state it can read; after a group the unconditional
// registers are the same; verify counts 0 wrong; every kind (A, B, C) and the owed set-ups occur. IDLE_NEG=1 (the driver script): built with
// PORT_PTCL_IDLE_NEG, which skips in front of a stripe that reads leftovers: the test must fail.   Build and run: bash tools/test_jpa_ptcl_idle.sh
#include "JSystem/JParticle/JPABaseShape.hpp"
#include "JSystem/JParticle/JPAChildShape.hpp"
#include "JSystem/JParticle/JPADynamicsBlock.hpp"
#include "JSystem/JParticle/JPAEmitter.hpp"
#include "JSystem/JParticle/JPAEmitterManager.hpp"
#include "JSystem/JParticle/JPAExTexShape.hpp"
#include "JSystem/JParticle/JPAExtraShape.hpp"
#include "JSystem/JParticle/JPAParticle.hpp"
#include "JSystem/JParticle/JPAResource.hpp"
#include "JSystem/JParticle/JPAResourceManager.hpp"
#include <cmath>
#include <map>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

static int gIdle = 0, gCull = 1, gCb = 1, gLook = 1;
extern "C" int port_hotprof_ptclcull_mode(void) { return gCull; }
extern "C" int port_ptcl_pre_mode(void) { return 1; }
extern "C" int port_ptcl_cullcb_on(void) { return gCb; }
extern "C" int port_ptcl_idle_mode(void) { return gIdle; }
extern "C" int port_jpa_look_on(void) { return gLook; }
extern "C" int port_jpa_look_pure_mode(void) { return gLook; }
extern "C" int port_ptcl_lookpar_mode(void) { return 0; }
extern "C" void port_ptcl_lookpar_note(unsigned, unsigned) {}
extern "C" void port_logic_count(int, unsigned) {}
extern "C" float port_pb_ptcl_turn_factor(void) { return 1.0f; }
extern "C" float port_pb_ptcl_scale_at(float, float, float) { return 1.0f; }
extern "C" int port_gx_fx_begin(void) { return 0; }
extern "C" void port_gx_fx_end(void) {}
extern "C" float port_ptcl_thin_min(void) { return 0.2f; }
extern "C" float port_ptcl_thin_d0(void) { return 300.0f; }
extern "C" float port_ptcl_thin_d1(void) { return 700.0f; }
extern "C" void port_jpa_idle_counts(unsigned long long out[6]);
extern "C" { float g_port_boss_ptcl_scale = 1.0f; float g_port_boss_ptcl_grow = 1.0f; }
bool gJpaLookPar = false;
JPANode< JPABaseParticle >* jpaPoolPop(JPAList< JPABaseParticle >* pool) { return pool->pop_front(); }
void jpaPoolPush(JPAList< JPABaseParticle >* pool, JPANode< JPABaseParticle >* node) { pool->push_front(node); }
bool port_jpa_idle_draw_group(JPAEmitterWorkData*, JPAResourceManager**, JSUList< JPABaseEmitter >&);

// ---- the recorder ----
typedef std::map< std::string, uint64_t > State;
extern State gState;
extern float gProj[7], gVp[6];
extern unsigned gScis[4];
static std::vector< std::string >* gOut = nullptr;
static uint64_t St(const std::string& k) { auto i = gState.find(k); return i == gState.end() ? ~0ull : i->second; }
static uint64_t Hv(int a) { const uint32_t v[6] = {static_cast< uint32_t >(a), 0, 0, 0, 0, 0}; uint64_t h = 1469598103934665603ull; const uint8_t* b = reinterpret_cast< const uint8_t* >(v); for (size_t i = 0; i < sizeof v; ++i) h = (h ^ b[i]) * 1099511628211ull; return h; }
static uint64_t gOrderMap1 = 0;  // (GXSetTevOrder(stage 0, texture map 1) as recorded)
// The state a quad or a primitive reads (what a count switches off is left out).
static std::string Readable() {
    std::string s;
    const int stages = St("GXSetNumTevStages/0") == Hv(2) ? 2 : 1, inds = St("GXSetNumIndStages/0") == Hv(1) ? 1 : 0;
    const uint64_t ng = St("GXSetNumTexGens/0");
    const int gens = ng == Hv(3) ? 3 : ng == Hv(2) ? 2 : 1;
    std::vector< std::string > keys = {"PosMtx/0", "TevColor/1", "TevColor/2", "Array/9", "Array/13", "GXSetVtxDesc/9", "GXSetVtxDesc/13", "GXSetBlendMode/0", "GXSetZMode/0",
                                       "GXSetAlphaCompare/0", "GXSetZCompLoc/0", "GXSetClipMode/0", "GXSetNumTevStages/0", "GXSetNumIndStages/0", "GXSetNumTexGens/0"};
    for (int t = 0; t < stages; ++t)
        for (const char* k : {"GXSetTevColorIn/", "GXSetTevAlphaIn/", "GXSetTevColorOp/", "GXSetTevAlphaOp/", "GXSetTevOrder/", "TevIndirect/"}) keys.push_back(k + std::to_string(t));
    for (int t = 0; t < gens; ++t) keys.push_back("GXSetTexCoordGen2/" + std::to_string(t));
    if (inds) { keys.push_back("IndTexMtx/1"); keys.push_back("GXSetIndTexOrder/0"); keys.push_back("GXSetIndTexCoordScale/0"); keys.push_back("TexMap/2"); }
    if (stages == 2) keys.push_back("TexMap/3");
    keys.push_back(St("GXSetTevOrder/0") == gOrderMap1 ? "TexMap/1" : "TexMap/0"); // (the map stage 0 names: a child's is 1)
    // (TEV register 1's alpha is read by no JPA stage (st_aa) and is, for a child, what its pool node held: left out)
    for (const std::string& k : keys) { char b[96]; snprintf(b, sizeof b, "%s=%llx ", k.c_str(), static_cast< unsigned long long >(k == "TevColor/2" ? St(k) & 0xFFFFFFu : St(k))); s += b; }
    return s;
}
void idle_record(uint64_t what) {
    char b[160];
    snprintf(b, sizeof b, "call %llx ", static_cast< unsigned long long >(what));
    gOut->push_back(b + Readable());
}

// ---- Overwrite.cpp's quad functions: a quad at the particle's place (what they read of the state is the same) ----
static const u8 kList[32] = {0x80, 0, 4, 0, 0, 1, 1, 2, 2, 3, 3};
bool port_jpa_ptcl_cull(JPAEmitterWorkData* work, const Mtx m, bool cross);
extern unsigned char gPortPtclCullArmed;
static void Quad(JPAEmitterWorkData* w, JPABaseParticle* p) {
    if (p->checkStatus(8)) return;
    Mtx s, t;
    PSMTXScale(s, w->mGlobalPtclScl.x * p->mParticleScaleX, w->mGlobalPtclScl.y * p->mParticleScaleY, 1.0f);
    PSMTXTrans(t, p->mPosition.x, p->mPosition.y, p->mPosition.z);
    PSMTXConcat(t, s, s);
    PSMTXConcat(w->mPosCamMtx, s, s);
    if (gPortPtclCullArmed != 0 && port_jpa_ptcl_cull(w, s, false)) return;
    GXLoadPosMtxImm(s, 0);
    void port_jpa_load_prj(JPAEmitterWorkData const*, const Mtx);
    port_jpa_load_prj(w, s);
    GXCallDisplayList(kList, 32);
}
void JPADrawDBillboard(JPAEmitterWorkData* w, JPABaseParticle* p) { Quad(w, p); }
void JPADrawDirection(JPAEmitterWorkData* w, JPABaseParticle* p) { Quad(w, p); }
void JPADrawRotDirection(JPAEmitterWorkData* w, JPABaseParticle* p) { Quad(w, p); }
void JPADrawRotYBillboard(JPAEmitterWorkData* w, JPABaseParticle* p) { Quad(w, p); }
void JPADrawYBillboard(JPAEmitterWorkData* w, JPABaseParticle* p) { Quad(w, p); }

struct PureCb : JPAParticleCallBack { int portCalcKind() const override { return 1; } };
struct OtherCb : JPAParticleCallBack { int portCalcKind() const override { return 2; } };
static PureCb gPure;
static OtherCb gOther;
static GXColor gTbl[64];
static u8 gTexTbl[16];
static u16 gTDB1[16];
static int R(int n) { return rand() % n; }

enum { kRes = 24, kEmt = 40, kPool = 6000 };
static void run(int idle, unsigned seed, std::vector< std::string >& out, std::vector< State >& after) {
    gIdle = idle;
    srand(seed);
    gOut = &out;
    gState.clear();
    static JPATexture* texArr[16];
    static u8 texMem[16][sizeof(JPATexture)];
    for (int i = 0; i < 16; ++i) { texArr[i] = reinterpret_cast< JPATexture* >(texMem[i]); gTDB1[i] = static_cast< u16 >(i); gTexTbl[i] = static_cast< u8 >((i / 3) % 16); }
    static u8 rmMem[sizeof(JPAResourceManager)];
    JPAResourceManager* rm = reinterpret_cast< JPAResourceManager* >(rmMem);
    rm->mpTexArr = texArr;
    JPAResourceManager* mgrs[1] = {rm};
    static u8 mgrMem[sizeof(JPAEmitterManager)];
    JPAEmitterManager* mgr = reinterpret_cast< JPAEmitterManager* >(mgrMem);
    static JPAEmitterWorkData work;
    work = JPAEmitterWorkData();
    memset(static_cast< void* >(&work), 0, sizeof work);
    mgr->pWd = &work;
    JPAResource* res[kRes];
    for (int i = 0; i < kRes; ++i) {
        const int types[] = {2, 2, 2, 7, 8, 3, 4, 9, 10, 2, 7, 5, 6, 0, 1};
        JPABaseShapeData* b = static_cast< JPABaseShapeData* >(calloc(1, 0x200));
        const int type = types[R(15)];
        b->mFlags = static_cast< u32 >(type) | (static_cast< u32 >(R(5)) << 4 & 0x70) | (static_cast< u32 >(R(4)) << 7) | (static_cast< u32 >(R(2)) << 10) | (R(3) == 0 ? 0x1000u : 0) | (R(3) == 0 ? 0x4000u : 0) |
                    (static_cast< u32 >(R(6)) << 15) | (R(4) == 0 ? 0x100000u : 0) | (R(2) ? 0x200000u : 0) | (R(2) ? 0x400000u : 0) | (R(2) ? 0x800000u : 0) | (R(4) == 0 ? 0x1000000u : 0);
        b->mFlags &= ~0x70u;
        if (b->mFlags & 0x100000) b->mFlags &= ~0x1000000u;
        b->mBlendModeCfg = static_cast< u16 >(1 | (R(4) << 2) | (R(4) << 6));
        b->mZModeCfg = static_cast< u8 >(R(64));
        b->mAlphaCompareCfg = static_cast< u8 >(R(256));
        b->mClrFlg = static_cast< u8 >((R(2) << 1) | (R(2) << 3));
        b->mTexFlg = static_cast< u8 >(R(2));
        b->mClrAnmFrmMax = 40;
        b->mTexAnmNum = 7;
        b->mBaseSizeX = 0.2f + R(20) * 0.05f;
        b->mBaseSizeY = 0.2f + R(20) * 0.05f;
        JPABaseShape* bsp = new JPABaseShape(reinterpret_cast< u8* >(b), nullptr);
        bsp->mpPrmClrAnmTbl = gTbl;
        bsp->mpEnvClrAnmTbl = gTbl + 7;
        bsp->mpTexIdxAnimTbl = gTexTbl;
        bsp->mpTexCrdMtxAnmTbl = calloc(1, 64);
        JPAExtraShapeData* e = static_cast< JPAExtraShapeData* >(calloc(1, 0x100));
        e->mFlags = (R(2) ? 1u : 0) | (R(2) ? 2u : 0) | (R(2) ? 0x10000u : 0) | (R(3) == 0 ? 0x20000u : 0) | (R(2) ? 0x1000000u : 0) | (1u << 12) | (1u << 14);
        e->mScaleInTiming = 0.2f; e->mScaleOutTiming = 0.7f; e->mScaleInValueX = e->mScaleInValueY = 0.3f; e->mScaleOutValueX = e->mScaleOutValueY = 1.7f;
        e->mScaleAnmCycleX = 9; e->mScaleAnmCycleY = 13;
        e->mAlphaInTiming = 0.15f; e->mAlphaOutTiming = 0.8f; e->mAlphaInValue = 0.1f; e->mAlphaBaseValue = 0.9f; e->mAlphaWaveFrequency = 0.3f; e->mAlphaWaveAmplitude = 0.6f;
        JPAChildShapeData* c = static_cast< JPAChildShapeData* >(calloc(1, 0x100));
        c->mFlags = static_cast< u32 >(types[R(15)]) | (R(2) ? 0x10000u : 0) | (R(2) ? 0x20000u : 0) | (R(2) ? 0x40000u : 0) | (R(2) ? 0x100000u : 0) | (R(2) ? 0x400000u : 0) | (R(2) ? 0x800000u : 0);
        c->mBaseVel = 2.0f; c->mScaleX = c->mScaleY = 0.5f; c->mInheritScale = 0.8f; c->mInheritAlpha = 0.7f; c->mInheritRGB = 0.6f; c->mTiming = 0.3f; c->mLife = 12; c->mRate = 1; c->mStep = 3;
        c->mPrmClr = GXColor{200, 100, static_cast< u8 >(R(256)), 255};
        c->mTexIdx = static_cast< u8 >(R(16));
        JPADynamicsBlockData* d = static_cast< JPADynamicsBlockData* >(calloc(1, 0x100));
        d->mEmitterScl.set(1.0f, 1.0f, 1.0f); d->mEmitterDir.set(0.0f, 1.0f, 0.0f);
        d->mInitialVelOmni = 1.5f; d->mInitialVelDir = 1.0f; d->mSpread = 0.3f; d->mAirResist = 0.98f; d->mMoment = 1.0f;
        d->mRate = R(3) == 0 ? 0.02f : R(2) ? 0.1f : 0.9f;
        d->mLifeTime = 45; d->mVolumeSize = 10; d->mDivNumber = 3; d->mLifeTimeRndm = 0.4f;
        JPAExTexShapeData* x = static_cast< JPAExTexShapeData* >(calloc(1, 0x40));
        x->mFlags = R(2) ? 1u : 0x100u;
        x->mIndTexIdx = 3; x->mSecTexIdx = static_cast< s8 >(R(16));
        JPAResource* r = res[i] = new JPAResource();
        r->mpBaseShape = bsp;
        r->mpExtraShape = R(4) ? new JPAExtraShape(reinterpret_cast< u8* >(e)) : nullptr;
        r->mpChildShape = R(3) == 0 ? new JPAChildShape(reinterpret_cast< u8* >(c)) : nullptr;
        r->mpExTexShape = R(6) == 0 ? new JPAExTexShape(reinterpret_cast< u8* >(x)) : nullptr;
        r->mpDynamicsBlock = new JPADynamicsBlock(reinterpret_cast< u8* >(d));
        r->mpTDB1 = gTDB1;
        r->mTDB1Num = 16;
        r->init(nullptr);
    }
    static JPANode< JPABaseParticle > nodes[kPool];
    for (JPANode< JPABaseParticle >& n : nodes) memset(static_cast< void* >(&n.mData), 0, sizeof n.mData); // (a child's unread alpha is what its node held)
    JPAList< JPABaseParticle > pool;
    for (int i = 0; i < kPool; ++i) pool.push_back(&nodes[i]);
    JSUList< JPABaseEmitter >& group = *new JSUList< JPABaseEmitter >();
    JPABaseEmitter* em = new JPABaseEmitter[kEmt];
    mgr->mPortEmtrArr = em;
    for (int i = 0; i < kEmt; ++i) {
        JPABaseEmitter& t = em[i];
        JPAResource* r = res[R(kRes)];
        const JPADynamicsBlockData* d = r->mpDynamicsBlock->mpData;
        t.mpEmtrMgr = mgr; t.mpRes = r; t.mpPtclPool = &pool;
        t.mLocalScl.set(1.0f, 1.0f, 1.0f); t.mLocalTrs.zero(); t.mLocalDir.set(0.0f, 1.0f, 0.0f);
        t.mMaxFrame = 0; t.mRate = d->mRate; t.mVolumeSweep = 1.0f; t.mVolumeMinRad = 0.0f; t.mAwayFromCenterSpeed = d->mInitialVelOmni; t.mAwayFromAxisSpeed = 0.0f;
        t.mDirSpeed = d->mInitialVelDir; t.mSpread = d->mSpread; t.mRndmDirSpeed = 0.0f; t.mAirResist = d->mAirResist; t.mLocalRot.set(0, 0, 0);
        t.mLifeTime = d->mLifeTime; t.mVolumeSize = d->mVolumeSize; t.mRateStep = 0;
        PSMTXIdentity(t.mGlobalRot);
        t.mGlobalScl.set(1.0f, 1.0f, 1.0f);
        t.mGlobalTrs.set(static_cast< f32 >(R(1600) - 800), static_cast< f32 >(R(400) - 200), static_cast< f32 >(R(1600) - 800));
        t.mGlobalPScl.set(1.0f, 1.0f);
        t.mGlobalPrmClr = GXColor{255, static_cast< u8 >(R(256)), 255, 255}; t.mGlobalEnvClr = GXColor{255, 255, 255, 255};
        t.mPrmClr = GXColor{static_cast< u8 >(R(256)), 128, 128, 255}; t.mEnvClr = GXColor{64, static_cast< u8 >(R(256)), 64, 255};
        t.mpUserWork = 0; t.mScaleOut = 1.0f; t.mEmitCount = 0.0f; t.mStatus = 0x30; t.mDrawTimes = 1; t.mTick = 0; t.mWaitTime = 0; t.mRateStepTimer = 0; t.mTexAnmIdx = 0;
        t.mpEmtrCallBack = nullptr;
        t.mpPtclCallBack = R(5) == 0 ? nullptr : R(8) == 0 ? static_cast< JPAParticleCallBack* >(&gOther) : &gPure;
        t.mRndm.mSeed = seed * 31u + static_cast< unsigned >(i);
        t.mGroupID = 0; t.mResMgrID = 0; t.mPortLookStale = 0; t.mPortWork = nullptr;
        group.append(&t.mLink);
    }
    for (int turn = 0; turn < 120; ++turn) {
        for (int i = 0; i < kEmt; ++i) {
            if (R(40) == 0) em[i].mRate = R(2) ? 0.0f : 0.5f;
            em[i].mpRes->calc(&work, &em[i]);
        }
        Mtx ry, t;
        PSMTXRotRad(ry, 'y', turn * 0.21f);
        PSMTXTrans(t, 0.0f, 0.0f, -static_cast< f32 >(R(300)));
        PSMTXConcat(t, ry, work.mPosCamMtx);
        PSMTXIdentity(work.mYBBCamMtx);
        PSMTXScale(work.mPrjMtx, 0.5f, 0.5f, 1.0f);
        work.mPrjMtx[2][2] = 1.0f;
        const float proj[7] = {0.0f, 1.8f, 0.0f, 2.4f, 0.0f, -1e-4f, -10.0f}, vp[6] = {0, 0, 640, 456, 0, 1};
        memcpy(gProj, proj, sizeof proj);
        memcpy(gVp, vp, sizeof vp);
        gScis[0] = gScis[1] = 0; gScis[2] = 640; gScis[3] = 456;
        out.push_back("-- turn " + std::to_string(turn));
        if (!port_jpa_idle_draw_group(&work, mgrs, group)) {
            work.mpResMgr = rm;
            for (JSULink< JPABaseEmitter >* l = group.getFirst(); l != group.getEnd(); l = l->getNext()) l->getObject()->mpRes->draw(&work, l->getObject());
        }
        after.push_back(gState);
    }
}
int main() {
    for (int i = 0; i < 64; ++i) gTbl[i] = GXColor{static_cast< u8 >(i * 4), static_cast< u8 >(255 - i * 3), static_cast< u8 >(i * 7), static_cast< u8 >(100 + i)};
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP1, GX_COLOR_NULL);
    gOrderMap1 = St("GXSetTevOrder/0");
    int fail = 0;
    unsigned long long calls = 0, regDiff = 0;
    std::map< std::string, unsigned > regNames;
    for (unsigned seed = 1; seed <= 24; ++seed) {
        std::vector< std::string > off;
        std::vector< State > aOff;
        run(0, seed, off, aOff);
        calls += off.size();
        for (int mode : {1, 2, 3}) {
            std::vector< std::string > on;
            std::vector< State > aOn;
            run(mode, seed, on, aOn);
            size_t i = 0;
            while (i < off.size() && i < on.size() && off[i] == on[i]) ++i;
            if (i != off.size() || on.size() != off.size()) {
                if (fail < 4) printf("FAIL seed %u mode %d: call %zu of %zu / %zu differs\n  %s\n  %s\n", seed, mode, i, off.size(), on.size(), i < off.size() ? off[i].c_str() : "-", i < on.size() ? on[i].c_str() : "-");
                ++fail;
            }
            for (size_t k = 0; k < aOff.size(); ++k)
                for (const auto& kv : aOff[k]) if (aOn[k][kv.first] != kv.second) { ++regDiff; ++regNames[kv.first]; }
        }
    }
    unsigned long long c[6];
    port_jpa_idle_counts(c);
    printf("%llu calls compared (off against on / no off-screen test / verify); asked %llu: no particle %llu, thinned whole %llu, off screen %llu, owed set-ups drawn %llu, verify wrong %llu\n",
           calls, c[0], c[1], c[2], c[3], c[4], c[5]);
    if (c[5] != 0 || c[1] < 100 || c[2] < 100 || c[3] < 100 || c[4] < 10) { printf("FAIL counts\n"); ++fail; }
    printf("registers that differ after a group (of the conditional ones only):");
    for (const auto& r : regNames) {
        printf(" %s x%u", r.first.c_str(), r.second);
        static const char* const cond[] = {"TexMap/", "TexMtx/", "PosMtx/", "TevColor/", "GXSetPointSize", "GXSetLineWidth", "IndTexMtx", "GXSetIndTex", "GXSetTexCoordGen2/1", "GXSetTexCoordGen2/2",
                                           "GXSetTevOrder/1", "GXSetTevColorIn/1", "GXSetTevAlphaIn/1", "GXSetTevColorOp/1", "GXSetTevAlphaOp/1"};
        bool ok = false;
        for (const char* k : cond) ok |= r.first.compare(0, strlen(k), k) == 0;
        if (!ok) { printf(" (FAIL)"); ++fail; }
    }
    printf("\njpa_ptcl_idle: %s\n", fail ? "FAIL" : "PASS");
    return fail ? 1 : 0;
}
