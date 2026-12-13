#!/usr/bin/env bash
# prewarm312 (GXV_PREWARM312): the pure parts, then the display-list cache with lists built ahead of their first draw against the same lists built at their draws.
# No device. SAN=1 builds with the sanitizers (g++ where clang has no runtime).
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ -z ${OUT:-} ]]; then
  out=$(mktemp -d)
  trap 'rm -rf "$out"' EXIT
else
  out=$OUT
fi
mkdir -p "$out"
src=platform/vgx/src
cxx=${CXX:-clang++}
flags=(-O2)
if [[ ${SAN:-0} == 1 ]]; then
  flags=(-O1 -DVGX_NATIVE_HOST_HEAP -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all)
  if [[ $(uname -s) == Darwin ]]; then flags+=(-Wl,-undefined,dynamic_lookup); fi
  export ASAN_OPTIONS=detect_leaks=0  # (the cache's entries live until the process ends, with the switch off too)
fi
"$cxx" -std=c++17 "${flags[@]}" -Iplatform/include tests/prewarm312_model.cpp -o "$out/model"
"$out/model"
"$cxx" -std=c++17 "${flags[@]}" -g -w -DVGX_STUBS_NO_SCENE -include tests/vgx_drawmemo_host_compat.h -I"$src" -Iplatform/include -Iplatform/vgx/third_party -pthread \
    tests/vgx_prewarm312.cpp tests/vgx_drawmemo_link_stubs.cpp "$src"/vgx_{state,draw,fesplit,dlcache,guestmem,bpsync,shadergen,texcache,texdecode,stats,backend_null,texcomp}.cpp -o "$out/test"
export GXV_DLCACHE=1 GXV_STATICBUF=1 GXV_SOFTXFORM=32 GXV_FOLDREGS=0 GXV_DYNCULL=1 GXV_RETAINED=1 GXV_ATLAS=0 GXV_RIGIDMERGE=1 GXV_DECODE_X4=1
run() { # run <name> <mode> [env...]
  local name=$1 mode=$2
  shift 2
  env "$@" GXV_PREWARM312="$mode" "$out/test" "$name" > "$out/$name-$tag.out" 2> "$out/$name-$tag.err" || { echo "FAILED: $name ($tag)"; cat "$out/$name-$tag.err"; exit 1; }
}
pairs=0
for split in 0 1 2; do
  for abs in 0 1; do
    for strip in 0 1; do
      tag="$split-$abs-$strip"
      cfg=(GXV_SPLIT=$split GXV_ABSIDX=$abs GXV_DL_STRIP_RUN=$strip)
      run lazy 0 "${cfg[@]}"         # the switch off: the lists are built at their draws
      run lazy1 1 "${cfg[@]}"        # the switch on, nothing named: the same, and the census counts the two builds in play
      run prewarm 1 "${cfg[@]}"      # named by the markers inside a scope
      run direct 1 "${cfg[@]}"       # the function itself
      run verify 2 "${cfg[@]}"
      run cap 1 "${cfg[@]}" GXV_PREWARM312_DL_MAX=1
      run wrongkey 1 "${cfg[@]}"     # named under another vertex state than the draw's
      run outside 1 "${cfg[@]}"      # named outside a scope
      run lazy-mut 0 "${cfg[@]}"     # a source byte changes before the first draw
      run stale 1 "${cfg[@]}"
      run verify-neg 2 "${cfg[@]}"
      # what is drawn once the lists are static buffers is the same in every run, and the static buffers hold the same bytes
      for n in lazy1 prewarm direct verify cap wrongkey outside; do
        [[ $(grep -o 'steady=[0-9a-f]*' "$out/$n-$tag.out") == $(grep -o 'steady=[0-9a-f]*' "$out/lazy-$tag.out") ]] || { echo "steady picture differs: $n ($tag)"; exit 1; }
        pairs=$((pairs + 1))
      done
      for n in lazy1 prewarm direct outside; do  # (the same upload order: the buffers' bytes compare as a sequence)
        diff -q <(grep buffers= "$out/$n-$tag.out") <(grep buffers= "$out/lazy-$tag.out") > /dev/null || { echo "static buffers differ: $n ($tag)"; exit 1; }
      done
      # a prewarmed run's FIRST picture in play is the lazy run's steady picture (nothing left to build), draw for draw
      for n in prewarm direct; do
        grep -q 'first_static=1' "$out/$n-$tag.out" || { echo "first picture not from static buffers: $n ($tag)"; exit 1; }
      done
      grep -q 'first_static=0' "$out/lazy-$tag.out"
      # a source that changed between the prewarm and the draw is drawn as the lazy path draws it
      for n in stale verify-neg; do
        [[ $(grep -o 'steady=[0-9a-f]*' "$out/$n-$tag.out") == $(grep -o 'steady=[0-9a-f]*' "$out/lazy-mut-$tag.out") ]] || { echo "changed source drawn differently: $n ($tag)"; exit 1; }
        pairs=$((pairs + 1))
      done
      [[ $(grep -o 'steady=[0-9a-f]*' "$out/lazy-mut-$tag.out") != $(grep -o 'steady=[0-9a-f]*' "$out/lazy-$tag.out") ]] || { echo "the changed source is not visible to the test ($tag)"; exit 1; }
      # the log lines
      grep -q '^prewarm312: 2 checked, 0 differ' "$out/verify-$tag.err" || { echo "no clean verify line ($tag)"; cat "$out/verify-$tag.err"; exit 1; }
      grep -q '^prewarm312: 2 checked, 1 differ' "$out/verify-neg-$tag.err" || { echo "the verify did not see a changed source ($tag)"; cat "$out/verify-neg-$tag.err"; exit 1; }
      grep -q 'MISMATCH' "$out/verify-neg-$tag.err"
      if grep -l 'MISMATCH\|[1-9][0-9]* differ' "$out"/{lazy,lazy1,prewarm,direct,verify,cap,wrongkey,outside,stale}-"$tag".err 2> /dev/null; then echo "unexpected mismatch ($tag)"; exit 1; fi
      grep -q "prewarm312: stage 4aa29ec8 screen open (GXV_PREWARM312=1): display lists prewarmed 2 (2 promoted" "$out/prewarm-$tag.err" || { echo "no stage line ($tag)"; cat "$out/prewarm-$tag.err"; exit 1; }
    done
  done
done
# the stage manifest: learned in one run, used by the next (a new process each: the file is all they share), growing by what play had to build
tag=man1
man="$out/manifest.txt"
rm -f "$man".*
mcfg=(GXV_SPLIT=1 GXV_ABSIDX=1 GXV_PREWARM312_FILE="$man" GXV_PREWARM312_DL_KIB=400 GXV_CARD_ASYNC=0)
run man-learn 1 "${mcfg[@]}"
grep -q "man-learn: built in play 1, added to the manifest 1" "$out/man-learn-man1.out" || { echo "manifest: not learned"; cat "$out/man-learn-man1.out"; exit 1; }
[[ $(head -1 "$man.4aa29ec8") == "prewarm312-manifest 1" && $(wc -l < "$man.4aa29ec8") == 2 ]] || { echo "manifest: no file"; exit 1; }
tag=man2
run man-use 1 "${mcfg[@]}"
grep -q "man-use: known 1 prewarmed 1 in-manifest 1 not-listed 1" "$out/man-use-man2.out" || { echo "manifest: not used"; cat "$out/man-use-man2.out"; exit 1; }
grep -q "man-use: built in play 1, added to the manifest 1" "$out/man-use-man2.out" || { echo "manifest: the unlisted list was not learned"; cat "$out/man-use-man2.out"; exit 1; }
[[ $(wc -l < "$man.4aa29ec8") == 3 ]] || { echo "manifest: file not grown"; exit 1; }
tag=man3
run man-use 1 "${mcfg[@]}"
grep -q "man-use: known 2 prewarmed 2 in-manifest 2 not-listed 0" "$out/man-use-man3.out" || { echo "manifest: second visit"; cat "$out/man-use-man3.out"; exit 1; }
grep -q "man-use: built in play 0, added to the manifest 0" "$out/man-use-man3.out" || { echo "manifest: second visit built in play"; cat "$out/man-use-man3.out"; exit 1; }
if grep -q "[0-9a-f]\{8\} [0-9a-f]\{16\} [0-9]* [0-9]* [0-9]*$" "$man.4aa29ec8"; then :; else echo "manifest: unexpected line format"; exit 1; fi
tag=hold
run hold 1 GXV_SPLIT=1 GXV_ABSIDX=1
run nohold 0 GXV_SPLIT=1 GXV_ABSIDX=1
grep -q "left (GXV_PREWARM312=1): display lists first built in play 0 .*prewarmed 2, drawn since 1, not drawn yet 1 " "$out/hold-hold.err" || { echo "no stage-left line"; cat "$out/hold-hold.err"; exit 1; }
echo "PASS: prewarm312: $pairs picture pairs (prewarmed / verified / capped / wrong key / stale source against the lazy path; split 0/1/2, absolute/relative, strip batching 0/1), verify 12 clean + 12 negative controls, hold, stage manifest learned / used / grown across three runs"
