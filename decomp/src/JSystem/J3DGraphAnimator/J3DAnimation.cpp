#include "JSystem/J3DGraphAnimator/J3DAnimation.hpp"
#include "JSystem/J3DGraphAnimator/J3DMaterialAttach.hpp"
#include "JSystem/J3DGraphAnimator/J3DModelData.hpp"
#include "JSystem/J3DGraphBase/J3DStruct.hpp"
#include "JSystem/JMath/JMath.hpp"
#ifdef TARGET_PC
#include "port/logic_prof.h"  // (GXV_LOGIC_PROF=2, logic23: BCK evaluations counted, and those repeating one already made this turn)
#endif

void J3DFrameCtrl::init(s16 endFrame) {
    mAttribute = EMode_LOOP;
    mState = 0;
    mStart = 0;
    mEnd = endFrame;
    mLoop = 0;
    mRate = 1.0f;
    mFrame = 0.0f;
}

int J3DFrameCtrl::checkPass(f32 passFrame) {
    f32 next_frame = mFrame + mRate;

    switch (mAttribute) {
    case 0:
    case 1:
        if (next_frame < mStart) {
            next_frame = mStart;
        }

        if (next_frame >= mEnd) {
            next_frame = mEnd - 0.001f;
        }

        if (mFrame <= next_frame) {
            if (mFrame <= passFrame && passFrame < next_frame) {
                return true;
            } else {
                return false;
            }
        }

        if (next_frame <= passFrame && passFrame < mFrame) {
            return true;
        }

        return false;
    case 2:
        if (mFrame < mStart) {
            while (next_frame < mStart) {
                if (mLoop - mStart <= 0.0f) {
                    break;
                }

                next_frame += mLoop - mStart;
            }

            if (next_frame <= passFrame && passFrame < mLoop) {
                return true;
            } else {
                return false;
            }
        } else if (mEnd <= mFrame) {
            while (next_frame >= mEnd) {
                if (mEnd - mLoop <= 0.0f) {
                    break;
                }

                next_frame -= mEnd - mLoop;
            }

            if (mLoop <= passFrame && passFrame < next_frame) {
                return true;
            } else {
                return false;
            }
        } else if (next_frame < mStart) {
            while (next_frame < mStart) {
                if (mLoop - mStart <= 0.0f) {
                    break;
                }

                next_frame += mLoop - mStart;
            }

            if ((mStart <= passFrame && passFrame < mFrame) || (next_frame <= passFrame && passFrame < mLoop)) {
                return true;
            } else {
                return false;
            }
        } else if (mEnd <= next_frame) {
            while (next_frame >= mEnd) {
                if (mEnd - mLoop <= 0.0f) {
                    break;
                }

                next_frame -= mEnd - mLoop;
            }

            if ((mFrame <= passFrame && passFrame < mEnd) || (mLoop <= passFrame && passFrame < next_frame)) {
                return true;
            } else {
                return false;
            }
        } else if (mFrame <= next_frame) {
            if (mFrame <= passFrame && passFrame < next_frame) {
                return true;
            } else {
                return false;
            }
        } else if (next_frame <= passFrame && passFrame < mFrame) {
            return true;
        }

        return false;
    case 3:
    case 4:
        if (next_frame >= mEnd) {
            next_frame = mEnd - 0.001f;
        }

        if (next_frame < mStart) {
            next_frame = mStart;
        }

        if (mFrame <= next_frame) {
            if (mFrame <= passFrame && passFrame < next_frame) {
                return true;
            } else {
                return false;
            }
        }

        if (next_frame <= passFrame && passFrame < mFrame) {
            return true;
        }

        return false;
    default:
        return false;
    }
}

void J3DFrameCtrl::update() {
    mState = 0;
    mFrame += mRate;

    switch (mAttribute) {
    case EMode_NONE:
        if (mFrame < mStart) {
            mFrame = mStart;
            mRate = 0.0f;
            mState |= (u8)1;
        }

        if (mFrame >= mEnd) {
            mFrame = mEnd - 0.001f;
            mRate = 0.0f;
            mState |= (u8)1;
        }

        break;
    case EMode_RESET:
        if (mFrame < mStart) {
            mFrame = mStart;
            mRate = 0.0f;
            mState |= (u8)1;
        }

        if (mFrame >= mEnd) {
            mFrame = mStart;
            mRate = 0.0f;
            mState |= (u8)1;
        }

        break;
    case EMode_LOOP:
        while (mFrame < mStart) {
            mState |= (u8)2;
            if (mLoop - mStart <= 0.0f) {
                break;
            }

            mFrame += mLoop - mStart;
        }

        while (mFrame >= mEnd) {
            mState |= (u8)2;
            if (mEnd - mLoop <= 0.0f) {
                break;
            }

            mFrame -= mEnd - mLoop;
        }

        break;
    case EMode_REVERSE:
        if (mFrame >= mEnd) {
            mFrame = mEnd - (mFrame - mEnd);
            mRate = -mRate;
        }

        if (mFrame < mStart) {
            mFrame = mStart - (mFrame - mStart);
            mRate = 0.0f;
            mState |= (u8)1;
        }

        break;
    case EMode_LOOP_REVERSE:
        if (mFrame >= mEnd - 1.0f) {
            mFrame = (mEnd - 1.0f) - (mFrame - (mEnd - 1.0f));
            mRate = -mRate;
        }

        if (mFrame < mStart) {
            mFrame = mStart - (mFrame - mStart);
            mRate = -mRate;
            mState |= (u8)2;
        }

        break;
    }
}

J3DAnmTransform::J3DAnmTransform(s16 frameMax, f32* pScaleData, s16* pRotData, f32* pTransData) : J3DAnmBase(frameMax) {
    mScaleData = pScaleData;
    mRotData = pRotData;
    mTransData = pTransData;
    field_0x18 = 0;
    field_0x1a = 0;
    field_0x1c = 0;
    field_0x1e = 0;
}

void J3DAnmTransformFull::getTransform(u16 jointNo, J3DTransformInfo* pTransform) const {
    u16 idx = jointNo * 3;
    J3DAnmTransformFullTable* entryX = &mAnmTable[idx];
    J3DAnmTransformFullTable* entryY = &mAnmTable[idx + 1];
    J3DAnmTransformFullTable* entryZ = &mAnmTable[idx + 2];

    if (mFrame < 0.0f) {
        pTransform->mScale.x = mScaleData[entryX->mScaleOffset];
        pTransform->mScale.y = mScaleData[entryY->mScaleOffset];
        pTransform->mScale.z = mScaleData[entryZ->mScaleOffset];

        pTransform->mRotation.x = mRotData[entryX->mRotationOffset];
        pTransform->mRotation.y = mRotData[entryY->mRotationOffset];
        pTransform->mRotation.z = mRotData[entryZ->mRotationOffset];

        pTransform->mTranslate.x = mTransData[entryX->mTranslateOffset];
        pTransform->mTranslate.y = mTransData[entryY->mTranslateOffset];
        pTransform->mTranslate.z = mTransData[entryZ->mTranslateOffset];
    } else {
        u32 frame_max;
        u32 frame = (int)(mFrame + 0.5f);

        frame_max = entryX->mScaleMaxFrame;
        if (frame >= frame_max) {
            pTransform->mScale.x = mScaleData[entryX->mScaleOffset + (frame_max - 1)];
        } else {
            pTransform->mScale.x = mScaleData[entryX->mScaleOffset + frame];
        }

        frame_max = entryX->mRotationMaxFrame;
        if (frame >= frame_max) {
            pTransform->mRotation.x = mRotData[entryX->mRotationOffset + (frame_max - 1)];
        } else {
            pTransform->mRotation.x = mRotData[entryX->mRotationOffset + frame];
        }

        frame_max = entryX->mTranslateMaxFrame;
        if (frame >= frame_max) {
            pTransform->mTranslate.x = mTransData[entryX->mTranslateOffset + (frame_max - 1)];
        } else {
            pTransform->mTranslate.x = mTransData[entryX->mTranslateOffset + frame];
        }

        frame_max = entryY->mScaleMaxFrame;
        if (frame >= frame_max) {
            pTransform->mScale.y = mScaleData[entryY->mScaleOffset + (frame_max - 1)];
        } else {
            pTransform->mScale.y = mScaleData[entryY->mScaleOffset + frame];
        }

        frame_max = entryY->mRotationMaxFrame;
        if (frame >= frame_max) {
            pTransform->mRotation.y = mRotData[entryY->mRotationOffset + (frame_max - 1)];
        } else {
            pTransform->mRotation.y = mRotData[entryY->mRotationOffset + frame];
        }

        frame_max = entryY->mTranslateMaxFrame;
        if (frame >= frame_max) {
            pTransform->mTranslate.y = mTransData[entryY->mTranslateOffset + (frame_max - 1)];
        } else {
            pTransform->mTranslate.y = mTransData[entryY->mTranslateOffset + frame];
        }

        frame_max = entryZ->mScaleMaxFrame;
        if (frame >= frame_max) {
            pTransform->mScale.z = mScaleData[entryZ->mScaleOffset + (frame_max - 1)];
        } else {
            pTransform->mScale.z = mScaleData[entryZ->mScaleOffset + frame];
        }

        frame_max = entryZ->mRotationMaxFrame;
        if (frame >= frame_max) {
            pTransform->mRotation.z = mRotData[entryZ->mRotationOffset + (frame_max - 1)];
        } else {
            pTransform->mRotation.z = mRotData[entryZ->mRotationOffset + frame];
        }

        frame_max = entryZ->mTranslateMaxFrame;
        if (frame >= frame_max) {
            pTransform->mTranslate.z = mTransData[entryZ->mTranslateOffset + (frame_max - 1)];
        } else {
            pTransform->mTranslate.z = mTransData[entryZ->mTranslateOffset + frame];
        }
    }
}

void J3DAnmTransformFullWithLerp::getTransform(u16 jointNo, J3DTransformInfo* pTransform) const {
    u16 idx = jointNo * 3;
    J3DAnmTransformFullTable* entryX = &mAnmTable[idx];
    J3DAnmTransformFullTable* entryY = &mAnmTable[idx + 1];
    J3DAnmTransformFullTable* entryZ = &mAnmTable[idx + 2];

    if (mFrame < 0.0f) {
        pTransform->mScale.x = mScaleData[entryX->mScaleOffset];
        pTransform->mScale.y = mScaleData[entryY->mScaleOffset];
        pTransform->mScale.z = mScaleData[entryZ->mScaleOffset];

        pTransform->mRotation.x = mRotData[entryX->mRotationOffset];
        pTransform->mRotation.y = mRotData[entryY->mRotationOffset];
        pTransform->mRotation.z = mRotData[entryZ->mRotationOffset];

        pTransform->mTranslate.x = mTransData[entryX->mTranslateOffset];
        pTransform->mTranslate.y = mTransData[entryY->mTranslateOffset];
        pTransform->mTranslate.z = mTransData[entryZ->mTranslateOffset];
    } else {
        u32 frame_max;
        int frame = (int)mFrame;

        if (frame == mFrame) {
            frame_max = entryX->mScaleMaxFrame;
            if (frame >= frame_max) {
                pTransform->mScale.x = mScaleData[entryX->mScaleOffset + (frame_max - 1)];
            } else {
                pTransform->mScale.x = mScaleData[entryX->mScaleOffset + frame];
            }

            frame_max = entryX->mRotationMaxFrame;
            if (frame >= frame_max) {
                pTransform->mRotation.x = mRotData[entryX->mRotationOffset + (frame_max - 1)];
            } else {
                pTransform->mRotation.x = mRotData[entryX->mRotationOffset + frame];
            }

            frame_max = entryX->mTranslateMaxFrame;
            if (frame >= frame_max) {
                pTransform->mTranslate.x = mTransData[entryX->mTranslateOffset + (frame_max - 1)];
            } else {
                pTransform->mTranslate.x = mTransData[entryX->mTranslateOffset + frame];
            }

            frame_max = entryY->mScaleMaxFrame;
            if (frame >= frame_max) {
                pTransform->mScale.y = mScaleData[entryY->mScaleOffset + (frame_max - 1)];
            } else {
                pTransform->mScale.y = mScaleData[entryY->mScaleOffset + frame];
            }

            frame_max = entryY->mRotationMaxFrame;
            if (frame >= frame_max) {
                pTransform->mRotation.y = mRotData[entryY->mRotationOffset + (frame_max - 1)];
            } else {
                pTransform->mRotation.y = mRotData[entryY->mRotationOffset + frame];
            }

            frame_max = entryY->mTranslateMaxFrame;
            if (frame >= frame_max) {
                pTransform->mTranslate.y = mTransData[entryY->mTranslateOffset + (frame_max - 1)];
            } else {
                pTransform->mTranslate.y = mTransData[entryY->mTranslateOffset + frame];
            }

            frame_max = entryZ->mScaleMaxFrame;
            if (frame >= frame_max) {
                pTransform->mScale.z = mScaleData[entryZ->mScaleOffset + (frame_max - 1)];
            } else {
                pTransform->mScale.z = mScaleData[entryZ->mScaleOffset + frame];
            }

            frame_max = entryZ->mRotationMaxFrame;
            if (frame >= frame_max) {
                pTransform->mRotation.z = mRotData[entryZ->mRotationOffset + (frame_max - 1)];
            } else {
                pTransform->mRotation.z = mRotData[entryZ->mRotationOffset + frame];
            }

            frame_max = entryZ->mTranslateMaxFrame;
            if (frame >= frame_max) {
                pTransform->mTranslate.z = mTransData[entryZ->mTranslateOffset + (frame_max - 1)];
            } else {
                pTransform->mTranslate.z = mTransData[entryZ->mTranslateOffset + frame];
            }
        } else {
            f32 rate = mFrame - frame;
            f32 var_f30 = 1.0f - rate;

            u32 next_frame = frame + 1;

            frame_max = entryX->mScaleMaxFrame;
            if (next_frame >= frame_max) {
                pTransform->mScale.x = mScaleData[entryX->mScaleOffset + (frame_max - 1)];
            } else {
                pTransform->mScale.x = mScaleData[entryX->mScaleOffset + frame] +
                                       rate * (mScaleData[entryX->mScaleOffset + next_frame] - mScaleData[entryX->mScaleOffset + frame]);
            }

            frame_max = entryX->mRotationMaxFrame;
            if (next_frame >= frame_max) {
                pTransform->mRotation.x = mRotData[entryX->mRotationOffset + (frame_max - 1)];
            } else {
                u32 rot1 = (u16)mRotData[entryX->mRotationOffset + frame];
                u32 rot2 = (u16)mRotData[entryX->mRotationOffset + next_frame];
                int delta = rot2 - rot1;
                if (delta > 0x8000) {
                    rot1 += 0x10000;
                    delta -= 0x10000;
                } else if (-delta > 0x8000) {
                    delta += 0x10000;
                }

                pTransform->mRotation.x = (u32)((f32)rot1 + rate * (f32)delta);
            }

            frame_max = entryX->mTranslateMaxFrame;
            if (next_frame >= frame_max) {
                pTransform->mTranslate.x = mTransData[entryX->mTranslateOffset + (frame_max - 1)];
            } else {
                pTransform->mTranslate.x = mTransData[entryX->mTranslateOffset + frame] +
                                           rate * (mTransData[entryX->mTranslateOffset + next_frame] - mTransData[entryX->mTranslateOffset + frame]);
            }

            frame_max = entryY->mScaleMaxFrame;
            if (next_frame >= frame_max) {
                pTransform->mScale.y = mScaleData[entryY->mScaleOffset + (frame_max - 1)];
            } else {
                pTransform->mScale.y = mScaleData[entryY->mScaleOffset + frame] +
                                       rate * (mScaleData[entryY->mScaleOffset + next_frame] - mScaleData[entryY->mScaleOffset + frame]);
            }

            frame_max = entryY->mRotationMaxFrame;
            if (next_frame >= frame_max) {
                pTransform->mRotation.y = mRotData[entryY->mRotationOffset + (frame_max - 1)];
            } else {
                u32 rot1 = (u16)mRotData[entryY->mRotationOffset + frame];
                u32 rot2 = (u16)mRotData[entryY->mRotationOffset + next_frame];
                int delta = rot2 - rot1;
                if (delta > 0x8000) {
                    rot1 += 0x10000;
                    delta -= 0x10000;
                } else if (-delta > 0x8000) {
                    delta += 0x10000;
                }

                pTransform->mRotation.y = (u32)((f32)rot1 + rate * (f32)delta);
            }

            frame_max = entryY->mTranslateMaxFrame;
            if (next_frame >= frame_max) {
                pTransform->mTranslate.y = mTransData[entryY->mTranslateOffset + (frame_max - 1)];
            } else {
                pTransform->mTranslate.y = mTransData[entryY->mTranslateOffset + frame] +
                                           rate * (mTransData[entryY->mTranslateOffset + next_frame] - mTransData[entryY->mTranslateOffset + frame]);
            }

            frame_max = entryZ->mScaleMaxFrame;
            if (next_frame >= frame_max) {
                pTransform->mScale.z = mScaleData[entryZ->mScaleOffset + (frame_max - 1)];
            } else {
                pTransform->mScale.z = mScaleData[entryZ->mScaleOffset + frame] +
                                       rate * (mScaleData[entryZ->mScaleOffset + next_frame] - mScaleData[entryZ->mScaleOffset + frame]);
            }

            frame_max = entryZ->mRotationMaxFrame;
            if (next_frame >= frame_max) {
                pTransform->mRotation.z = mRotData[entryZ->mRotationOffset + (frame_max - 1)];
            } else {
                u32 rot1 = (u16)mRotData[entryZ->mRotationOffset + frame];
                u32 rot2 = (u16)mRotData[entryZ->mRotationOffset + next_frame];
                int delta = rot2 - rot1;
                if (delta > 0x8000) {
                    rot1 += 0x10000;
                    delta -= 0x10000;
                } else if (-delta > 0x8000) {
                    delta += 0x10000;
                }

                pTransform->mRotation.z = (u32)((f32)rot1 + rate * (f32)delta);
            }

            frame_max = entryZ->mTranslateMaxFrame;
            if (next_frame >= frame_max) {
                pTransform->mTranslate.z = mTransData[entryZ->mTranslateOffset + (frame_max - 1)];
            } else {
                pTransform->mTranslate.z = mTransData[entryZ->mTranslateOffset + frame] +
                                           rate * (mTransData[entryZ->mTranslateOffset + next_frame] - mTransData[entryZ->mTranslateOffset + frame]);
            }
        }
    }
}

inline f32 J3DHermiteInterpolation(f32 p1, f32 const* p2, f32 const* p3, f32 const* p4, f32 const* p5, f32 const* p6, f32 const* p7) {
    return JMAHermiteInterpolation(p1, *p2, *p3, *p4, *p5, *p6, *p7);
}

inline f32 J3DHermiteInterpolation(__REGISTER f32 pp1, __REGISTER s16 const* pp2, __REGISTER s16 const* pp3, __REGISTER s16 const* pp4,
                                   __REGISTER s16 const* pp5, __REGISTER s16 const* pp6, __REGISTER s16 const* pp7) {
#ifdef __MWERKS__
    register f32 value = pp1;
    register f32 time;
    register f32 start;
    register f32 end;
    register f32 duration;
    register f32 delta;
    register f32 t;
    register f32 squared;
    asm {
        psq_l time, 0(pp2), 1, 5
        psq_l end, 0(pp5), 1, 5
        psq_l start, 0(pp3), 1, 5
        fsubs duration, end, time
        psq_l end, 0(pp6), 1, 5
        fsubs t, value, time
        psq_l value, 0(pp7), 1, 5
        fsubs delta, end, start
        fdivs t, t, duration
        psq_l time, 0(pp4), 1, 5
        fmadds value, value, duration, start
        fnmsubs delta, duration, time, delta
        fmuls squared, t, t
        fsubs value, value, end
        fsubs value, value, delta
        fmuls end, squared, value
        fmadds value, duration, time, end
        fmadds value, value, t, start
        fmadds value, delta, squared, value
        fsubs value, value, end
    }

    return value;
#else
    // Same sequence as the paired-single code; GQR5 loads s16 with no scaling.
    f32 value = pp1;
    f32 time = (f32)*pp2;
    f32 end = (f32)*pp5;
    f32 start = (f32)*pp3;
    f32 duration = end - time;
    end = (f32)*pp6;
    f32 t = value - time;
    value = (f32)*pp7;
    f32 delta = end - start;
    t = t / duration;
    time = (f32)*pp4;
    value = value * duration + start;
    delta = delta - duration * time;
    f32 squared = t * t;
    value = value - end;
    value = value - delta;
    end = squared * value;
    value = duration * time + end;
    value = value * t + start;
    value = delta * squared + value;
    value = value - end;
    return value;
#endif
}

#ifdef TARGET_PC
// GXV_LC_KEYSEARCH (logiccut, 6 Nov; default 0): the key search below with integer compares (port/key_search.h says why, and why the
// interval found is the original's). Every keyed channel of every animated joint (BCK) and every animated TEV / colour register
// (BRK, BPK) runs one search per evaluation. A NaN frame or key time gives up and the original runs.
#include "port/hot_knob.h"
#include "port/key_search.h"
#include "port/bck_share.h"
namespace {
    inline bool lcKeySearch() {
        return PORT_HOT_KNOB(int, [] { const char* e = getenv("GXV_LC_KEYSEARCH"); return e && *e ? atoi(e) : 0; }()) != 0;
    }
}  // namespace

// The original search and interpolation below; false (nothing written) when the integer search gives up.
template < typename T >
static inline bool lcKeyFrameInterpolationPrepared(f32 frame, const typename port::keysearch::KeyOf< T >::Type& kf, J3DAnmKeyTableBase* pKeyTable,
                                                   T* pData, f32* pOut) {
    const u32 stride = pKeyTable->mType == 0 ? 3 : 4;
    const T* pKey = nullptr;
    switch (port::keysearch::FindPrepared< T >(kf, pKeyTable->mMaxFrame, stride, pData, &pKey)) {
    case port::keysearch::kBeforeFirst:
        *pOut = pData[1];
        return true;
    case port::keysearch::kAfterLast:
        *pOut = pData[(pKeyTable->mMaxFrame - 1) * stride + 1];
        return true;
    case port::keysearch::kBetween:
        if (stride == 3) {
            *pOut = J3DHermiteInterpolation(frame, &pKey[0], &pKey[1], &pKey[2], &pKey[3], &pKey[4], &pKey[5]);
        } else {
            *pOut = J3DHermiteInterpolation(frame, &pKey[0], &pKey[1], &pKey[3], &pKey[4], &pKey[5], &pKey[6]);
        }
        return true;
    default:
        return false;
    }
}
#endif

template < typename T >
static inline f32 J3DGetKeyFrameInterpolationRaw(f32 frame, J3DAnmKeyTableBase* pKeyTable, T* pData) {
    if (frame < pData[0]) {
        return pData[1];
    }

    if (pKeyTable->mType == 0) {
        u32 idx = (pKeyTable->mMaxFrame - 1) * 3;
        if (pData[idx] <= frame) {
            return pData[idx + 1];
        }

        u32 uVar7 = pKeyTable->mMaxFrame;
        while (uVar7 > 1) {
            u32 uVar2 = uVar7 >> 1;
            u32 tmp = uVar2 * 3;
            if (frame >= pData[tmp]) {
                pData += tmp;
                uVar7 = uVar7 - uVar2;
            } else {
                uVar7 = uVar2;
            }
        }

        f32 interpolated = J3DHermiteInterpolation(frame, &pData[0], &pData[1], &pData[2], &pData[3], &pData[4], &pData[5]);
        return interpolated;
    } else {
        u32 idx = pKeyTable->mMaxFrame - 1;
        if (pData[idx * 4] <= frame) {
            return pData[idx * 4 + 1];
        }

        u32 var_r27 = pKeyTable->mMaxFrame;
        while (var_r27 > 1) {
            u32 var_r25 = var_r27 >> 1;
            u32 var_r23 = var_r25 * 4;
            if (frame >= pData[var_r23]) {
                pData += var_r23;
                var_r27 = var_r27 - var_r25;
            } else {
                var_r27 = var_r25;
            }
        }

        f32 interpolated = J3DHermiteInterpolation(frame, &pData[0], &pData[1], &pData[3], &pData[4], &pData[5], &pData[6]);
        return interpolated;
    }
}

template < typename T >
f32 J3DGetKeyFrameInterpolation(f32 frame, J3DAnmKeyTableBase* pKeyTable, T* pData) {
#ifdef TARGET_PC
    if (lcKeySearch()) {
        typename port::keysearch::KeyOf< T >::Type kf;
        f32 out;
        if (kf.Init(frame) && lcKeyFrameInterpolationPrepared(frame, kf, pKeyTable, pData, &out)) {
            return out;
        }
    }
#endif
    return J3DGetKeyFrameInterpolationRaw(frame, pKeyTable, pData);
}

#ifdef TARGET_PC
template < typename T >
static inline f32 J3DGetKeyFrameInterpolationWithKey(f32 frame, J3DAnmKeyTableBase* pKeyTable, T* pData, bool useLc,
                                                     const typename port::keysearch::KeyOf< T >::Type& kf, bool kfOk) {
    if (useLc && kfOk) {
        f32 out;
        if (lcKeyFrameInterpolationPrepared(frame, kf, pKeyTable, pData, &out)) {
            return out;
        }
    }
    return J3DGetKeyFrameInterpolationRaw(frame, pKeyTable, pData);
}
#endif

#ifdef TARGET_PC
// GXV_BCK_SHARE (anim312, port/bck_share.h): models playing one animation at one frame share the joint evaluation within a turn.
// 1: a repeat of (animation, frame bits, joint) of the same turn is answered from the table; 2: it is also computed and compared.
extern "C" int port_on_frame_thread(void);
void J3DAnmTransformKey::calcTransform(f32 frame, u16 jointNo, J3DTransformInfo* pTransform) const {
    if (__builtin_expect(port_logic_prof_flag >= 2, 0)) {
        port_logic_prof_bck(this, frame, jointNo);
    }
    const int mode = port::bckshare::Mode();
    if (__builtin_expect(mode == 0, 1)) {
        calcTransformRaw(frame, jointNo, pTransform);
        return;
    }
    port::bckshare::Table& t = port::bckshare::gTable;
    if (!port::bckshare::Active(t) || !port_on_frame_thread()) {
        calcTransformRaw(frame, jointNo, pTransform);
        return;
    }
    uint32_t fb;
    memcpy(&fb, &frame, sizeof fb);
    port::bckshare::Xf x;
    port::bckshare::Entry* slot;
    bool wouldHit;
    if (port::bckshare::Lookup(t, this, fb, jointNo, &x, mode, &slot, &wouldHit)) {
        pTransform->mScale.x = x.sx;
        pTransform->mScale.y = x.sy;
        pTransform->mScale.z = x.sz;
        pTransform->mRotation.x = x.rx;
        pTransform->mRotation.y = x.ry;
        pTransform->mRotation.z = x.rz;
        pTransform->mTranslate.x = x.tx;
        pTransform->mTranslate.y = x.ty;
        pTransform->mTranslate.z = x.tz;
        return;
    }
    calcTransformRaw(frame, jointNo, pTransform);
    port::bckshare::ToXf(&x, pTransform->mScale.x, pTransform->mScale.y, pTransform->mScale.z, pTransform->mRotation.x, pTransform->mRotation.y,
                         pTransform->mRotation.z, pTransform->mTranslate.x, pTransform->mTranslate.y, pTransform->mTranslate.z);
    if (wouldHit) {
        port::bckshare::Check(t, *slot, x);  // (mode 2: the table's answer against the original's)
    } else {
        port::bckshare::Store(t, slot, this, fb, jointNo, x);
    }
}

void J3DAnmTransformKey::calcTransformRaw(f32 frame, u16 jointNo, J3DTransformInfo* pTransform) const {
#else
void J3DAnmTransformKey::calcTransform(f32 frame, u16 jointNo, J3DTransformInfo* pTransform) const {
#endif
#ifdef TARGET_PC
    const bool useLc = lcKeySearch();
    port::keysearch::KeyF32 kfF32;
    port::keysearch::KeyS16 kfS16;
    const bool hasF32 = useLc && kfF32.Init(frame);
    const bool hasS16 = useLc && kfS16.Init(frame);
#define J3D_INTERP_F32(tbl, arr) J3DGetKeyFrameInterpolationWithKey(frame, (tbl), (arr), useLc, kfF32, hasF32)
#define J3D_INTERP_S16(tbl, arr) J3DGetKeyFrameInterpolationWithKey(frame, (tbl), (arr), useLc, kfS16, hasS16)
#else
#define J3D_INTERP_F32(tbl, arr) J3DGetKeyFrameInterpolation(frame, (tbl), (arr))
#define J3D_INTERP_S16(tbl, arr) J3DGetKeyFrameInterpolation(frame, (tbl), (arr))
#endif
    u16 idx = jointNo * 3;
    J3DAnmTransformKeyTable* entryX = &mAnmTable[idx];
    J3DAnmTransformKeyTable* entryY = &mAnmTable[idx + 1];
    J3DAnmTransformKeyTable* entryZ = &mAnmTable[idx + 2];

    switch (entryX->mScaleInfo.mMaxFrame) {
    case 0:
        pTransform->mScale.x = 1.0f;
        break;
    case 1:
        pTransform->mScale.x = mScaleData[entryX->mScaleInfo.mOffset];
        break;
    default:
        pTransform->mScale.x = J3D_INTERP_F32(&entryX->mScaleInfo, &mScaleData[entryX->mScaleInfo.mOffset]);
    }

    switch (entryY->mScaleInfo.mMaxFrame) {
    case 0:
        pTransform->mScale.y = 1.0f;
        break;
    case 1:
        pTransform->mScale.y = mScaleData[entryY->mScaleInfo.mOffset];
        break;
    default:
        pTransform->mScale.y = J3D_INTERP_F32(&entryY->mScaleInfo, &mScaleData[entryY->mScaleInfo.mOffset]);
    }

    switch (entryZ->mScaleInfo.mMaxFrame) {
    case 0:
        pTransform->mScale.z = 1.0f;
        break;
    case 1:
        pTransform->mScale.z = mScaleData[entryZ->mScaleInfo.mOffset];
        break;
    default:
        pTransform->mScale.z = J3D_INTERP_F32(&entryZ->mScaleInfo, &mScaleData[entryZ->mScaleInfo.mOffset]);
    }

    switch (entryX->mRotationInfo.mMaxFrame) {
    case 0:
        pTransform->mRotation.x = 0;
        break;
    case 1:
        pTransform->mRotation.x = mRotData[entryX->mRotationInfo.mOffset] << mDecShift;
        break;
    default:
        pTransform->mRotation.x = (int)J3D_INTERP_S16(&entryX->mRotationInfo, &mRotData[entryX->mRotationInfo.mOffset]) << mDecShift;
    }

    switch (entryY->mRotationInfo.mMaxFrame) {
    case 0:
        pTransform->mRotation.y = 0;
        break;
    case 1:
        pTransform->mRotation.y = mRotData[entryY->mRotationInfo.mOffset] << mDecShift;
        break;
    default:
        pTransform->mRotation.y = (int)J3D_INTERP_S16(&entryY->mRotationInfo, &mRotData[entryY->mRotationInfo.mOffset]) << mDecShift;
    }

    switch (entryZ->mRotationInfo.mMaxFrame) {
    case 0:
        pTransform->mRotation.z = 0;
        break;
    case 1:
        pTransform->mRotation.z = mRotData[entryZ->mRotationInfo.mOffset] << mDecShift;
        break;
    default:
        pTransform->mRotation.z = (int)J3D_INTERP_S16(&entryZ->mRotationInfo, &mRotData[entryZ->mRotationInfo.mOffset]) << mDecShift;
    }

    switch (entryX->mTranslateInfo.mMaxFrame) {
    case 0:
        pTransform->mTranslate.x = 0.0f;
        break;
    case 1:
        pTransform->mTranslate.x = mTransData[entryX->mTranslateInfo.mOffset];
        break;
    default:
        pTransform->mTranslate.x = J3D_INTERP_F32(&entryX->mTranslateInfo, &mTransData[entryX->mTranslateInfo.mOffset]);
    }

    switch (entryY->mTranslateInfo.mMaxFrame) {
    case 0:
        pTransform->mTranslate.y = 0.0f;
        break;
    case 1:
        pTransform->mTranslate.y = mTransData[entryY->mTranslateInfo.mOffset];
        break;
    default:
        pTransform->mTranslate.y = J3D_INTERP_F32(&entryY->mTranslateInfo, &mTransData[entryY->mTranslateInfo.mOffset]);
    }

    switch (entryZ->mTranslateInfo.mMaxFrame) {
    case 0:
        pTransform->mTranslate.z = 0.0f;
        break;
    case 1:
        pTransform->mTranslate.z = mTransData[entryZ->mTranslateInfo.mOffset];
        break;
    default:
        pTransform->mTranslate.z = J3D_INTERP_F32(&entryZ->mTranslateInfo, &mTransData[entryZ->mTranslateInfo.mOffset]);
    }
#undef J3D_INTERP_F32
#undef J3D_INTERP_S16
}

J3DAnmTextureSRTKey::J3DAnmTextureSRTKey() {
    mDecShift = 0;
    mTrackNum = mScaleNum = mRotNum = mTransNum = 0;
    mAnmTable = nullptr;
    mScaleData = mTransData = nullptr;
    mRotData = nullptr;
    field_0x4a = field_0x44 = field_0x46 = field_0x48 = 0;
    field_0x58 = nullptr;
    field_0x4c = field_0x54 = nullptr;
    field_0x50 = nullptr;
    mTexMtxCalcType = 0;
}

void J3DAnmTextureSRTKey::calcTransform(f32 frame, u16 jointNo, J3DTextureSRTInfo* pTexSRTInfo) const {
    u16 idx = jointNo * 3;
    J3DAnmTransformKeyTable* entryX = &mAnmTable[idx];
    J3DAnmTransformKeyTable* entryY = &mAnmTable[idx + 1];
    J3DAnmTransformKeyTable* entryRot = &mAnmTable[idx + 2];

    switch (entryX->mScaleInfo.mMaxFrame) {
    case 0:
        pTexSRTInfo->mScaleX = 1.0f;
        break;
    case 1:
        pTexSRTInfo->mScaleX = mScaleData[entryX->mScaleInfo.mOffset];
        break;
    default:
        pTexSRTInfo->mScaleX = J3DGetKeyFrameInterpolation(frame, &entryX->mScaleInfo, &mScaleData[entryX->mScaleInfo.mOffset]);
    }

    switch (entryY->mScaleInfo.mMaxFrame) {
    case 0:
        pTexSRTInfo->mScaleY = 1.0f;
        break;
    case 1:
        pTexSRTInfo->mScaleY = mScaleData[entryY->mScaleInfo.mOffset];
        break;
    default:
        pTexSRTInfo->mScaleY = J3DGetKeyFrameInterpolation(frame, &entryY->mScaleInfo, &mScaleData[entryY->mScaleInfo.mOffset]);
    }

    switch (entryRot->mRotationInfo.mMaxFrame) {
    case 0:
        pTexSRTInfo->mRotation = 0;
        break;
    case 1:
        pTexSRTInfo->mRotation = mRotData[entryRot->mRotationInfo.mOffset] << mDecShift;
        break;
    default:
        pTexSRTInfo->mRotation = (int)J3DGetKeyFrameInterpolation(frame, &entryRot->mRotationInfo, &mRotData[entryRot->mRotationInfo.mOffset])
                                 << mDecShift;
    }

    switch (entryX->mTranslateInfo.mMaxFrame) {
    case 0:
        pTexSRTInfo->mTranslationX = 0.0f;
        break;
    case 1:
        pTexSRTInfo->mTranslationX = mTransData[entryX->mTranslateInfo.mOffset];
        break;
    default:
        pTexSRTInfo->mTranslationX = J3DGetKeyFrameInterpolation(frame, &entryX->mTranslateInfo, &mTransData[entryX->mTranslateInfo.mOffset]);
    }

    switch (entryY->mTranslateInfo.mMaxFrame) {
    case 0:
        pTexSRTInfo->mTranslationY = 0.0f;
        break;
    case 1:
        pTexSRTInfo->mTranslationY = mTransData[entryY->mTranslateInfo.mOffset];
        break;
    default:
        pTexSRTInfo->mTranslationY = J3DGetKeyFrameInterpolation(frame, &entryY->mTranslateInfo, &mTransData[entryY->mTranslateInfo.mOffset]);
    }
}

f32 J3DAnmClusterFull::getWeight(u16 index) const {
    int maxFrame = mAnmTable[index].mMaxFrame;
    int frame = (int)(mFrame + 0.5f);

    if (mFrame < 0.0f) {
        return mWeight[mAnmTable[index].mOffset];
    } else if (frame >= (u16)maxFrame) {
        return mWeight[mAnmTable[index].mOffset + ((u16)maxFrame - 1)];
    } else {
        return mWeight[mAnmTable[index].mOffset + frame];
    }
}

f32 J3DAnmClusterKey::getWeight(u16 index) const {
    int maxFrame = (u16)mAnmTable[index].mWeightTable.mMaxFrame;
    switch (maxFrame) {
    case 0:
        return 1.0f;
    case 1:
        return mWeight[mAnmTable[index].mWeightTable.mOffset];
    default:
        return J3DGetKeyFrameInterpolation(mFrame, &mAnmTable[index].mWeightTable, &mWeight[mAnmTable[index].mWeightTable.mOffset]);
    }
}

J3DAnmVtxColor::J3DAnmVtxColor() {
    for (int i = 0; i < 2; i++) {
        mAnmTableNum[i] = 0;
    }

    for (int i = 0; i < 2; i++) {
        mAnmVtxColorIndexData[i] = nullptr;
    }
}

J3DAnmVtxColorFull::J3DAnmVtxColorFull() {
    for (int i = 0; i < 2; i++) {
        mpTable[i] = nullptr;
    }
}

void J3DAnmVtxColorFull::getColor(u8 tableNo, u16 index, GXColor* pColor) const {
    J3DAnmColorFullTable* entry = &mpTable[tableNo][index];

    if (mFrame < 0.0f) {
        pColor->r = mColorR[entry->mROffset];
        pColor->g = mColorG[entry->mGOffset];
        pColor->b = mColorB[entry->mBOffset];
        pColor->a = mColorA[entry->mAOffset];
    } else {
        int frame = (int)(mFrame + 0.5f);
        u16 maxFrame;

        maxFrame = entry->mRMaxFrame;
        if (frame >= maxFrame) {
            pColor->r = mColorR[entry->mROffset + (maxFrame - 1)];
        } else {
            pColor->r = mColorR[entry->mROffset + frame];
        }

        maxFrame = entry->mGMaxFrame;
        if (frame >= maxFrame) {
            pColor->g = mColorG[entry->mGOffset + (maxFrame - 1)];
        } else {
            pColor->g = mColorG[entry->mGOffset + frame];
        }

        maxFrame = entry->mBMaxFrame;
        if (frame >= maxFrame) {
            pColor->b = mColorB[entry->mBOffset + (maxFrame - 1)];
        } else {
            pColor->b = mColorB[entry->mBOffset + frame];
        }

        maxFrame = entry->mAMaxFrame;
        if (frame >= maxFrame) {
            pColor->a = mColorA[entry->mAOffset + (maxFrame - 1)];
        } else {
            pColor->a = mColorA[entry->mAOffset + frame];
        }
    }
}

J3DAnmVtxColorKey::J3DAnmVtxColorKey() {
    for (int i = 0; i < 2; i++) {
        mpTable[i] = 0;
    }
}

void J3DAnmVtxColorKey::getColor(u8 tableNo, u16 index, GXColor* pColor) const {
    J3DAnmColorKeyTable* entry = &mpTable[tableNo][index];

    f32 col;
    switch (entry->mRInfo.mMaxFrame) {
    case 0:
        pColor->r = 0;
        break;
    case 1:
        pColor->r = mColorR[entry->mRInfo.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mRInfo, &mColorR[entry->mRInfo.mOffset]);
        if (col <= 0.0f) {
            pColor->r = 0;
        } else if (col <= 255.0f) {
            OSf32tou8(&col, &pColor->r);
        } else {
            pColor->r = 255;
        }
    }

    switch (entry->mGInfo.mMaxFrame) {
    case 0:
        pColor->g = 0;
        break;
    case 1:
        pColor->g = mColorG[entry->mGInfo.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mGInfo, &mColorG[entry->mGInfo.mOffset]);
        if (col <= 0.0f) {
            pColor->g = 0;
        } else if (col <= 255.0f) {
            OSf32tou8(&col, &pColor->g);
        } else {
            pColor->g = 255;
        }
    }

    switch (entry->mBInfo.mMaxFrame) {
    case 0:
        pColor->b = 0;
        break;
    case 1:
        pColor->b = mColorB[entry->mBInfo.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mBInfo, &mColorB[entry->mBInfo.mOffset]);
        if (col <= 0.0f) {
            pColor->b = 0;
        } else if (col <= 255.0f) {
            OSf32tou8(&col, &pColor->b);
        } else {
            pColor->b = 255;
        }
    }

    switch (entry->mAInfo.mMaxFrame) {
    case 0:
        pColor->a = 0;
        break;
    case 1:
        pColor->a = mColorA[entry->mAInfo.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mAInfo, &mColorA[entry->mAInfo.mOffset]);
        if (col <= 0.0f) {
            pColor->a = 0;
        } else if (col <= 255.0f) {
            OSf32tou8(&col, &pColor->a);
        } else {
            pColor->a = 255;
        }
    }
}

J3DAnmColor::J3DAnmColor() : field_0xc(), field_0xe(), field_0x10(), field_0x12(), mUpdateMaterialNum(), mUpdateMaterialID() {
}

void J3DAnmColor::searchUpdateMaterialID(J3DMaterialTable* pMatTable) {
    for (u16 i = 0; i < mUpdateMaterialNum; i++) {
        int index = pMatTable->getMaterialName()->getIndex(mUpdateMaterialName.getName(i));
        if (index != -1) {
            mUpdateMaterialID[i] = index;
        } else {
            mUpdateMaterialID[i] = 0xffff;
        }
    }
}

void J3DAnmColor::searchUpdateMaterialID(J3DModelData* pModelData) {
    searchUpdateMaterialID(&pModelData->getMaterialTable());
}

J3DAnmColorFull::J3DAnmColorFull() {
    mColorR = nullptr;
    mColorG = nullptr;
    mColorB = nullptr;
    mColorA = nullptr;
    mAnmTable = nullptr;
}

void J3DAnmColorFull::getColor(u16 index, GXColor* pColor) const {
    J3DAnmColorFullTable* entry = &mAnmTable[index];

    if (mFrame < 0.0f) {
        pColor->r = mColorR[entry->mROffset];
        pColor->g = mColorG[entry->mGOffset];
        pColor->b = mColorB[entry->mBOffset];
        pColor->a = mColorA[entry->mAOffset];
    } else {
        int frame = (int)(mFrame + 0.5f);
        u16 maxFrame;

        maxFrame = entry->mRMaxFrame;
        if (frame >= maxFrame) {
            pColor->r = mColorR[entry->mROffset + (maxFrame - 1)];
        } else {
            pColor->r = mColorR[entry->mROffset + frame];
        }

        maxFrame = entry->mGMaxFrame;
        if (frame >= maxFrame) {
            pColor->g = mColorG[entry->mGOffset + (maxFrame - 1)];
        } else {
            pColor->g = mColorG[entry->mGOffset + frame];
        }

        maxFrame = entry->mBMaxFrame;
        if (frame >= maxFrame) {
            pColor->b = mColorB[entry->mBOffset + (maxFrame - 1)];
        } else {
            pColor->b = mColorB[entry->mBOffset + frame];
        }

        maxFrame = entry->mAMaxFrame;
        if (frame >= maxFrame) {
            pColor->a = mColorA[entry->mAOffset + (maxFrame - 1)];
        } else {
            pColor->a = mColorA[entry->mAOffset + frame];
        }
    }
}

J3DAnmColorKey::J3DAnmColorKey() {
    mColorR = nullptr;
    mColorG = nullptr;
    mColorB = nullptr;
    mColorA = nullptr;
    mAnmTable = nullptr;
}

void J3DAnmColorKey::getColor(u16 index, GXColor* pColor) const {
    J3DAnmColorKeyTable* entry = &mAnmTable[index];

    f32 col;
    switch (entry->mRInfo.mMaxFrame) {
    case 0:
        pColor->r = 0;
        break;
    case 1:
        pColor->r = mColorR[entry->mRInfo.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mRInfo, &mColorR[entry->mRInfo.mOffset]);
        if (col < 0.0f) {
            pColor->r = 0;
        } else if (col > 255.0f) {
            pColor->r = 255;
        } else {
            OSf32tou8(&col, &pColor->r);
        }
    }

    switch (entry->mGInfo.mMaxFrame) {
    case 0:
        pColor->g = 0;
        break;
    case 1:
        pColor->g = mColorG[entry->mGInfo.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mGInfo, &mColorG[entry->mGInfo.mOffset]);
        if (col < 0.0f) {
            pColor->g = 0;
        } else if (col > 255.0f) {
            pColor->g = 255;
        } else {
            OSf32tou8(&col, &pColor->g);
        }
    }

    switch (entry->mBInfo.mMaxFrame) {
    case 0:
        pColor->b = 0;
        break;
    case 1:
        pColor->b = mColorB[entry->mBInfo.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mBInfo, &mColorB[entry->mBInfo.mOffset]);
        if (col < 0.0f) {
            pColor->b = 0;
        } else if (col > 255.0f) {
            pColor->b = 255;
        } else {
            OSf32tou8(&col, &pColor->b);
        }
    }

    switch (entry->mAInfo.mMaxFrame) {
    case 0:
        pColor->a = 0;
        break;
    case 1:
        pColor->a = mColorA[entry->mAInfo.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mAInfo, &mColorA[entry->mAInfo.mOffset]);
        if (col < 0.0f) {
            pColor->a = 0;
        } else if (col > 255.0f) {
            pColor->a = 255;
        } else {
            OSf32tou8(&col, &pColor->a);
        }
    }
}

J3DAnmTevRegKey::J3DAnmTevRegKey() {
    mCRegUpdateMaterialNum = mKRegUpdateMaterialNum = 0;

    mCRegDataCountR = mCRegDataCountG = mCRegDataCountB = mCRegDataCountA = 0;

    mKRegDataCountR = mKRegDataCountG = mKRegDataCountB = mKRegDataCountA = 0;

    mCRegUpdateMaterialID = mKRegUpdateMaterialID = nullptr;

    mAnmCRegDataR = mAnmCRegDataG = mAnmCRegDataB = mAnmCRegDataA = nullptr;

    mAnmKRegDataR = mAnmKRegDataG = mAnmKRegDataB = mAnmKRegDataA = nullptr;
}

J3DAnmTexPattern::J3DAnmTexPattern() : mTextureIndex(), mAnmTable(), field_0x14(), mUpdateMaterialNum(), mUpdateMaterialID() {
}

void J3DAnmTexPattern::getTexNo(u16 index, u16* pTexNo) const {
    u32 maxFrame = mAnmTable[index].mMaxFrame;

    if (mFrame < 0.0f) {
        *pTexNo = mTextureIndex[mAnmTable[index].mOffset];
    } else if (mFrame >= (u16)maxFrame) {
        *pTexNo = mTextureIndex[mAnmTable[index].mOffset + ((u16)maxFrame - 1)];
    } else {
        *pTexNo = mTextureIndex[mAnmTable[index].mOffset + (int)mFrame];
    }
}

void J3DAnmVisibilityFull::getVisibility(u16 index, u8* visibility) const {
    int maxFrame = mAnmTable[index].mMaxFrame;
    int frame = static_cast< int >(mFrame + 0.5f);
    if (frame < 0) {
        *visibility = mVisibility[mAnmTable[index].mOffset];
    } else if (frame >= maxFrame) {
        *visibility = mVisibility[maxFrame + mAnmTable[index].mOffset - 1];
    } else {
        *visibility = mVisibility[mAnmTable[index].mOffset + frame];
    }
}

void J3DAnmTexPattern::searchUpdateMaterialID(J3DMaterialTable* pMatTable) {
    for (u16 i = 0; i < mUpdateMaterialNum; i++) {
        s32 index = pMatTable->getMaterialName()->getIndex(mUpdateMaterialName.getName(i));
        if (index != -1) {
            mUpdateMaterialID[i] = index;
        } else {
            mUpdateMaterialID[i] = -1;
        }
    }
}

void J3DAnmTexPattern::searchUpdateMaterialID(J3DModelData* pModelData) {
    searchUpdateMaterialID(&pModelData->getMaterialTable());
}

void J3DAnmTextureSRTKey::searchUpdateMaterialID(J3DMaterialTable* pMatTable) {
    for (u16 i = 0; i < getUpdateMaterialNum(); i++) {
        s32 index = pMatTable->getMaterialName()->getIndex(mUpdateMaterialName.getName(i));
        if (index != -1) {
            mUpdateMaterialID[i] = index;
        } else {
            mUpdateMaterialID[i] = -1;
        }
    }

    for (u16 i = 0; i < getPostUpdateMaterialNum(); i++) {
        s32 index = pMatTable->getMaterialName()->getIndex(mPostUpdateMaterialName.getName(i));
        if (index != -1) {
            mPostUpdateMaterialID[i] = index;
        } else {
            mPostUpdateMaterialID[i] = -1;
        }
    }
}

void J3DAnmTextureSRTKey::searchUpdateMaterialID(J3DModelData* pModelData) {
    searchUpdateMaterialID(&pModelData->getMaterialTable());
}

void J3DAnmTevRegKey::getTevColorReg(u16 index, GXColorS10* pColor) const {
    J3DAnmCRegKeyTable* entry = &mAnmCRegKeyTable[index];

    f32 col;
    switch (entry->mRTable.mMaxFrame) {
    case 0:
        pColor->r = 0;
        break;
    case 1:
        pColor->r = mAnmCRegDataR[entry->mRTable.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mRTable, &mAnmCRegDataR[entry->mRTable.mOffset]);
        if (col < -0x400) {
            pColor->r = -0x400;
        } else if (col > 0x3FF) {
            pColor->r = 0x3FF;
        } else {
            OSf32tos16(&col, &pColor->r);
        }
    }

    switch (entry->mGTable.mMaxFrame) {
    case 0:
        pColor->g = 0;
        break;
    case 1:
        pColor->g = mAnmCRegDataG[entry->mGTable.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mGTable, &mAnmCRegDataG[entry->mGTable.mOffset]);
        if (col < -0x400) {
            pColor->g = -0x400;
        } else if (col > 0x3FF) {
            pColor->g = 0x3FF;
        } else {
            OSf32tos16(&col, &pColor->g);
        }
    }

    switch (entry->mBTable.mMaxFrame) {
    case 0:
        pColor->b = 0;
        break;
    case 1:
        pColor->b = mAnmCRegDataB[entry->mBTable.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mBTable, &mAnmCRegDataB[entry->mBTable.mOffset]);
        if (col < -0x400) {
            pColor->b = -0x400;
        } else if (col > 0x3FF) {
            pColor->b = 0x3FF;
        } else {
            OSf32tos16(&col, &pColor->b);
        }
    }

    switch (entry->mATable.mMaxFrame) {
    case 0:
        pColor->a = 0;
        break;
    case 1:
        pColor->a = mAnmCRegDataA[entry->mATable.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mATable, &mAnmCRegDataA[entry->mATable.mOffset]);
        if (col < -0x400) {
            pColor->a = -0x400;
        } else if (col > 0x3FF) {
            pColor->a = 0x3FF;
        } else {
            OSf32tos16(&col, &pColor->a);
        }
    }
}

void J3DAnmTevRegKey::getTevKonstReg(u16 index, GXColor* pColor) const {
    J3DAnmKRegKeyTable* entry = &mAnmKRegKeyTable[index];

    f32 col;
    switch (entry->mRTable.mMaxFrame) {
    case 0:
        pColor->r = 0;
        break;
    case 1:
        pColor->r = mAnmKRegDataR[entry->mRTable.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mRTable, &mAnmKRegDataR[entry->mRTable.mOffset]);
        if (col < 0) {
            pColor->r = 0;
        } else if (col > 0xFF) {
            pColor->r = 0xFF;
        } else {
            OSf32tou8(&col, &pColor->r);
        }
    }

    switch (entry->mGTable.mMaxFrame) {
    case 0:
        pColor->g = 0;
        break;
    case 1:
        pColor->g = mAnmKRegDataG[entry->mGTable.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mGTable, &mAnmKRegDataG[entry->mGTable.mOffset]);
        if (col < 0) {
            pColor->g = 0;
        } else if (col > 0xFF) {
            pColor->g = 0xFF;
        } else {
            OSf32tou8(&col, &pColor->g);
        }
    }

    switch (entry->mBTable.mMaxFrame) {
    case 0:
        pColor->b = 0;
        break;
    case 1:
        pColor->b = mAnmKRegDataB[entry->mBTable.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mBTable, &mAnmKRegDataB[entry->mBTable.mOffset]);
        if (col < 0) {
            pColor->b = 0;
        } else if (col > 0xFF) {
            pColor->b = 0xFF;
        } else {
            OSf32tou8(&col, &pColor->b);
        }
    }

    switch (entry->mATable.mMaxFrame) {
    case 0:
        pColor->a = 0;
        break;
    case 1:
        pColor->a = mAnmKRegDataA[entry->mATable.mOffset];
        break;
    default:
        col = J3DGetKeyFrameInterpolation(mFrame, &entry->mATable, &mAnmKRegDataA[entry->mATable.mOffset]);
        if (col < 0) {
            pColor->a = 0;
        } else if (col > 0xFF) {
            pColor->a = 0xFF;
        } else {
            OSf32tou8(&col, &pColor->a);
        }
    }
}

void J3DAnmTevRegKey::searchUpdateMaterialID(J3DMaterialTable* pMatTable) {
    for (u16 i = 0; i < mCRegUpdateMaterialNum; i++) {
        s32 index = pMatTable->getMaterialName()->getIndex(mCRegUpdateMaterialName.getName(i));
        if (index != -1) {
            mCRegUpdateMaterialID[i] = index;
        } else {
            mCRegUpdateMaterialID[i] = -1;
        }
    }

    for (u16 i = 0; i < mKRegUpdateMaterialNum; i++) {
        s32 index = pMatTable->getMaterialName()->getIndex(mKRegUpdateMaterialName.getName(i));
        if (index != -1) {
            mKRegUpdateMaterialID[i] = index;
        } else {
            mKRegUpdateMaterialID[i] = -1;
        }
    }
}

void J3DAnmTevRegKey::searchUpdateMaterialID(J3DModelData* pModelData) {
    searchUpdateMaterialID(&pModelData->getMaterialTable());
}

void J3DAnimation_FORCE_EMIT(s16 frameMax, f32* pWeight) {
    J3DAnmCluster cluster(frameMax, pWeight);
}
