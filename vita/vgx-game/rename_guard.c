/* rename() of the VitaSDK's C library removes the destination FIRST (sceIoRemove, then sceIoRename), also when the source does not exist: "put the
 * copy back" (rename(x.bak, x)) without a copy, or a rotation (rename(log, log.prev)) without a log, deleted the good file. Linked in with
 * -Wl,--wrap=rename: a source that is missing, or that the card does not answer for, leaves the destination alone. An existing source: as before.
 * Host test: tests/rename_guard.cpp. */
#include <sys/stat.h>

int __real_rename(const char* from, const char* to);
int __wrap_rename(const char* from, const char* to);

int __wrap_rename(const char* from, const char* to) {
    struct stat st;
    if (stat(from, &st) != 0) return -1;  /* (errno is stat's: ENOENT, what rename itself would report) */
    return __real_rename(from, to);
}
