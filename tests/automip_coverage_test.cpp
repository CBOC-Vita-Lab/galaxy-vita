// Issue #56 host unit test: vgx::automip::Coverage must NEVER scale alpha downward (t >= 128).
// Previously s = 128.0 / t crushed opaque 255 texels to ~171 / 227 on high-coverage alpha-tested
// textures (Rosetta_eye_Lid want=0.753, Rosetta_eyeball want=0.112), breaking 0.625 * TEXA^2 >= 128
// and making Rosalina's eyelids disappear / eyes render white.
#include "vgx_automip.h"
#include "vgx_texdecode.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using Chain = std::vector<std::vector<uint8_t>>;

int gFail = 0;

void Check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++gFail;
}

Chain BuildMipChain(const std::vector<uint8_t>& l0, uint32_t w, uint32_t h) {
    Chain c;
    c.push_back(l0);
    while (w > 1 || h > 1) {
        std::vector<uint8_t> next;
        uint32_t nw = 0, nh = 0;
        vgx::Downsample(c.back().data(), w, h, next, nw, nh);
        c.push_back(std::move(next));
        w = nw;
        h = nh;
    }
    return c;
}

double Share(const std::vector<uint8_t>& lv) {
    size_t pass = 0;
    for (size_t i = 3; i < lv.size(); i += 4) pass += (lv[i] >= 128);
    return static_cast<double>(pass) / static_cast<double>(lv.size() / 4);
}

void VerifyOpaquePreserved(const char* name, const Chain& plain, const Chain& fixed) {
    bool all255Kept = true;
    bool neverLowered = true;
    bool rgbUntouched = true;
    uint8_t minKept255 = 255;
    size_t solidTexelsChecked = 0;

    for (size_t k = 1; k < plain.size(); ++k) {
        const auto& p = plain[k];
        const auto& f = fixed[k];
        if (p.size() != f.size()) {
            all255Kept = false;
            continue;
        }
        for (size_t i = 0; i + 3 < p.size(); i += 4) {
            if (p[i] != f[i] || p[i + 1] != f[i + 1] || p[i + 2] != f[i + 2]) rgbUntouched = false;
            if (p[i + 3] == 255) {
                ++solidTexelsChecked;
                if (f[i + 3] != 255) {
                    all255Kept = false;
                    if (f[i + 3] < minKept255) minKept255 = f[i + 3];
                }
            }
            if (f[i + 3] < p[i + 3]) neverLowered = false;
        }
    }

    char msg[200];
    std::snprintf(msg, sizeof(msg), "%s (want=%.3f): all %zu opaque 255 mip texels stayed 255 (min=%u)",
                  name, Share(plain[0]), solidTexelsChecked, static_cast<unsigned>(minKept255));
    Check(solidTexelsChecked > 0 && all255Kept, msg);
    std::snprintf(msg, sizeof(msg), "%s: Coverage() never lowered any mip alpha below box average", name);
    Check(neverLowered, msg);
    std::snprintf(msg, sizeof(msg), "%s: RGB channels untouched across all mip levels", name);
    Check(rgbUntouched, msg);
}

}  // namespace

int main() {
    // 1. Simulate Rosetta_eye_Lid: 128x128 texture with ~75.3% opaque solid region + ~24.7% transparent cutout.
    {
        constexpr uint32_t W = 128, H = 128;
        std::vector<uint8_t> l0(W * H * 4, 0);
        // 96 full rows + partial row -> ~75.3% coverage
        const size_t total = W * H;
        const size_t opaqueCount = static_cast<size_t>(std::lround(total * 0.753));
        for (uint32_t y = 0; y < H; ++y) {
            for (uint32_t x = 0; x < W; ++x) {
                const size_t idx = static_cast<size_t>(y) * W + x;
                l0[idx * 4 + 0] = static_cast<uint8_t>(220 - (x & 31));
                l0[idx * 4 + 1] = static_cast<uint8_t>(180 - (y & 31));
                l0[idx * 4 + 2] = 160;
                l0[idx * 4 + 3] = (idx < opaqueCount) ? 255 : 0;
            }
        }
        Chain plain = BuildMipChain(l0, W, H);
        Chain fixed = plain;
        vgx::automip::Coverage(fixed);
        VerifyOpaquePreserved("Rosetta_eye_Lid", plain, fixed);
        // Also verify the shader's 0.625 * (TEXA/255)^2 >= 0.5 threshold on all interior solid texels at mip 1..4
        bool thresholdOk = true;
        for (size_t k = 1; k <= 4 && k < fixed.size(); ++k) {
            for (size_t i = 3; i < fixed[k].size(); i += 4) {
                if (plain[k][i] == 255) {
                    const double a = static_cast<double>(fixed[k][i]) / 255.0;
                    if (0.625 * a * a < 0.5) thresholdOk = false;
                }
            }
        }
        Check(thresholdOk, "Rosetta_eye_Lid: 0.625 * TEXA^2 >= 0.5 holds on all solid mip texels");
    }

    // 2. Simulate Rosetta_eyeball: 128x128 texture with ~11.2% solid opaque iris disc surrounded by 0 alpha.
    {
        constexpr uint32_t W = 128, H = 128;
        std::vector<uint8_t> l0(W * H * 4, 0);
        // Circle of radius r = sqrt(0.112 * 128 * 128 / pi) ~= 24.16 centered at (64, 64)
        const double r2 = 24.16 * 24.16;
        for (uint32_t y = 0; y < H; ++y) {
            for (uint32_t x = 0; x < W; ++x) {
                const double dx = static_cast<double>(x) - 63.5;
                const double dy = static_cast<double>(y) - 63.5;
                const size_t idx = static_cast<size_t>(y) * W + x;
                l0[idx * 4 + 0] = 60;
                l0[idx * 4 + 1] = 170;
                l0[idx * 4 + 2] = 210;
                l0[idx * 4 + 3] = (dx * dx + dy * dy <= r2) ? 255 : 0;
            }
        }
        Chain plain = BuildMipChain(l0, W, H);
        Chain fixed = plain;
        vgx::automip::Coverage(fixed);
        VerifyOpaquePreserved("Rosetta_eyeball", plain, fixed);
    }

    // 3. Thinning alpha-test pattern (60% texels at alpha=160, 40% at 0 in alternating stripes):
    //    level 0 has want=0.60, mip 1 box averages are 80..120 (all < 128 -> plain drops to 0%),
    //    so Coverage() finds t < 128 and scales alpha UP (s > 1) to restore coverage.
    {
        constexpr uint32_t W = 128, H = 128;
        std::vector<uint8_t> l0(W * H * 4, 0);
        for (uint32_t y = 0; y < H; ++y) {
            for (uint32_t x = 0; x < W; ++x) {
                const size_t idx = static_cast<size_t>(y) * W + x;
                l0[idx * 4 + 0] = 200;
                l0[idx * 4 + 1] = 200;
                l0[idx * 4 + 2] = 200;
                // 3 out of every 5 pixels opaque-ish (160 >= 128) in a checkerboard-ish weave so 2x2 averages <= 120
                const bool on = ((x + y) % 5) < 3;
                l0[idx * 4 + 3] = on ? 160 : 0;
            }
        }
        Chain plain = BuildMipChain(l0, W, H);
        Chain fixed = plain;
        vgx::automip::Coverage(fixed);
        const double plainShare1 = Share(plain[1]);
        const double fixedShare1 = Share(fixed[1]);
        char msg[200];
        std::snprintf(msg, sizeof(msg),
                      "thinning weave (t < 128): Coverage() boosts mip 1 share %.3f -> %.3f (want %.3f)",
                      plainShare1, fixedShare1, Share(plain[0]));
        Check(plainShare1 < 0.3 && fixedShare1 > plainShare1 && std::fabs(fixedShare1 - Share(plain[0])) < 0.05, msg);
    }

    std::printf("%s (%d failed)\n", gFail ? "FAILED" : "PASS: automip coverage", gFail);
    return gFail ? 1 : 0;
}
