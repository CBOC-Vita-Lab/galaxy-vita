#pragma once

#include <atomic>
#include <cstdint>

namespace port {
namespace bck {

// Effect bindings are populated at setup, occasionally extended later.
// The owner still serializes edits to its list. Other actors can be set up
// concurrently, so use an atomic generation, not a process-wide dirty flag.
inline std::atomic<uint32_t>& Revision() {
    static std::atomic<uint32_t> version{1};
    return version;
}
inline void BindingsChanged() { Revision().fetch_add(1, std::memory_order_relaxed); }

// On a steady animation the only possible work is a matching effect or an
// effect that can outlive its animation. Store indices, never emitter pointers.
// The keeper's array is append-only. Dense and short arrays keep the old walk.
struct Plan {
    enum { capacity = 16 };
    const char* name = nullptr;
    uint32_t version = 0;
    uint16_t count = 0, used = 0;
    uint16_t active[capacity];

    template <class List, class Visit, class Report>
    void Run(List& list, const char* current, const char* previous, bool reset,
             int mode, Visit visit, Report report) {
        const unsigned n = list.size();
        const auto full = [&](unsigned start) {
            for (unsigned i = start; i < list.size(); ++i) visit(list[i]);
        };
        if (!mode || n < 8 || n > 65535) return full(0);
        const uint32_t gen = Revision().load(std::memory_order_relaxed);
        if (count != n || version != gen || current != name) {
            name = current;
            version = gen;
            count = static_cast<uint16_t>(n);
            used = 0;
            for (unsigned i = 0; i < list.size(); ++i) {
                auto* emitter = list[i];
                visit(emitter);
                // Only exclude a binding after the original visit proved the
                // name absent. Null is unregistered by definition.
                auto* info = emitter->_24;
                if (info && (info->mContinueAnimEnd || (current &&
                        (info->mPortLookupName != current || info->mPortLookupIndex >= 0)))) {
                    active[used++] = static_cast<uint16_t>(i);
                    if (used == capacity) return full(i + 1);
                }
            }
            return;
        }
        // If the inline indices filled up, the rest of the array is unknown.
        const unsigned end = used == capacity ? active[capacity - 1] + 1u : n;
        if (reset || current != previous || used * 2u > end) return full(0);
        if (mode == 1) {
            for (unsigned j = 0; j < used; ++j) {
                const unsigned i = active[j];
                visit(list[i]);
                // A callback may extend a binding or append an emitter. Resume
                // the ordinary walk immediately after the already visited one.
                if (Revision().load(std::memory_order_relaxed) != gen || list.size() != n) return full(i + 1);
            }
            return full(end);
        }
        unsigned j = 0, checked = 0, bad = 0;
        for (unsigned i = 0; i < list.size(); ++i) {
            auto* emitter = list[i];
            if (i < end && Revision().load(std::memory_order_relaxed) == gen && list.size() == n) {
                if (j < used && active[j] == i) ++j;
                else {
                    auto* info = emitter->_24;
                    ++checked;
                    if (info && (info->mContinueAnimEnd || info->isRegisteredBck(current))) ++bad;
                }
            }
            visit(emitter);
        }
        if (checked) report(checked, bad);
    }
};

} // namespace bck
} // namespace port
