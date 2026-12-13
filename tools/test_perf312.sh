#!/usr/bin/env bash
# Offline regression group. No device, shader capture or profile training.
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cxx=${CXX:-clang++}
common=(-O1 -Iplatform/include -Iplatform/vgx/src -Iplatform/vgx/third_party)
gc=(-Wl,--gc-sections)
weak=()
if [[ $(uname -s) == Darwin ]]; then
    gc=(-Wl,-dead_strip)
    weak=(-Wl,-undefined,dynamic_lookup)
fi
for t in stage_tally_reuse vgx_uni_small_test pace33_test realtime312 wake_plan312 bck_active gpu_price hiccup_credit_test vgx_static_template vgx_blend_ledger_test vgx_indcap_readers vgx_blend_unbounded par_prio_test vgx_rowbounds; do
    "$cxx" -std=c++17 "${common[@]}" -fsanitize=address,undefined "tests/$t.cpp" -o "$out/$t"
    "$out/$t"
done
"$cxx" -std=c++17 "${common[@]}" -fsanitize=address,undefined -pthread tests/particle_join.cpp -o "$out/join"
"$out/join"
CXX="$cxx" bash tools/test_vgx_texproof.sh "$out/proof"
CXX="$cxx" bash tools/test_vgx_array_spans.sh
CXX="$cxx" bash tools/test_endwait.sh "$out/endwait"
CXX="$cxx" bash tools/test_vgx_decode_x4.sh
CXX="$cxx" bash tools/test_vgx_dl_ranges.sh
CXX="$cxx" bash tools/test_vgx_sl_bank.sh
CXX="$cxx" OUT="$out/strips" bash tools/test_vgx_cold_strips.sh
bash tools/test_marine_clip.sh
CXX="$cxx" OUT="$out/marine-batch" bash tools/test_vgx_marine_batch_stream.sh
"$cxx" -std=c++17 -O2 tests/dma31_dma_load.cpp -o "$out/dma-load"
"$out/dma-load"
CXX="$cxx" bash tools/test_vgx_flat_mip.sh
CXX="$cxx" bash tools/test_vgx_splash_finish.sh
CXX="$cxx" bash tools/test_vgx_direct_boot_warm.sh
python3 -B tests/vgx_msaa_corner_guard_host.py
python3 -B tests/vgx_shadow_window_end_host.py
python3 -B tests/perf312_log.py
python3 -B tests/price_effects.py
python3 -B tests/rank_blend_ledger.py
bash tools/test_vgx_hsr_layered.sh "$out/layered"
bash tools/test_vgx_depth_only_kill.sh "$out/depth"
bash tools/test_indcap_vis.sh
bash tools/test_vgx_tilesave.sh
bash tools/test_vgx_vtxpack_shift.sh "$out/packed"
bash tools/test_vgx_tiefree.sh "$out/tiefree"
bash tools/test_bck_checker.sh
bash tools/test_core_layout.sh
bash tools/test_vgx_scenes28.sh
bash tools/test_dl_static_why.sh
bash tools/test_dl_static_tm.sh
bash tools/test_hud_retain.sh
"$cxx" -std=c++17 "${common[@]}" -fsanitize=address,undefined -ffunction-sections -fdata-sections \
    "${gc[@]}" platform/src/settings/{player_settings,settings_store,settings_launch}.cpp \
    platform/src/input/control_bindings.cpp tests/player_settings_launch.cpp -o "$out/launch"
"$out/launch"
bash tools/test_ocean_pack.sh
CXX="$cxx" bash tools/test_ocean_mesh.sh
bash tools/test_ocean_pending.sh
OUT="$out/hrw" CXX="$cxx" bash tools/test_hrw_mp.sh
bash tools/test_q30lock.sh
bash tools/test_vgx_hotprof_dyncull.sh
"$cxx" -std=c++20 "${common[@]}" -DTARGET_PC=1 -DNDEBUG=1 -DPORT_GX_VGX=1 -DPORT_GX_VGX_ONLY=1 \
    -DPORT_RUNTIME_DIAGNOSTICS=0 -DPORT_LOGGING=0 -ffunction-sections -fdata-sections "${gc[@]}" \
    -Ivita/runtime -Iplatform/vgx/include -Idecomp/libs/RVL_SDK/include -Wno-register -Wno-unknown-pragmas \
    -Wno-deprecated-declarations tests/vgx_seg_idle.cpp -pthread -o "$out/seg"
GXV_SEG_TRYDRAW=0 "$out/seg"
GXV_SEG_TRYDRAW=1 "$out/seg"
GXV_SEG_TRYDRAW=1 GXV_SEG_CARRY=1 "$out/seg"
GXV_SEG_TRYDRAW=1 GXV_SEG_CARRY=2 "$out/seg"
bash tools/test_midflush_stream.sh
bash tools/test_vgx_uni_shadow.sh
"$cxx" -std=c++17 "${common[@]}" -pthread -ffunction-sections -fdata-sections \
    tests/vgx_state_burst.cpp platform/vgx/src/vgx_{draw,fesplit,dlcache,guestmem,bpsync,shadergen,texcache,texdecode,stats,backend_null,texcomp}.cpp \
    "${gc[@]}" "${weak[@]}" -o "$out/burst"
GXV_REGSHADOW=0 "$out/burst"
GXV_REGSHADOW=1 "$out/burst"
echo "3.1.2: offline regression group passed"
