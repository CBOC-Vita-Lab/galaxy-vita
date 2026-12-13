#include "Game/Map/OceanBowlBloomDrawer.hpp"
#include "Game/Map/OceanBowl.hpp"
#include "Game/Map/OceanBowlPoint.hpp"
#include "Game/Scene/SceneFunction.hpp"
#include "Game/Util/CameraUtil.hpp"
#include "Game/Util/LiveActorUtil.hpp"
#include "Game/Util/ObjUtil.hpp"
#include <revolution/gx/GXVert.h>
#ifdef TARGET_PC
#include "port/ocean_pack.h"
#define PORT_OCEAN_MESH_GX 1
#include "port/ocean_mesh.h"
#endif

OceanBowlBloomDrawer::OceanBowlBloomDrawer(OceanBowl* pHost) : NameObj("\x83\x49\x81\x5b\x83\x56\x83\x83\x83\x93\x83\x7b\x83\x45\x83\x8b[\x83\x75\x83\x8b\x81\x5b\x83\x80\x95\x60\x89\xe6]"), mHost(pHost) {
}

void OceanBowlBloomDrawer::init(const JMapInfoIter&) {
    MR::connectToScene(this, MR::MovementType_None, MR::CalcAnimType_None, MR::DrawBufferType_None, MR::DrawType_OceanBowlBloomDrawer);
}

void OceanBowlBloomDrawer::draw() const {
    if (mHost->mIsClipped || !MR::isValidDraw(mHost) || !MR::isCameraInWater()) {
        return;
    }

    mHost->loadMaterialBloom();

#ifdef TARGET_PC
    // GXV_OCEAN_MESH (port/ocean_mesh.h): the strips below as one grid; the points are the surface pass's copy.
    if (port::ocean::MeshSubmit<true>(*mHost, MR::getCameraViewMtx())) return;
    port::ocean::Strips<true> strips;
#endif
    OceanBowlPoint* pPoint2;
    u16 zero = 0;
    u16 one = 1;
    for (s32 x = 0; x < 24; x++) {
        GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, 50);
#ifdef TARGET_PC
        if (strips.TryWrite(*mHost, x)) {
            zero += strips.kCount;
            one += strips.kCount;
            GXEnd();
            continue;
        }
#endif
        for (s32 y = 0; y < 25; y++) {
            pPoint2 = mHost->getPoint(x, y);
            OceanBowlPoint* pPoint = mHost->getPoint(x + 1, y);
            GXPosition3f32(pPoint->mVertexPosition.x, pPoint->mVertexPosition.y, pPoint->mVertexPosition.z);
            GXColor4u8(0xFF, 0xFF, 0xFF, mHost->getPoint(x + 1, y)->mAlpha);
            GXTexCoord2s16(zero, zero);

            GXPosition3f32(pPoint2->mVertexPosition.x, pPoint2->mVertexPosition.y, pPoint2->mVertexPosition.z);
            GXColor4u8(0xFF, 0xFF, 0xFF, mHost->getPoint(x, y)->mAlpha);
            GXTexCoord2s16(one, one);

            zero += 2;
            one += 2;
        }
#ifdef TARGET_PC
        if (strips.original) strips.Verify(*mHost, x);
#endif
        GXEnd();
    }
#ifdef TARGET_PC
    strips.Report();
#endif
}

#ifdef TARGET_PC
void OceanBowlBloomDrawer::rehearse() const {
    mHost->loadMaterialBloom();
    u16 zero = 0;
    u16 one = 1;
    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, 50);
    for (s32 y = 0; y < 25; y++) {
        OceanBowlPoint* pPoint = mHost->getPoint(1, y);
        OceanBowlPoint* pPoint2 = mHost->getPoint(0, y);
        GXPosition3f32(pPoint->mVertexPosition.x, pPoint->mVertexPosition.y, pPoint->mVertexPosition.z);
        GXColor4u8(0xFF, 0xFF, 0xFF, pPoint->mAlpha);
        GXTexCoord2s16(zero, zero);
        GXPosition3f32(pPoint2->mVertexPosition.x, pPoint2->mVertexPosition.y, pPoint2->mVertexPosition.z);
        GXColor4u8(0xFF, 0xFF, 0xFF, pPoint2->mAlpha);
        GXTexCoord2s16(one, one);
        zero += 2;
        one += 2;
    }
    GXEnd();
}
#endif
