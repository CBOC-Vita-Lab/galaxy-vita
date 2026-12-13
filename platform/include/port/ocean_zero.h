#pragma once

namespace port::ocean {
struct ZeroRange {
    unsigned first = 0;
    unsigned count = 50;
    unsigned removedTriangles = 0;
    bool empty = false;
};

// Surface alpha is RASA * TEXA; the GREATER 0 alpha test rejects exact zero,
// and OceanBowl disables Z writes. Trim only complete edge triangles. Prefix
// trims occur in pairs to preserve strip parity; partial/interior triangles stay.
template <class Bowl>
inline ZeroRange FindZeroRange(const Bowl& bowl, unsigned row) {
    auto alpha = [&bowl, row](unsigned i) {
        const unsigned col = i / 2;
        return (i & 1) ? bowl.getPoint(row, col)->mAlpha : bowl.getPoint(row + 1, col)->mAlpha;
    };
    ZeroRange r;
    constexpr unsigned triangles = 48;
    while (r.removedTriangles + 1 < triangles && alpha(r.first) == 0 && alpha(r.first + 1) == 0 &&
           alpha(r.first + 2) == 0 && alpha(r.first + 3) == 0) {
        r.first += 2;
        r.removedTriangles += 2;
    }
    unsigned suffix = 0;
    while (suffix < triangles - r.removedTriangles && alpha(47 - suffix) == 0 &&
           alpha(48 - suffix) == 0 && alpha(49 - suffix) == 0) {
        ++suffix;
    }
    r.count = 50 - r.first - suffix;
    r.removedTriangles += suffix;
    r.empty = r.removedTriangles == triangles;
    return r;
}
} // namespace port::ocean
