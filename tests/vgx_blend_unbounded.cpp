#include "../platform/vgx/src/vgx_blend_unbounded.h"

#include <cassert>
#include <cstdio>

int main() {
    using namespace vgx;
    using namespace vgx::blendunbounded;
    static_assert(sizeof(Ledger) < 24 * 1024, "fixed diagnostic footprint");
    Ledger ledger;
    Key k{};
    k.stage = 0x1234;
    k.hash = 0x9876;
    k.scene = 2;
    k.phase = 9;
    k.info = 0x8002020c;
    k.isStatic = k.unbounded = true;
    k.base = gpuprice::Classify(k.phase, false, false, false, true);
    k.focus = gpuprice::Focus(k.base, k.info, true, true);
    assert(k.base == gpuprice::Blended && k.focus == gpuprice::BlendRest);
    k.texMask = 0x81;
    k.textures[0] = {256, 256, 1, true};
    k.textures[7] = {960, 544, kRenderTarget, false};

    // The short set includes a projectable sibling, but the aggregate and
    // existing coverage ledger must remain disjoint. Shadows are never priced.
    Key stream = k;
    stream.unbounded = stream.isStatic = false;
    Key shadow = k;
    shadow.phase = 20;
    shadow.base = gpuprice::Classify(shadow.phase, false, false, false, true);
    shadow.focus = gpuprice::Focus(shadow.base, shadow.info, true, true);
    assert(shadow.focus == gpuprice::NoPrice);
    for (int rep = 0; rep < 3; ++rep) {
        ledger.Add(shadow, 6);
        ledger.Add(k, 3000);
        ledger.Add(stream, 6);
        ledger.Add(k, 2010);
        ledger.Add(k, 2160);
        ledger.Add(k, 2001);
        ledger.CloseScene();
    }
    assert(ledger.size == 2 && ledger.entries[1].draws == 12 && ledger.entries[1].indices == 27513);
    const auto* best = ledger.MostCommon();
    assert(best && best->count == 5 && best->total == 9177 && best->occurrences == 3);
    assert(best->keys[1] == stream && best->indices[1] == 6);
    assert(best->keys[2].textures[7].upload == kRenderTarget);

    auto variant = [&](Key a) { ledger.Add(a, 6); ledger.CloseScene(); };
    Key a = k;
    a.textures[7].upload = kUnknown;
    variant(a);
    a = k; ++a.scene; variant(a);
    a = k; ++a.info; variant(a);
    a = k; ++a.hash; variant(a);
    a = k; ++a.phase; variant(a);
    assert(ledger.size == 7 && ledger.nExamples == 6 && ledger.MostCommon() == best);
    for (unsigned i = 0; i <= Scene::kLimit; ++i) ledger.Add(k, 100);
    ledger.CloseScene();
    assert(ledger.large == 1 && ledger.nExamples == 6);
    ledger.Reset();
    assert(ledger.size == 0 && !ledger.MostCommon() && !ledger.large);
    for (unsigned i = 0; i < 100; ++i) {
        k.hash = i;
        variant(k);
    }
    assert(ledger.dropped == 100 - ledger.entries.size() && ledger.overflow == 100 - ledger.examples.size());
    // A burst of unrelated short sets shouldn't mask a late alternating pair.
    k.hash = 100;
    for (int i = 0; i < 4; ++i) {
        k.scene = i % 2 ? 2 : 0;
        for (uint32_t indices : {3000, 6, 2010, 2160, 2001}) ledger.Add(k, indices);
        ledger.CloseScene();
    }
    assert(ledger.MostCommon()->total == 9177 && ledger.MostCommon()->occurrences == 2);
    for (unsigned i = 0; i < 40; ++i) {
        ++k.hash;
        variant(k);
    }
    assert(ledger.MostCommon()->occurrences == 2 && ledger.MostCommon()->count == 5);
    ledger.Reset();
    variant(k);
    assert(!ledger.dropped && !ledger.overflow && ledger.MostCommon()->occurrences == 1);
    std::puts("PASS unbounded blend keys, complete scene sets, caps and window reset");
}
