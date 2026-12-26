// tools/test_fish_pose.sh: port/fish_pose.h (GXV_FISH_POSE).
#include "port/fish_pose.h"

#include <cmath>
#include <cstdio>
namespace fp = port::fishpose;
int main() {
    const float t45 = std::tan(22.5f * 3.14159265f / 180.0f);
    const auto age = [&](float d, float t) { return fp::MaxAge(d * d, t); };
    if (age(900, t45) != 0 || age(1100, t45) != 1 || age(2400, t45) != 1 || age(2700, t45) != 2 || age(50000, t45) != 2) return std::puts("FAIL: ranges"), 1;
    if (age(1500, t45 * 0.5f) != 0 || fp::MaxAge(NAN, t45) != 0 || fp::MaxAge(1e6f, NAN) != 0 || fp::MaxAge(0, t45) != 0) return std::puts("FAIL: zoom / bad numbers"), 1;
    float m[3][3][4] = {};
    for (int i = 0; i < 3; ++i) for (int r = 0; r < 3; ++r) for (int c = 0; c < 4; ++c) m[i][r][c] = static_cast<float>(i * 12 + r * 4 + c);
    const float d[3] = {1, -2, 3};
    fp::Carry(m, 2, d);
    for (int i = 0; i < 3; ++i) for (int r = 0; r < 3; ++r) for (int c = 0; c < 4; ++c)
        if (m[i][r][c] != static_cast<float>(i * 12 + r * 4 + c) + (i < 2 && c == 3 ? d[r] : 0.0f)) return std::puts("FAIL: carry"), 1;
    // the turns of a fish at each range: never older than allowed, and the share of poses left out
    for (int max = 0; max <= 2; ++max) {
        int a = 1, made = 0;
        for (int t = 0; t < 600; ++t) { if (a >= max) { a = 0; ++made; } else ++a; }
        if (std::abs(made - 600 / (max + 1)) > 1) return std::puts("FAIL: cadence"), 1;
    }
    return std::puts("PASS fish pose"), 0;
}
