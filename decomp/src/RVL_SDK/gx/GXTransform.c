#include "revolution/gx/GXEnum.h"
#include "revolution/gx.h"
#include "revolution/gx/GXRegs.h"
#include "revolution/gx/GXTypes.h"
#include "revolution/mtx.h"
#define PORT_GXCAP_HOOKS 1  // (GX capture: the hook in each entry point, port/gx_capture.h)
#include "port/gx_capture.h"

#pragma optimizewithasm off

void GXProject(f32 x, f32 y, f32 z, const f32 mtx[3][4], const f32* pm, const f32* vp, f32* sx, f32* sy, f32* sz) {
    Vec peye;
    f32 xc, yc, zc, wc;

    peye.x = mtx[0][0] * x + mtx[0][1] * y + mtx[0][2] * z + mtx[0][3];
    peye.y = mtx[1][0] * x + mtx[1][1] * y + mtx[1][2] * z + mtx[1][3];
    peye.z = mtx[2][0] * x + mtx[2][1] * y + mtx[2][2] * z + mtx[2][3];

    if (pm[0] == (f32)GX_PERSPECTIVE) {
        xc = peye.x * pm[1] + peye.z * pm[2];
        yc = peye.y * pm[3] + peye.z * pm[4];
        zc = peye.z * pm[5] + pm[6];
        wc = 1.0f / -peye.z;
    } else {
        xc = peye.x * pm[1] + pm[2];
        yc = peye.y * pm[3] + pm[4];
        zc = peye.z * pm[5] + pm[6];
        wc = 1.0f;
    }

    *sx = xc * vp[2] / 2 * wc + vp[0] + vp[2] / 2;
    *sy = -yc * vp[3] / 2 * wc + vp[1] + vp[3] / 2;
    *sz = zc * (vp[5] - vp[4]) * wc + vp[5];
}

// clang-format off

#ifdef __MWERKS__
static void WriteProjPS(const register f32 proj[6], register volatile void* dest)
{
    register f32 p01, p23, p45;

    asm {
        psq_l p01, 0(proj),  0, 0
        psq_l p23, 8(proj),  0, 0
        psq_l p45, 16(proj), 0, 0
        psq_st p01, 0(dest), 0, 0
        psq_st p23, 0(dest), 0, 0
        psq_st p45, 0(dest), 0, 0
    }
}

static void Copy6Floats(const register f32 src[6], register f32 dst[6]) {
    register f32 ps_0, ps_1, ps_2;

    asm {
        psq_l  ps_0,  0(src), 0, 0
        psq_l  ps_1,  8(src), 0, 0
        psq_l  ps_2, 16(src), 0, 0
        psq_st ps_0,  0(dst), 0, 0
        psq_st ps_1,  8(dst), 0, 0
        psq_st ps_2, 16(dst), 0, 0
    }
}

// clang-format on

#else
static void WriteProjPS(const f32 proj[6], volatile void* dest) {
    int i;
    (void)dest;
    for (i = 0; i < 6; i++) {
        GX_WRITE_F32(proj[i]);
    }
}

static void Copy6Floats(const f32 src[6], f32 dst[6]) {
    int i;
    for (i = 0; i < 6; i++) {
        dst[i] = src[i];
    }
}
#endif

void __GXSetProjection(void) {
    volatile void* wgpipe = (volatile void*)0xCC008000;
#if defined(TARGET_PC)
    if (__PortGXNativeXfLive) {
        u32 w[7];
        memcpy(w, gx->projMtx, 6 * sizeof(u32));
        w[6] = (u32)gx->projType;
        __PortGXFifo_xf_words(0x1020u, w, 7u);
        return;
    }
#endif
    GX_WRITE_U8(0x10);
    GX_WRITE_U32(0x61020);
    WriteProjPS(gx->projMtx, wgpipe);
    GX_WRITE_XF_MEM_U32(0x1026, gx->projType);
}

void GXSetProjection(const f32 mtx[4][4], GXProjectionType type) {
    PORT_GXCAP(GXSetProjection, (mtx, type));
    gx->projType = type;
    gx->projMtx[0] = mtx[0][0];
    gx->projMtx[2] = mtx[1][1];
    gx->projMtx[4] = mtx[2][2];
    gx->projMtx[5] = mtx[2][3];

    if (type == GX_ORTHOGRAPHIC) {
        gx->projMtx[1] = mtx[0][3];
        gx->projMtx[3] = mtx[1][3];
    } else {
        gx->projMtx[1] = mtx[0][2];
        gx->projMtx[3] = mtx[1][2];
    }

    gx->dirtyState |= 0x8000000;
}

void GXSetProjectionv(const f32* ptr) {
    PORT_GXCAP(GXSetProjectionv, (ptr));
    gx->projType = (ptr[0] == 0.0f ? GX_PERSPECTIVE : GX_ORTHOGRAPHIC);
    Copy6Floats(&ptr[1], gx->projMtx);
    gx->dirtyState |= 0x8000000;
}

void GXGetProjectionv(f32* ptr) {
    PORT_GXCAP(GXGetProjectionv, (ptr));
    ptr[0] = gx->projType ? 1.0f : 0.0f;
    Copy6Floats(gx->projMtx, &ptr[1]);
}

// clang-format off

#ifdef __MWERKS__
static void  WriteMTXPS3x3from3x4(register void* mtx, register volatile void* dest) {
    register f32 a00_a01, a02_a03, a10_a11;
    register f32 a12_a13, a20_a21, a22_a23;
    asm {
        psq_l   a00_a01, 0(mtx), 0, 0    
        lfs     a02_a03, 8(mtx)
        psq_l   a10_a11, 16(mtx), 0, 0    
        lfs     a12_a13, 24(mtx)
        psq_l   a20_a21, 32(mtx), 0, 0    
        lfs     a22_a23, 40(mtx)
        psq_st  a00_a01, 0(dest), 0, 0    
        stfs    a02_a03, 0(dest)
        psq_st  a10_a11, 0(dest), 0, 0    
        stfs    a12_a13, 0(dest)
        psq_st  a20_a21, 0(dest), 0, 0    
        stfs    a22_a23, 0(dest)
    }
}

static void WriteMTXPS4x3(const register f32 src[3][4], register volatile void* dst) {
    register f32 ps_0, ps_1, ps_2, ps_3, ps_4, ps_5;

    // clang-format off
    asm {
        psq_l  ps_0,  0(src), 0, 0
        psq_l  ps_1,  8(src), 0, 0
        psq_l  ps_2, 16(src), 0, 0
        psq_l  ps_3, 24(src), 0, 0
        psq_l  ps_4, 32(src), 0, 0
        psq_l  ps_5, 40(src), 0, 0

        psq_st ps_0, 0(dst),  0, 0
        psq_st ps_1, 0(dst),  0, 0
        psq_st ps_2, 0(dst),  0, 0
        psq_st ps_3, 0(dst),  0, 0
        psq_st ps_4, 0(dst),  0, 0
        psq_st ps_5, 0(dst),  0, 0
    }
    // clang-format on
}

static void WriteMTXPS4x2(const register f32 mtx[3][4], register volatile void* dest) {
    register f32 a00_a01, a02_a03;
    register f32 a10_a11, a12_a13;

    asm
    {
        psq_l   a00_a01, 0(mtx), 0, 0
        psq_l   a02_a03, 8(mtx), 0, 0
        psq_l   a10_a11, 16(mtx), 0, 0
        psq_l   a12_a13, 24(mtx), 0, 0

        psq_st  a00_a01, 0(dest), 0, 0
        psq_st  a02_a03, 0(dest), 0, 0
        psq_st  a10_a11, 0(dest), 0, 0
        psq_st  a12_a13, 0(dest), 0, 0
    }
}

// clang-format on

#else
static void WriteMTXPS3x3from3x4(void* mtx, volatile void* dest) {
    const f32(*m)[4] = (const f32(*)[4])mtx;
    int r;
    (void)dest;
    for (r = 0; r < 3; r++) {
        GX_WRITE_F32(m[r][0]);
        GX_WRITE_F32(m[r][1]);
        GX_WRITE_F32(m[r][2]);
    }
}

static void WriteMTXPS4x3(const f32 src[3][4], volatile void* dst) {
    int r, c;
    (void)dst;
#if defined(TARGET_PC) && defined(__ARM_NEON)
    if (__PortGXFifoXfBurst12(&src[0][0])) return;
#endif
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 4; c++) {
            GX_WRITE_F32(src[r][c]);
        }
    }
}

static void WriteMTXPS4x2(const f32 mtx[3][4], volatile void* dest) {
    int r, c;
    (void)dest;
    for (r = 0; r < 2; r++) {
        for (c = 0; c < 4; c++) {
            GX_WRITE_F32(mtx[r][c]);
        }
    }
}
#endif

void GXLoadPosMtxImm(const f32 mtx[3][4], u32 id) {
    PORT_GXCAP(GXLoadPosMtxImm, (mtx, id));
    u32 reg, addr;

    addr = id << 2;
    reg = CP_XF_LOADREGS(addr, 11);
#if defined(TARGET_PC)
    if (__PortGXFx) {  // (GXV_FXMERGE: gathered with the particle loop's other calls, GXDisplayList.c)
        __PortGXFxXF(reg, &mtx[0][0], 12);
        return;
    }
    if (__PortGXNativeXfLive) {
        __PortGXFifo_xf_f32(reg, &mtx[0][0], 12, 0);
        return;
    }
#endif
    GX_WRITE_U8(CP_OPCODE(0, CP_CMD_XF_LOADREGS));
    GX_WRITE_U32(reg);
    WriteMTXPS4x3(mtx, (volatile void*)GX_FIFO_ADDR);
}

void GXLoadNrmMtxImm(const f32 mtx[3][4], u32 id) {
    PORT_GXCAP(GXLoadNrmMtxImm, (mtx, id));
    u32 reg, addr;

    addr = 0x400 + (id * 3);
    reg = CP_XF_LOADREGS(addr, 3 * 3 - 1);

#if defined(TARGET_PC)
    if (__PortGXNativeXfLive) {
        __PortGXFifo_xf_f32(reg, &mtx[0][0], 9, 1);
        return;
    }
    {
        // GXV_FIFO_BATCH (port/gx_fifo.h): the header and the nine words as one batched command, the same bytes.
        u8* p;
        if (__PortGXFifoRoom(&p, 5 + 36)) {
            int r, c;
            p = __PortGXPut_u8(p, CP_OPCODE(0, CP_CMD_XF_LOADREGS));
            p = __PortGXPut_u32(p, reg);
            for (r = 0; r < 3; r++) {
                for (c = 0; c < 3; c++) {
                    p = __PortGXPut_f32(p, mtx[r][c]);
                }
            }
            __PortGXFifoCommit(p);
            return;
        }
    }
#endif
    GX_WRITE_U8(CP_OPCODE(0, CP_CMD_XF_LOADREGS));
    GX_WRITE_U32(reg);

    WriteMTXPS3x3from3x4((void*)mtx, (volatile void*)0xCC008000);
}

void GXSetCurrentMtx(u32 id) {
    PORT_GXCAP(GXSetCurrentMtx, (id));
    SC_CP_MATIDX_REG_A_SET_POSIDX(gx->matIdxA, id);
    gx->dirtyState |= 0x04000000;
}

void GXLoadTexMtxImm(const f32 mtx[3][4], u32 id, GXTexMtxType type) {
    PORT_GXCAP(GXLoadTexMtxImm, (mtx, id, type));
    u32 reg;
    u32 addr;
    u32 count;

    if (id >= GX_PTTEXMTX0) {
        addr = 0x0500 + ((id - GX_PTTEXMTX0) << 2);
    } else {
        addr = 0 + (id << 2);
    }
    count = (u32)((type == GX_MTX2x4) ? (2 * 4) : (3 * 4));
    reg = CP_XF_LOADREGS(addr, count - 1);

#if defined(TARGET_PC)
    if (__PortGXFx) {  // (GXV_FXMERGE: gathered, as GXLoadPosMtxImm)
        __PortGXFxXF(reg, &mtx[0][0], count);
        return;
    }
    if (__PortGXNativeXfLive) {
        __PortGXFifo_xf_f32(reg, &mtx[0][0], count, 0);
        return;
    }
#endif
    GX_WRITE_U8(CP_OPCODE(0, CP_CMD_XF_LOADREGS));
    GX_WRITE_U32(reg);

    if (type == GX_MTX3x4) {
        WriteMTXPS4x3(mtx, (volatile void*)GX_FIFO_ADDR);
    } else {
        WriteMTXPS4x2(mtx, (volatile void*)GX_FIFO_ADDR);
    }
}

void GXLoadTexMtxIndx(u16 mtx_indx, u32 id, GXTexMtxType type) {
    PORT_GXCAP(GXLoadTexMtxIndx, (mtx_indx, id, type));
    u32 offset;
    u32 count;
    u32 reg;

    if (id >= GX_PTTEXMTX0) {
        offset = 0x0500 + ((id - GX_PTTEXMTX0) << 2);
    } else {
        offset = 0 + (id << 2);
    }
    count = (u32)((type == GX_MTX2x4) ? (2 * 4) : (3 * 4));
    reg = 0;
    SC_CP_XF_LOADINDEX_SET_ADDR(reg, offset);
    SC_CP_XF_LOADINDEX_SET_CNT(reg, (count - 1));
    SC_CP_XF_LOADINDEX_SET_IDX(reg, mtx_indx);

    GX_WRITE_U8(CP_OPCODE(0, CP_CMD_XF_IDXLDREG_C));
    GX_WRITE_U32(reg);
}

void __GXSetViewport(void) {
    f32 sx, sy, sz, ox, oy, oz, zmin, zmax;
    u32 reg;

    sx = gx->vpWd / 2.0f;
    sy = -gx->vpHt / 2.0f;
    ox = gx->vpLeft + (gx->vpWd / 2.0f) + 342.0f;
    oy = gx->vpTop + (gx->vpHt / 2.0f) + 342.0f;

    zmin = gx->vpNearz * gx->zScale;
    zmax = gx->vpFarz * gx->zScale;

    sz = (zmax - zmin);
    oz = zmax + gx->zOffset;

#if defined(TARGET_PC)
    if (__PortGXNativeXfLive) {
        f32 vp[6];
        vp[0] = sx;
        vp[1] = sy;
        vp[2] = sz;
        vp[3] = ox;
        vp[4] = oy;
        vp[5] = oz;
        __PortGXFifo_xf_words(0x101Au, vp, 6u);
        return;
    }
#endif
    reg = CP_XF_LOADREGS(0x101A, 5);
    GX_WRITE_U8(CP_OPCODE(0, 2));
    GX_WRITE_U32(reg);
    GX_WRITE_XF_MEM_F32(XF_SCALEX + 0, sx);
    GX_WRITE_XF_MEM_F32(XF_SCALEX + 1, sy);
    GX_WRITE_XF_MEM_F32(XF_SCALEX + 2, sz);
    GX_WRITE_XF_MEM_F32(XF_SCALEX + 3, ox);
    GX_WRITE_XF_MEM_F32(XF_SCALEX + 4, oy);
    GX_WRITE_XF_MEM_F32(XF_SCALEX + 5, oz);
}

void GXSetViewportJitter(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz, u32 field) {
    PORT_GXCAP(GXSetViewportJitter, (left, top, wd, ht, nearz, farz, field));
    if (field == 0) {
        top -= 0.5f;
    }

    gx->vpLeft = left;
    gx->vpTop = top;
    gx->vpWd = wd;
    gx->vpHt = ht;
    gx->vpNearz = nearz;
    gx->vpFarz = farz;

    gx->dirtyState |= 0x10000000;
}

void GXSetViewport(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz) {
    PORT_GXCAP(GXSetViewport, (left, top, wd, ht, nearz, farz));
    GXSetViewportJitter(left, top, wd, ht, nearz, farz, 1);
}

void GXGetViewportv(f32* vp) {
    PORT_GXCAP(GXGetViewportv, (vp));
    Copy6Floats(&(gx->vpLeft), vp);
}

void GXSetZScaleOffset(f32 scale, f32 offset) {
    PORT_GXCAP(GXSetZScaleOffset, (scale, offset));
    f32 sz, oz;

    oz = offset * (f32)0x00FFFFFF;
    gx->zOffset = oz;

    sz = scale * (f32)0xffffff + 1.0F;
    gx->zScale = sz;
    gx->dirtyState |= 0x10000000;
}

void GXSetScissor(u32 left, u32 top, u32 wd, u32 ht) {
    PORT_GXCAP(GXSetScissor, (left, top, wd, ht));
    u32 tp, lf, bm, rt;
    tp = top + (u32)342.0f;
    lf = left + (u32)342.0f;
    bm = tp + ht - 1;
    rt = lf + wd - 1;

    SC_SU_SCIS0_SET_SY0(gx->suScis0, tp);
    SC_SU_SCIS0_SET_SX0(gx->suScis0, lf);

    SC_SU_SCIS1_SET_SY1(gx->suScis1, bm);
    SC_SU_SCIS1_SET_SX1(gx->suScis1, rt);

    GX_WRITE_RA_REG(gx->suScis0);
    GX_WRITE_RA_REG(gx->suScis1);
    gx->bpSentNot = GX_FALSE;
}

void GXGetScissor(u32* left, u32* top, u32* wd, u32* ht) {
    PORT_GXCAP(GXGetScissor, (left, top, wd, ht));
    u32 tp, lf, bm, rt;

    tp = SU_SCIS0_GET_SY0(gx->suScis0);
    lf = SU_SCIS0_GET_SX0(gx->suScis0);

    bm = SU_SCIS1_GET_SY1(gx->suScis1);
    rt = SU_SCIS1_GET_SX1(gx->suScis1);

    *left = lf - (u32)342.0f;
    *top = tp - (u32)342.0f;
    *wd = rt - lf + 1;
    *ht = bm - tp + 1;
}

void GXSetScissorBoxOffset(s32 x_off, s32 y_off) {
    PORT_GXCAP(GXSetScissorBoxOffset, (x_off, y_off));
    u32 reg = 0;
    u32 hx, hy;

    hx = (u32)(x_off + (u32)342.0f) >> 1;
    hy = (u32)(y_off + (u32)342.0f) >> 1;

    SC_PE_QUAD_OFFSET_SET_X(reg, hx);
    SC_PE_QUAD_OFFSET_SET_Y(reg, hy);
    SC_PE_QUAD_OFFSET_SET_RID(reg, PE_QUAD_OFFSET_ID);

    GX_WRITE_RA_REG(reg);
    __GXData->bpSentNot = GX_FALSE;
}

void GXSetClipMode(GXClipMode mode) {
    PORT_GXCAP(GXSetClipMode, (mode));
    GX_WRITE_XF_REG(0x1005, mode, 0);
    __GXData->bpSentNot = GX_TRUE;
}

void __GXSetMatrixIndex(GXAttr matIdxAttr) {
    if (matIdxAttr < GX_VA_TEX4MTXIDX) {
        GX_WRITE_CP_STRM_REG(3, 0, gx->matIdxA);
        GX_WRITE_XF_REG(0x1018, gx->matIdxA, 0);
    } else {
        GX_WRITE_CP_STRM_REG(4, 0, gx->matIdxB);
        GX_WRITE_XF_REG(0x1019, gx->matIdxB, 0);
    }

    gx->bpSentNot = GX_TRUE;
}

#pragma optimizewithasm reset
