#include "JSystem/JKernel/JKRDecomp.hpp"
#include "JSystem/JKernel/JKRAramPiece.hpp"
#include "JSystem/JKernel/JKRHeap.hpp"
#include <cstring>
#include <revolution.h>

#ifdef TARGET_PC
extern "C" void port_irq_poll(void);
extern "C" int64_t port_host_time_ns(void);
extern "C" void port_load_note_decomp(uint32_t bytes, int64_t ns) __attribute__((weak));  // (cook24: the load-split census, platform/src/dvd/dvd.cpp)
#endif

JKRDecomp* JKRDecomp::sDecompObject;
OSMessage JKRDecomp::sMessageBuffer[8];
OSMessageQueue JKRDecomp::sMessageQueue;

JKRDecomp* JKRDecomp::create(int a1) {
    if (sDecompObject == nullptr) {
        sDecompObject = new (JKRHeap::sSystemHeap, 0) JKRDecomp(a1);
    }

    return sDecompObject;
}

JKRDecomp::JKRDecomp(int a1) : JKRThread(0x4000, 0x10, a1) {
    OSResumeThread(mThread);
}

JKRDecomp::~JKRDecomp() {
}

void* JKRDecomp::run() {
    OSInitMessageQueue(&sMessageQueue, sMessageBuffer, 8);

    JKRDecompCommand* commandPtr;

    while (true) {
        OSReceiveMessage(&sMessageQueue, reinterpret_cast< OSMessage* >(&commandPtr), OS_MESSAGE_BLOCK);

        JKRDecompCommand& command = *commandPtr;

        decode(command.mSrc, command.mDst, command.mCompressedSize, command.mDecompressedSize);

        if (command._20 != 0) {
            if (command._20 == 1) {
                JKRAramPiece::sendCommand(command.mAmCommand);
            }

            continue;
        }

        if (command._14 != nullptr) {
            command._14(reinterpret_cast< u32 >(&command));
            continue;
        }

        if (command._1C != nullptr) {
            OSSendMessage(command._1C, reinterpret_cast< OSMessage >(1), OS_MESSAGE_NOBLOCK);
        } else {
            OSSendMessage(&command.mMessageQueue, reinterpret_cast< OSMessage >(1), OS_MESSAGE_NOBLOCK);
        }
    }
}

JKRDecompCommand* JKRDecomp::prepareCommand(unsigned char* pSrc, unsigned char* pDst, unsigned int compressedSize, unsigned int decompressedSize,
                                            void (*a5)(unsigned int)) {
    JKRDecompCommand* command = new (JKRHeap::sSystemHeap, -4) JKRDecompCommand();

    command->mSrc = pSrc;
    command->mDst = pDst;
    command->mCompressedSize = compressedSize;
    command->mDecompressedSize = decompressedSize;
    command->_14 = a5;

    return command;
}

void JKRDecomp::sendCommand(JKRDecompCommand* pCommand) {
    OSSendMessage(&sMessageQueue, pCommand, OS_MESSAGE_NOBLOCK);
}

bool JKRDecomp::sync(JKRDecompCommand* pCommand, int noBlock) {
    OSMessage message;

    if (noBlock == 0) {
        OSReceiveMessage(&pCommand->mMessageQueue, &message, OS_MESSAGE_BLOCK);
        return true;
    } else {
        return OSReceiveMessage(&pCommand->mMessageQueue, &message, OS_MESSAGE_NOBLOCK);
    }
}

bool JKRDecomp::orderSync(unsigned char* pSrc, unsigned char* pDst, unsigned int compressedSize, unsigned int decompressedSize) {
    JKRDecompCommand* command = prepareCommand(pSrc, pDst, compressedSize, decompressedSize, nullptr);

    OSSendMessage(&sMessageQueue, command, OS_MESSAGE_NOBLOCK);
    bool received = sync(command, 0);

    if (command != nullptr) {
        delete command;
    }

    return received;
}

void JKRDecomp::decode(unsigned char* pSrc, unsigned char* pDst, unsigned int compressedSize, unsigned int decompressedSize) {
    EJKRCompression compression = checkCompressed(pSrc);

#ifdef TARGET_PC
    const int64_t lsT0 = compression != JKR_COMPRESSION_NONE ? port_host_time_ns() : 0;
#endif
    if (compression == JKR_COMPRESSION_SZP) {
        decodeSZP(pSrc, pDst, compressedSize, decompressedSize);
    } else if (compression == JKR_COMPRESSION_SZS) {
        decodeSZS(pSrc, pDst, compressedSize, decompressedSize);
    }
#ifdef TARGET_PC
    if (lsT0 && port_load_note_decomp) port_load_note_decomp(JKRDecompExpandSize(pSrc), port_host_time_ns() - lsT0);
#endif
}

#define READU32_BE(ptr, offset) (((u32)ptr[offset] << 24) | ((u32)ptr[offset + 1] << 16) | ((u32)ptr[offset + 2] << 8) | (u32)ptr[offset + 3])

void JKRDecomp::decodeSZP(u8* src, u8* dst, u32 srcLength, u32 dstLength) {
    int linkInfo;
    int offset;
    u32 chunkBits;
    int srcChunkOffset;
    int count;
    int dstOffset;
    u32 length = srcLength;
    u32 skip = dstLength;
    int i;

    int decodedSize = READU32_BE(src, 4);
    int linkTableOffset = READU32_BE(src, 8);
    int srcDataOffset = READU32_BE(src, 12);

    u32 counter = 0;
    dstOffset = 0;
    srcChunkOffset = 16;

    if (srcLength == 0) {
        return;
    }

    if (dstLength > decodedSize) {
        return;
    }

    do {
        if (counter == 0) {
            chunkBits = READU32_BE(src, srcChunkOffset);
            srcChunkOffset += sizeof(u32);
            counter = sizeof(u32) * 8;
        }

        if (chunkBits & 0x80000000) {
            if (skip == 0) {
                dst[dstOffset] = src[srcDataOffset];
                length--;

                if (length == 0) {
                    return;
                }
            } else {
                skip--;
            }

            dstOffset++;
            srcDataOffset++;
        } else {
            linkInfo = src[linkTableOffset] << 8 | src[linkTableOffset + 1];
            linkTableOffset += sizeof(u16);

            offset = dstOffset - (linkInfo & 0xFFF);
            count = linkInfo >> 12;

            if (count == 0) {
                count = (u32)src[srcDataOffset++] + 0x12;
            } else {
                count += 2;
            }

            if (count > decodedSize - dstOffset) {
                count = decodedSize - dstOffset;
            }

            for (i = 0; i < count; i++, dstOffset++, offset++) {
                if (skip == 0) {
                    dst[dstOffset] = dst[offset - 1];
                    length--;

                    if (length == 0) {
                        return;
                    }
                } else {
                    skip--;
                }
            }
        }

        chunkBits <<= 1;
        counter--;
    } while (dstOffset < decodedSize);
}

void JKRDecomp::decodeSZS(u8* pSrc, u8* pDst, u32 compressedSize, u32 a4) {
    if (compressedSize == 0) {
        return;
    }

    if (pSrc[0] != 'Y' || pSrc[1] != 'a' || pSrc[2] != 'z' || pSrc[3] != '0') {
        return;
    }

    const u32 expandSize = JKRDecompExpandSize(pSrc);
    if (a4 >= expandSize) {
        return;
    }

    const u32 rem = expandSize - a4;
    const u32 outLimit = (compressedSize < rem) ? compressedSize : rem;
    if (outLimit == 0) {
        return;
    }

    u8* const pDstStart = pDst;
    u8* const destEnd = pDst + outLimit;
    s32 validBitCount = 0;
    u32 curBlock = 0;

    pSrc += 0x10;
#ifdef TARGET_PC
    u32 pollCount = 0;
#endif

    while (pDst < destEnd) {
        if (validBitCount == 0) {
            curBlock = *pSrc;
            validBitCount = 8;
            pSrc++;
#ifdef TARGET_PC
            // The decompression of a big archive is 50-200 ms of work on the Vita with no other safe point: let the sound in now
            // and then (on the console the audio thread would have taken the CPU from this one).
            if ((++pollCount & 0x1FF) == 0) {
                port_irq_poll();
            }
#endif
            if (curBlock == 0xFF && a4 == 0 && static_cast<size_t>(destEnd - pDst) >= 8) {
                std::memcpy(pDst, pSrc, 8);
                pSrc += 8;
                pDst += 8;
                validBitCount = 0;
                continue;
            }
        }

        if ((curBlock & 0x80) != 0) {
            if (a4 == 0) {
                *pDst++ = *pSrc;
                if (pDst >= destEnd) {
                    return;
                }
            } else {
                a4--;
            }

            pSrc++;
        } else {
            const u32 distance = pSrc[1] | ((pSrc[0] & 0xF) << 8);
            u32 numBytes = pSrc[0] >> 4;
            pSrc += 2;

            if (numBytes == 0) {
                numBytes = *pSrc++ + 0x12;
            } else {
                numBytes += 2;
            }

            if (a4 == 0) {
                const u32 written = static_cast<u32>(pDst - pDstStart);
                if (distance >= written) {
                    return;
                }
                const u8* srcPtr = pDst - distance - 1;
                const u32 outRem = static_cast<u32>(destEnd - pDst);
                const u32 copyLen = (numBytes < outRem) ? numBytes : outRem;
                if (distance == 0) {
                    std::memset(pDst, *srcPtr, copyLen);
                } else if (distance + 1 >= copyLen) {
                    std::memcpy(pDst, srcPtr, copyLen);
                } else {
                    for (u32 i = 0; i < copyLen; ++i) {
                        pDst[i] = srcPtr[i];
                    }
                }
                pDst += copyLen;
                if (pDst >= destEnd) {
                    return;
                }
            } else if (a4 >= numBytes) {
                a4 -= numBytes;
            } else {
                const u32 skip = a4;
                a4 = 0;
                u32 emit = numBytes - skip;
                const u32 written = static_cast<u32>(pDst - pDstStart);
                if (distance >= written + skip) {
                    return;
                }
                const u8* srcPtr = pDst + skip - distance - 1;
                const u32 outRem = static_cast<u32>(destEnd - pDst);
                if (emit > outRem) {
                    emit = outRem;
                }
                for (u32 i = 0; i < emit; ++i) {
                    if (srcPtr >= pDst) {
                        return;
                    }
                    *pDst++ = *srcPtr++;
                }
                if (pDst >= destEnd) {
                    return;
                }
            }
        }

        curBlock <<= 1;
        validBitCount--;
    }
}

EJKRCompression JKRDecomp::checkCompressed(unsigned char* pSrc) {
    if (pSrc[0] == 'Y' && pSrc[1] == 'a' && pSrc[3] == '0') {
        if (pSrc[2] == 'y') {
            return JKR_COMPRESSION_SZP;
        }

        if (pSrc[2] == 'z') {
            return JKR_COMPRESSION_SZS;
        }
    }

    if (pSrc[0] == 'A' && pSrc[1] == 'S' && pSrc[2] == 'R') {
        return JKR_COMPRESSION_ASR;
    }

    return JKR_COMPRESSION_NONE;
}

JKRDecompCommand::JKRDecompCommand() {
    OSInitMessageQueue(&mMessageQueue, &mMessage, 1);
    mThis = this;  // Probably a pointer to the data stored at 0x00 instead
    _14 = 0;
    _1C = nullptr;
    _20 = 0;
}
