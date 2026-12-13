#include "../platform/vgx/src/vgx_uni_small.h"

#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>

int main() {
    constexpr size_t sizes[] = {16, 32, 48, 64, 80, 96, 112, 128, 144, 160, 240};
    for (size_t bytes : sizes) {
        std::array<uint32_t, 80> src{}, dst{};
        for (size_t i = 0; i < bytes / 4; ++i) {
            src[i] = static_cast<uint32_t>(0x9e3779b9u * (i + 1));
            dst[i] = src[i];
        }
        vgx::uni_small::CopySmall(reinterpret_cast<float*>(dst.data()), reinterpret_cast<float*>(src.data()), bytes);
        assert(std::memcmp(src.data(), dst.data(), bytes) == 0);
        src[bytes / 4 - 1] ^= 0x80000000u;
        vgx::uni_small::CopySmall(reinterpret_cast<float*>(dst.data()), reinterpret_cast<float*>(src.data()), bytes);
        assert(std::memcmp(src.data(), dst.data(), bytes) == 0);
        vgx::uni_small::CopySmall(reinterpret_cast<float*>(dst.data()), reinterpret_cast<float*>(src.data()), bytes);
        assert(std::memcmp(src.data(), dst.data(), bytes) == 0);
    }
    for (size_t n : {96u, 144u}) {
        for (unsigned i = 0; i < 16; ++i) {
            for (unsigned j = 0; j < 16; ++j) {
                std::array<uint8_t, 176> src, dst, expected;
                for (unsigned k = 0; k < src.size(); ++k) src[k] = static_cast<uint8_t>(k * 47u);
                dst.fill(0xcd);
                expected = dst;
                std::memcpy(expected.data() + j, src.data() + i, n);
                vgx::uni_small::CopySmall(dst.data() + j, src.data() + i, n);
                assert(dst == expected);
            }
        }
    }
    // cpu312: every size a uniform block can have (a multiple of 4 bytes, and a multiple of 16 in practice) up to 1 KiB, at every source / destination
    // misalignment: the bytes written are exactly the source's, and nothing around them is touched
    for (size_t n = 4; n <= 1024; n += 4) {
        for (unsigned i = 0; i < 4; ++i) {
            for (unsigned j = 0; j < 4; ++j) {
                std::array<uint8_t, 1024 + 64> src, dst, expected;
                for (unsigned k = 0; k < src.size(); ++k) src[k] = static_cast<uint8_t>(k * 47u + n);
                dst.fill(0xcd);
                expected = dst;
                std::memcpy(expected.data() + j, src.data() + i, n);
                vgx::uni_small::CopySmall(dst.data() + j, src.data() + i, n);
                assert(dst == expected);
            }
        }
    }
    uint32_t a[] = {0x7fc00001u, 0x80000000u, 0u, 0x3f800000u};
    uint32_t b[] = {0x7fc00002u, 0u, 0u, 0x3f800000u};
    vgx::uni_small::CopySmall(reinterpret_cast<float*>(a), reinterpret_cast<float*>(b), sizeof a);
    assert(std::memcmp(a, b, sizeof a) == 0);
}
