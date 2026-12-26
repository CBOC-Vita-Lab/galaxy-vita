#!/usr/bin/env bash
# The environment the profile is recorded with (tools/pgo/gen_vita_env.py) against what a fresh console plays with: the 3.1.2 bundle, the prewarm members and
# every switch 3.2.4 turns on by default, in both picture modes. A switch whose default sits in the code ("unset = on") must not be set to something else.
# tools/pgo/record_all.sh runs this before it builds anything. NEG=1: the same with the bundle switched off must fail.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd); tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
fail=0
val() { tr ' "' '\n\n' < "$tmp/$1" | grep -E "^$2=" | tail -1 | cut -d= -f2- || true; }
want() { local got; got=$(val "$1" "$2"); [ "$got" = "$3" ] || { echo "pgo env ($1): $2='$got', the console has '$3'"; fail=1; }; }
for m in 60 30; do python3 -I "$root/tools/pgo/gen_vita_env.py" --picture-mode $m > "$tmp/$m"; done
if [ "${NEG:-0}" = 1 ]; then sed -i 's/GXV_STATE_BURST=1/GXV_STATE_BURST=0/' "$tmp/60"; fi
for m in 60 30; do
  for k in STATE_BURST MERGE_FAST UNI_SMALL OCEAN_PACK DYN_EARLY HUDRETAIN SL_BANK DECODE_X4 BCK_ACTIVE BCK_SHARE OCEAN_GRID OCEAN_MESH MARINE_BATCH MARINE_CULL \
           TEXUP_WC GREY_LA88 DL_STRIP_RUN SEG_TRYDRAW SEG_CARRY TALLY_REUSE SPLIT_PHASED TEXWARM TEXWARM_ENUM SHV_REPEAT CORE3; do want $m GXV_$k 1; done
  want $m GXV_SHV_JOIN 0; want $m GXV_DL_KEEP_MIB 6; want $m GXV_IO_PREFETCH_MB 0
  # on in the code when unset: nothing here may turn them off
  for k in ASYNC_PACKED STANDIN_SHAPE BLOOM_GATE CAPTURE_FRESH DD_SCANOUT DECOR_KEEP DL_SHARE FIX_SUSCALE FP_EYES HRW_COPY_CARRY HUD_NULL IO_PREFETCH_KEEP MOVIE_RETRY NPOT_MIRROR PLANT_MERGE \
           POSE_HOLD PTCL_CULLCB PTCL_IDLE PTCL_SMALLFADE REC_SIG SAVE_FAIL_GOON SAVE_RETRY WATERPLANT_BATCH EVEN60_TRIAL_MEAN; do want $m GXV_$k ""; done
done
want 60 GXV_PICTURE_MODE 60; want 60 GXV_AUTOQ_TARGET 60
for k in FISH_POSE PENDING_PAY TURN_ELASTIC EVEN60_DEADLINE SIM_EXACT TILESAVE; do want 60 GXV_$k 1; done
want 60 GXV_SPIKE_ABSORB 2; want 60 GXV_INDCAP_DECAY 120; want 60 GXV_DRAIN33_REST 600; want 60 GXV_OCEAN_ROWS 4
want 30 GXV_PICTURE_MODE 30; want 30 GXV_OCEAN_ROWS 24
[ $fail = 0 ] && echo "pgo env: ok (Performance and Quality)" || { echo "pgo env: FAIL"; exit 1; }
