#!/usr/bin/env bash
# GXV_SHV_REPEAT / GXV_SHV_JOIN (vgx_draw.cpp "shadow volume batch"): the pictures of tests/vgx_shadowfill_gl.cpp with every volume's two passes in the game's
# order (SF_SHV unset), as one batch between the markers (SF_SHV=1), and with the volume meshes joined, through the production front and back end on Mesa:
# all channels of every picture identical, the same windows taken by the shadow stencil, fewer records with the join; and a batch the front end does not
# repeat (GXV_SHV_REPEAT=0) must change pictures (the control: the stream really is another one).
# SF_LISTVOL=2: a volume with more position / normal pairs than the vertex limit (the game's sphere). SF_DEEP=100: that many volumes wholly behind the floor, whose
# additions sent all at once would pass 255 (the first version of the batch lost a shadow there).
#   tools/test_vgx_shvbatch_gl.sh <dir with vgx_shadowfill_gl, built by tools/test_vgx_shadowstencil_gl.sh <dir>>
set -euo pipefail
bin=${1:?the output directory of tools/test_vgx_shadowstencil_gl.sh}/vgx_shadowfill_gl
vita="GXV_FIX_DSTA=1 GXV_DSTALPHA_ZERO=1 GXV_NODISCARD=1 GXV_FS_TRIM=1 GXV_VS_TRIM=1 GXV_TEVWRAP=2 GXV_FIX_TEVIN=1 GXV_FS_HALF=1 GXV_FIX_TEXOFF=1
      GXV_FIX_LODBIAS=1 GXV_FIX_LOGICOP=1 GXV_FIX_INDPREV=1 GXV_FOGVTX=2 GXV_LTMERGE=1 GXV_PALROWS=1 GXV_PX_NOOP=1 GXV_PX_DEADCLEAR=1 GXV_PX_SCISSOR=1
      GXV_RIGIDMERGE=1 GXV_SOFTXFORM=32 GXV_DLWELD=1 GXV_BE_MERGE=1 GXV_SS_NOMASK=1 GXV_SS_TILEBOUND=1"
fail=0
run() { env LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=1 GXV_LOG=0 GXV_AUTOQ=0 GXV_FXHALF=0 GXV_PASSHALF=0 GXV_CROWD=0 SF_TRIPLE=1 SF_RW=160 SF_RH=120 $vita "$@" "$bin" 2>&1; }
pics() { sed -n 's/^\(frame[0-9]* hash=[0-9a-f]*\) scenes=[0-9]* \(taken=[0-9]*\).*/\1 \2/p' <<< "$1"; }
recs() { sed -n 's/^volumes: .* pictures \([0-9]*\)$/\1/p' <<< "$1"; }
for list in 0 1 2; do for deep in 0 100; do for st in "SF_STENCIL=1 GXV_SHADOW_STENCIL=1" "SF_STENCIL=1 GXV_SHADOW_STENCIL=0" "SF_STENCIL=3 GXV_SHADOW_STENCIL=1"; do for split in 0 1 2; do
  base="SF_LISTVOL=$list SF_DEEP=$deep $st GXV_SPLIT=$split"
  a=$(run $base) || fail=1
  b=$(run $base SF_SHV=1 GXV_SHV_REPEAT=1) || fail=1
  c=$(run $base SF_SHV=1 GXV_SHV_REPEAT=1 GXV_SHV_JOIN=1) || fail=1
  d=$(run $base SF_SHV=1 GXV_SHV_REPEAT=1 GXV_SHV_JOIN=2) || fail=1
  e=$(run $base SF_SHV=1 GXV_SHV_REPEAT=2) || fail=1
  [[ $(pics "$a") == "$(pics "$e")" ]] || { echo "FAILED: $base: GXV_SHV_REPEAT=2 changes a picture"; fail=1; }
  [[ $list == 0 || $(recs "$a") == "$(recs "$b")" ]] || { echo "FAILED: $base: the paired repeat makes other records"; fail=1; }
  [[ $(pics "$a") == "$(pics "$d")" ]] || { echo "FAILED: $base: GXV_SHV_JOIN=2 changes a picture"; fail=1; }
  [[ $list == 0 ]] || (( $(recs "$d") < $(recs "$b") )) || { echo "FAILED: $base: GXV_SHV_JOIN=2 joined nothing"; fail=1; }
  [[ -n $(pics "$a") && $(pics "$a") == "$(pics "$b")" ]] || { echo "FAILED: $base: the repeat changes a picture"; fail=1; }
  [[ $(pics "$a") == "$(pics "$c")" ]] || { echo "FAILED: $base: the join changes a picture"; fail=1; }
  if [[ $list == 1 ]]; then (( $(recs "$c") < $(recs "$b") )) || { echo "FAILED: $base: no record joined"; fail=1; }; fi
done; done; done; done
# volumes of two draws, as the game's box and line volumes have several: a part of the pass never ends inside one (without the markers it does, and pictures change)
for deep in 0 29 30 31 32 60 61 62 100; do for st in 0 1; do for split in 0 1; do
  base="SF_BOXDRAWS=2 SF_DEEP=$deep SF_STENCIL=1 GXV_SHADOW_STENCIL=$st GXV_SPLIT=$split"
  a=$(run $base) || fail=1
  b=$(run $base SF_SHV=1 GXV_SHV_REPEAT=1 GXV_SHV_JOIN=2) || fail=1
  [[ -n $(pics "$a") && $(pics "$a") == "$(pics "$b")" ]] || { echo "FAILED: $base: a picture changes"; fail=1; }
  b=$(run $base SF_SHV=1 GXV_SHV_REPEAT=1) || fail=1
  [[ $(pics "$a") == "$(pics "$b")" ]] || { echo "FAILED: $base: the paired repeat changes a picture"; fail=1; }
  [[ $(recs "$a") == "$(recs "$b")" ]] || { echo "FAILED: $base: the paired repeat splits a volume's record"; fail=1; }
done; done; done
c=$(run $base SF_SHV=1 GXV_SHV_REPEAT=1 GXV_SHV_JOIN=2 SF_SHV_NOMARK=1) || true
[[ $(pics "$a") != "$(pics "$c")" ]] || { echo "FAILED: the marker control changes nothing"; fail=1; }
n=$(run SF_LISTVOL=1 SF_STENCIL=1 GXV_SHADOW_STENCIL=1 GXV_SPLIT=1 SF_SHV=1 GXV_SHV_REPEAT=0) || true
a=$(run SF_LISTVOL=1 SF_STENCIL=1 GXV_SHADOW_STENCIL=1 GXV_SPLIT=1)
[[ $(pics "$n") != "$(pics "$a")" ]] || { echo "FAILED: the control changes nothing"; fail=1; }
[[ $fail == 0 ]] && echo "shadow volume batch: all pictures identical, control differs"
exit $fail
