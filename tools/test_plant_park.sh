#!/usr/bin/env bash
# GXV_PLANT_PARK: host test of the rule in Game/MapObj/PlantGroup.cpp over the game's own list states. See tests/plant_park_test.cpp.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd); out=${OUT:-$(mktemp -d)}; CXX=${CXX:-c++}
sed -n '/PORT_PLANTPARK_BEGIN/,/PORT_PLANTPARK_END/p' "$root/decomp/src/Game/MapObj/PlantGroup.cpp" > "$out/park.inc"
sed -n '/^void NameObjExecuteInfo::requestConnect/,/^}/p;/^void NameObjExecuteInfo::requestDisconnect/,/^}/p' "$root/decomp/src/Game/NameObj/NameObjExecuteHolder.cpp" > "$out/state.inc"
"$CXX" -std=c++17 -g -O1 -Wall -fsanitize=address,undefined -I"$root/platform/include" -DPARK_BLOCK="\"$out/park.inc\"" -DSTATE_BLOCK="\"$out/state.inc\"" "$root/tests/plant_park_test.cpp" -o "$out/t"
"$out/t"
GXV_PLANT_PARK=0 "$out/t"
