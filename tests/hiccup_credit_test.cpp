#include "port/hiccup_credit.h"

#include <cstdio>
#include <cstdlib>

static void Require(bool ok, const char* why) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", why); std::exit(1); }
}

int main() {
    using port::hiccup::CanBorrow;
    static_assert(CanBorrow(1, 1, 0, 3, true));
    static_assert(CanBorrow(2, 2, 3, 3, true));
    static_assert(!CanBorrow(2, 2, 2, 3, true));
    static_assert(!CanBorrow(1, 2, 1, 3, true));
    static_assert(!CanBorrow(3, 3, 0, 3, true));
    static_assert(!CanBorrow(1, 1, 0, 3, false));
    using port::hiccup::Credit;
    using port::hiccup::Request;

    Credit c;
    Request r{true, true, true, true, true, port::hiccup::kGrantAfterUs};
    Require(c.TryGrant(Request{false, true, true, true, true, r.rendererServiceUs}) == false, "disabled mode never grants");
    Require(!c.TryGrant(Request{true, false, true, true, true, r.rendererServiceUs}), "missing spare never grants");
    Require(!c.TryGrant(Request{true, true, false, true, true, r.rendererServiceUs}), "unsettled play never grants");
    Require(!c.TryGrant(Request{true, true, true, false, true, r.rendererServiceUs}), "queue headroom is not consumed");
    Require(!c.TryGrant(Request{true, true, true, true, true, port::hiccup::kGrantAfterUs - 1}), "sub-threshold work is not a hitch");
    Require(c.TryGrant(r), "a backed-up renderer hitch grants one credit");
    Require(!c.TryGrant(r), "the same hitch cannot grant twice");
    Require(c.GetStats().eligible == 1 && c.GetStats().granted == 1, "one candidate and one grant are counted");

    c.Completed(port::hiccup::kGrantAfterUs + 1, 3, 3, true);
    Require(c.HasDebt(), "credit remains owed while its buffer is still in use");
    for (unsigned i = 0; i < 8; ++i) {
        Require(!c.TryGrant(r), "a sustained slow run cannot widen the queue again");
        c.Completed(port::hiccup::kGrantAfterUs + 1, 4, 3, true);
    }
    Require(c.HasDebt(), "sustained slowdown keeps the one-credit debt latched");

    c.Completed(port::hiccup::kCleanServiceUs, 3, 3, false);
    c.Completed(port::hiccup::kCleanServiceUs, 3, 3, false);
    Require(c.HasDebt(), "recovery needs a short clean run");
    c.Completed(port::hiccup::kCleanServiceUs, 3, 3, false);
    Require(!c.HasDebt(), "drained queue plus clean recovery clears the credit");
    Require(c.TryGrant(r), "a later independent hitch can earn one fresh credit");
    c.ObserveQueue(3);
    c.ObserveQueue(4);
    c.ObserveQueue(3);
    Require(c.GetStats().highWater == 4, "high-water includes exactly the temporary extra job");
    Require(c.GetStats().eligible == 2 && c.GetStats().granted == 2, "diagnostic totals count independent hitch episodes");

    std::puts("PASS: hiccup credit is opt-in, one-shot, bounded, and recovery-gated");
    return 0;
}
