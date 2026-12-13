#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=${OUT:-/tmp/vgx_ocean_grid_stream}
cxx=${CXX:-clang++}
mkdir -p "$out"
cd "$root"
export GXV_OCEAN_ROWS=24
srcs=(tests/vgx_ocean_grid_stream.cpp platform/vgx/src/vgx_state.cpp platform/vgx/src/vgx_draw.cpp platform/vgx/src/vgx_fesplit.cpp
      platform/vgx/src/vgx_dlcache.cpp platform/vgx/src/vgx_guestmem.cpp platform/vgx/src/vgx_bpsync.cpp platform/vgx/src/vgx_shadergen.cpp
      platform/vgx/src/vgx_texcache.cpp platform/vgx/src/vgx_texdecode.cpp platform/vgx/src/vgx_stats.cpp platform/vgx/src/vgx_backend_null.cpp
      platform/vgx/src/vgx_texcomp.cpp)
"$cxx" -std=c++17 -O2 -g -Iplatform/vgx/src -Iplatform/include -Iplatform/vgx/third_party -pthread "${srcs[@]}" -o "$out/ocean-grid"
for mode in 0 1 2; do
  env GXV_OCEAN_GRID=$mode GXV_OCEAN_PACK=1 GXV_SOFTXFORM=32 GXV_SPLIT=0 GXV_ABSIDX=0 "$out/ocean-grid" > "$out/mode-$mode.txt" 2> "$out/mode-$mode.err"
done

field() {
  awk -v case_name="$1" -v key="$2" '$1 == "case=" case_name { for (i=2; i<=NF; ++i) if (index($i, key "=") == 1) { sub("^" key "=", "", $i); print $i; exit } }' "$3"
}
for case_name in full prefix-partial tail-partial bowl late-seam last-partial underwater bloom bloom-tail; do
  for key in stream geometry uniforms triangles; do
    base=$(field "$case_name" "$key" "$out/mode-0.txt")
    test -n "$base"
    for mode in 1 2; do
      got=$(field "$case_name" "$key" "$out/mode-$mode.txt")
      if test "$got" != "$base"; then
        printf 'FAIL: %s %s differs in mode %s: %s != %s\n' "$case_name" "$key" "$mode" "$got" "$base"
        exit 1
      fi
    done
  done
done

for case_name in full prefix-partial tail-partial; do
  normal=$(field "$case_name" vertices "$out/mode-0.txt")
  joined=$(field "$case_name" vertices "$out/mode-1.txt")
  verified=$(field "$case_name" vertices "$out/mode-2.txt")
  [[ "$normal" == 200 && "$verified" == 200 && "$joined" -lt "$normal" ]] || exit 1
done
for case_name in position-seam uv0-seam uv1-seam uv2-seam uv3-seam material-before \
  material-after-1 material-after-2 material-after-3 bad-layout depth-write blend-disabled wet wrong-additive bloom-seam bloom-depth bloom-blend; do
  for key in geometry uniforms triangles; do
    base=$(field "$case_name" "$key" "$out/mode-0.txt")
    test -n "$base"
    got=$(field "$case_name" "$key" "$out/mode-1.txt")
    test "$got" = "$base" || { echo "FAIL: $case_name $key differs with OceanGrid"; exit 1; }
  done
  test "$(field "$case_name" vertices "$out/mode-0.txt")" = 200
  test "$(field "$case_name" vertices "$out/mode-2.txt")" = 200
done
for case_name in material-before bad-layout depth-write blend-disabled wet wrong-additive bloom-depth bloom-blend; do
  test "$(field "$case_name" vertices "$out/mode-1.txt")" = 200
done
for case_name in position-seam uv0-seam uv1-seam uv2-seam uv3-seam material-after-1 material-after-2 material-after-3 bloom-seam; do
  test "$(field "$case_name" vertices "$out/mode-1.txt")" = 150
done
for split in 1 2; do
  for mode in 0 1 2; do
    file="$out/split-$split-$mode"
    env GXV_OCEAN_GRID=$mode GXV_OCEAN_PACK=1 GXV_SPLIT=$split GXV_FE_PARALLEL=1 GXV_SOFTXFORM=32 \
      GXV_ABSIDX=0 OCEAN_SMOKE=1 "$out/ocean-grid" > "$file.txt" 2> "$file.err"
    for case_name in full prefix-partial tail-partial bowl late-seam last-partial underwater bloom bloom-tail; do
      for key in geometry uniforms vertices triangles; do
        test "$(field "$case_name" "$key" "$file.txt")" = "$(field "$case_name" "$key" "$out/mode-$mode.txt")" ||
          { echo "FAIL: split=$split mode=$mode $case_name $key"; exit 1; }
      done
    done
  done
done
for rows in 4 8 12 24; do
  for absolute in 0 1; do
    f="$out/rows-$rows-$absolute"
    env GXV_OCEAN_GRID=1 GXV_OCEAN_ROWS=$rows GXV_OCEAN_PACK=1 GXV_SOFTXFORM=32 GXV_SPLIT=0 GXV_ABSIDX=$absolute \
      "$out/ocean-grid" > "$f.txt" 2> "$f.err"
    for case_name in bowl late-seam last-partial underwater bloom bloom-tail; do
      for key in geometry uniforms triangles; do
        test "$(field "$case_name" "$key" "$f.txt")" = "$(field "$case_name" "$key" "$out/mode-0.txt")" ||
          { echo "FAIL: rows=$rows absolute=$absolute $case_name $key"; exit 1; }
      done
    done
    printf 'rows=%s absolute=%s ' "$rows" "$absolute"
    grep '^timing ' "$f.txt"
  done
done
# GXV_OCEAN_MESH: the game's grid packet (written by port/ocean_mesh.h) against the strips it stands for, in every run above
# (the binary fails on a difference); drawn as one grid here, as its strips where the strips would not have been joined.
for mode in 0 1 2; do grep -q '^ocean-mesh: 18 grids .* drawn as one grid' "$out/mode-$mode.txt"; done
for split in 1 2; do grep -q '^ocean-mesh: 18 grids .* drawn as strips' "$out/split-$split-1.txt"; done
for fallback in GXV_OCEAN_MESH_FE=0 GXV_OCEAN_MESH_FE=2 GXV_SOFTXFORM=128 GXV_SPLIT=1; do
  for mode in 0 1; do
    # (a CPU-transform limit of 50 or more turns the strip join off: the cases above expect joined strips in mode 1)
    if [[ $fallback == GXV_SOFTXFORM=128 && $mode == 1 ]]; then continue; fi
    env GXV_OCEAN_GRID=$mode GXV_OCEAN_PACK=1 GXV_SOFTXFORM=32 GXV_SPLIT=0 GXV_ABSIDX=0 OCEAN_SMOKE=1 "$fallback" "$out/ocean-grid" > "$out/mesh-fb.txt" 2> "$out/mesh-fb.err"
    if [[ $fallback == GXV_SPLIT=1 ]]; then want='drawn as one grid'; else want='drawn as strips'; fi
    grep -q "^ocean-mesh: 18 grids .* $want" "$out/mesh-fb.txt" || { echo "FAIL: ocean mesh with $fallback, mode $mode"; exit 1; }
  done
done
env GXV_OCEAN_GRID=1 GXV_OCEAN_PACK=1 GXV_SOFTXFORM=0 GXV_SPLIT=0 GXV_ABSIDX=1 OCEAN_SMOKE=1 "$out/ocean-grid" | grep -q '^ocean-mesh: 18 grids .* drawn as one grid'
grep -q '^timing mode=0 ' "$out/mode-0.txt"
grep -q '^timing mode=1 ' "$out/mode-1.txt"
grep -q '^timing mode=2 ' "$out/mode-2.txt"
cat "$out/mode-0.txt" "$out/mode-1.txt" "$out/mode-2.txt"
printf 'PASS: Ocean grid preserves split geometry/uniforms and rejects seams, layouts, material boundaries, and ineligible state; the game'"'"'s grid packet equals its strips\n'
