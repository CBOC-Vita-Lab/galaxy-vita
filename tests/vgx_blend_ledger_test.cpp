#include "../platform/vgx/src/vgx_blend_ledger.h"

#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
}
}

int main() {
    vgx::blendledger::Ledger<3> ledger;
    vgx::blendledger::Key base{};
    base.stage = 0x1234;
    base.fsHash = 0xfeed;
    base.fs = 33;
    base.width = 960;
    base.height = 544;
    base.samples = 1;
    base.phase = 7;
    base.target = 0;
    base.src = 4;
    base.dst = 5;
    base.equation = 0;
    base.colorMask = 15;
    base.alphaMask = 0;

    ledger.Add(base, 1.0);
    ledger.Add(base, 0.5);
    Check(ledger.size == 1 && ledger.entries[0].draws == 2 && ledger.entries[0].screens == 1.5,
          "same draw signature aggregates count and coverage");

    auto otherPhase = base;
    otherPhase.phase++;
    ledger.Add(otherPhase, 2.0);
    auto otherBlend = base;
    otherBlend.dst++;
    ledger.Add(otherBlend, 0.25);
    auto overflow = base;
    overflow.fs++;
    ledger.Add(overflow, 8.0);
    Check(ledger.size == 3 && ledger.dropped == 1, "new phase and blend signatures stay separate with bounded capacity");

    size_t top[2]{};
    Check(ledger.Top(top, 2) == 2 && ledger.entries[top[0]].screens == 8.0 && ledger.entries[top[1]].screens == 2.0,
          "top entries rank by accumulated screen coverage");
    ledger.Reset();
    Check(ledger.size == 0 && ledger.dropped == 0, "window reset clears totals and overflow");
    std::puts("PASS blended draw ledger aggregation, key separation, cap and ranking");
}
