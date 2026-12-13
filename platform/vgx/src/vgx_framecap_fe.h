// Frame capture / replay: the parts that touch the front end's state (vgx_framecap.h is the pure part).
// Diagnostic builds only; nothing here runs unless a capture is armed (GXV_FRAMECAP) or a replay started (GXV_FRAMEREPLAY).
#pragma once
#include <cstdlib>
#include <cstring>
#include <string>

#include "vgx_framecap.h"
#include "vgx_state.h"

namespace vgx {
const uint8_t* DiagTlutMemory(); // vgx_bpsync.cpp: the palette memory (kTlutSlots * 512 bytes)
}

namespace vgx::framecap {

// The recorder: installed as the front end's Sink for one picture. Thread-safe (the front end's helper threads resolve too).
class Recorder final : public Sink {
public:
    Recorder(uint64_t budgetBytes, uint32_t arrayCapBytes) : mem_(budgetBytes), arrayCap_(arrayCapBytes) {}
    ~Recorder() override { Stop(); }
    void Note(uint32_t addr, const uint8_t* host, uint32_t len, uint32_t kind) override {
        Lock();
        ++notes_;
        if (kind == kArray) {
            ++arrayNotes_;
            if (len > arrayCap_) { len = arrayCap_; ++capped_; }
        }
        mem_.Add(addr, host, len, kind);
        Unlock();
    }
    // Start of the picture: the register state now, the sink installed.
    void Begin() {
        TakeState(cap_.state, mem_);
        g_sink.store(this, std::memory_order_release);
        active_ = true;
    }
    // The bytes of one ProcessStream call (consumed commands only).
    void Chunk(const uint8_t* p, uint32_t n) {
        if (!n) return;
        cap_.chunkLen.push_back(n);
        cap_.stream.insert(cap_.stream.end(), p, p + n);
    }
    void Stop() {
        if (active_) { g_sink.store(nullptr, std::memory_order_release); active_ = false; Lock(); Unlock(); }
    }
    uint64_t StreamBytes() const { return cap_.stream.size(); }
    // End of the picture: the capture. The recorder is empty afterwards.
    Capture& Finish() {
        Stop();
        cap_.mem = std::move(mem_.Map());
        cap_.SetMeta("notes", std::to_string(notes_));
        cap_.SetMeta("array_notes", std::to_string(arrayNotes_));
        cap_.SetMeta("array_capped", std::to_string(capped_));
        cap_.SetMeta("array_cap_bytes", std::to_string(arrayCap_));
        cap_.SetMeta("dropped_over_budget", std::to_string(mem_.Dropped()));
        uint64_t bytes = 0;
        for (const auto& kv : cap_.mem) bytes += kv.second.data.size();
        cap_.SetMeta("memory_bytes", std::to_string(bytes));
        cap_.SetMeta("ranges", std::to_string(cap_.mem.size()));
        cap_.SetMeta("stream_bytes", std::to_string(cap_.stream.size()));
        cap_.SetMeta("stream_chunks", std::to_string(cap_.chunkLen.size()));
        return cap_;
    }
    Capture& Cap() { return cap_; }
    uint32_t Dropped() const { return mem_.Dropped(); }

private:
    // The front end's register file (and the palette memory) as the picture starts.
    static void TakeState(StateSnap& s, MemSet& mem) {
        const State& g = vgx::g;
        std::memcpy(s.bp, g.bp, sizeof s.bp);
        for (int i = 0; i < 4; ++i)
            for (int c = 0; c < 4; ++c) { s.tevReg[i * 4 + c] = g.tevReg[i][c]; s.tevKonst[i * 4 + c] = g.tevKonst[i][c]; }
        std::memcpy(s.xfPos, g.xfPos, sizeof s.xfPos);
        std::memcpy(s.xfNrm, g.xfNrm, sizeof s.xfNrm);
        std::memcpy(s.xfPost, g.xfPost, sizeof s.xfPost);
        std::memcpy(s.xfLight, g.xfLight, sizeof s.xfLight);
        std::memcpy(s.xfReg, g.xfReg, sizeof s.xfReg);
        std::memcpy(s.cpRaw, g.cpRaw, sizeof s.cpRaw);
        s.cpRawValid = g.cpRawValid;
        s.matIdxA = g.matIdxA; s.matIdxB = g.matIdxB;
        std::memcpy(s.cpBase, g.cpBase, sizeof s.cpBase);
        std::memcpy(s.cpStride, g.cpStride, sizeof s.cpStride);
        s.efbW = g.efbW; s.efbH = g.efbH;
        // palette memory: runs of pages that hold anything
        const uint8_t* t = vgx::DiagTlutMemory();
        s.tlut.clear();
        for (uint32_t slot = 0; slot < static_cast<uint32_t>(kTlutSlots);) {
            auto used = [&](uint32_t i) { for (uint32_t k = 0; k < kTlutPage; ++k) if (t[i * kTlutPage + k]) return true; return false; };
            if (!used(slot)) { ++slot; continue; }
            uint32_t end = slot + 1;
            while (end < static_cast<uint32_t>(kTlutSlots) && used(end)) ++end;
            s.tlut.push_back({static_cast<uint16_t>(slot), static_cast<uint16_t>(end - slot)});
            mem.Add(kTlutFakeBase + slot * kTlutPage, t + slot * kTlutPage, (end - slot) * kTlutPage, kTlut);
            slot = end;
        }
    }
    void Lock() { while (lock_.test_and_set(std::memory_order_acquire)) {} }
    void Unlock() { lock_.clear(std::memory_order_release); }
    MemSet mem_;
    Capture cap_;
    uint32_t arrayCap_;
    std::atomic_flag lock_ = ATOMIC_FLAG_INIT;
    bool active_ = false;
    uint64_t notes_ = 0, arrayNotes_ = 0, capped_ = 0;
};

// Replay: the pieces both the console and the host use.
struct Replay {
    Capture cap;
    AddrMap map;
    std::vector<uint8_t> prelude;
    // Joined chunks (a command cut by a chunk end) stay alive until the replay ends: decodes on helper threads may still read them.
    std::vector<std::vector<uint8_t>*> keep;
    ~Replay() { for (auto* v : keep) delete v; }
    void Prepare() {
        map.Build(cap.mem);
        BuildPrelude(cap.state, prelude);
    }
    // One run: the state prelude, then the stream in the chunks it was made in. `process(p, n)` is ProcessStream (returns the bytes
    // consumed); `timed(true/false)` brackets the stream part (the prelude is not timed). Returns false if a command was left over at the end.
    template <class P, class T>
    bool Run(P&& process, T&& timed) {
        size_t at = 0;
        const uint8_t* p = prelude.data();
        size_t n = prelude.size();
        while (n) { const uint32_t used = process(p, static_cast<uint32_t>(n)); if (!used) return false; p += used; n -= used; }
        timed(true);
        std::vector<uint8_t>* carry = nullptr;
        for (uint32_t len : cap.chunkLen) {
            const uint8_t* b = cap.stream.data() + at;
            at += len;
            if (carry) { // join what was left over with this chunk
                auto* j = new std::vector<uint8_t>(*carry);
                j->insert(j->end(), b, b + len);
                keep.push_back(j);
                carry = nullptr;
                b = j->data();
                len = static_cast<uint32_t>(j->size());
            }
            uint32_t done = 0;
            while (done < len) {
                const uint32_t used = process(b + done, len - done);
                if (!used) break;
                done += used;
            }
            if (done < len) carry = new std::vector<uint8_t>(b + done, b + len); // (a cut command: joined with the next chunk)
            if (carry && carry->empty()) { delete carry; carry = nullptr; }
            if (carry) { keep.push_back(carry); }
        }
        timed(false);
        return carry == nullptr;
    }
};

} // namespace vgx::framecap
