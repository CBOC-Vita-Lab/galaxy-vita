// GXV_FLUSH_PF2 (gamedraw, 12 Dec): the staged look-ahead of the drawn turn's material-list flush (ModelManager.cpp port_dl_flush_stale), written once
// over "ops" so that tests/flush_pf2_test.cpp can run the real stage logic on the host against stand-in objects.
// Per listed entry j the stages run at the steps i = j - 10, j - 7, j - 5, j - 3 (a step is one entry of the flush loop; i may be negative before the
// loop): 10 ask for the actor's lines; 7 ask the scene snapshot once (the answer is kept in the ring for the later stages) and ask for the manager's
// lines; 5 for the manager's Xanime player (or, with none, the plain model's lines); 3 for the model's lines. A stage reads only what an earlier
// stage asked for at least two steps before, and nothing at all of an entry the snapshot does not hold. Nothing here writes anything.
#pragma once
#include <cstddef>
namespace port {
namespace flushpf {
struct Ring {
    bool ok[16];
};
// Ops: size_t Count(); Owner Actor(size_t j); bool Valid(Owner); Mm Manager(Owner); Xp Xanime(Mm); Model XanimeModel(Xp); Model PlainModel(Mm);
//      void AskActor(Owner); void AskManager(Mm); void AskXanime(Xp); void AskModel(Model, bool plain)
template < class Ops >
inline void Step(Ops& o, long i, Ring& ring) {
    const long count = static_cast< long >(o.Count());
    if (i + 10 >= 0 && i + 10 < count) {
        o.AskActor(o.Actor(static_cast< size_t >(i + 10)));
    }
    if (i + 7 >= 0 && i + 7 < count) {
        const size_t j = static_cast< size_t >(i + 7);
        const bool ok = o.Valid(o.Actor(j));
        ring.ok[j & 15] = ok;
        if (ok) {
            auto mm = o.Manager(o.Actor(j));
            if (mm != nullptr) {
                o.AskManager(mm);
            }
        }
    }
    if (i + 5 >= 0 && i + 5 < count && ring.ok[(i + 5) & 15]) {
        auto mm = o.Manager(o.Actor(static_cast< size_t >(i + 5)));
        if (mm != nullptr) {
            auto xp = o.Xanime(mm);
            if (xp != nullptr) {
                o.AskXanime(xp);
            } else {
                auto model = o.PlainModel(mm);
                if (model != nullptr) {
                    o.AskModel(model, true);
                }
            }
        }
    }
    if (i + 3 >= 0 && i + 3 < count && ring.ok[(i + 3) & 15]) {
        auto mm = o.Manager(o.Actor(static_cast< size_t >(i + 3)));
        if (mm != nullptr) {
            auto xp = o.Xanime(mm);
            if (xp != nullptr) {
                auto model = o.XanimeModel(xp);
                if (model != nullptr) {
                    o.AskModel(model, false);
                }
            }
        }
    }
}
}  // namespace flushpf
}  // namespace port
