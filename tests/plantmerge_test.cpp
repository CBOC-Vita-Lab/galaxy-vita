// GXV_PLANT_MERGE on the host: port/plantmerge.h and the glue of Game/MapObj/PlantGroup.cpp as it stands (the text between its PORT_PLANTMERGE markers, given as
// PLANTMERGE_BLOCK) over the production J3DShape / J3DGD / GD code and synthetic flower models. Checked: every vertex of the merged lists, put through the leader's matrix,
// lies where the member's own vertex lies through the member's matrix (position and normal), in the same order, with the same colour / texture indices; the vertex state sent
// to the GX says 16-bit indices and floats; the leader's packets and arrays come back; models that must be refused are; a busy member puts the bed back.
// PLANTMERGE_NEG=1 (negative control): a member is moved after the geometry was made: the comparison must fail.
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#define private public  // (J3DShapeTable: the fixture fills it in)
#include <JSystem/J3DGraphAnimator/J3DShapeTable.hpp>
#undef private
#include "Game/Animation/XanimePlayer.hpp"
#include "Game/LiveActor/ActorLightCtrl.hpp"
#include "Game/LiveActor/ModelManager.hpp"
#include "Game/MapObj/PlantGroup.hpp"
#include "Game/Util.hpp"
#include <JSystem/J3DGraphAnimator/J3DAnimation.hpp>
#include <JSystem/J3DGraphAnimator/J3DJoint.hpp>
#include <JSystem/J3DGraphAnimator/J3DModel.hpp>
#include <JSystem/J3DGraphAnimator/J3DModelData.hpp>
#include <JSystem/J3DGraphAnimator/J3DMtxBuffer.hpp>
#include <JSystem/J3DGraphBase/J3DShape.hpp>
#include <JSystem/J3DGraphBase/J3DShapeDraw.hpp>
#include <JSystem/J3DGraphBase/J3DShapeMtx.hpp>
#include <JSystem/J3DGraphBase/J3DVertex.hpp>
#include "port/host_vector.h"
#include "port/lockstep.h"
#include "Game/Util/MemoryUtil.hpp"
#include <JSystem/JKernel/JKRSolidHeap.hpp>
#include "port/plantfar.h"
#include "port/plantmerge.h"

template <class T> static T* Z(size_t n = 1) { return static_cast<T*>(calloc(n, sizeof(T) + 64)); }
static u32 gPicture = 1000;
static J3DFrameCtrl* gCtrl[16];
static J3DModel* gModel[16];
static PlantMember* gMember[16];
static bool gRest[16];
static int Idx(const LiveActor* a) { for (int i = 0; i < 16; ++i) if (gMember[i] == a) return i; abort(); }
u32 J3DPortPicture() { return gPicture; }
extern "C" {
void port_log_summary(const char*, ...) {}
int port_perf_mode_60(void) { return 1; }
int port_net_session_lockstep(void) { return 0; }
void* port_host_alloc(size_t n, int) { return malloc(n); }
void port_host_free(void* p) { free(p); }
void port_host_alloc_failed(size_t, int) { abort(); }
void DCStoreRange(void*, u32) {}
void DCFlushRange(void*, u32) {}
BOOL OSDisableInterrupts() { return 1; }
BOOL OSRestoreInterrupts(BOOL) { return 1; }
s32 OSDisableScheduler(void) { return 0; }
s32 OSEnableScheduler(void) { return 0; }
void port_mtx_profile_begin(void) {}
void port_mtx_profile_end(void) {}
uint32_t port_host_to_phys(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
}
void* operator new[](size_t n, int a) { return aligned_alloc(a < 32 ? 32 : a, (n + 63) & ~size_t(63)); }
u32 j3dDefaultViewNo;
void J3DFrameCtrl::init(s16 e) { mAttribute = 2; mState = 0; mStart = 0; mEnd = e; mLoop = 0; mRate = 1.0f; mFrame = 0.0f; }
void J3DShapeMtx::load() const {}
void J3DShapeMtx::calcNBTScale(Vec const&, f32 (*)[3][3], f32 (*)[3][3]) {}
// (J3DMtxBuffer.cpp's, statement for statement)
void J3DCalcViewBaseMtx(Mtx view, Vec const& s, const Mtx& b, Mtx dst) {
    Mtx m;
    for (int i = 0; i < 3; ++i) { m[i][0] = b[i][0] * s.x; m[i][1] = b[i][1] * s.y; m[i][2] = b[i][2] * s.z; m[i][3] = b[i][3]; }
    PSMTXConcat(view, m, dst);
}
static s32 gFree = 64 << 20;
s32 JKRHeap::getFreeSize() { return gFree; }
namespace MR {
JKRSolidHeap* getSceneHeapGDDR3() { static char fake[4096]; return reinterpret_cast<JKRSolidHeap*>(fake); }
CurrentHeapRestorer::CurrentHeapRestorer(JKRHeap*) {}
CurrentHeapRestorer::~CurrentHeapRestorer() {}
bool isDead(const LiveActor* a) { return a->mFlag.mIsDead; }
bool isHiddenModel(const LiveActor*) { return false; }
J3DModel* getJ3DModel(const LiveActor* a) { return gModel[Idx(a)]; }
J3DFrameCtrl* getBckCtrl(const LiveActor* a) { return gCtrl[Idx(a)]; }
}
bool PlantMember::portCanRest() const { return gRest[Idx(this)]; }

#include PLANTMERGE_BLOCK

static u32 gRng = 1;
static u32 Rnd() { gRng ^= gRng << 13; gRng ^= gRng >> 17; gRng ^= gRng << 5; return gRng; }
static f32 RndF(f32 a, f32 b) { return a + (b - a) * static_cast<f32>(Rnd() % 100001) / 100000.0f; }
static void RndMtx(Mtx m, f32 scale, f32 far) {
    const f32 x = RndF(-3, 3), y = RndF(-3, 3), z = RndF(-3, 3);
    const f32 cx = cosf(x), sx = sinf(x), cy = cosf(y), sy = sinf(y), cz = cosf(z), sz = sinf(z);
    const f32 r[3][3] = {{cy * cz, sx * sy * cz - cx * sz, cx * sy * cz + sx * sz}, {cy * sz, sx * sy * sz + cx * cz, cx * sy * sz - sx * cz}, {-sy, sx * cy, cx * cy}};
    for (int i = 0; i < 3; ++i) { for (int j = 0; j < 3; ++j) m[i][j] = r[i][j] * scale; m[i][3] = RndF(-far, far); }
}
enum { kPos = 90, kNrm = 40, kJoints = 3 };
struct Src { J3DModelData* data; int posType; u32 frac; int idxPos; std::vector<std::vector<u8>> lists; };
static Src MakeData(int posType, int idxPos, int odd) {
    Src S; S.posType = posType; S.frac = posType == GX_S16 ? 5 : 0; S.idxPos = idxPos;
    J3DModelData* d = S.data = Z<J3DModelData>();
    J3DVertexData& v = d->mVertexData;
    v.mVtxNum = kPos; v.mNrmNum = kNrm;
    if (posType == GX_F32) { f32* p = Z<f32>(kPos * 3); for (int i = 0; i < kPos * 3; ++i) p[i] = RndF(-60, 120); v.mVtxPosArray = p; }
    else { s16* p = Z<s16>(kPos * 3); for (int i = 0; i < kPos * 3; ++i) p[i] = static_cast<s16>(Rnd() % 5000) - 2000; v.mVtxPosArray = p; }
    s16* n = Z<s16>(kNrm * 3);
    for (int i = 0; i < kNrm; ++i) { Mtx m; RndMtx(m, 1, 0); for (int c = 0; c < 3; ++c) n[3 * i + c] = static_cast<s16>(m[c][0] * 16383.0f); }
    v.mVtxNrmArray = n;
    GXVtxAttrFmtList* f = Z<GXVtxAttrFmtList>(5);
    f[0].attr = GX_VA_POS; f[0].cnt = GX_POS_XYZ; f[0].type = static_cast<GXCompType>(posType); f[0].frac = S.frac;
    f[1].attr = GX_VA_NRM; f[1].cnt = GX_NRM_XYZ; f[1].type = GX_S16; f[1].frac = 14;
    f[2].attr = GX_VA_TEX0; f[2].cnt = GX_TEX_ST; f[2].type = GX_S16; f[2].frac = 8;
    f[3].attr = GX_VA_NULL;
    v.mVtxAttrFmtList = f;
    v.mVtxTexCoordArray[0] = Z<s16>(100);
    J3DJointTree& t = d->mJointTree;
    t.mJointNum = kJoints; t.mDrawMtxData.mEntryNum = kJoints;
    t.mDrawMtxData.mDrawMtxFlag = Z<u8>(kJoints); t.mDrawMtxData.mDrawMtxIndex = Z<u16>(kJoints);
    t.mJointNodePointer = Z<J3DJoint*>(kJoints);
    for (int i = 0; i < kJoints; ++i) { t.mDrawMtxData.mDrawMtxIndex[i] = static_cast<u16>(kJoints - 1 - i); t.mJointNodePointer[i] = Z<J3DJoint>(); }
    if (odd == 1) t.mDrawMtxData.mDrawMtxFlag[1] = 1;
    if (odd == 2) t.mJointNodePointer[1]->setMtxType(1);
    d->mShapeTable.mShapeNum = 2;
    d->mShapeTable.mShapeNodePointer = Z<J3DShape*>(2);
    for (int s = 0; s < 2; ++s) {
        J3DShape* sh = new J3DShape();
        GXVtxDescList* l = Z<GXVtxDescList>(4);
        l[0].attr = GX_VA_POS; l[0].type = idxPos == 1 ? GX_INDEX8 : GX_INDEX16;
        l[1].attr = GX_VA_NRM; l[1].type = GX_INDEX8;
        l[2].attr = GX_VA_TEX0; l[2].type = s ? GX_INDEX16 : GX_INDEX8;
        l[3].attr = GX_VA_NULL;
        sh->mVtxDesc = l; sh->mVertexData = &v; sh->mMtxGroupNum = static_cast<u16>(1 + s);
        sh->mHasPNMTXIdx = odd == 3 && s == 1;
        sh->mShapeMtx = Z<J3DShapeMtx*>(2); sh->mShapeDraw = Z<J3DShapeDraw*>(2);
        for (int g = 0; g < 1 + s; ++g) {
            sh->mShapeMtx[g] = new J3DShapeMtx(static_cast<u16>(s + g));
            std::vector<u8> b;
            for (int k = 0; k < 5; ++k) {
                const int cnt = 3 + Rnd() % 9;
                b.push_back(k & 1 ? 0x98 : 0xA0); b.push_back(0); b.push_back(static_cast<u8>(cnt));
                for (int i = 0; i < cnt; ++i) {
                    const u32 p = Rnd() % kPos; if (idxPos == 2) b.push_back(static_cast<u8>(p >> 8)); b.push_back(static_cast<u8>(p));
                    b.push_back(static_cast<u8>(Rnd() % kNrm));
                    if (s) b.push_back(0); b.push_back(static_cast<u8>(Rnd() % 50));
                }
            }
            while (b.size() % 32) b.push_back(0);
            u8* mem = Z<u8>(b.size()); memcpy(mem, b.data(), b.size());
            sh->mShapeDraw[g] = new J3DShapeDraw(mem, static_cast<u32>(b.size()));
        }
        d->mShapeTable.mShapeNodePointer[s] = sh;
    }
    return S;
}
struct V { u32 p, n, t; int op; };
static std::vector<V> Read(J3DShape* sh, int g) {
    std::vector<V> out; const u8* q = sh->mShapeDraw[g]->getDisplayList(); const u8* e = q + sh->mShapeDraw[g]->getDisplayListSize();
    int ord = 0;
    while (q < e) {
        if (!*q) { ++q; continue; }
        const int op = *q; const int n = q[1] << 8 | q[2]; q += 3;
        for (int i = 0; i < n; ++i) {
            V v{0, 0, 0, op * 65536 + n * 256 + i};
            u32* w[3] = {&v.p, &v.n, &v.t};
            for (int a = 0; a < 3; ++a) { if (sh->mVtxDesc[a].type == GX_INDEX8) *w[a] = *q++; else { *w[a] = q[0] << 8 | q[1]; q += 2; } }
            out.push_back(v);
        }
        ++ord;
    }
    return out;
}
static void Mul(const Mtx m, const f32* v, f32 w, double* o) { for (int i = 0; i < 3; ++i) o[i] = double(m[i][0]) * v[0] + double(m[i][1]) * v[1] + double(m[i][2]) * v[2] + double(m[i][3]) * w; }
static double gWorstP, gWorstN;

static bool Compare(const Src& S, PlantGroup* bed, int calcMode) {
    J3DModel* lead = gModel[0];
    const J3DVertexData& vd = S.data->mVertexData;
    gWorstP = gWorstN = 0;
    for (int s = 0; s < 2; ++s) {
        J3DShape* own = lead->mShapePacket[s].mpShape; J3DShape* org = S.data->mShapeTable.mShapeNodePointer[s];
        assert(own != org && own->mMaterial == org->mMaterial && own->mShapeMtx == org->mShapeMtx);
        for (int g = 0; g < org->mMtxGroupNum; ++g) {
            const std::vector<V> a = Read(org, g), b = Read(own, g);
            assert(b.size() == a.size() * bed->mMemberCount);
            const u16 joint = S.data->mJointTree.mDrawMtxData.mDrawMtxIndex[org->mShapeMtx[g]->getUseMtxIndex(0)];
            for (size_t i = 0; i < b.size(); ++i) {
                const int k = static_cast<int>(i / a.size()); const V& x = a[i % a.size()]; const V& y = b[i];
                assert(x.t == y.t && x.op == y.op);
                Mtx L, M; PortMergeJoint(gMember[0], joint, L); PortMergeJoint(gMember[k], joint, M);
                f32 p[3], n[3]; PortMergeRead(vd.mVtxPosArray, S.posType, S.frac, x.p, p); PortMergeRead(vd.mVtxNrmArray, GX_S16, 14, x.n, n);
                const f32* mp = static_cast<f32*>(lead->mVertexBuffer.mCurrentVtxPos) + 3 * y.p; const f32* mn = static_cast<f32*>(lead->mVertexBuffer.mCurrentVtxNrm) + 3 * y.n;
                double w0[3], w1[3], n0[3], n1[3]; Mul(M, p, 1, w0); Mul(L, mp, 1, w1); Mul(M, n, 0, n0); Mul(L, mn, 0, n1);
                double l0 = 0, l1 = 0; for (int c = 0; c < 3; ++c) { l0 += n0[c] * n0[c]; l1 += n1[c] * n1[c]; }
                for (int c = 0; c < 3; ++c) {
                    gWorstP = fmax(gWorstP, fabs(w0[c] - w1[c])); gWorstN = fmax(gWorstN, fabs(n0[c] / sqrt(l0) - n1[c] / sqrt(l1)));
                }
            }
        }
    }
    (void)calcMode;
    return gWorstP < 0.2 && gWorstN < 0.001;
}

int main() {
    const bool neg = getenv("PLANTMERGE_NEG") != nullptr;
    using namespace port::plantfar;
    // the state rule
    assert(port::plantmerge::Want(false, 3001, 2000, 3000) && !port::plantmerge::Want(false, 2990, 2000, 3000) && port::plantmerge::Want(true, 2990, 2000, 3000));
    assert(!port::plantmerge::Want(true, 2700, 2000, 3000) && !port::plantmerge::Want(false, 9000, 500, 3000) && port::plantmerge::Want(false, 9000, -1, 3000));
    int beds = 0; double wp = 0, wn = 0;
    for (int round = 0; round < 60; ++round) {
        gRng = 77 + round * 131; gPicture += 2000;
        const int odd = round % 10 == 9 ? 1 + round / 10 % 3 : 0;
        const Src S = MakeData(round & 1 ? GX_S16 : GX_F32, 1 + (round >> 1 & 1), odd);
        const int n = 3 + round % 5, mode = round % 3 == 0 ? 0 : 2;
        PlantGroup* bed = Z<PlantGroup>();
        bed->mMembers = Z<PlantMember*>(8); bed->mMemberCount = n;
        const f32 scale = RndF(0.8f, 1.3f);
        TVec3f at; at.x = RndF(-9000, 9000); at.y = RndF(-9000, 9000); at.z = RndF(-9000, 9000);
        for (int i = 0; i < n; ++i) {
            PlantMember* a = Z<PlantMember>(); gMember[i] = a; bed->mMembers[i] = a; gRest[i] = true;
            a->mPortFarScale = 1.0f; a->mLodRadius = 90.0f; a->mScale.x = a->mScale.y = a->mScale.z = scale;
            a->mPosition.x = at.x + RndF(-300, 300); a->mPosition.y = at.y + RndF(-300, 300); a->mPosition.z = at.z + RndF(-300, 300);
            gCtrl[i] = new J3DFrameCtrl(static_cast<s16>(120)); gCtrl[i]->mRate = 1.0f; gCtrl[i]->mFrame = static_cast<f32>(10 * i);
            J3DModel* m = gModel[i] = Z<J3DModel>();
            m->mModelData = S.data; m->mFlags = mode; m->mShapePacket = Z<J3DShapePacket>(2);
            for (int s = 0; s < 2; ++s) m->mShapePacket[s].mpShape = S.data->mShapeTable.mShapeNodePointer[s];
            m->mVertexBuffer.mVtxPosArray[0] = m->mVertexBuffer.mCurrentVtxPos = S.data->mVertexData.mVtxPosArray;
            m->mVertexBuffer.mVtxNrmArray[0] = m->mVertexBuffer.mCurrentVtxNrm = S.data->mVertexData.mVtxNrmArray;
            m->mMtxBuffer = Z<J3DMtxBuffer>(); m->mMtxBuffer->mpAnmMtx = Z<Mtx>(kJoints);
            RndMtx(m->mBaseTransformMtx, 1.0f, 0.0f);
            m->mBaseTransformMtx[0][3] = a->mPosition.x; m->mBaseTransformMtx[1][3] = a->mPosition.y; m->mBaseTransformMtx[2][3] = a->mPosition.z;
            m->mBaseScale.x = m->mBaseScale.y = m->mBaseScale.z = scale;
            for (int j = 0; j < kJoints; ++j) {
                RndMtx(m->mMtxBuffer->mpAnmMtx[j], 1.0f, 40.0f);
                if (mode == 0) { Mtx w; PSMTXConcat(m->mBaseTransformMtx, m->mMtxBuffer->mpAnmMtx[j], w); PSMTXCopy(w, m->mMtxBuffer->mpAnmMtx[j]); }
            }
        }
        gFree = 2 << 20;
        assert(PortMergeMake(bed) == nullptr);  // (no room in the scene's heap: the bed stays as it is)
        gFree = 64 << 20;
        bed->mPortMerge = PortMergeMake(bed);
        if (odd) { assert(bed->mPortMerge == nullptr); continue; }
        assert(bed->mPortMerge != nullptr);
        // far enough: held first, posed by the flush, then merged
        ++sMergeTurnTick;
        assert(!bed->portMergeTurn(true));
        for (int i = 0; i < n; ++i) { assert(gMember[i]->mPortPlantFar == kHold); gMember[i]->mPortPlantFar |= kPosed; }
        ++sMergeTurnTick;
        assert(bed->portMergeTurn(true) && bed->mPortMerge->merged);
        assert(gMember[0]->mPortPlantFar == (kHold | kPosed) && gMember[1]->mPortPlantFar == kDrop);
        f32 reach = 0; for (int i = 1; i < n; ++i) reach = fmaxf(reach, (gMember[i]->mPosition - gMember[0]->mPosition).length());
        assert(gMember[0]->mLodRadius * scale >= reach + 89.0f * scale);
        // the vertex state: CP 0x50 = VCD low (position 9..10, normal 11..12 = 3: 16-bit index), CP 0x70 = VAT A (position type bits 1..3 = 4 float, normal 10..12 = 4)
        const u8* c = gModel[0]->mShapePacket[0].mpShape->mVcdVatCmd; bool vcd = false, vat = false;
        for (int i = 0; i + 6 <= J3DShape::kVcdVatDLSize;) {
            if (c[i] == 0x08) {
                const u32 v = c[i + 2] << 24 | c[i + 3] << 16 | c[i + 4] << 8 | c[i + 5];
                if (c[i + 1] == 0x50) { assert((v >> 9 & 3) == 3 && (v >> 11 & 3) == 3); vcd = true; }
                if (c[i + 1] == 0x70) { assert((v >> 1 & 7) == 4 && (v >> 10 & 7) == 4); vat = true; }
                i += 6;
            } else if (c[i] == 0x10) i += 5 + 4 * ((c[i + 1] << 8 | c[i + 2]) + 1);
            else ++i;
        }
        assert(vcd && vat);
        if (neg) gModel[1]->mMtxBuffer->mpAnmMtx[1][0][3] += 5.0f;
        const bool same = Compare(S, bed, mode);
        if (neg) { if (same) { puts("negative control NOT seen"); return 1; } puts("negative control seen"); return 0; }
        if (!same) { printf("FAIL round %d: position off by %g units, normal by %g\n", round, gWorstP, gWorstN); return 1; }
        wp = fmax(wp, gWorstP); wn = fmax(wn, gWorstN); ++beds;
        // a member is touched: back at once, all live, the model's own shapes again
        gRest[n - 1] = false;
        assert(!bed->portMergeTurn(true) && !bed->mPortMerge->merged);
        for (int i = 0; i < n; ++i) assert(gMember[i]->mPortPlantFar == 0);
        assert(gModel[0]->mShapePacket[1].mpShape == S.data->mShapeTable.mShapeNodePointer[1] && gModel[0]->mVertexBuffer.mCurrentVtxPos == S.data->mVertexData.mVtxPosArray &&
               gMember[0]->mLodRadius == 90.0f);
        // at rest again: each waits for the frame the geometry has, no new geometry
        gRest[n - 1] = true;
        const u32 makes = sMergeCensus.makes; int turns = 0;
        for (int i = 0; i < n; ++i) gCtrl[i]->mFrame += 7.0f;
        for (; turns < 300 && !bed->mPortMerge->merged; ++turns) {
            ++sMergeTurnTick; ++gPicture;
            bed->portMergeTurn(true);
            for (int i = 0; i < n; ++i) {
                if (gMember[i]->mPortPlantFar & kHold) { if (!bed->mPortMerge->merged) gMember[i]->mPortPlantFar |= kPosed; }
                else if (!bed->mPortMerge->merged) { gCtrl[i]->mFrame += 1.0f; if (gCtrl[i]->mFrame >= 120.0f) gCtrl[i]->mFrame -= 120.0f; }
            }
        }
        assert(bed->mPortMerge->merged && turns > 100 && turns < 125 && sMergeCensus.makes == makes);
        // near: back
        assert(!bed->portMergeTurn(false) && !bed->mPortMerge->merged);
        // clipped, then in view again far away (GXV_PLANT_MERGE_SNAP): the made pose is taken at once, merged on the second turn, no new geometry
        for (int i = 0; i < n; ++i) { gMember[i]->mPortPlantFar = 0; gCtrl[i]->mFrame += 11.0f; }
        ++sMergeTurnTick; ++gPicture;
        bed->mPortMerge->unseen = true;
        assert(!bed->portMergeTurn(true));
        for (int i = 0; i < n; ++i) { assert(gMember[i]->mPortPlantFar == kHold && gCtrl[i]->mFrame == bed->mPortMerge->madeFrame[i]); gMember[i]->mPortPlantFar |= kPosed; }
        ++sMergeTurnTick; ++gPicture;
        bed->mPortMerge->unseen = false;
        assert(bed->portMergeTurn(true) && bed->mPortMerge->merged && sMergeCensus.makes == makes);
        assert(Compare(S, bed, mode));
        assert(!bed->portMergeTurn(false) && !bed->mPortMerge->merged);
    }
    printf("PASS: %d beds, worst position error %.4f units, worst normal error %.5f\n", beds, wp, wn);
    return 0;
}
