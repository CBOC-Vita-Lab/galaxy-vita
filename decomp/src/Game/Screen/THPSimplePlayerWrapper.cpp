#include "Game/Screen/THPSimplePlayerWrapper.hpp"
#ifdef TARGET_PC
#include "port/audio_cpu1.h"
#else
#define PORT_AUDIO_TOUCH() ((void)0)
#endif
#include "Game/LiveActor/Nerve.hpp"
#include "Game/Util/MemoryUtil.hpp"
#include "Game/Util/NerveUtil.hpp"
#include <JSystem/JAudio2/JASAiCtrl.hpp>
#include <JSystem/JKernel/JKRHeap.hpp>
#include <cstring>

#ifdef TARGET_PC
// (platform/src/sdk/thp_video.cpp: the decoder copies the compressed picture for its worker threads and needs its length)
extern "C" void port_thp_frame_size(u32 size);
extern "C" void port_thp_held_skip_hint(int allow);
extern "C" int port_thp_last_decode_held(void);
extern "C" void port_thp_movie_closed(void);  // (the decoder writes the movie's summary line to the log)
extern "C" void port_thp_no_frame(void);      // (that line's count of the turns that found no frame read from the card)
extern "C" void port_thp_ring_note(int valid, int have, int soundOnly);  // (movie47: frames read ahead / none read, for the second summary line)
#include "port/diagnostics.h"
#include "port/hot_knob.h"
#include "port/port.h"
#include <cstdlib>
#endif

static u16 VolumeTable[] = {0,     2,     8,     18,    32,    50,    73,    99,    130,   164,   203,   245,   292,   343,   398,   457,
                            520,   587,   658,   733,   812,   895,   983,   1074,  1170,  1269,  1373,  1481,  1592,  1708,  1828,  1952,
                            2080,  2212,  2348,  2488,  2632,  2781,  2933,  3090,  3250,  3415,  3583,  3756,  3933,  4114,  4298,  4487,
                            4680,  4877,  5079,  5284,  5493,  5706,  5924,  6145,  6371,  6600,  6834,  7072,  7313,  7559,  7809,  8063,
                            8321,  8583,  8849,  9119,  9394,  9672,  9954,  10241, 10531, 10826, 11125, 11427, 11734, 12045, 12360, 12679,
                            13002, 13329, 13660, 13995, 14335, 14678, 15025, 15377, 15732, 16092, 16456, 16823, 17195, 17571, 17951, 18335,
                            18723, 19115, 19511, 19911, 20316, 20724, 21136, 21553, 21974, 22398, 22827, 23260, 23696, 24137, 24582, 25031,
                            25484, 25941, 26402, 26868, 27337, 27810, 28288, 28769, 29255, 29744, 30238, 30736, 31238, 31744, 32254, 32768};

static s32 WorkBuffer[16] __attribute__((aligned(32)));
#ifdef TARGET_PC
// PETARI_MOVIE_INHAND (MoviePlayerSimple::exePlaying; from Producdevity's fork, 4c7d7e4): decode() on the game thread for a frame's
// sound only, its picture left out (decodeAudioOnly).
static bool sAudioOnly = false;
// GXV_MOVIE_HOLD (movie36; read once; default 1, 0 = as the original): a turn without a new picture shows the picture of
// the turn before again. The player decodes into two texture sets in turn and drawCurrentFrame() draws the set the next
// picture will go to and then switches sets, whether or not a picture was decoded since the last draw. On a turn that took
// no frame the set it draws therefore still holds the picture BEFORE the one on the screen: the movie steps one picture
// back for a turn (N, N-1, N+1). The original only has such turns when a frame was not read in time; here they are regular:
// the player takes no frame while 8 frames of sound are in hand (PETARI_MOVIE_INHAND), which the console's 60.1 turns a
// second against the movie's 59.94 make happen about every 6 seconds, and a movie of 29.97 pictures a second takes a
// frame every other turn. With the switch such a turn draws the set drawn last and does not switch sets, and reports that
// set's frame number (the newest: a frame whose picture was left out is counted on it too, so the end of the movie is seen).
static bool sPictureSinceDraw = false;
static bool movieHoldOn() {
    return PORT_HOT_KNOB(bool, [] {
        const char* e = getenv("GXV_MOVIE_HOLD");
        return !(e && *e && atoi(e) == 0);
    }());
}
// GXV_MOVIE_RETRY (default 1, 0 = as before): a read of the movie's file that failed. The original stops reading for good (mDvdError: on the Wii the
// disc error screen takes over), so the frames in hand play out and then the last picture stays, silent, for ever; a failure before the first
// picture is a black screen for ever. Now the read is asked for again: half a second after a failure (each has had the drive worker's own retries,
// platform/src/dvd/dvd.cpp), and after kMovieReadTries failures in a row, or when the file is cut short or is no movie, the movie is given up:
// MoviePlayingSequence then goes on as when the player skips it.
static const int kMovieReadTries = 20;
static const int kMovieRetryTurns = 30;
static volatile int sMovieReadFails = 0;  // failures in a row (set in the read's callback)
static volatile int sMovieRetryIn = 0;    // turns until the next try
static volatile bool sMovieBad = false;   // the file cannot be played
static bool movieRetryOn() {
    return PORT_HOT_KNOB(bool, [] {
        const char* e = getenv("GXV_MOVIE_RETRY");
        return !(e && *e && atoi(e) == 0);
    }());
}
static void movieReadFailed() {
    sMovieReadFails = sMovieReadFails + 1;
    sMovieRetryIn = kMovieRetryTurns;
}
extern "C" int port_movie_given_up(void) {
    return movieRetryOn() && (sMovieBad || sMovieReadFails >= kMovieReadTries);
}
#endif
#if defined(TARGET_PC) && PORT_RUNTIME_DIAGNOSTICS
// "movie:" every 10 s while a movie plays: the frames not read in time and the blocks of sound the movie had nothing for. (The audio
// log line sees the mixed blocks arrive on time, not that a movie left them silent.) Counted on the game thread and the mixer's
// thread without a lock: a diagnostic.
static struct {
    u32 turns, decoded, noFrame, blocks, silent;
    s64 at;
} sMovieLog;
void port_movie_log_turn(s32 result) {
    sMovieLog.turns++;
    sMovieLog.decoded += result == 0;
    sMovieLog.noFrame += result == 2;
    const s64 now = port_host_time_ns();
    if (now - sMovieLog.at >= 10000000000ll) {
        if (sMovieLog.at != 0) {
            port_log("movie: %u turns, %u frames, %u not read in time; %u blocks of sound, %u silent", sMovieLog.turns, sMovieLog.decoded,
                     sMovieLog.noFrame, sMovieLog.blocks, sMovieLog.silent);
        }
        sMovieLog = {};
        sMovieLog.at = now;
    }
}
#endif

// One stereo frame of s16 samples.  The original clears with sizeof(s16*),
// which is the same 4 bytes on the Wii but overruns the mix buffer on 64-bit.
#ifdef TARGET_PC
static const u32 kStereoFrameBytes = 2 * sizeof(s16);
#else
static const u32 kStereoFrameBytes = sizeof(s16*);
#endif

THPSimplePlayerStaticAudio THPSimplePlayerWrapper::mStaticAudioPlayer;
THPSimplePlayerWrapper* THPSimplePlayerStaticAudio::mPlayer;

namespace NrvTHPSimplePlayerWrapper {
    NEW_NERVE(HostTypeWait, THPSimplePlayerWrapper, Wait);
    NEW_NERVE(HostTypeReadHeader, THPSimplePlayerWrapper, ReadHeader);
    NEW_NERVE(HostTypeReadFrameComp, THPSimplePlayerWrapper, ReadFrameComp);
    NEW_NERVE(HostTypeReadVideoComp, THPSimplePlayerWrapper, ReadVideoComp);
    NEW_NERVE(HostTypeReadAudioComp, THPSimplePlayerWrapper, ReadAudioComp);
    NEW_NERVE(HostTypeReadPreLoad, THPSimplePlayerWrapper, ReadPreLoad);
};  // namespace NrvTHPSimplePlayerWrapper

namespace {
    void dvdCallBackFunc(s32 a1, DVDFileInfo* pFileInfo) {
        THPSimplePlayerWrapper* player = (THPSimplePlayerWrapper*)pFileInfo->cb.userData;
        player->dvdCallBack(a1);
    }
};  // namespace

THPSimplePlayerWrapper::THPSimplePlayerWrapper(const char* pName) : NerveExecutor(pName) {
    _8 = 0;
    _9 = 0;
    _C = 0;
    _10 = 0;
    mTHPWork = nullptr;
    mOpen = 0;
    mPreFetchState = 0;
    mAudioState = 0;
    mLoop = 0;
    mAudioExist = 0;
    mCurOffset = 0;
    mDvdError = 0;
    mReadProgress = 0;
    mNextDecodeIndex = 0;
    mReadIndex = 0;
    mReadSize = 0;
    mTotalReadFrame = 0;
    mCurrentVolume = 0.0f;
    mTargetVolume = 0.0f;
    mDeltaVolume = 0.0f;
    mRampCount = 0;
    mAudioDecodeIndex = 0;
    mAudioOutputIndex = 0;
    _2F0 = 0;
    _2F4 = 1.0f;
    _2F8 = 0.0f;
    _2FC = 0;
    mSoundBufferIndex = 0;
    _30C = 0;
    _310 = 0;
    mSoundBuffer[0] = new (32) s32[0x230];
    mSoundBuffer[1] = new (32) s32[0x230];
    MR::zeroMemory(mSoundBuffer[0], 0x8C0);
    MR::zeroMemory(mSoundBuffer[1], 0x8C0);
    DCFlushRange(mSoundBuffer[0], 0x8C0);
    DCFlushRange(mSoundBuffer[1], 0x8C0);
    MR::zeroMemory(&mFileInfo, 0x3C);
    MR::zeroMemory(&mHeader, 0x30);
    MR::zeroMemory(&mFrameComp, 0x14);
    MR::zeroMemory(&mVideoInfo, 0xC);
    MR::zeroMemory(&mAudioInfo, 0x10);
    MR::zeroMemory(mReadBuffer, 0xF0);
    MR::zeroMemory(&mTextureSet[0], 0x10);
    MR::zeroMemory(&mTextureSet[1], 0x10);
    MR::zeroMemory(mAudioBuffer, 0xF0);
    initNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeWait));
}

bool THPSimplePlayerWrapper::init(s32 audio) {
    LCEnable();
    if (!THPInit()) {
        return false;
    }

    s32 old = OSDisableInterrupts();
    mSoundBufferIndex = 0;
    initAudio();
    OSRestoreInterrupts(old);
    MR::zeroMemory(mSoundBuffer[0], 0x8C0);
    MR::zeroMemory(mSoundBuffer[1], 0x8C0);
    DCFlushRange(mSoundBuffer[0], 0x8C0);
    DCFlushRange(mSoundBuffer[1], 0x8C0);
    _2F0 = 0;
    _2F4 = 1.0f;
    _2F8 = 0.0f;
    _2FC = 0;
    _8 = 1;
    return true;
}

void THPSimplePlayerWrapper::quit() {
    LCDisable();
    JASDriver::registerMixCallback(nullptr, (JASMixMode)3);
    THPSimplePlayerStaticAudio::mPlayer = nullptr;
    _8 = 0;
}

bool THPSimplePlayerWrapper::open(const char* pName) {
    if (!tryDvdOpen(pName)) {
        return false;
    }

    setNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadHeader));
    return true;
}

bool THPSimplePlayerWrapper::close() {
    if (mOpen) {
        if (mPreFetchState == 0) {
            if (mAudioExist) {
                if (mAudioState == 1) {
                    return false;
                }
            } else {
                mAudioState = 0;
            }

            if (!mReadProgress) {
                mOpen = 0;
                DVDClose(&mFileInfo);
                return true;
            }
        }
    }

    return false;
}

s32 THPSimplePlayerWrapper::getUseTextureCount() const {
    return 2;
}

u32 THPSimplePlayerWrapper::calcNeedMemory() {
    if (!mOpen) {
        return 0;
    }

    u32 size = OSRoundUp32B(mHeader.bufSize) * 20;
    size += OSRoundUp32B(mVideoInfo.xSize * mVideoInfo.ySize * 2);
    size += OSRoundUp32B(mVideoInfo.xSize * mVideoInfo.ySize >> 1 & 0x7FFFFFFE);
    size += OSRoundUp32B(mVideoInfo.xSize * mVideoInfo.ySize >> 1 & 0x7FFFFFFE);

    if (mAudioExist) {
        size += (OSRoundUp32B(mHeader.audioMaxSamples * 4) * 20);
    }

    size += 0x1000;
    return size;
}

bool THPSimplePlayerWrapper::setBuffer(u8* pBuffer) {
    if (mOpen && !mPreFetchState) {
        if (mAudioState == 1) {
            return false;
        }

        u32 ysize = OSRoundUp32B(mVideoInfo.xSize * mVideoInfo.ySize);
        u32 uvsize = OSRoundUp32B(mVideoInfo.xSize * mVideoInfo.ySize / 4);
        mTextureSet[0].ytexture = pBuffer;
        DCInvalidateRange(pBuffer, ysize);
        pBuffer += ysize;
        mTextureSet[0].utexture = pBuffer;
        DCInvalidateRange(pBuffer, uvsize);
        pBuffer += uvsize;
        mTextureSet[0].vtexture = pBuffer;
        DCInvalidateRange(pBuffer, uvsize);
        pBuffer += uvsize;
        mTextureSet[1].ytexture = pBuffer;
        DCInvalidateRange(pBuffer, ysize);
        pBuffer += ysize;
        mTextureSet[1].utexture = pBuffer;
        DCInvalidateRange(pBuffer, uvsize);
        pBuffer += uvsize;
        mTextureSet[1].vtexture = pBuffer;
        DCInvalidateRange(pBuffer, uvsize);
        pBuffer += uvsize;

        for (s32 i = 0; i < 20; i++) {
            mReadBuffer[i].ptr = pBuffer;
            pBuffer += OSRoundUp32B(mHeader.bufSize);
            mReadBuffer[i].isValid = 0;
        }

        if (mAudioExist) {
            for (s32 i = 0; i < 20; i++) {
                mAudioBuffer[i].buffer = (s16*)pBuffer;
                mAudioBuffer[i].curPtr = (s16*)pBuffer;
                mAudioBuffer[i].validSample = 0;
                pBuffer += OSRoundUp32B(mHeader.audioMaxSamples * 4);
            }
        }

        mTHPWork = (void*)pBuffer;
    }

    return true;
}

bool THPSimplePlayerWrapper::preLoad(s32 loop) {
    PORT_AUDIO_TOUCH();  // (GXV_AUDIO_CPU1: the movie's sound state is shared with the audio thread's mix callback; port/audio_cpu1.h)
    if (!mOpen || mPreFetchState) {
        return false;
    }

    mLoop = loop;
    _314 = 20;
    if (!mLoop) {
        if (mHeader.numFrames < 0x14) {
            _314 = mHeader.numFrames;
        }
    }

    setNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadPreLoad));
    return true;
}

bool THPSimplePlayerWrapper::loadStop() {
    PORT_AUDIO_TOUCH();
    if (mOpen && !mAudioState) {
        mPreFetchState = 0;

        if (mReadProgress) {
            DVDCancel(&mFileInfo.cb);
            mReadProgress = 0;
        }

        for (s32 i = 0; i < 0x14; i++) {
            mReadBuffer[i].isValid = 0;
        }

        for (s32 i = 0; i < 0x14; i++) {
            mAudioBuffer[i].validSample = 0;
        }

        mTextureSet[0].frameNumber = -1;
        mTextureSet[1].frameNumber = -1;
#ifdef TARGET_PC
        sPictureSinceDraw = false;
        port_thp_movie_closed();
#endif
        mCurOffset = mHeader.movieDataOffsets;
        mReadSize = mHeader.firstFrameSize;
        mReadIndex = 0;
        mTotalReadFrame = 0;
        mDvdError = 0;
        mNextDecodeIndex = 0;
        mAudioDecodeIndex = 0;
        mAudioOutputIndex = 0;
        mCurrentVolume = mTargetVolume;
        mRampCount = 0;
        _310 = 0;
        return true;
    }

    return false;
}

s32 THPSimplePlayerWrapper::decode(s32 audio) {
    PORT_AUDIO_TOUCH();
    bool isValid = mReadBuffer[mNextDecodeIndex].isValid == true;
#ifdef TARGET_PC
    {
        // movie47: how far ahead of the player the card is (a count for the movie's summary; nothing changes)
        int valid = 0;
        for (int i = 0; i < 20; i++) {
            valid += mReadBuffer[i].isValid == true;
        }
        port_thp_ring_note(valid, isValid ? 1 : 0, sAudioOnly ? 1 : 0);
    }
#endif
    if (isValid) {
        u32* compSize = (u32*)mReadBuffer[mNextDecodeIndex].ptr + 2;
        u8* ptr = mReadBuffer[mNextDecodeIndex].ptr + mFrameComp.numComponents * 4 + 8;

        if (mAudioExist) {
            if (audio < 0 || audio >= mAudioInfo.sndNumTracks) {
                return 4;
            }

            if (mAudioBuffer[mAudioDecodeIndex].validSample == 0) {
                for (s32 i = 0; i < mFrameComp.numComponents; i++) {
                    switch (mFrameComp.frameComp[i]) {
                    case 0:
#ifdef TARGET_PC
                        port_thp_frame_size(*compSize);
                        if (sAudioOnly) {
                            // (PETARI_MOVIE_INHAND: the frame's picture is left out; the picture last decoded stays on screen under
                            // this frame's number, so the end of the movie is still seen)
                            const u32 validSlot = (!movieHoldOn() || sPictureSinceDraw || mTextureSet[_310 ^ 1].frameNumber < 0)
                                                      ? _310 : (_310 ^ 1);
                            mTextureSet[validSlot].frameNumber = mReadBuffer[mNextDecodeIndex].frameNumber;
                            break;
                        }
#endif
                        if (!videoDecode(ptr)) {
                            return 1;
                        }
                        break;
                    case 1:
                        u32 sample = THPAudioDecode(mAudioBuffer[mAudioDecodeIndex].buffer, ptr + (*compSize) * audio, 0);
                        s32 interrupt = OSDisableInterrupts();
                        mAudioBuffer[mAudioDecodeIndex].validSample = sample;
                        mAudioBuffer[mAudioDecodeIndex].curPtr = mAudioBuffer[mAudioDecodeIndex].buffer;
                        OSRestoreInterrupts(interrupt);
                        mAudioDecodeIndex++;

                        if (mAudioDecodeIndex >= 20) {
                            mAudioDecodeIndex = 0;
                        }

                        break;
                    }

                    ptr += *compSize;
                    compSize++;
                }
            } else {
                return 3;
            }
        } else {
            for (s32 i = 0; i < mFrameComp.numComponents; i++) {
                switch (mFrameComp.frameComp[i]) {
                case 0:
#ifdef TARGET_PC
                    port_thp_frame_size(*compSize);
#endif
                    if (!videoDecode(ptr)) {
                        return 1;
                    }
                    break;
                }

                ptr += *compSize;
                compSize++;
            }
        }

        mReadBuffer[mNextDecodeIndex].isValid = 0;
        mNextDecodeIndex = getNextBuffer(mNextDecodeIndex);
        checkPrefetch();
        return 0;
    }

#ifdef TARGET_PC
    port_thp_no_frame();
#endif
    return 2;
}

#ifdef TARGET_PC
// The frames of sound decoded and not played yet; -1: this movie has no sound.
s32 THPSimplePlayerWrapper::audioFramesInHand() const {
    if (!mAudioExist) {
        return -1;
    }
    s32 frames = 0;
    for (s32 i = 0; i < 20; i++) {
        frames += mAudioBuffer[i].validSample != 0;
    }
    return frames;
}

// The next frame's sound, its picture left out.
s32 THPSimplePlayerWrapper::decodeAudioOnly(s32 audio) {
    sAudioOnly = true;
    const s32 result = decode(audio);
    sAudioOnly = false;
    return result;
}
#endif

s32 THPSimplePlayerWrapper::drawCurrentFrame(_GXRenderModeObj* rmode, u32 x, u32 y, u32 polyW, u32 polyH) {
#ifdef TARGET_PC
    if (movieHoldOn() && !sPictureSinceDraw && mTextureSet[_310 ^ 1].frameNumber >= 0) {
        // (GXV_MOVIE_HOLD: no picture was decoded since the last draw; the set drawn then is drawn again, the sets stay as they are)
        const u32 shown = _310 ^ 1;
        THPGXYuv2RgbSetup(rmode);
        THPGXYuv2RgbDraw(mTextureSet[shown].ytexture, mTextureSet[shown].utexture, mTextureSet[shown].vtexture, x, y, mVideoInfo.xSize,
                         mVideoInfo.ySize, polyW, polyH);
        THPGXRestore();
        return mTextureSet[shown].frameNumber;
    }
    sPictureSinceDraw = false;
#endif
    if (mTextureSet[_310].frameNumber < 0) {
        return -1;
    }

    THPGXYuv2RgbSetup(rmode);
    THPGXYuv2RgbDraw(mTextureSet[_310].ytexture, mTextureSet[_310].utexture, mTextureSet[_310].vtexture, x, y, mVideoInfo.xSize, mVideoInfo.ySize,
                     polyW, polyH);
    THPGXRestore();
    s32 ret = mTextureSet[_310].frameNumber;
    _310 = _310 == 0;
    return ret;
}

bool THPSimplePlayerWrapper::getVideoInfo(THPVideoInfo* pInfo) const {
    if (!mOpen) {
        return false;
    }

    memcpy(pInfo, &mVideoInfo, sizeof(mVideoInfo));
    return true;
}

f32 THPSimplePlayerWrapper::getFrameRate() const {
    if (mOpen) {
        return mHeader.frameRate;
    }

    return 0.0f;
}

s32 THPSimplePlayerWrapper::getTotalFrame() const {
    if (mOpen) {
        return mHeader.numFrames;
    }

    return 0;
}

bool THPSimplePlayerWrapper::videoDecode(u8* pFile) {
#ifdef TARGET_PC
    const bool canSkipHeld = movieHoldOn() && !sPictureSinceDraw && mTextureSet[_310 ^ 1].frameNumber >= 0;
    port_thp_held_skip_hint(canSkipHeld ? 1 : 0);
#endif
    if (THPVideoDecode(pFile, mTextureSet[_310].ytexture, mTextureSet[_310].utexture, mTextureSet[_310].vtexture, mTHPWork)) {
        return false;
    }

#ifdef TARGET_PC
    if (port_thp_last_decode_held()) {
        const u32 validSlot = sPictureSinceDraw ? _310 : (_310 ^ 1);
        mTextureSet[validSlot].frameNumber = mReadBuffer[mNextDecodeIndex].frameNumber;
        return true;
    }
    sPictureSinceDraw = true;
#endif
    mTextureSet[_310].frameNumber = mReadBuffer[mNextDecodeIndex].frameNumber;
    return true;
}

void THPSimplePlayerWrapper::readFrameAsync() {
    if (!mDvdError && mPreFetchState != 0) {
        if (mTotalReadFrame > mHeader.numFrames - 1) {
            if (mLoop == 1) {
                mTotalReadFrame = 0;
                mCurOffset = mHeader.movieDataOffsets;
                mReadSize = mHeader.firstFrameSize;
            } else {
                return;
            }
        }

        mReadProgress = 1;
        mFileInfo.cb.userData = this;

        if (DVDReadAsyncPrio(&mFileInfo, mReadBuffer[mReadIndex].ptr, mReadSize, mCurOffset, ::dvdCallBackFunc, 2) != 1) {
            mReadProgress = 0;
            mDvdError = 1;
        }
    }

    return;
}

void THPSimplePlayerWrapper::checkPrefetch() {
    BOOL in = OSDisableInterrupts();
    bool isValid = mReadBuffer[mReadIndex].isValid == true;
    if (!isValid && !mReadProgress) {
        readFrameAsync();
    }

    OSRestoreInterrupts(in);
}

void THPSimplePlayerWrapper::dvdCallBack(s32 result) {
    if (result == -1) {
        mDvdError = 1;
#ifdef TARGET_PC
        if (movieRetryOn()) {
            mReadProgress = 0;  // (nothing is under way: portRetryRead asks again)
            movieReadFailed();
        }
#endif
        return;
    } else if (result == -3) {
        return;
    }

    mReadProgress = 0;
    mReadBuffer[mReadIndex].frameNumber = mTotalReadFrame;
    mTotalReadFrame++;
    mReadBuffer[mReadIndex].isValid = 1;
    mCurOffset += mReadSize;
    mReadSize = *(u32*)mReadBuffer[mReadIndex].ptr;
#ifdef TARGET_PC
    sMovieReadFails = 0;
    if (movieRetryOn() && !portCheckReadSize()) {
        mDvdError = 1;
        return;
    }
#endif
    int index = mReadIndex;
    index = getNextBuffer(index);
    mReadIndex = index;

    bool valid = mReadBuffer[index].isValid == TRUE;

    if (!valid) {
        readFrameAsync();
    }
}

#ifdef TARGET_PC
// The size of the next frame (from the frame just read) when there is a next one: 0 past the end of a file cut short, and never more than a read buffer holds.
bool THPSimplePlayerWrapper::portCheckReadSize() {
    if (mTotalReadFrame <= mHeader.numFrames - 1 && ((u32)mReadSize == 0 || (u32)mReadSize > OSRoundUp32B(mHeader.bufSize))) {
        sMovieBad = true;
        return false;
    }
    return true;
}

// A movie begins (MoviePlayerSimple::startMovie): what the one before left does not count.
void THPSimplePlayerWrapper::portRetryReset() {
    sMovieReadFails = 0;
    sMovieRetryIn = 0;
    sMovieBad = false;
}

// Every turn of the movie player (GXV_MOVIE_RETRY): a failed read is asked for again.
void THPSimplePlayerWrapper::portRetryRead() {
    if (!movieRetryOn() || sMovieReadFails == 0 || sMovieBad || sMovieReadFails >= kMovieReadTries) {
        return;
    }
    if (sMovieRetryIn > 0) {
        if (sMovieRetryIn == kMovieRetryTurns) {
            port_log_summary("movie: a read failed at %u (%d in a row): asked for again in %d turns (GXV_MOVIE_RETRY)", (unsigned)(mOpen ? mCurOffset : _C),
                             (int)sMovieReadFails, kMovieRetryTurns);
        }
        sMovieRetryIn = sMovieRetryIn - 1;
        return;
    }
    BOOL in = OSDisableInterrupts();
    if (mOpen && mPreFetchState != 0) {
        if (mDvdError && !mReadProgress) {
            mDvdError = 0;
            sMovieRetryIn = -1;  // (under way)
            readFrameAsync();
        }
    } else if (sMovieRetryIn == 0) {
        // (the header, the component list or a frame before the first picture: the same step again)
        const Nerve* steps[] = {GET_NERVE(THPSimplePlayerWrapper, HostTypeReadHeader),    GET_NERVE(THPSimplePlayerWrapper, HostTypeReadFrameComp),
                                GET_NERVE(THPSimplePlayerWrapper, HostTypeReadVideoComp), GET_NERVE(THPSimplePlayerWrapper, HostTypeReadAudioComp),
                                GET_NERVE(THPSimplePlayerWrapper, HostTypeReadPreLoad)};
        for (u32 i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
            if (isNerve(steps[i])) {
                sMovieRetryIn = -1;
                setNerve(steps[i]);
                break;
            }
        }
    }
    OSRestoreInterrupts(in);
}
#endif

void THPSimplePlayerWrapper::readAsyncCallBack(s32 a1) {
#ifdef TARGET_PC
    if (a1 >= 0) {
        sMovieReadFails = 0;
    } else if (a1 == -1) {
        movieReadFailed();
    }
#endif
    if (a1 < 0) {
        if (!isNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadHeader)) && !isNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadFrameComp)) &&
            !isNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadVideoComp)) &&
            !isNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadAudioComp))) {
            isNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadPreLoad));
        }

        DVDClose(&mFileInfo);
        return;
    }

    if (isNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadHeader))) {
        endReadHeader();
#ifdef TARGET_PC
        if (movieRetryOn() && sMovieBad) {
            return;
        }
#endif
        setNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadFrameComp));
        return;
    }

    if (isNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadFrameComp))) {
        _10 = 0;
        endReadFrameComp();
#ifdef TARGET_PC
        if (!checkComponentsInFrame(_10)) {
            sMovieBad = true;  // (no picture and no sound listed: nothing would be read next)
        }
#else
        checkComponentsInFrame(_10);
#endif
        return;
    }

    if (isNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadVideoComp))) {
        endReadVideoComp();
        if (tryFinishDvdOpen()) {
            return;
        }

        checkComponentsInFrame(_10);
        return;
    }

    if (isNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadAudioComp))) {
        endReadAudioComp();
        if (tryFinishDvdOpen()) {
            return;
        }

        checkComponentsInFrame(_10);
        return;
    }

    if (isNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadPreLoad))) {
        endReadPreLoadOne();
#ifdef TARGET_PC
        if (movieRetryOn() && !portCheckReadSize()) {
            return;
        }
#endif
        setNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadPreLoad));
    }
}

s32 THPSimplePlayerWrapper::getNextBuffer(u32 idx) const {
    return ((idx) + 1 >= 0x14 ? 0 : (idx) + 1);
}

bool THPSimplePlayerWrapper::tryDvdOpen(const char* pFileName) {
    if (!_8) {
        return false;
    }

    if (mOpen) {
        return false;
    }

    MR::zeroMemory(&mVideoInfo, sizeof(THPVideoInfo));
    MR::zeroMemory(&mAudioInfo, sizeof(THPAudioInfo));

    if (!DVDOpen(pFileName, &mFileInfo)) {
        return false;
    }

    _C = 0;
    _9 = 0;
    return true;
}

void THPSimplePlayerWrapper::setupParams() {
    mCurOffset = mHeader.movieDataOffsets;
    mReadSize = mHeader.firstFrameSize;
    mReadIndex = 0;
    mTotalReadFrame = 0;
    mDvdError = 0;
    mTextureSet[0].frameNumber = -1;
    mTextureSet[1].frameNumber = -1;
    mNextDecodeIndex = 0;
    mPreFetchState = 0;
    mAudioState = 0;
    mLoop = 0;
    mOpen = 1;
    _310 = 0;
#ifdef TARGET_PC
    sPictureSinceDraw = false;
#endif
    resetAudioParams();
}

namespace {
    void readAsyncCallBackFunc(s32 a1, DVDFileInfo* pInfo) {
        THPSimplePlayerWrapper* player = (THPSimplePlayerWrapper*)pInfo->cb.userData;
        player->readAsyncCallBack(a1);
    }
};  // namespace

void THPSimplePlayerWrapper::exeWait() {
}

void THPSimplePlayerWrapper::exeReadHeader() {
    if (MR::isFirstStep(this)) {
        mFileInfo.cb.userData = this;
        DVDReadAsyncPrio(&mFileInfo, WorkBuffer, 64, _C, ::readAsyncCallBackFunc, 2);
    }
}

void THPSimplePlayerWrapper::exeReadFrameComp() {
    if (MR::isFirstStep(this)) {
        mFileInfo.cb.userData = this;
        _C = mHeader.compInfoDataOffsets;
        DVDReadAsyncPrio(&mFileInfo, WorkBuffer, 32, _C, ::readAsyncCallBackFunc, 2);
    }
}

void THPSimplePlayerWrapper::exeReadVideoComp() {
    if (MR::isFirstStep(this)) {
        mFileInfo.cb.userData = this;
        DVDReadAsyncPrio(&mFileInfo, WorkBuffer, 32, _C, ::readAsyncCallBackFunc, 2);
    }
}

void THPSimplePlayerWrapper::exeReadAudioComp() {
    if (MR::isFirstStep(this)) {
        mFileInfo.cb.userData = this;
        DVDReadAsyncPrio(&mFileInfo, WorkBuffer, 32, _C, ::readAsyncCallBackFunc, 2);
    }
}

void THPSimplePlayerWrapper::endReadHeader() {
    memcpy(&mHeader, WorkBuffer, sizeof(mHeader));
#ifdef TARGET_PC
    // (an empty or cut-off file reads as zeros. The magic and the version are not asked: a mismatch has never stopped a movie here)
    if (mHeader.numFrames == 0 || mHeader.firstFrameSize == 0 || mHeader.firstFrameSize > OSRoundUp32B(mHeader.bufSize)) {
        sMovieBad = true;
    }
#endif
    if (strcmp(mHeader.magic, "THP")) {
        DVDClose(&mFileInfo);
        return;
    }

    if (mHeader.version != 0x11000) {
        DVDClose(&mFileInfo);
    }
}

void THPSimplePlayerWrapper::endReadFrameComp() {
    memcpy(&mFrameComp, WorkBuffer, sizeof(mFrameComp));
    mAudioExist = 0;
    _C += 0x14;
}

void THPSimplePlayerWrapper::endReadVideoComp() {
    memcpy(&mVideoInfo, WorkBuffer, sizeof(mVideoInfo));
    _C += 12;
    _10++;
}

void THPSimplePlayerWrapper::endReadAudioComp() {
    memcpy(&mAudioInfo, WorkBuffer, sizeof(mAudioInfo));
    mAudioExist = 1;
    _C += 0x10;
    _10++;
}

void THPSimplePlayerWrapper::exeReadPreLoad() {
    if (MR::isFirstStep(this)) {
        DVDReadAsyncPrio(&mFileInfo, mReadBuffer[mReadIndex].ptr, mReadSize, mCurOffset, ::readAsyncCallBackFunc, 2);
    }

    if (!_314) {
        mPreFetchState = 1;
        setNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeWait));
    }
}

void THPSimplePlayerWrapper::endReadPreLoadOne() {
    mCurOffset += mReadSize;
    mReadSize = *(s32*)mReadBuffer[mReadIndex].ptr;
    mReadBuffer[mReadIndex].isValid = 1;
    mReadBuffer[mReadIndex].frameNumber = mTotalReadFrame;
    mReadIndex = getNextBuffer(mReadIndex);
    mTotalReadFrame++;

    if (mTotalReadFrame > mHeader.numFrames - 1 && mLoop == 1) {
        mTotalReadFrame = 0;
        mCurOffset = mHeader.movieDataOffsets;
        mReadSize = mHeader.firstFrameSize;
    }

    _314--;
}

bool THPSimplePlayerWrapper::checkComponentsInFrame(s32 comp) {
    if (comp < 0 || mFrameComp.numComponents <= comp) {
        return false;
    }

    switch (mFrameComp.frameComp[comp]) {
    case 0:
        setNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadVideoComp));
        return true;
    case 1:
        setNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadAudioComp));
        return true;
    }

    return false;
}

bool THPSimplePlayerWrapper::tryFinishDvdOpen() {
    if (_10 < mFrameComp.numComponents) {
        return false;
    }

    setupParams();
    _9 = 1;
    setNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeWait));
    return true;
}

void THPSimplePlayerWrapper::initAudio() {
    if (!SCGetSoundMode()) {
        _30C = 1;
    } else {
        _30C = 0;
    }

    THPSimplePlayerStaticAudio::mPlayer = this;
    JASDriver::registerMixCallback(THPSimplePlayerStaticAudio::audioCallback, (JASMixMode)3);
}

bool THPSimplePlayerWrapper::isAudioProcessValid() {
    if (mOpen && mAudioExist) {
        return true;
    }

    return false;
}

s16* THPSimplePlayerWrapper::audioCallback(s32 sample) {
    if (!isAudioProcessValid()) {
        return nullptr;
    }

    s32 en = OSEnableInterrupts();
    mSoundBufferIndex ^= 1;
    mixAudio((s16*)mSoundBuffer[mSoundBufferIndex], sample);
    OSRestoreInterrupts(en);
    return (s16*)mSoundBuffer[mSoundBufferIndex];
}

void THPSimplePlayerWrapper::mixAudio(s16* pDest, u32 sample) {
    u32 sampleNum, requestSample;
    s32 mix;
    s16 *libsrc, *thpsrc;
    u16 attenuation;

    if (isAudioProcessValid()) {
#if defined(TARGET_PC) && PORT_RUNTIME_DIAGNOSTICS
        sMovieLog.blocks++;
#endif
        if (_2F0) {
            _2F0 = 0;
            _2F4 = 0.0f;
            _2F8 = 0.001f;
            _2FC = 4800;

            s32 idx1 = (mAudioOutputIndex + 1) % 0x14;
            s32 idx2 = (mAudioOutputIndex + 2) % 0x14;
            if (!mAudioBuffer[idx1].validSample || !mAudioBuffer[idx2].validSample) {
                MR::zeroMemory(pDest, sample * kStereoFrameBytes);
                return;
            }
        } else if (!mAudioBuffer[(mAudioOutputIndex + 1) % 0x14].validSample) {
#if defined(TARGET_PC) && PORT_RUNTIME_DIAGNOSTICS
            sMovieLog.silent++;
#endif
            MR::zeroMemory(pDest, sample * kStereoFrameBytes);
            return;
        }

        do {
            if (mAudioBuffer[mAudioOutputIndex].validSample) {
                if (mAudioBuffer[mAudioOutputIndex].validSample >= sample) {
                    sampleNum = sample;
                } else {
                    sampleNum = mAudioBuffer[mAudioOutputIndex].validSample;
                }

                thpsrc = mAudioBuffer[mAudioOutputIndex].curPtr;

                for (u32 i = 0; i < sampleNum; i++) {
                    if (mRampCount) {
                        mRampCount--;
                        mCurrentVolume += mDeltaVolume;
                    } else {
                        mCurrentVolume = mTargetVolume;
                    }

                    f32 vol = mCurrentVolume;

                    if (_2FC > 0) {
                        s32 v19 = _2FC - 1;
                        vol = 0.0f;
                        _2FC = v19;
                        if (v19 < 0) {
                            _2FC = 0;
                        }
                    } else if (_2F4 < 1.0f) {
                        vol = mCurrentVolume * _2F4;
                        f32 v20 = _2F4 + _2F8;
                        _2F4 += _2F8;

                        if (v20 >= 1.0f) {
                            _2F4 = 1.0f;
                            _2F8 = 0.0f;
                        }
                    }

                    attenuation = VolumeTable[(s32)vol];
                    mix = ((attenuation * (*thpsrc)) >> 15);

                    if (mix < -32768) {
                        mix = -32768;
                    }

                    if (mix > 32767) {
                        mix = 32767;
                    }

                    *pDest = (s16)mix;
                    *thpsrc = 0;
                    pDest++;
                    thpsrc++;

                    mix = ((attenuation * (*thpsrc)) >> 15);

                    if (mix < -32768) {
                        mix = -32768;
                    }
                    if (mix > 32767) {
                        mix = 32767;
                    }

                    *pDest = (s16)mix;
                    *thpsrc = 0;
                    pDest++;
                    thpsrc++;

                    if (_30C) {
                        s32 diff = *(pDest - 2) + (*(pDest - 1));
                        f32 v16 = (diff / 2);
                        *(pDest - 1) = *(pDest - 2) = 0.707f * v16;
                    }
                }

                sample -= sampleNum;
                mAudioBuffer[mAudioOutputIndex].validSample -= sampleNum;
                mAudioBuffer[mAudioOutputIndex].curPtr = thpsrc;

                if (mAudioBuffer[mAudioOutputIndex].validSample == 0) {
                    mAudioOutputIndex++;
                    if (mAudioOutputIndex >= 0x14) {
                        mAudioOutputIndex = 0;
                    }
                }
                if (sample == 0)
                    break;
            } else {
                MR::zeroMemory(pDest, sample * kStereoFrameBytes);
                return;
            }
        } while (true);

    } else {
        MR::zeroMemory(pDest, sample * kStereoFrameBytes);
    }
}

void THPSimplePlayerWrapper::resetAudioParams() {
    mAudioDecodeIndex = 0;
    mAudioOutputIndex = 0;
    MR::zeroMemory(mAudioBuffer, 0xF0);

    for (s32 i = 0; i < 20; i++) {
        mAudioBuffer[i].validSample = 0;
    }

    mRampCount = 0;
    mCurrentVolume = 127.0f;
    mTargetVolume = 127.0f;
}

bool THPSimplePlayerWrapper::setVolume(s32 volume, s32 time) {
    PORT_AUDIO_TOUCH();
    if (!isAudioProcessValid()) {
        return false;
    }

    if (volume > 127) {
        volume = 127;
    }

    if (volume < 0) {
        volume = 0;
    }

    if (time > 60000) {
        time = 60000;
    }

    if (time < 0) {
        time = 0;
    }

    s32 en = OSEnableInterrupts();
    mTargetVolume = (f32)volume;

    if (time > 0) {
        mRampCount = 32 * time;
        mDeltaVolume = (mTargetVolume - mCurrentVolume) / (f32)mRampCount;
    } else {
        mRampCount = 0;
        mCurrentVolume = mTargetVolume;
    }

    OSRestoreInterrupts(en);
    return true;
}

bool THPSimplePlayerWrapper::isPreLoading() const {
    return isNerve(GET_NERVE(THPSimplePlayerWrapper, HostTypeReadPreLoad));
}

void THPSimplePlayerWrapper::setUnpauseFrameFlag() {
    s32 en = OSDisableInterrupts();
    _2F0 = 1;
    OSRestoreInterrupts(en);
}

s16* THPSimplePlayerStaticAudio::audioCallback(s32 audio) {
    THPSimplePlayerWrapper* player = THPSimplePlayerStaticAudio::mPlayer;
    if (player == nullptr) {
        return nullptr;
    }

    return player->audioCallback(audio);
}

THPSimplePlayerStaticAudio::THPSimplePlayerStaticAudio() {
}
