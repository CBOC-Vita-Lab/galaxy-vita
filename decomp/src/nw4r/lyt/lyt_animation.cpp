#include <revolution.h>

#include "nw4r/lyt/common.h"
#include "nw4r/lyt/pane.h"
#include "nw4r/lyt/group.h"
#include "nw4r/lyt/material.h"
#include "nw4r/lyt/animation.h"
#include "nw4r/lyt/layout.h"
#include "nw4r/lyt/resourceAccessor.h"
#include <new>
#ifdef TARGET_PC
#include "port/diagnostics.h"
#include "port/hot_knob.h"
#include <cstdlib>
#include <cstring>
#endif

const f32 R_SAME_TOLERANCE = 1.0e-5F;
const f32 R_FRAME_TOLERANCE = 0.001F;

namespace nw4r {
    namespace lyt {

        namespace {

            inline bool RIsSame(const f32 a, const f32 b, const f32 tolerance = R_SAME_TOLERANCE) {
                f32 c = a - b;
                return (-tolerance < c && c < tolerance);
            }

            u16 GetStepCurveValue(f32 frame, const res::StepKey* keyArray, u32 keySize) {
                if (keySize == 1 || frame <= keyArray[0].frame) {
                    return keyArray[0].value;
                } else if (frame >= keyArray[keySize - 1].frame) {
                    return keyArray[keySize - 1].value;
                }

                int ikeyL = 0;
                int ikeyR = (int)keySize - 1;
                while (ikeyL != ikeyR - 1 && ikeyL != ikeyR) {
                    int ikeyCenter = (ikeyL + ikeyR) / 2;
                    const res::StepKey& centerKey = keyArray[ikeyCenter];
                    if (frame < centerKey.frame) {
                        ikeyR = ikeyCenter;
                    } else {
                        ikeyL = ikeyCenter;
                    }
                }

                if (RIsSame(frame, keyArray[ikeyR].frame, R_FRAME_TOLERANCE)) {
                    return keyArray[ikeyR].value;
                } else {
                    return keyArray[ikeyL].value;
                }
            }

            f32 GetHermiteCurveValue(f32 frame, const res::HermiteKey* keyArray, u32 keySize) {
                if (keySize == 1 || frame <= keyArray[0].frame) {
                    return keyArray[0].value;
                } else if (frame >= keyArray[keySize - 1].frame) {
                    return keyArray[keySize - 1].value;
                }

                int ikeyL = 0;
                int ikeyR = (int)keySize - 1;
                while (ikeyL != ikeyR - 1 && ikeyL != ikeyR) {
                    int ikeyCenter = (ikeyL + ikeyR) / 2;
                    if (frame <= keyArray[ikeyCenter].frame) {
                        ikeyR = ikeyCenter;
                    } else {
                        ikeyL = ikeyCenter;
                    }
                }

                const res::HermiteKey& key0 = keyArray[ikeyL];
                const res::HermiteKey& key1 = keyArray[ikeyR];
                if (RIsSame(frame, key1.frame, R_FRAME_TOLERANCE)) {
                    if (ikeyR < keySize - 1 && key1.frame == keyArray[ikeyR + 1].frame) {
                        return keyArray[ikeyR + 1].value;
                    } else {
                        return key1.value;
                    }
                }
                f32 t1 = frame - key0.frame;
                f32 t2 = 1.0F / (key1.frame - key0.frame);
                f32 v0 = key0.value;
                f32 v1 = key1.value;
                f32 s0 = key0.slope;
                f32 s1 = key1.slope;

                f32 t1t1t2 = t1 * t1 * t2;
                f32 t1t1t2t2 = t1t1t2 * t2;
                f32 t1t1t1t2t2 = t1 * t1t1t2t2;
                f32 t1t1t1t2t2t2 = t1t1t1t2t2 * t2;

                return v0 * (2.0F * t1t1t1t2t2t2 - 3.0F * t1t1t2t2 + 1.0F) + v1 * (-2.0F * t1t1t1t2t2t2 + 3.0F * t1t1t2t2) +
                       s0 * (t1t1t1t2t2 - 2.0F * t1t1t2 + t1) + s1 * (t1t1t1t2t2 - t1t1t2);
            }

            void AnimatePaneSRT(Pane* pPane, const res::AnimationInfo* pAnimInfo, const u32* animTargetOffsets, f32 frame) {
                for (int i = 0; i < pAnimInfo->num; ++i) {
                    const res::AnimationTarget* pAnimTarget = detail::ConvertOffsToPtr< res::AnimationTarget >(pAnimInfo, animTargetOffsets[i]);

                    const res::HermiteKey* keys = detail::ConvertOffsToPtr< res::HermiteKey >(pAnimTarget, pAnimTarget->keysOffset);
                    pPane->SetSRTElement(pAnimTarget->target, GetHermiteCurveValue(frame, keys, pAnimTarget->keyNum));
                }
            }

            void AnimateVisibility(Pane* pPane, const res::AnimationInfo* pAnimInfo, const u32* animTargetOffsets, f32 frame) {
                for (int i = 0; i < pAnimInfo->num; ++i) {
                    const res::AnimationTarget* pAnimTarget = detail::ConvertOffsToPtr< res::AnimationTarget >(pAnimInfo, animTargetOffsets[i]);

                    const res::StepKey* keys = detail::ConvertOffsToPtr< res::StepKey >(pAnimTarget, pAnimTarget->keysOffset);
                    pPane->SetVisible(0 != GetStepCurveValue(frame, keys, pAnimTarget->keyNum));
                }
            }

            void AnimateVertexColor(Pane* pPane, const res::AnimationInfo* pAnimInfo, const u32* animTargetOffsets, f32 frame) {
                for (int i = 0; i < pAnimInfo->num; ++i) {
                    const res::AnimationTarget* pAnimTarget = detail::ConvertOffsToPtr< res::AnimationTarget >(pAnimInfo, animTargetOffsets[i]);

                    const res::HermiteKey* keys = detail::ConvertOffsToPtr< res::HermiteKey >(pAnimTarget, pAnimTarget->keysOffset);
                    f32 value = GetHermiteCurveValue(frame, keys, pAnimTarget->keyNum);
                    value += 0.5f;
                    u8 u8Val;
                    OSf32tou8(&value, &u8Val);
                    pPane->SetColorElement(pAnimTarget->target, u8Val);
                }
            }

            void AnimateMaterialColor(Material* pMaterial, const res::AnimationInfo* pAnimInfo, const u32* animTargetOffsets, f32 frame) {
                using namespace nw4r;

                for (int i = 0; i < pAnimInfo->num; ++i) {
                    const res::AnimationTarget* pAnimTarget = detail::ConvertOffsToPtr< res::AnimationTarget >(pAnimInfo, animTargetOffsets[i]);

                    const res::HermiteKey* keys = detail::ConvertOffsToPtr< res::HermiteKey >(pAnimTarget, pAnimTarget->keysOffset);
                    f32 value = GetHermiteCurveValue(frame, keys, pAnimTarget->keyNum);
                    value += 0.5f;
                    s16 s16Val;
                    OSf32tos16(&value, &s16Val);

                    s16Val = ut::Min(ut::Max(s16Val, s16(-1024)), s16(1023));
                    pMaterial->SetColorElement(pAnimTarget->target, s16Val);
                }
            }

            void AnimateTextureSRT(Material* pMaterial, const res::AnimationInfo* pAnimInfo, const u32* animTargetOffsets, f32 frame) {
                for (int i = 0; i < pAnimInfo->num; ++i) {
                    const res::AnimationTarget* pAnimTarget = detail::ConvertOffsToPtr< res::AnimationTarget >(pAnimInfo, animTargetOffsets[i]);

                    if (pAnimTarget->id < pMaterial->GetTexSRTCap()) {
                        const res::HermiteKey* keys = detail::ConvertOffsToPtr< res::HermiteKey >(pAnimTarget, pAnimTarget->keysOffset);
                        pMaterial->SetTexSRTElement(pAnimTarget->id, pAnimTarget->target, GetHermiteCurveValue(frame, keys, pAnimTarget->keyNum));
                    }
                }
            }

            void AnimateTexturePattern(Material* pMaterial, const res::AnimationInfo* pAnimInfo, const u32* animTargetOffsets, f32 frame,
                                       void** tpls) {
                for (int j = 0; j < pAnimInfo->num; ++j) {
                    const res::AnimationTarget* pAnimTarget = detail::ConvertOffsToPtr< res::AnimationTarget >(pAnimInfo, animTargetOffsets[j]);

                    if (pAnimTarget->id < pMaterial->GetTextureNum()) {
                        const res::StepKey* keys = detail::ConvertOffsToPtr< res::StepKey >(pAnimTarget, pAnimTarget->keysOffset);
                        const u16 fileIdx = GetStepCurveValue(frame, keys, pAnimTarget->keyNum);

                        if (tpls[fileIdx]) {
                            pMaterial->GetTexturePtr(pAnimTarget->id)->ReplaceImage(static_cast< TPLPalettePtr >(tpls[fileIdx]));
                        }
                    }
                }
            }

            void AnimateIndTexSRT(Material* pMaterial, const res::AnimationInfo* pAnimInfo, const u32* animTargetOffsets, f32 frame) {
                for (int i = 0; i < pAnimInfo->num; ++i) {
                    const res::AnimationTarget* pAnimTarget = detail::ConvertOffsToPtr< res::AnimationTarget >(pAnimInfo, animTargetOffsets[i]);

                    if (pAnimTarget->id < pMaterial->GetIndTexSRTCap()) {
                        const res::HermiteKey* keys = detail::ConvertOffsToPtr< res::HermiteKey >(pAnimTarget, pAnimTarget->keysOffset);
                        pMaterial->SetIndTexSRTElement(pAnimTarget->id, pAnimTarget->target, GetHermiteCurveValue(frame, keys, pAnimTarget->keyNum));
                    }
                }
            }

            inline bool IsBindAnimation(Pane* pPane, AnimTransform* pAnimTrans) {
#if 1

                (void)pPane;
                (void)pAnimTrans;

#else

                if (pPane->FindAnimationLinkSelf(pAnimTrans)) {
                    return true;
                }

#endif

                return false;
            }

            inline bool IsBindAnimation(Material* pMaterial, AnimTransform* pAnimTrans) {
#if 1

                (void)pMaterial;
                (void)pAnimTrans;

#else

                if (pMaterial->FindAnimationLink(pAnimTrans)) {
                    return true;
                }

#endif

                return false;
            }

        }

#ifdef TARGET_PC
// GXV_HUDRETAIN (hudretain, 11 Dec; default 0; 1 = on; 2 = verify). The HUD's layouts run every pane's animation links every turn:
// per link, three levels of offsets into the animation resource (content, info, target), a key search and a Hermite interpolation per
// target, then the stores into the pane or material. Most of the HUD stands still between events, and a stopped animation (or a
// layout whose animation is paused or finished) stands at the same frame turn after turn.
// What a link writes is a pure function of (the resource block, the link's index, the transform's frame, and for a material the
// texture-SRT and indirect-SRT capacities that gate two kinds of write). So a link that has stood at one frame bit pattern for two
// evaluations in a row keeps the list of its writes (PortOp: the setter, the target element, the value, in the order the original
// loops make them) and from then on makes exactly those stores, by the same setters, with no resource walk. The writes are the same
// calls with the same values, so every field ends as it would have: also when the game changed a field between turns (the stores are
// repeated, not skipped). A link that has not stood still twice in a row pays one compare and a store of the frame bits (a running
// animation). A link with a texture-pattern curve (ReplaceImage: a texture change with side effects) or more than six writes
// is marked never-cached and always runs the original. Enabled link arrays append bounded slots after the whole link array; the
// history is dropped when a link is bound anew (AnimationLink::Set), and the transform's resource pointer is part of the key.
// 2: every link also runs the original, and the list it would replay is rebuilt and compared with the stored one (a difference is
// logged: "hudretain: ... differed", and the stored list is dropped).
        namespace detail {
            namespace {
                enum { OP_SRT, OP_VIS, OP_VCOL, OP_MCOL, OP_TSRT, OP_ISRT };
                struct PortOp {
                    u8 kind;
                    u8 id;
                    u8 target;
                    u8 pad;
                    u32 v;
                };
                const int kPortOpMax = 6;
                struct PortOpSlot {
                    u32 key;
                    PortOp ops[kPortOpMax];
                };
                static_assert(alignof(AnimationLink) >= alignof(PortOpSlot), "unaligned animation storage");
                u32 sHrReplayed = 0, sHrEvaluated = 0, sHrNever = 0, sHrChecked = 0, sHrBad = 0, sHrCalls = 0;

                inline u32 F2U(f32 f) {
                    u32 u;
                    memcpy(&u, &f, 4);
                    return u;
                }
                inline f32 U2F(u32 u) {
                    f32 f;
                    memcpy(&f, &u, 4);
                    return f;
                }

                // The writes of AnimTransformBasic::Animate(idx, pane/material) at `frame`, in order; -1: not replayable.
                int PortBuildOps(const res::AnimationBlock* pRes, u32 idx, f32 frame, bool isPane, u32 texSrtCap, u32 indSrtCap, u32 texNum, PortOp* out) {
                    int n = 0;
                    const u32 animContOffsets = ConvertOffsToPtr< u32 >(pRes, pRes->animContOffsetsOffset)[idx];
                    const res::AnimationContent* pAnimCont = ConvertOffsToPtr< res::AnimationContent >(pRes, animContOffsets);
                    const u32* animInfoOffsets = ConvertOffsToPtr< u32 >(pAnimCont, sizeof(*pAnimCont));
                    for (int i = 0; i < pAnimCont->num; ++i) {
                        const res::AnimationInfo* pAnimInfo = ConvertOffsToPtr< res::AnimationInfo >(pAnimCont, animInfoOffsets[i]);
                        const u32* animTargetOffsets = ConvertOffsToPtr< u32 >(pAnimInfo, sizeof(*pAnimInfo));
                        const u32 kind = pAnimInfo->kind;
                        if (isPane ? (kind != res::ANIMATIONTYPE_RLPA && kind != res::ANIMATIONTYPE_RLVI && kind != res::ANIMATIONTYPE_RLVC)
                                   : (kind != res::ANIMATIONTYPE_RLMC && kind != res::ANIMATIONTYPE_RLTS && kind != res::ANIMATIONTYPE_RLTP &&
                                      kind != res::ANIMATIONTYPE_RLIM)) {
                            continue;  // (the original's switch does nothing for it)
                        }
                        if (kind == res::ANIMATIONTYPE_RLTP) {
                            return -1;
                        }
                        for (int j = 0; j < pAnimInfo->num; ++j) {
                            const res::AnimationTarget* t = ConvertOffsToPtr< res::AnimationTarget >(pAnimInfo, animTargetOffsets[j]);
                            if (kind == res::ANIMATIONTYPE_RLTS && !(t->id < texSrtCap)) {
                                continue;
                            }
                            if (kind == res::ANIMATIONTYPE_RLIM && !(t->id < indSrtCap)) {
                                continue;
                            }
                            if (n >= kPortOpMax) {
                                return -1;
                            }
                            PortOp& op = out[n++];
                            op.id = t->id;
                            op.target = t->target;
                            op.pad = 0;
                            if (kind == res::ANIMATIONTYPE_RLVI) {
                                const res::StepKey* keys = ConvertOffsToPtr< res::StepKey >(t, t->keysOffset);
                                op.kind = OP_VIS;
                                op.v = 0 != GetStepCurveValue(frame, keys, t->keyNum);
                                continue;
                            }
                            const res::HermiteKey* keys = ConvertOffsToPtr< res::HermiteKey >(t, t->keysOffset);
                            f32 value = GetHermiteCurveValue(frame, keys, t->keyNum);
                            if (kind == res::ANIMATIONTYPE_RLPA) {
                                op.kind = OP_SRT;
                                op.v = F2U(value);
                            } else if (kind == res::ANIMATIONTYPE_RLVC) {
                                value += 0.5f;
                                u8 u8Val;
                                OSf32tou8(&value, &u8Val);
                                op.kind = OP_VCOL;
                                op.v = u8Val;
                            } else if (kind == res::ANIMATIONTYPE_RLMC) {
                                value += 0.5f;
                                s16 s16Val;
                                OSf32tos16(&value, &s16Val);
                                s16Val = ut::Min(ut::Max(s16Val, s16(-1024)), s16(1023));
                                op.kind = OP_MCOL;
                                op.v = static_cast< u16 >(s16Val);
                            } else if (kind == res::ANIMATIONTYPE_RLTS) {
                                op.kind = OP_TSRT;
                                op.v = F2U(value);
                            } else {
                                op.kind = OP_ISRT;
                                op.v = F2U(value);
                            }
                        }
                    }
                    (void)texNum;
                    return n;
                }

                inline void PortApply(const PortOp* ops, int n, Pane* p) {
                    for (int i = 0; i < n; i++) {
                        const PortOp& op = ops[i];
                        if (op.kind == OP_SRT) {
                            p->SetSRTElement(op.target, U2F(op.v));
                        } else if (op.kind == OP_VIS) {
                            p->SetVisible(op.v != 0);
                        } else {
                            p->SetColorElement(op.target, static_cast< u8 >(op.v));
                        }
                    }
                }

                inline void PortApply(const PortOp* ops, int n, Material* m) {
                    for (int i = 0; i < n; i++) {
                        const PortOp& op = ops[i];
                        if (op.kind == OP_MCOL) {
                            m->SetColorElement(op.target, static_cast< s16 >(static_cast< u16 >(op.v)));
                        } else if (op.kind == OP_TSRT) {
                            m->SetTexSRTElement(op.id, op.target, U2F(op.v));
                        } else {
                            m->SetIndTexSRTElement(op.id, op.target, U2F(op.v));
                        }
                    }
                }

                inline void PortCaps(Pane*, u32& t, u32& ind, u32& tex) {
                    t = ind = tex = 0;
                }
                inline void PortCaps(Material* m, u32& t, u32& ind, u32& tex) {
                    t = m->GetTexSRTCap();
                    ind = m->GetIndTexSRTCap();
                    tex = m->GetTextureNum();
                }

                void PortLog(int mode) {
                    port_log_summary(
                        "hudretain: anim links: %u replayed, %u evaluated, %u never cached of the last 262144 (GXV_HUDRETAIN=%d); verify: %u checked, %u differed since the start",
                        sHrReplayed, sHrEvaluated, sHrNever, mode, sHrChecked, sHrBad);
                    sHrReplayed = sHrEvaluated = sHrNever = 0;
                }

                template < typename T >
                inline void PortAnimateLinkT(AnimationLink* pLink, T* pTarget, bool isPane, int mode) {
                    AnimTransform* const pTrans = pLink->GetAnimTransform();
                    PortOpSlot* const slot = static_cast< PortOpSlot* >(pLink->mPortOps);
                    if (!slot) {
                        pTrans->Animate(pLink->GetIndex(), pTarget);
                        return;
                    }
                    const u32 fb = F2U(pTrans->mFrame);
                    const void* const res = pTrans->mpRes;
                    u32 tc, ic, xn;
                    PortCaps(pTarget, tc, ic, xn);
                    // All three Material accessors return u8. Exact packed key, not a hash.
                    const u32 key = (isPane ? 1u : 2u) | (tc << 8) | (ic << 16) | (xn << 24);
                    if (((++sHrCalls) & 0x3FFFFu) == 0) {
                        PortLog(mode);
                    }
                    const bool same = pLink->mPortState != 0 && pLink->mPortFrameBits == fb && pLink->mPortRes == res;
                    if (same && pLink->mPortState == 2 && slot->key == key) {
                        if (mode == 1) {
                            sHrReplayed++;
                            PortApply(slot->ops, pLink->mPortOpN, pTarget);
                            return;
                        }
                        // verify: the original's writes, then the list it would have replayed against a fresh one
                        pTrans->Animate(pLink->GetIndex(), pTarget);
                        PortOp fresh[kPortOpMax];
                        const int n = PortBuildOps(pTrans->mpRes, pLink->GetIndex(), pTrans->mFrame, isPane, tc, ic, xn, fresh);
                        sHrChecked++;
                        if (n != pLink->mPortOpN || memcmp(fresh, slot->ops, sizeof(PortOp) * n) != 0) {
                            if (sHrBad++ < 8) {
                                port_log_summary("hudretain: link %u of transform %p at frame bits %08x differed from its stored writes (%d now, %d stored)",
                                                 static_cast< unsigned >(pLink->GetIndex()), static_cast< void* >(pTrans), fb, n, static_cast< int >(pLink->mPortOpN));
                            }
                            pLink->mPortState = 0;
                        }
                        return;
                    }
                    if (same && pLink->mPortState == 3) {
                        sHrNever++;
                        pTrans->Animate(pLink->GetIndex(), pTarget);
                        return;
                    }
                    if (same && pLink->mPortState == 2) {
                        pLink->mPortState = 0;  // target kind/capacity changed; reevaluate and rebuild below
                    }
                    sHrEvaluated++;
                    pTrans->Animate(pLink->GetIndex(), pTarget);
                    if (!same) {
                        pLink->mPortState = 1;  // (first evaluation at this frame)
                        pLink->mPortFrameBits = fb;
                        pLink->mPortRes = res;
                        return;
                    }
                    // the second evaluation in a row at this frame: keep what it wrote
                    PortOp fresh[kPortOpMax];
                    const int n = PortBuildOps(pTrans->mpRes, pLink->GetIndex(), pTrans->mFrame, isPane, tc, ic, xn, fresh);
                    if (n < 0 || n > pLink->mPortOpCap) {
                        pLink->mPortState = 3;
                        return;
                    }
                    slot->key = key;
                    memcpy(slot->ops, fresh, sizeof(PortOp) * n);
                    pLink->mPortOpN = static_cast< u16 >(n);
                    pLink->mPortState = 2;
                }
            }  // namespace

            int PortHudRetainMode() {
                return PORT_HOT_KNOB(int, [] { const char* e = getenv("GXV_HUDRETAIN"); return e && *e ? atoi(e) : 0; }());
            }

            u32 PortLinkStorageBytes(u16 count) {
                // Never add more than 13 KiB per layout transform. Oversized
                // transforms run their original animation path.
                if (count == 0 || count > 256 || PortHudRetainMode() == 0) {
                    return 0;
                }
                return sizeof(PortOpSlot) * count;
            }

            void PortAttachStorage(AnimationLink* links, u16 count) {
                u8* slots = reinterpret_cast< u8* >(links) + sizeof(AnimationLink) * count;
                for (u16 i = 0; i < count; ++i) {
                    auto* slot = new (slots + sizeof(PortOpSlot) * i) PortOpSlot;
                    links[i].SetPortOpsStorage(slot, kPortOpMax);
                }
            }

            void PortAnimateLink(AnimationLink* pLink, Pane* pPane) {
                PortAnimateLinkT(pLink, pPane, true, PortHudRetainMode());
            }

            void PortAnimateLink(AnimationLink* pLink, Material* pMaterial) {
                PortAnimateLinkT(pLink, pMaterial, false, PortHudRetainMode());
            }
        }  // namespace detail
#endif

        AnimTransform::AnimTransform() : mpRes(0), mFrame(0) {
        }

        AnimTransform::~AnimTransform() {
        }

        u16 AnimTransform::GetFrameSize() const {
            return mpRes->frameSize;
        }

        bool AnimTransform::IsLoopData() const {
            return mpRes->loop != 0;
        }

        AnimTransformBasic::AnimTransformBasic() : mpFileResAry(0), mAnimLinkAry(0), mAnimLinkNum(0) {
        }

        AnimTransformBasic::~AnimTransformBasic() {
            Layout::DeleteArray(mAnimLinkAry, mAnimLinkNum);
            Layout::DeletePrimArray(mpFileResAry);
        }

        void AnimTransformBasic::SetResource(const res::AnimationBlock* pRes, ResourceAccessor* pResAccessor) {
            SetResource(pRes, pResAccessor, pRes->animContNum);
        }

        void AnimTransformBasic::SetResource(const res::AnimationBlock* pBlock, ResourceAccessor* pResAccessor, u16 animNum) {
            mpRes = pBlock;
            mpFileResAry = nullptr;

            if (pBlock->fileNum > 0) {
                mpFileResAry = static_cast< void** >(Layout::AllocMemory(sizeof(void*) * pBlock->fileNum));
                if (mpFileResAry != nullptr) {
                    const u32* fileNameOffs = detail::ConvertOffsToPtr< u32 >(mpRes, sizeof(*mpRes));
                    for (int i = 0; i < mpRes->fileNum; i++) {
                        const char* const name = detail::GetStrTableStr(fileNameOffs, i);
                        mpFileResAry[i] = pResAccessor->GetResource('timg', name, 0);
                    }
                }
            }

            const u32 linkBytes = sizeof(AnimationLink) * animNum;
#ifdef TARGET_PC
            const u32 opBytes = detail::PortLinkStorageBytes(animNum);
            mAnimLinkAry = static_cast< AnimationLink* >(Layout::AllocMemory(linkBytes + opBytes));
            const bool hasOpStorage = mAnimLinkAry != nullptr && opBytes != 0;
            if (mAnimLinkAry == nullptr && opBytes != 0) {
                mAnimLinkAry = static_cast< AnimationLink* >(Layout::AllocMemory(linkBytes));
            }
#else
            mAnimLinkAry = static_cast< AnimationLink* >(Layout::AllocMemory(linkBytes));
#endif
            if (mAnimLinkAry != nullptr) {
                mAnimLinkNum = animNum;
                memset(mAnimLinkAry, 0, animNum * sizeof(AnimationLink));

                for (u16 i = 0; i < animNum; i++) {
                    new (&mAnimLinkAry[i]) AnimationLink();
                }
#ifdef TARGET_PC
                if (hasOpStorage) {
                    detail::PortAttachStorage(mAnimLinkAry, animNum);
                }
#endif
            }
        }

        void AnimTransformBasic::Bind(Pane* pPane, bool bRecursive) {
            AnimationLink* pCrAnimLink = 0;

            const u32* const animContOffsets = detail::ConvertOffsToPtr< u32 >(mpRes, mpRes->animContOffsetsOffset);
            for (u16 i = 0; i < mpRes->animContNum; ++i) {
                const res::AnimationContent& animCont = *detail::ConvertOffsToPtr< res::AnimationContent >(mpRes, animContOffsets[i]);
                if (animCont.type == ANIMCONTENTTYPE_PANE) {
                    if (Pane* const pFindPane = pPane->FindPaneByName(animCont.name, bRecursive)) {
                        if (!IsBindAnimation(pFindPane, this)) {
                            pCrAnimLink = Bind(pFindPane, pCrAnimLink, i);
                            if (!pCrAnimLink) {
                                break;
                            }
                        }
                    }
                } else {
                    if (Material* const pFindMat = pPane->FindMaterialByName(animCont.name, bRecursive)) {
                        if (!IsBindAnimation(pFindMat, this)) {
                            pCrAnimLink = Bind(pFindMat, pCrAnimLink, i);
                            if (!pCrAnimLink) {
                                break;
                            }
                        }
                    }
                }
            }
        }

        void AnimTransformBasic::Bind(Material* pMaterial) {
            AnimationLink* pCrAnimLink = 0;

            const u32* const animContOffsets = detail::ConvertOffsToPtr< u32 >(mpRes, mpRes->animContOffsetsOffset);
            for (u16 i = 0; i < mpRes->animContNum; ++i) {
                const res::AnimationContent& animCont = *detail::ConvertOffsToPtr< res::AnimationContent >(mpRes, animContOffsets[i]);
                if (animCont.type == ANIMCONTENTTYPE_MATERIAL) {
                    if (detail::EqualsMaterialName(pMaterial->GetName(), animCont.name)) {
                        if (!IsBindAnimation(pMaterial, this)) {
                            pCrAnimLink = Bind(pMaterial, pCrAnimLink, i);
                            if (!pCrAnimLink) {
                                break;
                            }
                        }
                    }
                }
            }
        }

        template < typename T >
        AnimationLink* AnimTransformBasic::Bind(T* pTarget, AnimationLink* pAnimLink, u16 idx) {
            pAnimLink = FindUnbindLink(pAnimLink);
            if (!pAnimLink) {
                return 0;
            }

            pAnimLink->Set(this, idx);
            pTarget->AddAnimationLink(pAnimLink);

            return ++pAnimLink;
        }

        void AnimTransformBasic::Animate(u32 idx, Pane* pPane) {
            u32 animContOffsets = detail::ConvertOffsToPtr< u32 >(mpRes, mpRes->animContOffsetsOffset)[idx];
            const res::AnimationContent* pAnimCont = detail::ConvertOffsToPtr< res::AnimationContent >(mpRes, animContOffsets);

            const u32* animInfoOffsets = detail::ConvertOffsToPtr< u32 >(pAnimCont, sizeof(*pAnimCont));
            for (int i = 0; i < pAnimCont->num; ++i) {
                const res::AnimationInfo* pAnimInfo = detail::ConvertOffsToPtr< res::AnimationInfo >(pAnimCont, animInfoOffsets[i]);
                const u32* animTargetOffsets = detail::ConvertOffsToPtr< u32 >(pAnimInfo, sizeof(*pAnimInfo));

                switch (pAnimInfo->kind) {
                case res::ANIMATIONTYPE_RLPA:
                    AnimatePaneSRT(pPane, pAnimInfo, animTargetOffsets, mFrame);
                    break;
                case res::ANIMATIONTYPE_RLVI:
                    AnimateVisibility(pPane, pAnimInfo, animTargetOffsets, mFrame);
                    break;
                case res::ANIMATIONTYPE_RLVC:
                    AnimateVertexColor(pPane, pAnimInfo, animTargetOffsets, mFrame);
                    break;
                }
            }
        }

        void AnimTransformBasic::Animate(u32 idx, Material* pMaterial) {
            u32 animContOffsets = detail::ConvertOffsToPtr< u32 >(mpRes, mpRes->animContOffsetsOffset)[idx];
            const res::AnimationContent* pAnimCont = detail::ConvertOffsToPtr< res::AnimationContent >(mpRes, animContOffsets);

            const u32* animInfoOffsets = detail::ConvertOffsToPtr< u32 >(pAnimCont, sizeof(*pAnimCont));
            for (int i = 0; i < pAnimCont->num; ++i) {
                const res::AnimationInfo* pAnimInfo = detail::ConvertOffsToPtr< res::AnimationInfo >(pAnimCont, animInfoOffsets[i]);
                const u32* animTargetOffsets = detail::ConvertOffsToPtr< u32 >(pAnimInfo, sizeof(*pAnimInfo));

                switch (pAnimInfo->kind) {
                case res::ANIMATIONTYPE_RLMC:
                    AnimateMaterialColor(pMaterial, pAnimInfo, animTargetOffsets, mFrame);
                    break;
                case res::ANIMATIONTYPE_RLTS:
                    AnimateTextureSRT(pMaterial, pAnimInfo, animTargetOffsets, mFrame);
                    break;
                case res::ANIMATIONTYPE_RLTP:
                    if (mpFileResAry) {
                        AnimateTexturePattern(pMaterial, pAnimInfo, animTargetOffsets, mFrame, mpFileResAry);
                    }
                    break;
                case res::ANIMATIONTYPE_RLIM:
                    AnimateIndTexSRT(pMaterial, pAnimInfo, animTargetOffsets, mFrame);
                    break;
                }
            }
        }

        AnimationLink* AnimTransformBasic::FindUnbindLink(AnimationLink* pLink) const {
            if (pLink == 0) {
                pLink = mAnimLinkAry;
            }

            while (pLink < mAnimLinkAry + mAnimLinkNum) {
                if (pLink->GetAnimTransform() == 0) {
                    return pLink;
                }

                ++pLink;
            }

            return 0;
        }

        AnimResource::AnimResource() {
            Init();
        }

        void AnimResource::Set(const void* anmResBuf) {
            Init();

            const res::BinaryFileHeader* const pFileHeader = static_cast< const res::BinaryFileHeader* >(anmResBuf);

            if (!detail::TestFileHeader(*pFileHeader, res::FILESIGNATURE_RLAN)) {
                return;
            }

            if (!detail::TestFileVersion(*pFileHeader)) {
                return;
            }

            mpFileHeader = pFileHeader;

            const res::DataBlockHeader* pDataBlockHead = detail::ConvertOffsToPtr< res::DataBlockHeader >(mpFileHeader, mpFileHeader->headerSize);
            for (int i = 0; i < mpFileHeader->dataBlocks; ++i) {
                switch (detail::GetSignatureInt(pDataBlockHead->kind)) {
                case res::DATABLOCKKIND_PANEANIMTAG:
                    mpTagBlock = reinterpret_cast< const res::AnimationTagBlock* >(pDataBlockHead);
                    break;

                case res::DATABLOCKKIND_PANEANIMINFO:
                    mpResBlock = reinterpret_cast< const res::AnimationBlock* >(pDataBlockHead);
                    break;
                }

                pDataBlockHead = detail::ConvertOffsToPtr< res::DataBlockHeader >(pDataBlockHead, pDataBlockHead->size);
            }
        }

        void AnimResource::Init() {
            mpFileHeader = 0;
            mpResBlock = 0;
            mpTagBlock = 0;
        }

        namespace detail {

            AnimationLink* FindAnimationLink(AnimationList* pAnimList, AnimTransform* pAnimTrans) {
                for (AnimationList::Iterator it = pAnimList->GetBeginIter(); it != pAnimList->GetEndIter(); ++it) {
                    if (pAnimTrans == it->GetAnimTransform()) {
                        return &(*it);
                    }
                }

                return 0;
            }

            AnimationLink* FindAnimationLink(AnimationList* pAnimList, const AnimResource& animRes) {
                for (AnimationList::Iterator it = pAnimList->GetBeginIter(); it != pAnimList->GetEndIter(); ++it) {
                    if (animRes.GetResourceBlock() == it->GetAnimTransform()->GetAnimResource()) {
                        return &(*it);
                    }
                }

                return 0;
            }

            void UnbindAnimationLink(AnimationList* pAnimList, AnimTransform* pAnimTrans) {
                for (AnimationList::Iterator it = pAnimList->GetBeginIter(); it != pAnimList->GetEndIter();) {
                    AnimationList::Iterator currIt = it++;
                    if (!pAnimTrans || currIt->GetAnimTransform() == pAnimTrans) {
                        pAnimList->Erase(currIt);
                        currIt->Reset();
                    }
                }
            }

        }

    }
}
