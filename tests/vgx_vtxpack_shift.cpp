#include "vgx_vtxpack_shift.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

static int Shift(const std::vector<float>& values, int lo, int hi) {
    std::vector<uint8_t> bytes(values.size() * sizeof(float));
    std::memcpy(bytes.data(), values.data(), bytes.size());
    return vgx_vtxpack::ShiftOf(bytes.data(), static_cast<uint32_t>(values.size()), 4, 0, 1, lo, hi);
}

static int ReferenceShift(const std::vector<float>& values, int lo, int hi) {
    int k = 0;
    for (float x : values) {
        uint32_t u;
        std::memcpy(&u, &x, 4);
        int f;
        if (!vgx_vtxpack::FracBits(u, f) || f > 30) return -1;
        if (f > k) k = f;
    }
    for (float x : values) {
        const double q = std::ldexp(static_cast<double>(x), k);
        if (q < lo || q > hi) return -1;
    }
    return k;
}

int main() {
    assert(Shift({0.0f, 0.5f, -0.25f}, -32768, 32767) == 2);
    assert(Shift({0.5f, 8192.0f}, -32768, 32767) == 1);
    assert(Shift({-16384.0f, 0.5f}, -32768, 32767) == 1);
    assert(Shift({16383.5f}, -32768, 32767) == 1);
    assert(Shift({16384.0f, 0.5f}, -32768, 32767) == -1);
    assert(Shift({-16384.5f}, -32768, 32767) == -1);
    assert(Shift({63.5f, -64.0f}, -128, 127) == 1);
    assert(Shift({64.0f, 0.5f}, -128, 127) == -1);
    assert(Shift({std::ldexp(1.0f, -30)}, -32768, 32767) == 30);
    assert(Shift({std::ldexp(1.0f, -31)}, -32768, 32767) == -1);
    assert(Shift({-0.0f}, -32768, 32767) == -1);
    assert(Shift({-1.0f}, 0, 32767) == -1);
    assert(Shift({std::numeric_limits<float>::denorm_min()}, -32768, 32767) == -1);
    assert(Shift({std::numeric_limits<float>::infinity()}, -32768, 32767) == -1);
    assert(Shift({std::numeric_limits<float>::quiet_NaN()}, -32768, 32767) == -1);

    uint32_t state = 0xC001D00Du;
    for (int shift = 0; shift <= 30; ++shift) {
        for (const auto& bounds : {std::pair{-32768, 32767}, std::pair{-128, 127}, std::pair{0, 32767}}) {
            for (int endpoint : {bounds.first, bounds.second}) {
                for (int delta = -2; delta <= 2; ++delta) {
                    const float edge = std::ldexp(float(endpoint + delta), -shift);
                    const float unit = std::ldexp(1.0f, -shift);
                    for (bool reverse : {false, true}) {
                        const std::vector<float> vals{reverse ? edge : unit, reverse ? unit : edge};
                        assert(Shift(vals, bounds.first, bounds.second) == ReferenceShift(vals, bounds.first, bounds.second));
                    }
                }
            }
        }
    }
    for (int trial = 0; trial < 3000; ++trial) {
        std::vector<float> values(12);
        for (float& x : values) {
            state = state * 1664525u + 1013904223u;
            std::memcpy(&x, &state, 4);
        }
        for (const auto& bounds : {std::pair{-32768, 32767}, std::pair{-128, 127}, std::pair{0, 32767}})
            assert(Shift(values, bounds.first, bounds.second) == ReferenceShift(values, bounds.first, bounds.second));
    }
}
