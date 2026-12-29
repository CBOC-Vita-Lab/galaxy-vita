// Test legs in water (GameScene.cpp): PETARI_STAGE=Galaxy:scenario@cold[:k[:depth[:seconds]]] or @water[...]. Mario is put into the stage's k-th cold (or any) water
// area, `depth` units under its surface, for `seconds`, then back where he stood for as long, and so on: entering, staying in and leaving on a clock, with no
// coordinates to know. Pure logic, host-tested by tests/water_leg_test.cpp.
#pragma once
#include <stdlib.h>
#include <string.h>

namespace port::waterleg {

struct Spec {
    bool on = false, coldOnly = false;
    int area = 1;           // from 1, in the stage's order
    float depth = 200.0f;   // he swims only where his head (110 units up) is in the water too
    float seconds = 12.0f;  // two of the log's 5 s windows
};
inline Spec Parse(const char* text) {
    Spec s;
    if (!text) return s;
    const bool cold = strncmp(text, "cold", 4) == 0, water = strncmp(text, "water", 5) == 0;
    const char* p = text + (cold ? 4 : water ? 5 : 0);
    if ((!cold && !water) || (*p != 0 && *p != ':')) return s;
    s.on = true;
    s.coldOnly = cold;
    float v[3] = {1.0f, s.depth, s.seconds};
    for (int i = 0; i < 3 && *p == ':'; ++i) {
        ++p;
        char* end = nullptr;
        const float x = strtof(p, &end);
        if (end != p) v[i] = x;
        p = end;
    }
    s.area = v[0] >= 1.0f && v[0] < 1000.0f ? static_cast<int>(v[0]) : 1;
    s.depth = v[1] >= 0.0f && v[1] < 100000.0f ? v[1] : 200.0f;
    s.seconds = v[2] >= 1.0f && v[2] < 3600.0f ? v[2] : 12.0f;
    return s;
}

enum Event { kNone, kIn, kOut };
// The leg's n-th play turn (from 0; 60 a second): what happens at it.
inline Event At(const Spec& s, unsigned turn) {
    const unsigned half = static_cast<unsigned>(s.seconds * 60.0f);
    if (!s.on || turn % half != 0) return kNone;
    return (turn / half) % 2 == 0 ? kIn : kOut;
}
inline bool InWater(const Spec& s, unsigned turn) { return s.on && (turn / static_cast<unsigned>(s.seconds * 60.0f)) % 2 == 0; }
// How far under the surface in an area `height` high: never through its floor.
inline float DepthIn(float height, float depth) { return height > 0.0f && depth > 0.75f * height ? 0.75f * height : depth; }

}  // namespace port::waterleg
