#include "vgx_depthonlykill.h"

#include <cstdio>

using namespace vgx;
int main() {
    unsigned failures = 0;
    auto check = [&](bool ok, const char* name) { std::printf("%s: %s\n", ok ? "PASS" : "FAIL", name); failures += !ok; };
    DrawRec d;
    d.depthMark = 2;
    d.prim = PRIM_TRIANGLES; d.idxCount = 6;
    d.exX = d.exY = 0; d.exW = d.exH = 128;
    d.rs.depthTest = d.rs.depthWrite = 1; d.rs.depthFunc = CMP_ALWAYS;
    d.rs.colorWrite = d.rs.alphaWrite = 0; d.rs.cull = CULL_NONE;
    d.rs.scX = d.rs.scY = 0; d.rs.scW = d.rs.scH = 128;
    d.rs.vpX = d.rs.vpY = 0; d.rs.vpW = d.rs.vpH = 128;
    d.rs.zNear = d.rs.zFar = 1.0f;
    depthonly::Context c{128, 128, 1, true, true, true, true, true};
    check(depthonly::FullDepthClear(d, c), "complete marked depth-only clear accepted");
    auto reject = [&](const char* name, auto mutate) {
        DrawRec bad = d; depthonly::Context ctx = c;
        mutate(bad, ctx);
        check(!depthonly::FullDepthClear(bad, ctx), name);
    };
    reject("HRW/keepdepth active rejects", [](DrawRec&, depthonly::Context& x) { x.noHrw = false; });
    reject("offscreen pass rejects", [](DrawRec&, depthonly::Context& x) { x.noPass = false; });
    reject("overscan rejects", [](DrawRec&, depthonly::Context& x) { x.noOverscan = false; });
    reject("discard shader rejects", [](DrawRec&, depthonly::Context& x) { x.noDiscard = false; });
    reject("active stencil rejects", [](DrawRec&, depthonly::Context& x) { x.noStencil = false; });
    reject("2x MSAA rejects", [](DrawRec&, depthonly::Context& x) { x.samples = 2; });
    reject("unmarked geometry rejects", [](DrawRec& x, depthonly::Context&) { x.depthMark = 0; });
    reject("zero index count rejects", [](DrawRec& x, depthonly::Context&) { x.idxCount = 0; });
    reject("partial extent rejects", [](DrawRec& x, depthonly::Context&) { x.exW = 127; });
    reject("partial scissor rejects", [](DrawRec& x, depthonly::Context&) { x.rs.scX = 1; });
    reject("partial viewport rejects", [](DrawRec& x, depthonly::Context&) { x.rs.vpW = 127; });
    reject("culling rejects", [](DrawRec& x, depthonly::Context&) { x.rs.cull = CULL_BACK; });
    reject("stencil rejects", [](DrawRec& x, depthonly::Context&) { x.stOp = 1; });
    reject("occlusion query rejects", [](DrawRec& x, depthonly::Context&) { x.occ = 1; });
    reject("blend rejects", [](DrawRec& x, depthonly::Context&) { x.rs.blend = 1; });
    reject("colour output rejects", [](DrawRec& x, depthonly::Context&) { x.rs.colorWrite = 1; });
    reject("non-ALWAYS depth function rejects", [](DrawRec& x, depthonly::Context&) { x.rs.depthFunc = CMP_LEQUAL; });
    reject("nonconstant depth rejects", [](DrawRec& x, depthonly::Context&) { x.rs.zFar = 0.0f; });
    std::printf("depth-only clear eligibility: %s (%u failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
