#!/usr/bin/env bash
# GXV_SAVE_RETRY: the game's write request on the real nand.cpp and atomic writer, with a memory card that is away for a while, or full.
#   tools/test_save_write_retry.sh [output-dir]     (clang++; host only)
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-$(mktemp -d)}
mkdir -p "$out"
python3 - "$out" <<'PY'
import pathlib, sys
s = pathlib.Path("decomp/src/Game/System/NANDManagerThread.cpp").read_text()
def block(sig):
    a = s.index(sig); i = s.index("{", a) + 1; d = 1
    while d:
        d += (s[i] == "{") - (s[i] == "}"); i += 1
    return s[a:i]
pathlib.Path(sys.argv[1], "save_write_retry_actual.inc").write_text("#define TARGET_PC 1\n" + block("void* NANDManagerThread::run()") + "\n" + block("void NANDManagerThread::executeWriteSequence(") + "\n")
PY
clang++ -std=c++20 -g -Itests/nand_stub -Iplatform/include -Iplatform/src/mp -I"$out" tests/save_write_retry.cpp platform/src/nand/nand.cpp platform/src/mp/mp_savefile.cpp \
  platform/src/mp/mp_savecheck.cpp -Wl,--wrap=open,--wrap=write,--wrap=fsync,--wrap=rename,--wrap=usleep,--wrap=clock_gettime -pthread -o "$out/save_retry"
rm -rf "$out/on" "$out/off"; mkdir -p "$out/on" "$out/off"
GXV_SAVE_RETRY=1 "$out/save_retry" on "$out/on"
GXV_SAVE_RETRY=0 "$out/save_retry" off "$out/off"
