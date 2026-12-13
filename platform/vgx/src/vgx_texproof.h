#pragma once
#include "vgx_cmd.h"
#include <bitset>

namespace vgx {
#ifndef VGX_CLONE_B
namespace texproof {
// Front-end use only. Guest and EFB ids are disjoint; a guest id follows
// TexAdopt, but is cleared on release and rewritten at every upload.
// Limit storage to 8 KiB without allocating on the texture hot path.
inline std::bitset<1u << 16> singleIntensity;

inline void Forget(uint32_t id) {
    if (id < singleIntensity.size()) singleIntensity[id] = false;
}

inline void Record(const TexUpload& up, bool originalIntensity) {
    if (!up.texId || up.texId >= singleIntensity.size()) return;
    singleIntensity[up.texId] = originalIntensity && up.format == TF_I8 &&
        !up.genMips && !up.autoMip && !up.preserveI4Mips && up.authored == 1 &&
        up.width && up.height && up.levels.size() == 1 &&
        up.levels[0].size() == static_cast<size_t>(up.width) * up.height;
}
} // namespace texproof

inline bool TexSingleIntensity(uint32_t id) {
    return id < texproof::singleIntensity.size() && texproof::singleIntensity[id];
}
#else
// The speculative worker only peeks at the player's bindings. It cannot
// certify the upload and uses the unrestricted shader.
inline bool TexSingleIntensity(uint32_t) { return false; }
#endif
} // namespace vgx
