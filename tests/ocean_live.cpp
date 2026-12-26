// tools/test_ocean_live.sh: port/ocean_live.h (GXV_OCEAN_LIVE): the blend against the game's own formula.
#include "port/ocean_live.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
int main() {
    // the sea: the game's formula with the copy equal to the scene, against the blend, in 8-bit levels
    const int K[3] = {200, 230, 210};
    const auto k = port::oceanlive::Make(K[0], K[1], K[2]);
    double worst = 0, mid = 0;
    for (int ch = 0; ch < 3; ++ch)
        for (int al = 0; al <= 255; al += 5)
            for (int wave = 0; wave <= 167; wave += 4)
                for (int scene = 0; scene <= 255; scene += 5) {
                    const double a = al / 255.0, src = std::min(255.0, wave + scene * K[ch] / 255.0);
                    const double game = a * src + (1 - a) * scene;
                    const double col = std::clamp(static_cast<double>(wave + k.tint[ch]), 0.0, 255.0);
                    const double ours = std::min(255.0, a * col + scene * (1 - a * k.cover / 255.0));
                    const double e = std::fabs(game - ours);
                    if (wave >= 8 && wave + scene * K[ch] / 255.0 <= 255) { worst = std::max(worst, e); if (scene >= 120 && scene <= 135) mid = std::max(mid, e); }
                }
    std::printf("live sea: worst %.1f levels of 255 (black or white behind the water), %.1f behind a half-bright scene\n", worst, mid);
    return worst <= 8.6 && mid <= 1.6 ? 0 : (std::puts("FAIL: live sea"), 1);
}
