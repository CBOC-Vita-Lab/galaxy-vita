#include "../platform/vgx/src/vgx_static_template.h"
#include <cassert>

using namespace vgx;

int main() {
    staticmemo::Cache cache;
    split::DrawJob job{};
    job.kind = split::JOB_STATIC;
    job.prim = PRIM_TRIANGLES;
    job.vbuf = 11;
    job.vtxOffset = 64;
    job.count = 24;
    job.idxOffset = 128;
    job.idxCount = 36;
    job.vtxFirst = 3;
    job.layoutMask = VL_NRM | VL_COL0;

    RenderState rs;
    TexBind tex[8]{};
    tex[0].texId = 42;
    split::DrawStateRef state{7, 19, 1, 0, &rs, tex};
    DrawRec rec{};
    rec.prim = job.prim;
    rec.vbuf = job.vbuf;
    rec.vtxOffset = job.vtxOffset;
    rec.vtxCount = job.count;
    rec.idxOffset = job.idxOffset;
    rec.idxCount = job.idxCount;
    rec.vtxFirst = job.vtxFirst;
    rec.layoutMask = job.layoutMask;
    rec.vsId = state.vsId;
    rec.fsId = state.useFs;
    rec.texMask = state.texMask;
    rec.rs = rs;
    for (unsigned i = 0; i < 8; ++i) rec.tex[i] = tex[i];
    rec.ublock[0] = 5;
    rec.hud = 1;

    assert(cache.Find(job, state) == nullptr);
    cache.Store(rec);
    const DrawRec* found = cache.Find(job, state);
    assert(found && staticmemo::Cache::Same(*found, rec));

    // These fields are intentionally outside the address hash; full verification rejects both.
    split::DrawJob changed = job;
    changed.idxCount++;
    assert(cache.Find(changed, state) == nullptr);
    changed = job;
    changed.layoutMask++;
    assert(cache.Find(changed, state) == nullptr);
    changed = job;
    changed.vbuf++;
    assert(cache.Find(changed, state) == nullptr);

    split::DrawStateRef changedState = state;
    changedState.useFs++;
    assert(cache.Find(job, changedState) == nullptr);
    changedState = state;
    tex[0].texId++;
    assert(cache.Find(job, changedState) == nullptr);
    tex[0].texId--;
    rs.vpW += 1.0f;
    assert(cache.Find(job, changedState) == nullptr);
    rs.vpW -= 1.0f;

    DrawRec altered = rec;
    altered.ublock[0]++;
    assert(!staticmemo::Cache::Same(rec, altered));
    altered = rec;
    altered.pricePhase++;
    assert(!staticmemo::Cache::Same(rec, altered));

    // Find two valid keys that share a direct-mapped slot and ensure the replacement is exact.
    split::DrawJob collision = job;
    uint32_t candidate = job.vbuf + 1;
    for (;; ++candidate) {
        collision.vbuf = candidate;
        DrawRec other = rec;
        other.vbuf = candidate;
        staticmemo::Cache probe;
        probe.Store(rec);
        probe.Store(other);
        if (probe.Find(job, state) == nullptr && probe.Find(collision, state) != nullptr) {
            cache.Store(other);
            assert(cache.Find(collision, state) != nullptr);
            assert(cache.Find(job, state) == nullptr);
            break;
        }
    }
    return 0;
}
