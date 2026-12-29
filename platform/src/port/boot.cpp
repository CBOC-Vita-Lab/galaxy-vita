// Brings up the emulated Wii environment and starts the game's main().
#include "port/port.h"
#include "port/diagnostics.h"

#include <chrono>
#include <thread>

extern "C" void port_os_time_init(void);
extern "C" void port_gx_init(void);
extern "C" void port_gx_select_backend(void);
#if PORT_RUNTIME_DIAGNOSTICS
extern "C" int port_vgx_replay_active(void) __attribute__((weak));  // (vgx_galaxy.cpp)
#endif
extern "C" void port_dvd_set_root(const char* root);
extern "C" void port_dvd_load_dol_data(const char* root);
extern "C" void port_nand_set_root(const char* root);
extern "C" void port_zoom_set_root(const char* saveRoot);  // perf.cpp: where the camera zoom setting is kept
extern "C" int port_boot_data_report(const char* message);
extern "C" int port_vgx_vita_fail(const char* message) __attribute__((weak));  // (vgx_host_galaxy_vita.cpp: a message on the loading screen; 1 when it can be shown)
extern "C" void port_log_summary(const char* fmt, ...) __attribute__((format(printf, 1, 2), weak));  // (weak: host tests need not define it)
extern "C" int port_dvd_problem(char* out, size_t size) __attribute__((weak));     // (dvd.cpp, GXV_DATA_FIND: why there are no game files, for the loading screen)
extern "C" void mp_port_boot(const char* dataRoot) __attribute__((weak));  // MP3: platform/src/mp/mp_boot.cpp (weak: host tests include this file without it)

// GameSystem.cpp's main(), renamed for the port.
void port_game_main(void);

static void gameEntry() { port_game_main(); }

extern "C" void port_boot(const char* dataRoot, const char* saveRoot) {
    port_log("port_boot: data=%s save=%s", dataRoot, saveRoot);
    port_mem_init();
    port_os_time_init();
    port_dvd_set_root(dataRoot);
    const PortDisc* disc = port_dvd_disc();
    if (!disc) {
        static char kMissing[200] = "Game files not found in ux0:data/smg/game. See the install guide.";
        if (port_dvd_problem) port_dvd_problem(kMissing, sizeof kMissing);
        if (port_boot_data_report(kMissing))
            return;  // The direct splash remains live; no guest was started.
        // (robust-io: as DVDInit does, the message goes on the loading screen whether or not GXV_BOOTDATA is on, instead of an abort that shows only in log.txt)
        // The host thread itself parks here (review311: port_boot_data_park is the DVDInit guest's: it suspends the current OS thread, and no
        // OS thread exists before port_os_boot). The loading screen's own thread keeps showing the message; nothing else starts.
        if (port_vgx_vita_fail && port_vgx_vita_fail(kMissing)) {
            if (port_log_summary) port_log_summary("boot: %s (shown on the loading screen)", kMissing);
            port_log_flush();
            for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        port_fatal("%s: not the files of a Super Mario Galaxy disc the port knows (no EuEnglish, UsEnglish, JpJapanese or KrKorean "
                   "folder with the game's texts in sys/fst.bin and files/)",
                   dataRoot);
    }
    port_log("disc: %s (%s), %d languages", disc->id, disc->region, port_language_count());
    port_mem_set_disc_id(disc->id);
    port_dvd_load_dol_data(dataRoot);
    // MP3: the multiplayer session layer: its settings (mp.cfg) and the data fingerprint. No session, thread or socket starts here.
    if (mp_port_boot) mp_port_boot(dataRoot);
    port_nand_set_root(saveRoot);
    port_zoom_set_root(saveRoot);
    port_gx_init();
    port_gx_select_backend();
#if PORT_RUNTIME_DIAGNOSTICS
    // GXV_FRAMEREPLAY (vgx_galaxy_fcap_b.inc): the front end's thread replays a captured picture through the renderer; the game does not start.
    if (port_vgx_replay_active && port_vgx_replay_active()) {
        port_log_summary("boot: GXV_FRAMEREPLAY: the renderer runs a captured picture, the game does not start");
        for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
    }
#endif
    port_os_boot(gameEntry);
}
