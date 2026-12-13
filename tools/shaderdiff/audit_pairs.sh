#!/usr/bin/env bash
# On the owner's machine (where tools/audit_shacc_fragment.sh has its prepared local/shacc-tools): compile the old and the new text of the
# first N pairs that `shaderdiff --dump DIR` wrote and leave the evidence next to each other (local/shacc-tools/logs/<label>.*).
#   tools/shaderdiff/audit_pairs.sh DIR [N=10] [OPTIMIZATION=1]
# Compare the instruction counts of <label>-old and <label>-new in the JSON / profile outputs: equal means the shader compiler folded the
# text already (the change buys nothing for that key); fewer means it did not.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
DIR="${1:?dump dir}"; N="${2:-10}"; OPT="${3:-1}"
n=0
for old in "$DIR"/*.old.txt; do
    [[ -e "$old" ]] || break
    base="$(basename "$old" .old.txt)"
    stamp="$(date -u +%H%M%S)"
    bash "$ROOT/tools/audit_shacc_fragment.sh" "$old" "$OPT" "mf-$base-old-$stamp" || true
    bash "$ROOT/tools/audit_shacc_fragment.sh" "$DIR/$base.new.txt" "$OPT" "mf-$base-new-$stamp" || true
    n=$((n + 1)); (( n >= N )) && break
done
