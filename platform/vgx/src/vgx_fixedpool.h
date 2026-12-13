// mem312: a fixed-size object pool for a type with a stage-long lifetime and many instances (the front end's state-list entries: up to 16,384 per stage).
//
// Why: each such object was its own over-aligned `new` (alignas(32): newlib's memalign, which takes a larger chunk and frees the spare as a separate piece, one hole
// in the C heap per object), created while a stage loads and destroyed together at the stage's end, in between the short-lived blocks of the same threads. The pool
// takes chunks of `PerChunk` objects, hands them out from a free list and takes them back on a free list. The objects are the same objects (same constructors, same
// destructors, same addresses relative to their neighbours' contents: only where the bytes live changes), so nothing a frame holds depends on it.
//
// Chunks are never given back: the memory kept is the most objects ever alive at once, in a few contiguous blocks that no short-lived block can be put between.
// Single thread (the owner calls it from one thread, as the structures it serves are). A chunk that cannot be had (the host heap has no room) is reported by a null
// from Alloc, and the caller takes the ordinary path.
#pragma once
#include <cstddef>
#include <new>

namespace vgx {

template <size_t Size, size_t Align, unsigned PerChunk>
class FixedPool {
    static_assert(Size % Align == 0 && Size >= sizeof(void*) && Align >= alignof(void*), "slots keep their alignment and hold a link");
    struct Node { Node* next; };
    Node* free_ = nullptr;
    void* chunks_ = nullptr;  // the chunks, linked through their first word (the first slot is the link: PerChunk - 1 objects per chunk)
    unsigned nChunks_ = 0, live_ = 0, peak_ = 0, refused_ = 0;

    bool Grow() {
        const size_t bytes = Size * PerChunk;
        void* c = ::operator new(bytes, std::align_val_t(Align), std::nothrow);
        if (!c) return false;
        *static_cast<void**>(c) = chunks_;
        chunks_ = c;
        ++nChunks_;
        // slot 0 is the chunk's link; slots 1..PerChunk-1 are objects, pushed so that the first allocation is the lowest address
        for (unsigned i = PerChunk; i-- > 1;) {
            Node* n = reinterpret_cast<Node*>(static_cast<char*>(c) + i * Size);
            n->next = free_;
            free_ = n;
        }
        return true;
    }

public:
    void* Alloc() {
        if (!free_ && !Grow()) { ++refused_; return nullptr; }
        Node* n = free_;
        free_ = n->next;
        if (++live_ > peak_) peak_ = live_;
        return n;
    }
    void Free(void* p) {
        Node* n = static_cast<Node*>(p);
        n->next = free_;
        free_ = n;
        --live_;
    }
    // Whether p is a pool slot (a block the caller took from the ordinary path when a chunk could not be had is not). Free of the walk while nothing was refused.
    bool Owns(const void* p) const {
        if (refused_ == 0) return true;
        const char* q = static_cast<const char*>(p);
        for (void* c = chunks_; c; c = *static_cast<void**>(c)) {
            const char* b = static_cast<const char*>(c);
            if (q > b && q < b + Size * PerChunk) return true;
        }
        return false;
    }
    unsigned Refused() const { return refused_; }
    unsigned Chunks() const { return nChunks_; }
    unsigned Live() const { return live_; }
    unsigned Peak() const { return peak_; }
    size_t HeldBytes() const { return static_cast<size_t>(nChunks_) * Size * PerChunk; }
    // test only: every chunk back to the heap (the owner has no object alive)
    void ReleaseAll() {
        while (chunks_) {
            void* next = *static_cast<void**>(chunks_);
            ::operator delete(chunks_, std::align_val_t(Align));
            chunks_ = next;
        }
        free_ = nullptr;
        nChunks_ = live_ = 0;
    }
};

}  // namespace vgx
