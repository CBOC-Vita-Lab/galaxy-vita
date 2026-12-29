// The console's rename() (it removes the destination first, whatever becomes of the rest) under vita/vgx-game/rename_guard.c, and the two writers whose files
// the player cannot get back: the save layer (platform/src/mp/mp_savefile.cpp) and the multiplayer settings with the console's key (mp_config.cpp).
// tools/test_rename_guard.sh links the shipped files with -Wl,--wrap=rename,--wrap=stat. -DOLD: the C library's rename alone, as in 3.2.4.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <string>

#include "../platform/src/mp/mp_config.h"
#include "../platform/src/mp/mp_savefile.h"

static int sStatFails = 0;             // stat number n from now on answers EIO (1 = the next one), for one call
static const char* sNoMoveOf = nullptr;  // the system refuses to move a file with this in its name (after its destination was removed)
extern "C" {
void mp_log(const char*, ...) {}
int __real_stat(const char*, struct stat*);
int __wrap_stat(const char* p, struct stat* st) {
    if (sStatFails > 0 && --sStatFails == 0) { errno = EIO; return -1; }
    return __real_stat(p, st);
}
int console_rename(const char* from, const char* to) {  // (libc.a, _rename_r: the same path is 0; sceIoRemove(to); sceIoRename(from, to))
    if (strcmp(from, to) == 0) return 0;
    unlink(to);
    if (sNoMoveOf && strstr(from, sNoMoveOf)) { errno = EIO; return -1; }
    return static_cast<int>(syscall(SYS_renameat, AT_FDCWD, from, AT_FDCWD, to));
}
#ifdef OLD
int __wrap_rename(const char* from, const char* to) { return console_rename(from, to); }
#endif
}

static int sFailed = 0;
static void check(bool ok, const char* what) { sFailed += !ok; printf("%s: %s\n", ok ? "ok" : "FAIL", what); }
static void put(const std::string& p, const std::string& s) { FILE* f = fopen(p.c_str(), "wb"); fwrite(s.data(), 1, s.size(), f); fclose(f); }
static std::string get(const std::string& p) {
    std::string s;
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return "<none>";
    for (int c; (c = fgetc(f)) != EOF;) s += static_cast<char>(c);
    fclose(f);
    return s;
}
static bool write(const std::string& p, const std::string& s) { return mp_save_write_atomic(p.c_str(), reinterpret_cast<const uint8_t*>(s.data()), static_cast<uint32_t>(s.size())); }

int main() {
    char dirb[] = "/tmp/rename-guard-XXXXXX";
    const std::string d = mkdtemp(dirb);
    const std::string a = d + "/log.txt", b = d + "/log.txt.prev";

    // the guard itself, and the rotation of the log at every start (os_alarm.cpp port_log_file)
    put(b, "the crash");
    errno = 0;
    check(rename(a.c_str(), b.c_str()) == -1 && errno == ENOENT && get(b) == "the crash", "no log.txt: log.txt.prev is not deleted");
    put(a, "new");
    sStatFails = 1;
#ifndef OLD
    check(rename(a.c_str(), b.c_str()) == -1 && get(b) == "the crash", "a card that does not answer: nothing is deleted");
#endif
    sStatFails = 0;
    check(rename(a.c_str(), b.c_str()) == 0 && get(b) == "new" && get(a) == "<none>", "an existing source replaces the destination");

    // the save: the card does not answer the question whether the old file is there, then refuses the move
    const std::string save = d + "/GameData.bin";
    check(write(save, "stars: 60") && get(save) == "stars: 60", "a first save");
    check(write(save, "stars: 61") && get(save) == "stars: 61" && get(save + ".mpbak") == "stars: 60", "a second one keeps the first beside it");
    sStatFails = 1;
    sNoMoveOf = ".mptmp";
    check(!write(save, "stars: 62"), "a save on a card that fails is reported");
    sNoMoveOf = nullptr;
    sStatFails = 0;
    check(get(save) == "stars: 61", "and the save of before is still there");

    // the settings: the new file cannot be moved in; then neither the old one out nor the new one in
    put(d + "/mp.cfg", "version = 1\nname = Alex\nlook = 2\n");
    mp_config_set_dir(d.c_str());
    mp_config_load();
    const auto kept = [&] { return get(d + "/mp.cfg").find("name = Alex") != std::string::npos; };
    sNoMoveOf = "mp.cfg.tmp";
    mp_config_record_upnp_permanent(41000);
    check(kept(), "settings: the old file is back after a move that failed");
    sNoMoveOf = "mp.cfg";
    mp_config_record_upnp_permanent(41001);
    check(kept(), "settings: a card that moves nothing leaves the old file");
    sNoMoveOf = nullptr;
    mp_config_record_upnp_permanent(41002);
    check(kept() && get(d + "/mp.cfg").find("41002") != std::string::npos, "settings: and the next save works");

    if (system(("rm -rf '" + d + "'").c_str()) != 0) return 1;
    printf("%s: %d failed\n", sFailed ? "FAIL" : "PASS", sFailed);
    return sFailed != 0;
}
