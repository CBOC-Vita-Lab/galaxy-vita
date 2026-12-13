#pragma inline_max_size(250)
#include "JSystem/JKernel/JKRDvdRipper.hpp"
#include "JSystem/JKernel/JKRCompression.hpp"
#include "JSystem/JKernel/JKRDecomp.hpp"
#include "JSystem/JKernel/JKRDvdFile.hpp"
#include "JSystem/JUtility/JUTException.hpp"
#include <cstring>
#include <stdint.h>

#ifdef TARGET_PC
extern "C" void port_irq_poll(void);
extern "C" int64_t port_host_time_ns(void);
extern "C" void port_load_note_decomp(uint32_t bytes, int64_t ns) __attribute__((weak));  // (cook24: the load-split census, platform/src/dvd/dvd.cpp)
#endif

JSUList< JKRDMCommand > JKRDvdRipper::sDvdAsyncList = JSUList< JKRDMCommand >();

static int JKRDecompressFromDVD(JKRDvdFile*, void*, u32, u32, u32, u32, u32*);
static inline int decompSZS_subroutine(u8*, u8*);
static u8* firstSrcData();
static u8* nextSrcData(u8*);

static OSMutex decompMutex;
static bool data_80451458;
alignas(32) static u8 sDvdStage[256 * 1024];

static void ensureDecompMutex() {
    BOOL interrupts = OSDisableInterrupts();
    if (data_80451458 == false) {
        OSInitMutex(&decompMutex);
        data_80451458 = true;
    }
    OSRestoreInterrupts(interrupts);
}

void* JKRDvdRipper::loadToMainRAM(char const* name, u8* dst, JKRExpandSwitch expandSwitch, u32 dstLength, JKRHeap* heap,
                                  JKRDvdRipper::EAllocDirection allocDirection, u32 offset, int* pCompression, u32* param_8) {
    JKRDvdFile file;

    if (!file.open(name)) {
        return nullptr;
    }

    return JKRDvdToMainRam(&file, dst, expandSwitch, dstLength, heap, allocDirection, offset, pCompression, param_8);
}

void* JKRDvdRipper::loadToMainRAM(s32 entryNumber, u8* dst, JKRExpandSwitch expandSwitch, u32 dstLength, JKRHeap* heap,
                                  JKRDvdRipper::EAllocDirection allocDirection, u32 offset, int* pCompression, u32* param_8) {
    JKRDvdFile file;
    if (!file.open(entryNumber)) {
        return nullptr;
    }
    return JKRDvdToMainRam(&file, dst, expandSwitch, dstLength, heap, allocDirection, offset, pCompression, param_8);
}

bool JKRDvdRipper::errorRetry = true;

void* JKRDvdRipper::loadToMainRAM(JKRDvdFile* dvdFile, u8* dst, JKRExpandSwitch expandSwitch, u32 dstLength, JKRHeap* heap,
                                  JKRDvdRipper::EAllocDirection allocDirection, u32 offset, int* pCompression, u32* param_8) {
    s32 readSize;
    s32 fileSizeAligned;
    bool hasAllocated = false;
    JKRCompression compression = COMPRESSION_NONE;
    u32 expandSize = 0;
    u8* mem = nullptr;
    alignas(32) u8 first32[0x20];
    bool haveFirst32 = false;

    const u32 fileSize = dvdFile->getFileSize();
    fileSizeAligned = ALIGN_NEXT(fileSize, 32);
    if (expandSwitch == EXPAND_SWITCH_UNKNOWN1 && offset == 0 && fileSizeAligned > 0 &&
        fileSizeAligned <= static_cast< s32 >(sizeof(sDvdStage))) {
        ensureDecompMutex();
        OSLockMutex(&decompMutex);
        int readBytes = 0;
        while (true) {
            readBytes = DVDReadPrio(dvdFile->getFileInfo(), sDvdStage, fileSizeAligned, 0, 2);
            if (readBytes >= static_cast< int >(fileSize))
                break;

            if (readBytes == -3 || readBytes >= 0 || errorRetry == false) {
                OSUnlockMutex(&decompMutex);
                return nullptr;
            }

            VIWaitForRetrace();
        }
        DCInvalidateRange(sDvdStage, fileSizeAligned);

        compression = JKRCheckCompressed_noASR(sDvdStage);
        expandSize = JKRDecompExpandSize(sDvdStage);
        if (pCompression)
            *pCompression = static_cast< int >(compression);

        if (compression == COMPRESSION_NONE) {
            u32 copySize = static_cast< u32 >(fileSizeAligned);
            if (copySize > static_cast< u32 >(readBytes)) {
                copySize = static_cast< u32 >(readBytes);
            }
            if (dstLength != 0 && copySize > dstLength) {
                copySize = dstLength;
            }
            if (dst == nullptr) {
                dst = reinterpret_cast< u8* >(
                    JKRAllocFromHeap(heap, copySize, allocDirection == ALLOC_DIRECTION_FORWARD ? 32 : -32));
                if (dst == nullptr) {
                    OSUnlockMutex(&decompMutex);
                    return nullptr;
                }
            }
            std::memcpy(dst, sDvdStage, copySize);
            DCStoreRangeNoSync(dst, copySize);
            if (param_8) {
                *param_8 = copySize;
            }
            OSUnlockMutex(&decompMutex);
            return dst;
        }
        if (compression == COMPRESSION_YAZ0 || compression == COMPRESSION_YAY0) {
            if (readBytes < 16 || expandSize == 0) {
                OSUnlockMutex(&decompMutex);
                return nullptr;
            }
            if (dstLength != 0 && expandSize > dstLength) {
                expandSize = dstLength;
            }
            if (dst == nullptr) {
                dst = reinterpret_cast< u8* >(
                    JKRAllocFromHeap(heap, expandSize, allocDirection == ALLOC_DIRECTION_FORWARD ? 32 : -32));
                if (dst == nullptr) {
                    OSUnlockMutex(&decompMutex);
                    return nullptr;
                }
            }
            JKRDecomp::decode(sDvdStage, dst, expandSize, 0);
            DCStoreRangeNoSync(dst, expandSize);
            if (param_8) {
                *param_8 = expandSize;
            }
            OSUnlockMutex(&decompMutex);
            return dst;
        }
        OSUnlockMutex(&decompMutex);
        return nullptr;
    }

    if (expandSwitch == EXPAND_SWITCH_UNKNOWN1) {
        u8 buffer[0x3F];
        u8* bufPtr = reinterpret_cast< u8* >(ALIGN_NEXT(reinterpret_cast< uintptr_t >(buffer), 32));
        const int wantHdr = (fileSize < 0x20u) ? static_cast< int >(fileSize) : 0x20;
        while (true) {
            int readBytes = DVDReadPrio(dvdFile->getFileInfo(), bufPtr, 0x20, 0, 2);
            if (readBytes >= wantHdr)
                break;

            if (readBytes == -3 || readBytes >= 0 || errorRetry == false)
                return nullptr;

            VIWaitForRetrace();
        }
        DCInvalidateRange(bufPtr, 0x20);

        compression = JKRCheckCompressed_noASR(bufPtr);
        expandSize = JKRDecompExpandSize(bufPtr);
        if (offset == 0) {
            std::memcpy(first32, bufPtr, 0x20);
            haveFirst32 = true;
        }
    }

    if (pCompression)
        *pCompression = static_cast< int >(compression);

    if (expandSwitch == EXPAND_SWITCH_UNKNOWN1 && compression != COMPRESSION_NONE) {
        if (dstLength != 0 && expandSize > dstLength) {
            expandSize = dstLength;
        }
        if (dst == nullptr) {
            dst = reinterpret_cast< u8* >(JKRAllocFromHeap(heap, expandSize, allocDirection == ALLOC_DIRECTION_FORWARD ? 32 : -32));
            hasAllocated = true;
        }
        if (dst == nullptr)
            return nullptr;
        if (compression == COMPRESSION_YAY0) {
            mem = reinterpret_cast< u8* >(JKRAllocFromHeap((heap), fileSizeAligned, 32));
            if (mem == nullptr) {
                if (hasAllocated == true) {
                    JKRFree(dst);
                }
                return nullptr;
            }
        }
    } else {
        if (offset > static_cast< u32 >(fileSizeAligned))
            return nullptr;
        JKRCompression compression2 = COMPRESSION_NONE;
        if (compression == COMPRESSION_NONE && offset != 0) {
            u8 buffer[0x3F];
            u8* bufPtr = reinterpret_cast< u8* >(ALIGN_NEXT(reinterpret_cast< uintptr_t >(buffer), 32));
            const u32 remAtOff = (offset < fileSize) ? (fileSize - offset) : 0u;
            const int wantOff = (remAtOff < 32u) ? static_cast< int >(remAtOff) : 32;
            while (true) {
                int readBytes = DVDReadPrio(dvdFile->getFileInfo(), bufPtr, 32, static_cast< s32 >(offset), 2);
                if (readBytes >= wantOff)
                    break;

                if (readBytes == -3 || readBytes >= 0 || !errorRetry) {
                    return nullptr;
                }
                VIWaitForRetrace();
            }
            DCInvalidateRange(bufPtr, 32);

            compression2 = JKRCheckCompressed_noASR(bufPtr);
            std::memcpy(first32, bufPtr, 0x20);
            haveFirst32 = true;
        }
        if (dst == nullptr) {
            u32 size = fileSizeAligned - offset;
            if (compression == COMPRESSION_NONE && compression2 == COMPRESSION_YAZ0 && expandSwitch == EXPAND_SWITCH_UNKNOWN1) {
                size = JKRDecompExpandSize(first32);
            }
            if ((dstLength != 0) && (size > dstLength))
                size = dstLength;

            dst = reinterpret_cast< u8* >(JKRAllocFromHeap(heap, size, allocDirection == ALLOC_DIRECTION_FORWARD ? 32 : -32));
            hasAllocated = true;
        }
        if (dst == nullptr)
            return nullptr;

        if (compression == COMPRESSION_NONE) {
            if ((compression2 == COMPRESSION_NONE || expandSwitch == EXPAND_SWITCH_UNKNOWN2) || expandSwitch == EXPAND_SWITCH_UNKNOWN0) {
                readSize = fileSizeAligned - offset;
                if (dstLength != 0 && dstLength < readSize)
                    readSize = dstLength;
                if (haveFirst32) {
                    if (readSize <= 0x20) {
                        if (readSize > 0) {
                            std::memcpy(dst, first32, readSize);
                        }
                        if (param_8) {
                            *param_8 = readSize;
                        }
                        return dst;
                    }
                    std::memcpy(dst, first32, 0x20);
                    const u32 tailOff = offset + 0x20u;
                    const u32 remTail = (tailOff < fileSize) ? (fileSize - tailOff) : 0u;
                    const u32 tailReq = static_cast< u32 >(readSize - 0x20);
                    const int wantTail = static_cast< int >(tailReq < remTail ? tailReq : remTail);
                    while (true) {
                        int readBytes = DVDReadPrio(dvdFile->getFileInfo(), dst + 0x20, readSize - 0x20, static_cast< s32 >(tailOff), 2);
                        if (readBytes >= wantTail)
                            break;

                        if (readBytes == -3 || readBytes >= 0 || !errorRetry) {
                            if (hasAllocated == true)
                                JKRFree(dst);
                            return nullptr;
                        }
                        VIWaitForRetrace();
                    }
                    if (param_8) {
                        *param_8 = readSize;
                    }
                    return dst;
                }
                const u32 remRaw = (offset < fileSize) ? (fileSize - offset) : 0u;
                const u32 rawReq = static_cast< u32 >(readSize);
                const int wantRaw = static_cast< int >(rawReq < remRaw ? rawReq : remRaw);
                while (readSize > 0) {
                    int readBytes = DVDReadPrio(dvdFile->getFileInfo(), dst, readSize, static_cast< s32 >(offset), 2);
                    if (readBytes >= wantRaw)
                        break;

                    if (readBytes == -3 || readBytes >= 0 || !errorRetry) {
                        if (hasAllocated == true)
                            JKRFree(dst);
                        return nullptr;
                    }
                    VIWaitForRetrace();
                }
                if (param_8) {
                    *param_8 = readSize;
                }
                return dst;
            } else if (compression2 == COMPRESSION_YAZ0) {
                const u32 maxOut = dstLength ? dstLength : JKRDecompExpandSize(first32);
                if (JKRDecompressFromDVD(dvdFile, dst, fileSizeAligned, maxOut, 0, offset, param_8) != 0u) {
                    if (hasAllocated)
                        JKRFree(dst);
                    return nullptr;
                }
            } else {
                JUTException::panic(__FILE__, 0x143, "Sorry, not applied for SZP archive.");
            }
            return dst;
        }
    }
    if (compression == COMPRESSION_YAY0) {
        if (offset != 0) {
            JUTException::panic(__FILE__, 0x14d, "Not support SZP with offset read");
        }
        while (true) {
            int readBytes = DVDReadPrio(dvdFile->getFileInfo(), mem, fileSizeAligned, 0, 2);
            if (readBytes >= static_cast< int >(fileSize))
                break;

            if (readBytes == -3 || readBytes >= 0 || !errorRetry) {
                if (hasAllocated == true) {
                    JKRFree(dst);
                }

                JKRFree(mem);
                return nullptr;
            }
            VIWaitForRetrace();
        }

        DCInvalidateRange(mem, fileSizeAligned);
        JKRDecompress(mem, dst, expandSize, offset);
        JKRFree(mem);
        if (param_8) {
            *param_8 = expandSize;
        }

        return dst;

    } else if (compression == COMPRESSION_YAZ0) {
        u32 result = JKRDecompressFromDVD(dvdFile, dst, fileSizeAligned, expandSize, offset, 0, param_8);
        if (result != 0u) {
            if (hasAllocated)
                JKRFree(dst);
            dst = nullptr;
        }
        return dst;
    } else if (hasAllocated) {
        JKRFree(dst);
        dst = nullptr;
    }
    return nullptr;
}


static u8 lit_491[12];
u32 JKRDvdRipper::sSZSBufferSize = 0x00020000;
static u8* szpBuf;
static u8* szpEnd;
static u8* refBuf;
static u8* refEnd;
static u8* refCurrent;
static u32 srcOffset;
static u32 transLeft;
static u8* srcLimit;
static JKRDvdFile* srcFile;
static u32 fileOffset;
static u32 readCount;
static u32 maxDest;
static u32* tsPtr;
static u32 tsArea;

static inline u8* nextSrcData(u8* src) {
    u32 limit = szpEnd - src;
    u8* dest;
    if (IS_NOT_ALIGNED(limit, 0x20)) {
        dest = szpBuf + 0x20 - (limit & (0x20 - 1));
    } else {
        dest = szpBuf;
    }

    memcpy(dest, src, limit);
    u32 transSize = static_cast< uintptr_t >((szpEnd - (dest + limit)));
    if (transSize > transLeft) {
        transSize = transLeft;
    }

    while (true) {
        s32 result = DVDReadPrio(srcFile->getFileInfo(), (dest + limit), transSize, srcOffset, 2);
        if (result >= 0 && static_cast< u32 >(result) >= transSize)  // (a short read of a cut file would leave stale bytes for the decoder: as at the other sites, the full length or a failure)
            break;

        if (result == -3 || result >= 0 || !JKRDvdRipper::isErrorRetry())
            return nullptr;

        VIWaitForRetrace();
    }
    DCInvalidateRange((dest + limit), transSize);
    srcOffset += transSize;
    transLeft -= transSize;
    if (transLeft == 0)
        srcLimit = transSize + (dest + limit);

    return dest;
}

static inline u8* firstSrcData() {
    srcLimit = szpEnd - 0x19;
    u8* buffer = szpBuf;
    u32 bufSize = szpEnd - buffer;
    u32 length = transLeft < bufSize ? transLeft : bufSize;

    while (true) {
        int result = DVDReadPrio(srcFile->getFileInfo(), buffer, length, srcOffset, 2);
        if (result >= 0 && static_cast< u32 >(result) >= length) {  // (the full length, as at the other sites: a short read of a cut file is a failure)
            break;
        }

        if (result == -3 || result >= 0 || !JKRDvdRipper::isErrorRetry()) {
            return nullptr;
        }
        VIWaitForRetrace();
    }

    DCInvalidateRange(buffer, length);
    srcOffset += length;
    transLeft -= length;
    if (transLeft == 0)
        srcLimit = buffer + length;
    return buffer;
}

static inline int decompSZS_subroutine(u8* src, u8* dest) {
    s32 validBitCount = 0;
    s32 currCodeByte = 0;
    u32 ts = 0;

    if (transLeft == 0 && (srcLimit < src || static_cast< size_t >(srcLimit - src) < 0x10)) {
        return -1;
    }

    if (src[0] != 'Y' || src[1] != 'a' || src[2] != 'z' || src[3] != '0') {
        return -1;
    }

    const u32 expandSize = JKRDecompExpandSize(src);
    if (fileOffset >= expandSize || maxDest == 0) {
        *tsPtr = 0;
        return 0;
    }
    const u64 rem = static_cast< u64 >(expandSize) - fileOffset;
    const u64 outBytes = rem < maxDest ? rem : maxDest;
    u8* const origDest = dest;
    u8* const endPtr = dest + outBytes;

    src += 0x10;
    s32 b1;
    u32 dist;
    u8* copySource;
    s32 numBytes;
#ifdef TARGET_PC
    u32 pollCount = 0;
#endif
    while (dest < endPtr) {
        if (validBitCount == 0) {
            if ((src > srcLimit) && transLeft) {
                src = nextSrcData(src);
                if (!src) {
                    return -1;
                }
            }
            if (transLeft == 0 && src >= srcLimit) {
                return -1;
            }
            currCodeByte = *src++;
            validBitCount = 8;
#ifdef TARGET_PC
            // Same as JKRDecomp::decodeSZS: the decoding of one read buffer of a big archive is 100-170 ms of work on the Vita
            // with no safe point in it; let the sound in now and then.  (This is the decoder for loads to main memory; the stage
            // archives go through JKRDvdAramRipper's, which has the same poll.)
            if ((++pollCount & 0x1FF) == 0) {
                port_irq_poll();
            }
#endif
            if (fileOffset == 0 && currCodeByte == 0xFF && static_cast< size_t >(endPtr - dest) >= 8 &&
                (transLeft > 0 || (srcLimit >= src && static_cast< size_t >(srcLimit - src) >= 8))) {
                std::memcpy(dest, src, 8);
                src += 8;
                dest += 8;
                ts += 8;
                readCount += 8;
                validBitCount = 0;
                if (dest == endPtr) {
                    break;
                }
                continue;
            }
        }
        if (currCodeByte & 0x80) {
            if (transLeft == 0 && src >= srcLimit) {
                return -1;
            }
            if (fileOffset != 0) {
                if (readCount >= fileOffset) {
                    *dest = *src;
                    dest++;
                    ts++;
                    if (dest == endPtr) {
                        break;
                    }
                }
                *(refCurrent++) = *src;
                if (refCurrent == refEnd) {
                    refCurrent = refBuf;
                }
                src++;
            } else {
                *dest++ = *src++;
                ts++;
                if (dest == endPtr) {
                    break;
                }
            }
            readCount++;
        } else {
            if (transLeft == 0 && (src >= srcLimit || static_cast< size_t >(srcLimit - src) < 2)) {
                return -1;
            }
            b1 = src[0];
            dist = src[1] | ((b1 & 0x0f) << 8);
            numBytes = b1 >> 4;
            src += 2;
            if (fileOffset != 0) {
                if (dist >= readCount) {
                    return -1;
                }
                copySource = refCurrent - dist - 1;
                if (copySource < refBuf) {
                    copySource += refEnd - refBuf;
                }
            } else {
                if (dist >= static_cast< u32 >(dest - origDest)) {
                    return -1;
                }
                copySource = dest - dist - 1;
            }
            if (numBytes == 0) {
                if (transLeft == 0 && src >= srcLimit) {
                    return -1;
                }
                numBytes = (*src++) + 0x12;
            } else {
                numBytes += 2;
            }
            if (fileOffset != 0) {
                do {
                    if (readCount >= fileOffset) {
                        *dest = *copySource;
                        dest++;
                        ts++;
                        if (dest == endPtr) {
                            break;
                        }
                    }
                    *(refCurrent++) = *copySource;
                    if (refCurrent == refEnd) {
                        refCurrent = refBuf;
                    }
                    copySource++;
                    if (copySource == refEnd) {
                        copySource = refBuf;
                    }
                    readCount++;
                    numBytes--;
                } while (numBytes != 0);
            } else {
                const u32 remOut = static_cast< u32 >(endPtr - dest);
                const u32 copyLen = (static_cast< u32 >(numBytes) < remOut) ? static_cast< u32 >(numBytes) : remOut;
                const u32 actualDist = dist + 1;
                if (dist == 0) {
                    std::memset(dest, *copySource, copyLen);
                } else if (actualDist >= copyLen) {
                    std::memcpy(dest, copySource, copyLen);
                } else {
                    for (u32 i = 0; i < copyLen; ++i) {
                        dest[i] = copySource[i];
                    }
                }
                dest += copyLen;
                ts += copyLen;
                readCount += copyLen;
                if (dest == endPtr) {
                    break;
                }
            }
        }
        currCodeByte <<= 1;
        validBitCount--;
    }
    *tsPtr = ts;
    return 0;
}

static int JKRDecompressFromDVD(JKRDvdFile* dvdFile, void* dst, u32 fileSize, u32 inMaxDest, u32 inFileOffset, u32 inSrcOffset, u32* inTsPtr) {
    ensureDecompMutex();
    OSLockMutex(&decompMutex);
    if (inSrcOffset > fileSize) {
        OSUnlockMutex(&decompMutex);
        return -1;
    }
    u32 result = 0;
    u32 szsBufferSize = JKRDvdRipper::getSZSBufferSize();
    if (fileSize > inSrcOffset) {
        const u32 needed = ALIGN_NEXT(fileSize - inSrcOffset, 32);
        if (needed < szsBufferSize) {
            szsBufferSize = needed < 0x400u ? 0x400u : needed;
        }
    }
    szpBuf = reinterpret_cast< u8* >(JKRAllocFromSysHeap(szsBufferSize, -0x20));
    if (szpBuf == nullptr && szsBufferSize > 0x4000u) {
        szsBufferSize = 0x4000u;
        szpBuf = reinterpret_cast< u8* >(JKRAllocFromSysHeap(szsBufferSize, -0x20));
    }
    if (szpBuf == nullptr && szsBufferSize > 0x400u) {
        szsBufferSize = 0x400u;
        szpBuf = reinterpret_cast< u8* >(JKRAllocFromSysHeap(szsBufferSize, -0x20));
    }
    if (szpBuf == nullptr) {
        OSUnlockMutex(&decompMutex);
        return -1;
    }

    szpEnd = szpBuf + szsBufferSize;
    if (inFileOffset != 0) {
        refBuf = reinterpret_cast< u8* >(JKRAllocFromSysHeap(0x1120, -4));
        if (refBuf == nullptr) {
            JKRFree(szpBuf);
            szpBuf = nullptr;
            OSUnlockMutex(&decompMutex);
            return -1;
        }
        refEnd = refBuf + 0x1120;
        refCurrent = refBuf;
    } else {
        refBuf = nullptr;
    }
    srcFile = dvdFile;
    srcOffset = inSrcOffset;
    transLeft = fileSize - srcOffset;
    fileOffset = inFileOffset;
    readCount = 0;
    maxDest = inMaxDest;
    tsPtr = inTsPtr ? inTsPtr : &tsArea;
    *tsPtr = 0;
    u8* data = firstSrcData();
    if (data != nullptr) {
#ifdef TARGET_PC
        const int64_t lsT0 = port_host_time_ns();
#endif
        result = decompSZS_subroutine(data, reinterpret_cast< u8* >(dst));
#ifdef TARGET_PC
        if (port_load_note_decomp) port_load_note_decomp(*tsPtr, port_host_time_ns() - lsT0);
#endif
    } else {
        result = -1;
    }
    JKRFree(szpBuf);
    if (refBuf) {
        JKRFree(refBuf);
    }
    DCStoreRangeNoSync(dst, *tsPtr);
    OSUnlockMutex(&decompMutex);
    return result;
}



