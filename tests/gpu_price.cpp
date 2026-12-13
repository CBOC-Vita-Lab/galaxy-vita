#include "vgx_gpu_price.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

static void TestShaderSweep() {
    using namespace vgx;
    using namespace vgx::gpuprice;
    const std::string list = "66550b5265a79fff,f9952b848534d922,c692e3f2fba655a0,d6551ddddf22ecb9,a77936f310a1a439";
    const auto keys = ShaderSweep::Parse(list.c_str());
    assert(keys && keys.keys[0] == 0x66550b5265a79fffULL && keys.keys[4] == 0xa77936f310a1a439ULL);
    assert(!ShaderSweep::Parse(nullptr));
    for (size_t i = 0; i < list.size(); ++i) assert(!ShaderSweep::Parse(list.substr(0, i).c_str()));
    assert(!ShaderSweep::Parse((list + ",").c_str()));
    assert(!ShaderSweep::Parse(("0000000000000000" + list.substr(16)).c_str()));
    assert(!ShaderSweep::Parse((list.substr(17, 16) + list.substr(16)).c_str()));
    assert(!ShaderSweep::Parse(("z" + list.substr(1)).c_str()));
    assert(!ShaderSweep::Parse((list.substr(0, 16) + ";" + list.substr(17)).c_str()));

    std::map<std::string, const char*> env{{"PETARI_BOOT", "1"}, {"PETARI_STAGE", "Test:1"},
                                         {"GXV_GPU_PRICE", "3"}, {"GXV_GPU_PRICE_KEYS", list.c_str()}};
    const auto read = [&](const char* key) { return env[key]; };
    assert(ShaderSweep::ForTour(read, false));
    assert(!ShaderSweep::ForTour(read, true));
    const auto rejectSetting = [&](const char* key, const char* value) {
        const char* previous = env[key];
        env[key] = value;
        assert(!ShaderSweep::ForTour(read, false));
        env[key] = previous;
    };
    rejectSetting("PETARI_BOOT", nullptr);
    rejectSetting("PETARI_BOOT", "flow");
    rejectSetting("PETARI_BOOT", "1flow");
    rejectSetting("PETARI_STAGE", "");
    rejectSetting("GXV_GPU_PRICE", "2");
    rejectSetting("GXV_GPU_PRICE", "3suffix");
    rejectSetting("GXV_GPU_PRICE_KEYS", nullptr);
    rejectSetting("GXV_BLEND_LEDGER", "1");
    rejectSetting("SMG_MP_DEMO", "1");
    rejectSetting("SMG_MP_DEMO", "menus");
    env["SMG_MP_DEMO"] = env["GXV_BLEND_LEDGER"] = "0";
    assert(ShaderSweep::ForTour(read, false));

    DrawRec r;
    r.pricePhase = 10;
    r.vbuf = 1;
    r.rs.blend = 1;
    r.rs.blendSrc = BF_SRC_ALPHA;
    r.rs.blendDst = BF_INV_SRC_ALPHA;
    r.rs.alphaWrite = 0;
    r.rs.depthTest = 1;
    r.rs.cull = CULL_BACK;
    const uint32_t indices[] = {1824, 1785, 1872, 1872, 1824};
    for (unsigned seq = 0; seq < 40; ++seq) {
        const auto trial = Schedule(seq, 33, 2, false, keys);
        assert(trial.sweep == 5 && trial.effect == Shader && trial.shader == keys.keys[(seq / 4) % 5]);
        const bool middle = seq % 4 == 1 || seq % 4 == 2;
        assert(trial.repeat == (seq < 20 ? middle : !middle));
        Budget budget;
        Cost cost;
        cost.trial = trial;
        for (unsigned i = 0; i < 5; ++i) {
            r.idxCount = indices[i];
            if (ShaderFocus(trial, r, keys.keys[i], true) == trial.effect) {
                assert(!budget.Draw(cost, r.idxCount, true));
                assert(budget.Draw(cost, r.idxCount, false) == trial.repeat);
            }
        }
        assert(cost.hit == 1 && cost.refused == 1 && cost.idx == indices[(seq / 4) % 5]);
        assert(cost.extra == unsigned(trial.repeat));
    }
    const auto trial = Schedule(1, 33, 2, false, keys);
    assert(ShaderFocus(trial, r, trial.shader, false) == NoPrice);
    assert(ShaderFocus(trial, r, 0, true) == NoPrice);
    assert(ShaderFocus(trial, r, trial.shader ^ 1, true) == NoPrice);
    const auto reject = [&](auto change) {
        auto d = r;
        change(d);
        assert(ShaderFocus(trial, d, trial.shader, true) == NoPrice);
    };
    reject([](auto& d) { d.pricePhase = 17; });
    reject([](auto& d) { d.vbuf = 0; });
    reject([](auto& d) { d.stOp = 1; });
    reject([](auto& d) { d.hud = 1; });
    reject([](auto& d) { d.playerMark = 1; });
    reject([](auto& d) { d.prim = PRIM_LINES; });
    reject([](auto& d) { d.rs.colorWrite = 0; });
    reject([](auto& d) { d.rs.alphaWrite = 1; });
    reject([](auto& d) { d.rs.blend = 0; });
    reject([](auto& d) { d.rs.blendDst = BF_ONE; });
    reject([](auto& d) { d.rs.depthTest = 0; });
    reject([](auto& d) { d.rs.depthWrite = 1; });
}

int main() {
    using namespace vgx::gpuprice;
    TestShaderSweep();
    assert(Classify(17, false, false, true, true) == Ocean);
    assert(Classify(18, false, false, true, true) == Bloom);
    assert(Classify(19, false, false, false, true) == Effects);
    assert(Classify(20, false, false, false, true) == Shadows);
    assert(Classify(5, false, false, false, false) == Opaque);
    assert(Classify(5, false, false, true, false) == Cutout);
    assert(Classify(3, false, false, false, true) == Blended);
    assert(Classify(16, true, false, false, false) == Shadows);
    constexpr uint32_t one = 0x94010107;
    assert(Focus(Blended, one, true, true) == BlendOne);
    assert(Focus(Blended, one, false, true) == NoPrice);
    assert(Focus(Ocean, one, true, true) == Ocean);
    assert(Focus(Blended, one | 0x40000000, true, true) == BlendRest);
    assert(Focus(Blended, one + 0x100, true, true) == BlendRest);
    assert(Focus(Shadows, one, true, true) == NoPrice);
    assert(Focus(Blended, 0, true, true) == NoPrice);
    assert(Schedule(4, 33, 2, true).effect == BlendOne);
    assert(Schedule(20, 33, 2, true).repeat && Schedule(20, 33, 2, true).sweep == 4);
    for (unsigned i = 0; i < Count; ++i) {
        const auto base = Schedule(4*i, 33, 2);
        assert(base.effect == i && base.stage == 33 && base.samples == 2 && !base.repeat);
        for (unsigned other = 0; other < i; ++other) assert(std::strcmp(Name(base.effect), Name(Class(other))));
        for (unsigned slot = 0; slot < 4; ++slot) {
            const auto a = Schedule(4*i+slot, 33, 2);
            const auto b = Schedule(4*i+(slot^2), 33, 2);
            const auto c = Schedule(4*i+slot+4*Count, 33, 2);
            assert(a.effect == b.effect && a.effect == c.effect);
            assert(a.repeat != b.repeat && a.repeat != c.repeat);
            Budget budget;
            Cost cost;
            cost.trial = a;
            assert(!budget.Draw(cost, 1, true) && cost.refused == 1 && !cost.extra);
            for (unsigned n = 0; n < 256; ++n) assert(budget.Draw(cost, 3, false) == a.repeat);
            assert(!budget.Draw(cost, 3, false) && cost.refused == 2);
            assert(cost.hit == 256 && cost.idx == 768 && cost.extra == (a.repeat ? 256u : 0u));
            budget = {};
            assert(!budget.Draw(cost, 0xffffffffu, false));
            assert(budget.Draw(cost, 350000, false) == a.repeat);
            assert(!budget.Draw(cost, 1, false));
        }
    }
    std::puts("GPU price: five shader arms, phase, parity, single-hit controls and per-picture limits passed");
}
