#pragma once
// Two-strike SceShaccCg shader crash sentinel (3.0.4).
// ZERO disk I/O on shader cache hits: only invoked around cold shark_compile_shader_extended() calls.
// If SceShaccCg hard-crashes while compiling an unseen shader:
//   Boot N:   writes compile.pending (<type> <fnv1a64>), crashes before unlink.
//   Boot N+1: Init() finds compile.pending, records strike 1 in suspect_shaders.txt, removes compile.pending.
//   Boot N+2: if the same shader crashes a second time, promotes it to bad_shaders.txt; subsequent boots
//             skip SceShaccCg cleanly (returning NULL so vgx falls back without crash-looping).
#include <atomic>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace port::shadersentinel {

inline uint64_t HashSource(int shaderType, const char* src, uint32_t len) {
    uint64_t h = 14695981039346656037ull;
    const uint8_t t = static_cast<uint8_t>(shaderType & 0xFF);
    h ^= t;
    h *= 1099511628211ull;
    if (src) {
        for (uint32_t i = 0; i < len; ++i) {
            h ^= static_cast<uint8_t>(src[i]);
            h *= 1099511628211ull;
        }
    }
    return h;
}

class Sentinel {
public:
    static constexpr int kBadStrikes = 2;

    void Init(const char* cacheDir) {
        std::lock_guard<std::mutex> hold(mtx_);
        dir_ = cacheDir ? cacheDir : "";
        pendingPath_ = dir_.empty() ? "" : (dir_ + "/compile.pending");
        suspectPath_ = dir_.empty() ? "" : (dir_ + "/suspect_shaders.txt");
        badPath_ = dir_.empty() ? "" : (dir_ + "/bad_shaders.txt");
        bad_.clear();
        suspect_.clear();
        promotedOnBoot_ = 0;
        if (dir_.empty()) { enabled_.store(false, std::memory_order_release); return; }
        enabled_.store(true, std::memory_order_release);
        LoadBadLocked();
        LoadSuspectLocked();
        // Check if a previous boot died inside SceShaccCg
        if (FILE* pf = std::fopen(pendingPath_.c_str(), "rb")) {
            char line[64] = {};
            if (std::fgets(line, sizeof line, pf)) {
                unsigned long long h = 0;
                if (std::sscanf(line, "%llx", &h) == 1 && h != 0) {
                    const uint64_t key = static_cast<uint64_t>(h);
                    const int strikes = ++suspect_[key];
                    if (strikes >= kBadStrikes && bad_.insert(key).second) {
                        ++promotedOnBoot_;
                        SaveBadLocked();
                    }
                    SaveSuspectLocked();
                }
            }
            std::fclose(pf);
            std::remove(pendingPath_.c_str());
        }
    }

    bool Enabled() const { return enabled_.load(std::memory_order_acquire); }
    size_t BadCount() const {
        std::lock_guard<std::mutex> hold(mtx_);
        return bad_.size();
    }
    unsigned PromotedOnBoot() const {
        std::lock_guard<std::mutex> hold(mtx_);
        return promotedOnBoot_;
    }

    bool IsBad(uint64_t key) const {
        if (!enabled_.load(std::memory_order_acquire)) return false;
        std::lock_guard<std::mutex> hold(mtx_);
        return bad_.find(key) != bad_.end();
    }

    // Returns false if the shader is already blacklisted (caller should skip compiling).
    // Note: SceShaccCg is serialized inside vitaGL, so depth_ handles any nested/concurrent entry safely.
    bool BeginCompile(uint64_t key) {
        if (!enabled_.load(std::memory_order_acquire)) return true;
        std::lock_guard<std::mutex> hold(mtx_);
        if (bad_.find(key) != bad_.end()) return false;
        ++depth_;
        if (FILE* f = std::fopen(pendingPath_.c_str(), "wb")) {
            std::fprintf(f, "%016llx\n", static_cast<unsigned long long>(key));
            std::fflush(f);
            std::fclose(f);
        }
        return true;
    }

    void EndCompile() {
        if (!enabled_.load(std::memory_order_acquire)) return;
        std::lock_guard<std::mutex> hold(mtx_);
        if (depth_ > 0) --depth_;
        if (depth_ == 0) std::remove(pendingPath_.c_str());
    }

private:
    void LoadBadLocked() {
        FILE* f = std::fopen(badPath_.c_str(), "rb");
        if (!f) return;
        char line[64];
        while (std::fgets(line, sizeof line, f)) {
            unsigned long long h = 0;
            if (std::sscanf(line, "%llx", &h) == 1 && h != 0) bad_.insert(static_cast<uint64_t>(h));
        }
        std::fclose(f);
    }
    void SaveBadLocked() {
        if (bad_.size() > 256) return; // bounded file size
        FILE* f = std::fopen(badPath_.c_str(), "wb");
        if (!f) return;
        for (uint64_t h : bad_) std::fprintf(f, "%016llx\n", static_cast<unsigned long long>(h));
        std::fclose(f);
    }
    void LoadSuspectLocked() {
        FILE* f = std::fopen(suspectPath_.c_str(), "rb");
        if (!f) return;
        char line[64];
        while (std::fgets(line, sizeof line, f)) {
            unsigned long long h = 0;
            int n = 0;
            if (std::sscanf(line, "%llx %d", &h, &n) == 2 && h != 0 && n > 0) suspect_[static_cast<uint64_t>(h)] = n;
        }
        std::fclose(f);
    }
    void SaveSuspectLocked() {
        if (suspect_.size() > 256) return;
        FILE* f = std::fopen(suspectPath_.c_str(), "wb");
        if (!f) return;
        for (const auto& kv : suspect_) std::fprintf(f, "%016llx %d\n", static_cast<unsigned long long>(kv.first), kv.second);
        std::fclose(f);
    }

    mutable std::mutex mtx_;
    std::atomic<bool> enabled_{false};
    int depth_ = 0;
    unsigned promotedOnBoot_ = 0;
    std::string dir_, pendingPath_, suspectPath_, badPath_;
    std::unordered_set<uint64_t> bad_;
    std::unordered_map<uint64_t, int> suspect_;
};

} // namespace port::shadersentinel
