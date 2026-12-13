#!/usr/bin/env bash
# vitaGL patch 0052 (uni_hist_eq in NEON): the function is cut out of the patch file and built on x86 with a scalar stand-in for the NEON intrinsics
# (tests/vgl_unihist_eq_test.cpp); it must equal memcmp == 0 for every size 0..4096 bytes (multiples of 4) and every single-bit difference.
set -euo pipefail
cd "$(dirname "$0")/.."
patch=tools/vitagl/patches-post/0052-vp40-unihist-neon-compare.patch
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# the function: the context and added lines of the second hunk (up to its last line), then the lines of the original function that follow them
{
    awk '/^@@ -594/ {on=1; next} on && /^[ +]/ {print substr($0, 2)}' "$patch"
    cat <<'TAIL'
		x += 8;
		y += 8;
		w -= 8;
	}
	while (w--) {
		if (*x++ != *y++)
			return 0;
	}
	return 1;
}
TAIL
} > "$out/fn.inc"
grep -q 'uni_hist_eq' "$out/fn.inc"
"${CXX:-g++}" -std=c++17 -O2 -w -D__ARM_NEON=1 -DUNIHIST_EQ_FN="\"$out/fn.inc\"" tests/vgl_unihist_eq_test.cpp -o "$out/t"
"$out/t"
echo "vgl unihist eq: PASS"
