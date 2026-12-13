#pragma once

#include <cstddef>
#include <cstring>
#include "vgx_common.h"

namespace vgx::uni_small {

// u_mv has six vec4s; u_tm uses three per texture and u_lt uses four
// plus five per light. Cover the common matrix and single-light cases.
constexpr size_t kProbeBytes = 9 * 16;

// The comparison remains SameUniforms (including its NEON path); this keeps
// the changed-block copy bounded and statically sized for common blocks.
inline void CopySmall(void* dst, const void* src, size_t bytes) {
    switch (bytes) {
    case 16: std::memcpy(dst, src, 16); return;
    case 32: std::memcpy(dst, src, 32); return;
    case 48: std::memcpy(dst, src, 48); return;
    case 64: std::memcpy(dst, src, 64); return;
    case 96: CopyWords(dst, src, 24); return;
    case 144: CopyWords(dst, src, 36); return;
    }
    // cpu312: the other sizes (lights, palettes, TEV blocks: 150-700 bytes) no longer go through memcpy, which the console build routes through the
    // __aeabi_memcpy8 wrapper's uncached-range test (6 % of the back end's samples in a Honey Hive profile were that call); the same bytes either way.
    if ((bytes & 3u) == 0) { CopyWords(dst, src, static_cast<uint32_t>(bytes >> 2)); return; }
    std::memcpy(dst, src, bytes);
}

} // namespace vgx::uni_small
