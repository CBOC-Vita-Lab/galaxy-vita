// GXV_FE_ORDER (front end; used by vgx_state.cpp): the words a material list's hit reads (SlEntry::delta, what the replay walks, and SlEntry::bytes, what a rewritten
// list is compared with) laid out in the order the lists are first called in, whole cache lines each. After Melee's vgx_fe_order.h. From the heap they lie wherever
// a hole is and begin 8 or 16 bytes into a line: often one line more than they need, a page of their own. Here they are cut from 64 KiB blocks front to back.
// A freed cell is used again by the next one of its size, so after a scene change the order would be lost: Retire (when the scene's lists are dropped) puts every
// block aside; new cells come from fresh blocks, and an old block goes back to the heap with its last cell. No pointer into a block is kept but by the vector that
// took the cell. Only where the bytes lie changes. One thread (the front end). Plain C++: tests/vgx_fe_order.cpp runs it.
#pragma once
#include <cstddef>
#include <cstdint>
#include <new>
#include <vector>

// (the renderer's way to a host block that is refused with null, not by ending the program: vgx_arena.h)
extern "C" void* port_host_alloc(size_t, int) __attribute__((weak));
extern "C" void port_host_free(void*) __attribute__((weak));

namespace vgx::feorder {

inline char* BlockNew(size_t n) { return static_cast<char*>(port_host_alloc ? port_host_alloc(n, 16) : ::operator new(n, std::nothrow)); }
inline void BlockFree(char* p) { if (port_host_free) port_host_free(p); else ::operator delete(p); }

class Arena {
public:
    static constexpr size_t kBlock = 64u << 10, kLine = 32, kMaxCell = 8192;
    Arena() = default;
    Arena(const Arena&) = delete;
    Arena& operator=(const Arena&) = delete;
    ~Arena() { for (Block& b : blocks_) BlockFree(b.mem); }
    void* Take(size_t n) { // null: too big for a cell, off, or no memory (the heap is asked then)
        const size_t lines = (n + kLine - 1) / kLine;
        if (!on || !lines || lines * kLine > kMaxCell) return nullptr;
        if (Free* const f = free_[lines - 1]) {
            free_[lines - 1] = f->next;
            ++Of(f)->live;
            return f;
        }
        if (blocks_.empty() || blocks_.back().old || blocks_.back().used + lines * kLine > kBlock) {
            char* const m = BlockNew(kBlock + kLine);
            if (!m) return nullptr;
            blocks_.push_back(Block{m, m + (kLine - reinterpret_cast<uintptr_t>(m) % kLine) % kLine, 0, 0, false});
        }
        Block& b = blocks_.back();
        void* const p = b.at + b.used;
        b.used += lines * kLine;
        ++b.live;
        return p;
    }
    bool Give(void* p, size_t n) { // false: not from here
        Block* const b = Of(p);
        if (!b) return false;
        --b->live;
        if (b->old) {
            if (!b->live) { BlockFree(b->mem); blocks_.erase(blocks_.begin() + (b - blocks_.data())); }
            return true;
        }
        Free* const f = static_cast<Free*>(p);
        Free*& head = free_[(n + kLine - 1) / kLine - 1];
        f->next = head;
        head = f;
        return true;
    }
    void Retire() {
        for (Free*& f : free_) f = nullptr;
        size_t k = 0;
        for (size_t i = 0; i < blocks_.size(); ++i) {
            blocks_[i].old = true;
            if (blocks_[i].live) blocks_[k++] = blocks_[i]; else BlockFree(blocks_[i].mem);
        }
        blocks_.resize(k);
    }
    size_t Blocks() const { return blocks_.size(); }
    size_t Live() const { size_t n = 0; for (const Block& b : blocks_) n += b.live; return n; }
    bool on = false; // new cells only; what was taken is given back whatever it says
private:
    struct Free { Free* next; };
    struct Block { char* mem; char* at; size_t used; size_t live; bool old; };
    Block* Of(const void* p) {
        const char* const c = static_cast<const char*>(p);
        for (size_t i = blocks_.size(); i-- > 0;) if (c >= blocks_[i].at && c < blocks_[i].at + kBlock) return &blocks_[i];
        return nullptr;
    }
    std::vector<Block> blocks_;
    Free* free_[kMaxCell / kLine] = {};
};

} // namespace vgx::feorder
