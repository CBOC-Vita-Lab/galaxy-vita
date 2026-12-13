#!/usr/bin/env bash
# Host check of vitaGL patch 0051 (the three Strikers hardening fixes). Needs the patched tree (tools/vitagl/build-release.sh's work folder, or any tree the
# series is applied to). Two parts: (1) the guards are in the driver text, with their ordering; (2) a model of each guarded step, run with and without the guard,
# shows what the guard changes (only the failing cases) and that the cases that already worked are untouched.
set -euo pipefail
if test "$#" != 2 || test "$1" != --vitagl-source; then
    echo 'usage: test_vitagl_hardening.sh --vitagl-source <patched vitaGL root or source directory>' >&2
    exit 2
fi
src=$2
test -d "$src/source" && src="$src/source"
fail=0
need() { grep -q -- "$2" "$src/$1" || { echo "MISSING in $1: $2"; fail=1; }; }
need custom_shaders.c 'static uniform vgl_dummy_texunit'
need custom_shaders.c 'p->frag_texunits\[i\] = &vgl_dummy_texunit;'
need custom_shaders.c 'p->vert_texunits\[i\] = &vgl_dummy_texunit;'
need framebuffers.c 'if (fb && fb->active) {'
need framebuffers.c 'fb->depthbuffer_state = DEPTHBUFFER_MISSING;'
need gxm.c 'active_write_fb->target = NULL;'
# order: the gap fill is the last thing before the program is marked linked
awk '/vgl_dummy_texunit;/ {seen=1} seen && /p->status = PROG_LINKED;/ {ok=1} END {exit ok?0:1}' "$src/custom_shaders.c" || { echo "gap fill is not before PROG_LINKED"; fail=1; }
test $fail = 0 || exit 1
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/model.c" <<'C'
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
typedef struct { int sampler_index; } uniform;
static uniform dummy = {0};
// 1. the unit loop of SAMPLERS_SPEEDHACK: dereferences every unit below max
static int run_units(uniform **units, int max, int guard, uniform *pool) {
    if (guard) for (int i = 0; i < max; i++) if (!units[i]) units[i] = &dummy;
    int sum = 0;
    for (int i = 0; i < max; i++) { if (!units[i]) return -1; sum += units[i]->sampler_index; }
    (void)pool; return sum;
}
// 2. glDeleteFramebuffers: how many times the collector is handed the same render target
typedef struct { int active; void *target; } fbo;
static int handed;
static void del(fbo *f, int guard) {
    if (guard && !f->active) return;
    f->active = 0;
    if (f->target) { handed++; if (guard) f->target = NULL; }
}
// 3. scene entry after a failed target creation: a call may leave garbage in the pointer
static int entry(void **target, int r, void *garbage, int guard) {
    *target = garbage;                       // what an emulator's failed call left
    if (guard && r) *target = NULL;
    return *target ? 1 : 0;                  // 1: the scene begins with that target
}
int main(void) {
    int bad = 0;
    uniform a = {2}, b = {3}, c = {5};
    uniform *full[3] = {&a, &b, &c};
    uniform *gap[3] = {&a, NULL, &c};
    uniform *f2[3]; memcpy(f2, full, sizeof f2);
    uniform *g2[3]; memcpy(g2, gap, sizeof g2);
    if (run_units(f2, 3, 0, 0) != run_units(full, 3, 1, 0)) { puts("no-gap program changed"); bad++; }
    if (run_units(g2, 3, 0, 0) != -1) { puts("model: an unguarded gap must fail"); bad++; }
    if (run_units(gap, 3, 1, 0) != 7) { puts("guarded gap must sum 2+0+5"); bad++; }
    fbo x = {1, (void *)1}, y = {1, (void *)1};
    handed = 0; del(&x, 0); del(&x, 0); int unguarded = handed;
    handed = 0; del(&y, 1); del(&y, 1); int guarded = handed;
    if (unguarded != 2 || guarded != 1) { printf("double delete: unguarded %d guarded %d\n", unguarded, guarded); bad++; }
    fbo z = {1, (void *)1}; handed = 0; del(&z, 1); if (handed != 1) { puts("a first delete must still reach the collector"); bad++; }
    void *t; int junk;
    if (entry(&t, 0, NULL, 1) != 0 || entry(&t, 1, &junk, 1) != 0 || entry(&t, 1, &junk, 0) != 1) { puts("scene entry model"); bad++; }
    if (bad) return 1;
    puts("PASS: vitaGL 0051 model (no-gap programs unchanged, gap safe, one collector hand-off per delete, failed target never begins a scene)");
    return 0;
}
C
${CC:-gcc} -O1 -Wall -o "$tmp/model" "$tmp/model.c" && "$tmp/model"
echo "PASS: 0051 guards present"
