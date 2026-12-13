// The player's own pictures. The package's bubble and LiveArea pictures are the contributor artwork (it includes the game's key art and logo; vita/vgx-game/sce_sys/ARTWORK.md);
// an install by hand keeps them. Where the installer places the player's own: the first time the real title screen has been fully
// shown, this worker copies the presented frame to ux0:data/smg/art/title.rgba (the loading screen and the Settings backdrop read
// it from then on) and makes the bubble and LiveArea pictures from it (the console shows them after the home screen has been
// refreshed). Everything that is not a console call is in port/title_art.h and is tested on the host.
//
// At each start (GXV_TITLEART=1) it compares the home-screen icon on the card with what it wrote last time (size and checksum, in
// ux0:data/smg/art/title.ver): a package update, the console's "Refresh LiveArea" or a database rebuild that puts the package's
// own pictures back is noticed at the next start and the pictures are made again from the saved capture, without capturing.
//
// It never touches the render path: the thread runs at the lowest user priority, reads the display buffer once in a few large
// slices (the buffer is in video memory, which the CPU reads slowly), and does the rest from its own memory. Memory is bounded
// (about 9 MiB at the peak: the 2 MiB capture and about 7 MiB for the pictures, freed afterwards, and not started at all when the C heap has less than 32 MiB free). Every failure
// is silent apart from one log line.
#include "title_art_runtime.h"
#include "port/title_art.h"
#include "vgx_common.h"

#include <malloc.h>
#include <psp2/appmgr.h>
#include <psp2/display.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <cstdio>
#include <cstring>

extern "C" int port_boot_title_is_visible(void);
extern "C" int port_vgx_vita_splash_active(void);
extern "C" int port_settings_scanout_enter(unsigned* gen);  // (settings_runtime.cpp: 0 when the menu owns, or has freed since, its video memory)
extern "C" void port_settings_scanout_leave(void);
extern "C" void port_log_summary(const char*, ...) __attribute__((format(printf, 1, 2)));
extern "C" unsigned int _newlib_heap_size_user;

namespace {
using namespace port::titleart;

uint64_t NowUs() { return sceKernelGetProcessTimeWide(); }

long FileSize(const char* path) {
    SceIoStat st{};
    if (sceIoGetstat(path, &st) < 0 || !SCE_S_ISREG(st.st_mode) || st.st_size < 0) return -1;
    return static_cast<long>(st.st_size);
}
bool WriteAll(const char* path, const uint8_t* data, size_t size) {
    const SceUID f = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (f < 0) return false;
    size_t done = 0;
    bool ok = true;
    while (done < size) {
        const size_t piece = size - done < 65536 ? size - done : 65536;
        const int n = sceIoWrite(f, data + done, static_cast<SceSize>(piece));
        if (n <= 0) { ok = false; break; }
        done += static_cast<size_t>(n);
    }
    if (sceIoClose(f) < 0) ok = false;
    return ok && done == size;
}
// Written beside the target and renamed over it. The console's rename need not replace an existing file, so an existing file
// is moved aside to `.bak` only after `.tmp` is completely written; `.bak` is removed after success or restored on rename failure.
bool ReplaceFile(const char* path, const uint8_t* data, size_t size) {
    char temporary[128], backup[128];
    const int nTmp = std::snprintf(temporary, sizeof temporary, "%s.tmp", path);
    const int nBak = std::snprintf(backup, sizeof backup, "%s.bak", path);
    if (nTmp < 0 || static_cast<size_t>(nTmp) >= sizeof temporary ||
        nBak < 0 || static_cast<size_t>(nBak) >= sizeof backup) {
        return false;
    }
    if (!WriteAll(temporary, data, size)) {
        sceIoRemove(temporary);
        return false;
    }
    SceIoStat st{};
    const bool hadOriginal = sceIoGetstat(path, &st) >= 0;
    if (hadOriginal) {
        sceIoRemove(backup);
        if (sceIoRename(path, backup) < 0) {
            sceIoRemove(temporary);
            return false;
        }
    }
    if (sceIoRename(temporary, path) >= 0) {
        if (hadOriginal) sceIoRemove(backup);
        return true;
    }
    sceIoRemove(temporary);
    if (hadOriginal) (void)sceIoRename(backup, path);
    return false;
}
bool ReadSmall(const char* path, char* out, size_t size) {
    const SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (f < 0) return false;
    const int n = sceIoRead(f, out, static_cast<SceSize>(size - 1));
    sceIoClose(f);
    if (n <= 0) return false;
    out[n] = 0;
    return true;
}

// BubbleSum (port/title_art.h) of what the home screen shows now: the app folder's icon0.png and the shell's copy in ur0:appmeta.
// Two small files (tens of KiB), read on this low-priority thread only.
uint32_t CurrentBubbleSum(const char* titleId) {
    BubbleSum sum;
    char paths[2][96];
    std::snprintf(paths[0], sizeof paths[0], "ux0:app/%s/sce_sys/icon0.png", titleId);
    std::snprintf(paths[1], sizeof paths[1], "ur0:appmeta/%s/icon0.png", titleId);
    for (const char* path : paths) {
        const long size = FileSize(path);
        Mem<uint8_t> data;
        long got = -1;
        if (size >= 0 && size <= 4L * 1024 * 1024 && (size == 0 || data.Alloc(static_cast<size_t>(size)))) {
            const SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0);
            if (f >= 0) {
                got = 0;
                while (got < size) {
                    const int n = sceIoRead(f, data.p + got, static_cast<SceSize>(size - got > 65536 ? 65536 : size - got));
                    if (n <= 0) break;
                    got += n;
                }
                sceIoClose(f);
                if (got != size) got = -1;
            }
        }
        sum.File(got > 0 ? data.p : nullptr, got);
    }
    return sum.crc;
}

bool HeapAllows() {
    const struct mallinfo mi = mallinfo();
    const long freeBytes = static_cast<long>(_newlib_heap_size_user) - static_cast<long>(mi.uordblks);
    return freeBytes >= 32L * 1024 * 1024;
}

struct Display {
    const uint8_t* base = nullptr;
    size_t pitchBytes = 0;
    bool Query() {
        SceDisplayFrameBuf fb;
        std::memset(&fb, 0, sizeof fb);
        fb.size = sizeof fb;
        // The buffer set for the next frame: finished (the renderer sets a buffer only once it has been drawn) and not being drawn into.
        if (sceDisplayGetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME) < 0 || !fb.base) return false;
        if (fb.pixelformat != SCE_DISPLAY_PIXELFORMAT_A8B8G8R8 || fb.width < kW || fb.height < kH || fb.pitch < kW) return false;
        base = static_cast<const uint8_t*>(fb.base);
        pitchBytes = static_cast<size_t>(fb.pitch) * 4;
        return true;
    }
};
bool SampleDisplay(uint8_t* out, unsigned gen = 0) {
    if (!port_settings_scanout_enter(&gen)) return false;
    Display d;
    const bool ok = d.Query();
    if (ok) SampleFrame(d.base, d.pitchBytes, out);
    port_settings_scanout_leave();
    return ok;
}
// The presented frame as 960x544 RGBA, in slices with a short pause between them (the video memory is slow to read and the game
// is drawing into it); checked afterwards against a fresh sample of the display, so that a swap during the copy (a torn frame)
// is not kept.
bool CaptureFrame(uint8_t* rgba) {
    sceDisplayWaitVblankStart();
    Display d;
    // The display's NEXTFRAME buffer can be the Settings menu's own video memory, which it frees on close: each slice of 32 rows is copied only while the
    // menu has not (re)taken or freed its buffers since the capture began (port_settings_scanout_enter), and the base is read again for it.
    unsigned gen = 0;
    if (!port_settings_scanout_enter(&gen)) return false;
    const bool first = d.Query();
    port_settings_scanout_leave();
    if (!first) return false;
    const uint8_t* const base0 = d.base;
    for (int y = 0; y < kH; y += 32) {
        if (!port_settings_scanout_enter(&gen)) return false;
        const bool same = d.Query() && d.base == base0;
        if (same) {
            const int rows = y + 32 <= kH ? 32 : kH - y;
            for (int r = 0; r < rows; ++r)
                std::memcpy(rgba + static_cast<size_t>(y + r) * kW * 4, d.base + static_cast<size_t>(y + r) * d.pitchBytes, static_cast<size_t>(kW) * 4);
        }
        port_settings_scanout_leave();
        if (!same) return false;
        sceKernelDelayThread(400);
    }
    for (size_t i = 3; i < kRgbaBytes; i += 4) rgba[i] = 255;
    uint8_t now[kSampleBytes], mine[kSampleBytes];
    if (!SampleDisplay(now, gen)) return false;
    SampleFrame(rgba, static_cast<size_t>(kW) * 4, mine);
    return MeanAbsDiff(now, mine, kSampleBytes) <= 4.0;
}

struct SinkContext {
    const char* titleId;
    int written = 0, wanted = 0, writableWanted = 0;
    bool liveAreaMeta = false;      // bg.png / startup.png also to the shell's LiveArea copy (Targets)
    bool appWritable = false;
    bool metaWritable = false;
    bool liveAreaWritable = false;
};
bool Sink(void* context, int which, const uint8_t* png, size_t length) {
    auto& c = *static_cast<SinkContext*>(context);
    char targets[2][96];
    const int count = Targets(which, c.titleId, targets, c.liveAreaMeta);
    // Retail Vita mounts ux0:app/<TITLE_ID>/ read-only (EACCES), while ur0:appmeta/<TITLE_ID>/ is writable.
    // Treat ur0:appmeta/ (targets[1]) as the primary LiveArea target and only touch targets[0] when appDir is writable.
    c.wanted += count;
    const bool want1 = count == 2 && ((which == kPic0 || which == kIcon) ? c.metaWritable : c.liveAreaWritable);
    const bool want0 = c.appWritable;
    bool ok = want0 || want1;
    if (want1) {
        ++c.writableWanted;
        if (ReplaceFile(targets[1], png, length)) ++c.written;
        else ok = false;
    }
    if (want0) {
        ++c.writableWanted;
        if (ReplaceFile(targets[0], png, length)) ++c.written;
        else ok = false;
    }
    return ok;
}

// Can a file be made in `dir` (a test write, removed again)?
bool Writable(const char* dir) {
    char probe[112];
    std::snprintf(probe, sizeof probe, "%s/.smgart-probe", dir);
    const SceUID f = sceIoOpen(probe, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (f < 0) return false;
    sceIoClose(f);
    sceIoRemove(probe);
    return true;
}

// Makes the pictures from `rgba`, records the stamp. Returns true when every writable target file was written.
bool MakePictures(const uint8_t* rgba, const char* titleId) {
    const uint64_t t0 = NowUs();
    SinkContext context{titleId};
    int made = 0;
    char liveArea[96];
    {
        // GXV_TITLEART_LIVEAREA (default 1; 2.3, issue 7): the LiveArea's two pictures also go to the shell's copy of the LiveArea, which
        // is what the home screen shows; only when the install made that folder (a folder made here would hold a LiveArea without its
        // template). 0: the app folder only, as 2.2.
        std::snprintf(liveArea, sizeof liveArea, "ur0:appmeta/%s/livearea/contents", titleId);
        SceIoStat st{};
        context.liveAreaMeta = vgx::EnvInt("GXV_TITLEART_LIVEAREA", 1) != 0 && sceIoGetstat(liveArea, &st) >= 0 && SCE_S_ISDIR(st.st_mode);
    }
    // On the console a homebrew game may not be allowed to change its own folder or the home screen's copy of its pictures
    // (both refused on a retail Vita with the default settings): then the pictures are not made at all (they take about 13 s of
    // a spare core) and the stamp says so, so it is not tried at every start. The capture still gives the loading screen and Settings.
    char appDir[96], metaDir[96];
    std::snprintf(appDir, sizeof appDir, "ux0:app/%s/sce_sys", titleId);
    std::snprintf(metaDir, sizeof metaDir, "ur0:appmeta/%s", titleId);
    context.appWritable = Writable(appDir);
    context.metaWritable = Writable(metaDir);
    context.liveAreaWritable = context.liveAreaMeta && Writable(liveArea);
    bool built = false;
    if (!context.appWritable && !context.metaWritable && !context.liveAreaWritable) {
        port_log_summary("title art: the console does not let the game change its home-screen pictures (%s and %s refused a test write); "
                         "the loading screen and Settings use the capture", appDir, metaDir);
        built = true;  // (nothing to try again at the next start)
    } else {
        built = BuildPictures(rgba, Sink, &context, &made);
    }
    char metaIconPath[96], appIconPath[96];
    std::snprintf(metaIconPath, sizeof metaIconPath, "ur0:appmeta/%s/icon0.png", titleId);
    std::snprintf(appIconPath, sizeof appIconPath, "ux0:app/%s/sce_sys/icon0.png", titleId);
    const long metaIconSize = FileSize(metaIconPath);
    Stamp stamp;
    stamp.capture = kCaptureVersion;
    const bool allWritableOk = built && context.written == context.writableWanted;
    stamp.bubble = allWritableOk ? kBubbleVersion : 0;  // a build that failed on a writable target is tried again at the next start
    stamp.icon = metaIconSize >= 0 ? metaIconSize : FileSize(appIconPath);
    stamp.sum = CurrentBubbleSum(titleId);  // what is on the card now (also when a folder refused the pictures: then that is not retried)
    stamp.hasSum = true;
    char text[96];
    const int length = FormatStamp(stamp, text, sizeof text);
    if (length > 0) ReplaceFile(kStampPath, reinterpret_cast<const uint8_t*>(text), static_cast<size_t>(length));
    port_log_summary("title art: %d of %d picture files written (%d of 4 pictures made, ID %s) in %u ms", context.written, context.wanted, made, titleId,
                     static_cast<unsigned>((NowUs() - t0) / 1000u));
    return allWritableOk;
}

int Main(SceSize, void*) {
    const long mode = vgx::EnvInt("GXV_TITLEART", 1);
    const bool replaceShell = vgx::EnvInt("GXV_TITLEART_REPLACE_SHELL", 0) == 1;
    char titleId[32] = "";
    if (sceAppMgrAppParamGetString(0, 12, titleId, sizeof titleId) < 0 || !ValidTitleId(titleId)) std::snprintf(titleId, sizeof titleId, "%s", kDefaultTitleId);
    CaptureTrigger trigger;
    Plan plan = Plan::kNone;
    bool planned = false;
    double buildAfter = -1;
    uint8_t before[kSampleBytes], after[kSampleBytes];
    bool haveBefore = false, saved = false;
    for (;;) {
        sceKernelDelayThread(100000);
        const double now = static_cast<double>(NowUs()) / 1e6;
        const bool ready = port_boot_title_is_visible() != 0 && port_vgx_vita_splash_active() == 0;
        if (!ready) { haveBefore = false; buildAfter = -1; trigger.Poll(now, false); continue; }
        if (!planned) {
            planned = true;
            Stamp stamp;
            char text[96];
            if (!ReadSmall(kStampPath, text, sizeof text) || !ParseStamp(text, stamp)) stamp = Stamp{};
            char metaIconPath[96], appIconPath[96];
            std::snprintf(metaIconPath, sizeof metaIconPath, "ur0:appmeta/%s/icon0.png", titleId);
            std::snprintf(appIconPath, sizeof appIconPath, "ux0:app/%s/sce_sys/icon0.png", titleId);
            const long metaIconSize = FileSize(metaIconPath);
            const long iconSize = metaIconSize >= 0 ? metaIconSize : FileSize(appIconPath);
            const bool haveTitle = FileSize(kTitlePath) == static_cast<long>(kRgbaBytes);
            plan = replaceShell ? Decide(static_cast<int>(mode), haveTitle, stamp, iconSize,
                                         stamp.hasSum ? CurrentBubbleSum(titleId) : 0u)
                                : mode > 0 && (!haveTitle || mode >= 2) ? Plan::kCapture : Plan::kNone;
            if (plan == Plan::kNone) return sceKernelExitDeleteThread(0);
            if (plan == Plan::kBuildOnly && stamp.capture == kCaptureVersion)
                port_log_summary("title art: the home-screen pictures are not the ones made last time (a package update, a refresh, or a new "
                                 "picture version %d after %d): making them again from the saved capture", kBubbleVersion, stamp.bubble);
            if (!HeapAllows()) {
                port_log_summary("title art: skipped, the C heap has less than 32 MiB free");
                return sceKernelExitDeleteThread(0);
            }
            sceIoMkdir("ux0:data/smg", 0777);
            sceIoMkdir(kArtDir, 0777);
        }
        if (plan == Plan::kBuildOnly) {  // the capture is there; only the pictures are out of date: a few seconds after the title
            if (buildAfter < 0) buildAfter = now + 3.0;
            if (now < buildAfter) continue;
            Mem<uint8_t> rgba;
            const SceUID f = rgba.Alloc(kRgbaBytes) ? sceIoOpen(kTitlePath, SCE_O_RDONLY, 0) : -1;
            size_t got = 0;
            if (f >= 0) {
                while (got < kRgbaBytes) {
                    const int n = sceIoRead(f, rgba.p + got, static_cast<SceSize>(kRgbaBytes - got > 65536 ? 65536 : kRgbaBytes - got));
                    if (n <= 0) break;
                    got += static_cast<size_t>(n);
                }
                sceIoClose(f);
            }
            const bool valid = got == kRgbaBytes && LooksLikeTitle(rgba.p, 4);
            if (valid) {
                MakePictures(rgba.p, titleId);
            } else {
                port_log_summary("title art: the saved capture cannot be read or is not a title picture; it is captured again");
                sceIoRemove(kTitlePath);
            }
            return sceKernelExitDeleteThread(0);
        }
        switch (trigger.Poll(now, true)) {
            case CaptureTrigger::kWait: break;
            case CaptureTrigger::kSample: {
                uint8_t* out = haveBefore ? after : before;
                if (!SampleDisplay(out)) { trigger.Sampled(now, -1); haveBefore = false; break; }
                const double diff = haveBefore ? MeanAbsDiff(before, after, kSampleBytes) : -1.0;
                if (haveBefore) std::memcpy(before, after, sizeof before);
                haveBefore = true;
                trigger.Sampled(now, diff);
                break;
            }
            case CaptureTrigger::kCapture: {
                Mem<uint8_t> rgba;
                bool ok = false;
                if (!rgba.Alloc(kRgbaBytes)) {
                    port_log_summary("title art: no memory for the capture");
                } else if (!CaptureFrame(rgba.p)) {
                    port_log_summary("title art: the display could not be read, or the frame changed while it was copied; trying again");
                } else if (!LooksLikeTitle(rgba.p, 4)) {
                    port_log_summary("title art: the presented frame is not the title screen; not saved");
                } else if (!ReplaceFile(kTitlePath, rgba.p, kRgbaBytes)) {
                    port_log_summary("title art: ux0:data/smg/art/title.rgba could not be written");
                    ok = true;  // (nothing more to try this session)
                } else {
                    port_log_summary("title art: the title screen was captured to ux0:data/smg/art/title.rgba");
                    if (replaceShell) MakePictures(rgba.p, titleId);
                    ok = true;
                }
                saved = saved || ok;
                trigger.Captured(ok);
                haveBefore = false;
                break;
            }
            case CaptureTrigger::kGiveUp:
                if (!saved) port_log_summary("title art: no capture this start (the title screen did not settle, or the frame could not be read)");
                return sceKernelExitDeleteThread(0);
        }
    }
}
}  // namespace

extern "C" void port_title_art_start(void) {
    static bool started = false;
    if (started) return;
    started = true;
    if (vgx::EnvInt("GXV_TITLEART", 1) <= 0) return;  // read once: 0 = off, 1 = on (default), 2 = a new capture at every start
    // Lowest user priority, any user core: it only runs when a core would otherwise idle, and it never waits on the game.
    const SceUID thread = sceKernelCreateThread("smg_titleart", Main, 0xBF, 256 * 1024, 0, 0x70000, nullptr);
    if (thread < 0) return;
    if (sceKernelStartThread(thread, 0, nullptr) < 0) sceKernelDeleteThread(thread);
}
