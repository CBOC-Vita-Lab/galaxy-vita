// GXV_PTCL_THIN (gamecpu25, 12 Nov; default 0): direction D, the particle draw recording thinned at the source by distance. Pure parts (no game types).
// A particle emitter whose origin is farther than D0 from the camera draws only a FRACTION of its particles, the fraction falling linearly with the
// distance from 1 at D0 to FMIN at D1 (and staying FMIN beyond). Which particles stay is decided by a hash of the particle's own address, so a
// particle is in or out for its whole life at a given fraction, and as the camera moves the set shrinks or grows one particle at a time (no pop of a
// whole emitter; no flicker from list order). Nothing is thinned within D0 of the camera, in an orthographic (2D) group, or with FMIN >= 1.
#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace port {
namespace ptclthin {
struct Cfg {
    float fmin;      // fraction kept at and beyond D1; <= 0 or >= 1: off
    float d0, d1;    // distances (world units) from the camera
};
inline bool On(const Cfg& c) { return c.fmin > 0.0f && c.fmin < 1.0f && c.d1 > c.d0 && c.d0 >= 0.0f; }
// The camera's world position from a GX view matrix (3 rows of 4): -R^T t.
inline void CamPos(const float m[3][4], float out[3]) {
    for (int k = 0; k < 3; ++k) out[k] = -(m[0][k] * m[0][3] + m[1][k] * m[1][3] + m[2][k] * m[2][3]);
}
inline float KeepFraction(float dist2, const Cfg& c) {
    if (!On(c) || dist2 <= c.d0 * c.d0) return 1.0f;
    if (dist2 >= c.d1 * c.d1) return c.fmin;
    const float t = (std::sqrt(dist2) - c.d0) / (c.d1 - c.d0);
    return 1.0f - (1.0f - c.fmin) * t;
}
// A well-mixed value in [0, 1) from a particle's identity.
inline float Hash01(uintptr_t id) {
    uint32_t h = static_cast<uint32_t>(id >> 3) * 2654435761u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
}
inline bool Keep(uintptr_t id, float frac) { return Hash01(id) < frac; }

// GXV_PTCL_SMALLKEEP (lights56, #56; JPAResource.cpp PortThinBegin and JPADynamicsBlock::create): a SMALL emitter (a lamp or window glow: a few
// long-lived billboards re-spawned into pool slots, two or three alive) blinks when it is thinned particle by particle: the draw's address hash
// (GXV_PTCL_THIN) re-rolls at each respawn, and the emission's thinning (GXV_PB_PTCL) leaves gaps between its rare particles.
// Small = a STEADY population (new particles a frame times the particle life) of at most N (GXV_PTCL_SMALLKEEP_N, 16). It follows from the
// emitter's own rate and life, not from how many particles it holds this frame, so it does not flip from frame to frame and the emission
// thinning cannot push an emitter in or out of it. (A fixed-interval emitter, whose rate is not its count: N or fewer alive, for the draw only.)
//   2 (default since 3.2.2 rc6): a small emitter is thinned WHOLE: the draw keeps all of its particles or none, by a stable hash of the emitter
//      against the same distance fraction (EmitterKeep); the emission runs at its full rate or not at all, by a second hash against the
//      budget's scale. On average the same share of small-emitter particles is made and drawn as in 3.2.1, so the cost is the same, but a
//      kept glow is steady and a left-out one is simply not there; as the camera moves the kept sets are nested (one emitter at a time).
//   5: rc5: a small emitter's emission is not thinned (GXV_PTCL_SMALLKEEP_EMIT, 1) and it is drawn whole out to GXV_PTCL_SMALLKEEP_FAR x D1
//      (1), then over a ramp as long as the stage's (D1 - D0). Comet Observatory, Performance: -1.2 fps (FAR 0.5: -0.7); FAR 0 (rc4): -2.9.
//      (Every emitter in the Observatory's thinning distance holds 16 or fewer particles: about 20 a frame, hundreds of sparkles.)
//   1: 3.2.2 rc3: the draw keeps every particle of an emitter with N or fewer alive; the emission leaves alone every emitter under 2 new
//      particles a turn: -3 fps at the Observatory (the draw part alone ~-1, the emission part alone ~-0.3). 3: rc3's draw part only.
//   4: rc3's emission part only. 0: neither (3.2.1). Read once (at the first particle).
inline int SmallKeepEnv(const char* name, int def) {
    const char* v = std::getenv(name);
    return (v != nullptr && *v != '\0') ? std::atoi(v) : def;
}
inline int SmallKeepMode() {
    static const int m = SmallKeepEnv("GXV_PTCL_SMALLKEEP", 2);
    return m;
}
inline float SmallKeepN() {
    static const float n = static_cast<float>(SmallKeepEnv("GXV_PTCL_SMALLKEEP_N", 16));
    return n;
}
inline float SmallKeepEnvF(const char* name, float def) {
    const char* v = std::getenv(name);
    return (v != nullptr && *v != '\0') ? static_cast<float>(std::atof(v)) : def;
}
inline float SmallKeepFar() {
    static const float f = SmallKeepEnvF("GXV_PTCL_SMALLKEEP_FAR", 1.0f);
    return f;
}
inline bool SmallKeepEmit() {
    static const bool on = SmallKeepEnv("GXV_PTCL_SMALLKEEP_EMIT", 1) != 0;
    return on;
}
// A small emitter's kept fraction at squared distance dist2 (mode 2): 1 out to max(D0, far x D1), then down to FMIN over (D1 - D0). Never below the
// normal KeepFraction (the ramp starts at or beyond D0 and has the same length). far <= 0: 1 everywhere.
inline float SmallKeepFraction(float dist2, const Cfg& c, float far) {
    if (!(far > 0.0f)) return 1.0f;
    const float start = far * c.d1 > c.d0 ? far * c.d1 : c.d0;
    const Cfg s = {c.fmin, start, start + (c.d1 - c.d0)};
    return KeepFraction(dist2, s);
}
// The steady population of an emitter that makes `rate` new particles every (rateStep + 1) frames, each living up to `life` frames, is at most n.
// (life is the emitter's, the longest a particle lives; an unknown or nonsense value is not small.)
inline bool SmallSteady(float rate, int rateStep, int life, float n) {
    if (!(rate >= 0.0f) || life <= 0 || rateStep < 0) return false;
    return rate * static_cast<float>(life) <= n * static_cast<float>(rateStep + 1);
}
// Mode 2's whole-emitter choice: kept when a hash of the emitter's SLOT in its manager's pool (the same in every run that makes the same
// emitters in the same order: not its address) and a salt (one for the draw, one for the emission, so the two are independent and the kept
// share is the product, as in 3.2.1) is under the fraction. The kept sets are nested in the fraction.
constexpr uint32_t kSaltDraw = 0x2545F491u, kSaltEmit = 0x9E3779B9u;
inline float EmitterHash01(uint32_t slot, uint32_t salt) {
    uint32_t h = slot ^ salt;
    h *= 2654435761u;
    h ^= h >> 16;
    h *= 2246822519u;
    h ^= h >> 13;
    h *= 3266489917u;
    h ^= h >> 16;
    return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
}
inline bool EmitterKeep(uint32_t slot, float frac, uint32_t salt) { return EmitterHash01(slot, salt) < frac; }
// GXV_PTCL_SMALLFADE (glowpop324; 0.15; 0 = as 3.2.2): mode 2's draw switched a whole glow on or off in ONE picture where the falling fraction meets the
// emitter's hash, and with a street of lamps that is a glow popping every fraction of a second while Mario walks. The brightness (0..1) of a small emitter
// instead: 0 where it is left out, then a ramp over `band` of the fraction (~470 units of the way at D0 1500, D1 4000, FMIN 0.2), then 1. An emitter under
// FMIN is never left out and never dimmed, and all are whole at the full fraction; past D1 the same emitters are drawn as before, on the way a few more, dimmed.
inline float EmitterFade(uint32_t slot, float frac, float fmin, uint32_t salt, float band) {
    float h = EmitterHash01(slot, salt);
    if (!(band > 0.0f)) return h < frac ? 1.0f : 0.0f;
    if (h < fmin || frac >= 1.0f) return 1.0f;
    if (band > 0.5f * (1.0f - fmin)) band = 0.5f * (1.0f - fmin);
    h = fmin + (h - fmin) * (1.0f - band - fmin) / (1.0f - fmin);  // (so that the last ramp ends where the thinning begins)
    const float over = frac - h;
    return over <= 0.0f ? 0.0f : over >= band ? 1.0f : over / band;
}
inline float SmallFade() {
    static const float b = SmallKeepEnvF("GXV_PTCL_SMALLFADE", 0.15f);
    return b;
}
// GXV_PTCL_SMALLKEEP_LOG=1 (default 0): a "ptcl-small:" line every 8192 thinned-mode emitter draws, counting both rules whatever the mode. The
// emission's counts are made on the particle workers (GXV_PAR_PTCL), so they are relaxed atomics; nothing is counted with the log off.
inline bool SmallKeepLog() {
    static const bool on = SmallKeepEnv("GXV_PTCL_SMALLKEEP_LOG", 0) != 0;
    return on;
}
struct SmallKeepEmitCounts {
    std::atomic< unsigned > thinned{0}, rc3{0}, steady{0};  // emission turns GXV_PB_PTCL thins; of them under 2 a turn (rc3), small by steady size
};
inline SmallKeepEmitCounts& EmitCounts() {
    static SmallKeepEmitCounts c;
    return c;
}
inline void SmallKeepEmitNote(bool rc3, bool steady) {
    SmallKeepEmitCounts& c = EmitCounts();
    c.thinned.fetch_add(1, std::memory_order_relaxed);
    if (rc3) c.rc3.fetch_add(1, std::memory_order_relaxed);
    if (steady) c.steady.fetch_add(1, std::memory_order_relaxed);
}
} // namespace ptclthin
} // namespace port
