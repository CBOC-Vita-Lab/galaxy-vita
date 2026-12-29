#include "Game/System/FileRipper.hpp"
#include "Game/Util/FileUtil.hpp"
#include "Game/Util/MemoryUtil.hpp"
#include <JSystem/JKernel/JKRHeap.hpp>
#include <cstring>
#ifdef TARGET_PC
#include "port/arc_check.h"
#include <cstdlib>
extern "C" void port_log_summary(const char* fmt, ...);
extern "C" int64_t port_host_time_ns(void);
extern "C" void port_load_note_decomp(uint32_t bytes, int64_t ns) __attribute__((weak));  // (cook24: the load-split census, platform/src/dvd/dvd.cpp)
#endif

namespace {
    OSMutex sDecompMutex;

    u8* sReadBuffer;
    u8* sReadBufferEnd;
    u8* sReadBufferLimit;
    s32 sReadDvdOffset;
    u32 sReadDvdLeftSize;
    DVDFileInfo* sSrcFileInfo;
    alignas(32) u8 sStage[256 * 1024];
#ifdef TARGET_PC
    inline bool archiveBatchEnabled() {
        static const bool enabled = [] {
            const char* e = std::getenv("GXV_ARCHIVE_BATCH");
            return !e || *e != '0';
        }();
        return enabled;
    }
    // Names an archive that is damaged on the memory card, before the game crashes in it. Log only: the load goes on as it did.
    void noteArchive(const char* path, const u8* head, u32 fileBytes) {
        const size_t n = std::strlen(path);
        const char* fault = n > 4 && std::strcmp(path + n - 4, ".arc") == 0 ? port::arccheck::Fault(head, 32, fileBytes) : nullptr;
        if (fault) port_log_summary("file-damaged: %s on the memory card: %s (%u bytes). Copy the game folder again", path, fault, (unsigned)fileBytes);
    }
#endif

    struct DecompMutexGuard {
        bool locked;
        DecompMutexGuard() : locked(true) { OSLockMutex(&::sDecompMutex); }
        void unlock() {
            if (locked) {
                OSUnlockMutex(&::sDecompMutex);
                locked = false;
            }
        }
        ~DecompMutexGuard() { unlock(); }
    };
};  // namespace

void FileRipper::setup(u32 size, JKRHeap* pHeap) {
    ::sReadBuffer = new (pHeap, 0x40) u8[size];
    ::sReadBufferEnd = ::sReadBuffer + size;
    OSInitMutex(&::sDecompMutex);
}

s32 FileRipper::checkCompressed(const u8* pData) {
    if (pData[0] == 'Y' && pData[1] == 'a' && pData[3] == '0') {
        if (pData[2] == 'y') {
            return 1;
        }

        if (pData[2] == 'z') {
            return 2;
        }
    }

    return 0;
}

void* FileRipper::loadToMainRAM(const char* fpath, u8* dest, bool decompress, JKRHeap* pHeap, AllocDirection allocDir) {
    bool alloced = false;
    s32 compression = 0;
    u8* copySrc = 0;
    u32 decompressedSize;

    const s32 entry = DVDConvertPathToEntrynum(fpath);
    if (entry < 0) {
#ifdef TARGET_PC
        OSReport("FileRipper: the disc has no file %s\n", fpath);
        port_log_summary("file-missing: FileRipper: the disc has no file %s (the game stops here)", fpath);  // (luigi24: named in the basic log)
#endif
        OSPanic(__FILE__, 0x70, "File isn't exist.");
    }

    DVDFileInfo fileInfo;
    if (!DVDFastOpen(entry, &fileInfo)) {
        OSPanic(__FILE__, 0x77, "DVDOpen() failed");
    }
    if ((decompress && !fileInfo.length) || fileInfo.length > 0x7fffffe0u) {
#ifdef TARGET_PC
        port_log_summary("file-missing: %s is on the disc, but on the memory card it is missing, empty or not readable (length %u)", fpath, (unsigned)fileInfo.length);
#endif
        return nullptr;
    }
    const u32 fsize = (fileInfo.length + 31u) & ~31u;
    alignas(64) u8 header[32];

    if (decompress) {
#ifdef TARGET_PC
        if (fsize > 0 && fsize <= sizeof(::sStage) && archiveBatchEnabled()) {
            DecompMutexGuard lock;
            while (true) {
                s32 result = DVDReadPrio(&fileInfo, ::sStage, fsize, 0, 2);
                if (result >= 0) {
                    break;
                } else if (result == -3) {
                    return 0;
                }
                VIWaitForRetrace();
            }
            DCInvalidateRange(::sStage, fsize);
            compression = checkCompressed(::sStage);
            decompressedSize = (u32(::sStage[4]) << 24) | (u32(::sStage[5]) << 16) | (u32(::sStage[6]) << 8) | ::sStage[7];
            const int align = allocDir == 0 ? 0x40 : -0x40;
            noteArchive(fpath, ::sStage, fileInfo.length);
            if (!compression) {
                if (!dest) {
                    dest = (u8*)JKRHeap::alloc(fsize, align, pHeap);
                }
                if (!dest) {
                    port_log_summary("file-missing: FileRipper: no heap room for %s (%u bytes): the archive will not be there", fpath, (unsigned)fsize);
                    return 0;
                }
                std::memcpy(dest, ::sStage, fsize);
                DCStoreRangeNoSync(dest, fsize);
                return dest;
            }
            if (compression == 2) {
                if (!dest) {
                    dest = (u8*)JKRHeap::alloc(decompressedSize, align, pHeap);
                    alloced = true;
                }
                if (!dest) {
                    port_log_summary("file-missing: FileRipper: no heap room for %s (%u bytes unpacked): the archive will not be there", fpath, (unsigned)decompressedSize);
                    return 0;
                }
                ::sReadDvdLeftSize = 0;
                ::sReadBufferLimit = ::sStage + fsize;
                const int64_t lsT0 = port_host_time_ns();
                const bool ok = decompressSzsSub(::sStage, dest);
                if (port_load_note_decomp) port_load_note_decomp(decompressedSize, port_host_time_ns() - lsT0);
                DCStoreRangeNoSync(dest, decompressedSize);
                lock.unlock();
                if (!ok) {
                    if (alloced) {
                        JKRHeap::free(dest, 0);
                    }
                    return 0;
                }
                return dest;
            }
            return 0;
        }
#endif
        copySrc = header;
        while (true) {
            s32 result = DVDReadPrio(&fileInfo, copySrc, sizeof(header), 0, 2);
            if (result >= 0) {
                break;
            } else if (result == -3) {
                return 0;
            }
            VIWaitForRetrace();
        }
        DCInvalidateRange(copySrc, sizeof(header));
        compression = checkCompressed(copySrc);
#ifdef TARGET_PC
        noteArchive(fpath, copySrc, fileInfo.length);
#endif
        decompressedSize = (u32(copySrc[4]) << 24) | (u32(copySrc[5]) << 16) | (u32(copySrc[6]) << 8) | copySrc[7];
    }

    if (decompress && compression) {
        if (!dest) {
            int align = allocDir == 0 ? 0x40 : -0x40;
            dest = (u8*)JKRHeap::alloc(decompressedSize, align, pHeap);
            alloced = true;
        }
        if (!dest) {
#ifdef TARGET_PC
            port_log_summary("file-missing: FileRipper: no heap room for %s (%u bytes unpacked): the archive will not be there", fpath, (unsigned)decompressedSize);
#endif
            return 0;
        }
    } else {
        if (!dest) {
            int align = allocDir == 0 ? 0x40 : -0x40;
            dest = (u8*)JKRHeap::alloc(fsize, align, pHeap);
            alloced = true;
        }
        if (!dest) {
#ifdef TARGET_PC
            port_log_summary("file-missing: FileRipper: no heap room for %s (%u bytes): the archive will not be there", fpath, (unsigned)fsize);
#endif
            return 0;
        }
    }

    if (!compression) {
        if (copySrc && fsize <= sizeof(header)) {
            if (fsize > 0) {
                std::memcpy(dest, copySrc, fsize);
                DCStoreRangeNoSync(dest, fsize);
            }
            return dest;
        }
        u8* readDest;
        s32 readOffset;
        u32 readSize;
        while (true) {
            readDest = dest;
            readSize = fsize;
            readOffset = 0;
            if (copySrc) {
                readDest += 0x20;
                readSize -= 0x20;
                readOffset = 0x20;
                MR::copyMemory(dest, copySrc, 0x20);
            }
            s32 result = DVDReadPrio(&fileInfo, readDest, readSize, readOffset, 2);
            if (result >= 0) {
                break;
            }
            if (result == -3) {
                if (alloced == true) {
                    JKRHeap::free(dest, 0);
                }
                return 0;
            }
            VIWaitForRetrace();
        }
        return dest;
    } else if (compression == 2) {
        bool success = decompressFromDVD(&fileInfo, dest, fsize, decompressedSize, copySrc, copySrc ? 0x20 : 0);
        if (!success) {
            if (alloced) {
                JKRHeap::free(dest, 0);
            }
            dest = 0;
        }
        return dest;
    } else {
        if (alloced) {
            JKRHeap::free(dest, 0);
        }
        return 0;
    }
}

bool FileRipper::decompressFromDVD(DVDFileInfo* fileInfo, void* dest, u32 readSize, u32 destSize, const u8* currentPos, u32 copySize) {
    OSLockMutex(&::sDecompMutex);

    ::sSrcFileInfo = fileInfo;
    ::sReadDvdOffset = 0;
    ::sReadDvdLeftSize = readSize;
    ::sReadBufferLimit = ::sReadBufferEnd - 0x19;

    u8* buf;
    if (currentPos) {
        MR::copyMemory(::sReadBufferEnd - copySize, currentPos, copySize);
        ::sReadDvdOffset += copySize;
        ::sReadDvdLeftSize -= copySize;
        buf = readSrcDataNext(::sReadBufferEnd - copySize);
    } else {
        buf = readSrcDataFirst();
    }

    bool result;
    if (buf) {
#ifdef TARGET_PC
        const int64_t lsT0 = port_host_time_ns();
#endif
        result = decompressSzsSub(buf, (u8*)dest);
#ifdef TARGET_PC
        if (port_load_note_decomp) port_load_note_decomp(destSize, port_host_time_ns() - lsT0);
#endif
    } else {
        result = false;
    }

    DCStoreRangeNoSync(dest, destSize);
    OSUnlockMutex(&::sDecompMutex);

    return result;
}

bool FileRipper::decompressSzsSub(u8* src, u8* dest) {
    u8* copy_src;
    u32 group_count = 0;
    u32 group_head = 0;

    if (::sReadDvdLeftSize == 0 && (::sReadBufferLimit < src || static_cast<size_t>(::sReadBufferLimit - src) < 0x10)) {
        return false;
    }

    if (src[0] != 'Y' || src[1] != 'a' || src[2] != 'z' || src[3] != '0') {
        return false;
    }

    u32 data_len = (u32(src[4]) << 24) | (u32(src[5]) << 16) | (u32(src[6]) << 8) | src[7];
    if (data_len == 0) {
        return true;
    }
    u8* const origDest = dest;
    u8* dest_end = dest + data_len;
    src += 0x10;

    while (dest < dest_end) {
        if (!group_count) {
            if (src > ::sReadBufferLimit && ::sReadDvdLeftSize) {
                if (!(src = readSrcDataNext(src))) {
                    return false;
                }
            }
            if (::sReadDvdLeftSize == 0 && src >= ::sReadBufferLimit) {
                return false;
            }
            group_head = *src;
            group_count = 8;
            src = src + 1;
            if (group_head == 0xFF && static_cast<u32>(dest_end - dest) >= 8 &&
                (::sReadDvdLeftSize > 0 || (::sReadBufferLimit >= src && static_cast<size_t>(::sReadBufferLimit - src) >= 8))) {
                std::memcpy(dest, src, 8);
                src += 8;
                dest += 8;
                group_count = 0;
                if (dest == dest_end) {
                    break;
                }
                continue;
            }
        }

        if (group_head & 0x80) {
            if (::sReadDvdLeftSize == 0 && src >= ::sReadBufferLimit) {
                return false;
            }
            u8 b = *src++;
            *dest++ = b;
            if (dest == dest_end) {
                break;
            }
        } else {
            if (::sReadDvdLeftSize == 0 && (src >= ::sReadBufferLimit || ::sReadBufferLimit - src < 2)) {
                return false;
            }
            u8 b1 = *src++;
            u8 b2 = *src++;

            u32 offset = ((b1 & 0x0f) << 8);
            offset |= b2;

            if (offset >= static_cast<u32>(dest - origDest)) {
                return false;
            }
            copy_src = dest - offset - 1;
            u32 copy_len = b1 >> 4;
            if (copy_len == 0) {
                if (::sReadDvdLeftSize == 0 && src >= ::sReadBufferLimit) {
                    return false;
                }
                copy_len = *src++ + 0x12;
            } else {
                copy_len += 2;
            }
            const u32 rem = static_cast<u32>(dest_end - dest);
            const u32 n = (copy_len < rem) ? copy_len : rem;
            const u32 dist = offset + 1;
            if (offset == 0) {
                std::memset(dest, *copy_src, n);
            } else if (dist >= n) {
                std::memcpy(dest, copy_src, n);
            } else {
                for (u32 i = 0; i < n; ++i) {
                    dest[i] = copy_src[i];
                }
            }
            dest += n;
            if (dest == dest_end) {
                break;
            }
        }
        group_head <<= 1;
        --group_count;
    }

    return true;
}

u8* FileRipper::readSrcDataFirst() {
    u8* readBuf = ::sReadBuffer;
    u32 readSize = ::sReadBufferEnd - ::sReadBuffer;
    if (::sReadDvdLeftSize < readSize) {
        readSize = ::sReadDvdLeftSize;
    }
    while (true) {
        s32 result = DVDReadPrio(::sSrcFileInfo, readBuf, readSize, ::sReadDvdOffset, 2);
        if (result >= 0) {
            break;
        } else if (result == -3) {
            return 0;
        }
        VIWaitForRetrace();
    }
    DCInvalidateRange(readBuf, readSize);
    ::sReadDvdOffset += readSize;
    ::sReadDvdLeftSize -= readSize;
    if (!::sReadDvdLeftSize) {
        ::sReadBufferLimit = readBuf + readSize;
    }
    return readBuf;
}

u8* FileRipper::readSrcDataNext(u8* buf) {
    u32 size = ::sReadBufferEnd - buf;
    u8* start;
    if ((size & 0x1f) != 0) {
        start = ::sReadBuffer + 0x20 - (size & 0x1f);
    } else {
        start = ::sReadBuffer;
    }
    MR::copyMemory(start, buf, size);
    u8* readBuf = start + size;
    u32 readSize = ::sReadBufferEnd - readBuf;
    if (::sReadDvdLeftSize < readSize) {
        readSize = ::sReadDvdLeftSize;
    }
    while (true) {
        s32 result = DVDReadPrio(::sSrcFileInfo, readBuf, readSize, ::sReadDvdOffset, 2);
        if (result >= 0) {
            break;
        } else if (result == -3) {
            return 0;
        }
        VIWaitForRetrace();
    }
    DCInvalidateRange(readBuf, readSize);
    ::sReadDvdOffset += readSize;
    ::sReadDvdLeftSize -= readSize;
    if (!::sReadDvdLeftSize) {
        ::sReadBufferLimit = readBuf + readSize;
    }
    return start;
}
