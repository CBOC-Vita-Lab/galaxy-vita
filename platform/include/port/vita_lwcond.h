#pragma once
// Native PS Vita SceKernelLwMutexWork / SceKernelLwCondWork wrapper (3.0.4).
// Provides true microsecond-resolution timed waits (sceKernelWaitLwCond) and low-overhead
// userland uncontended locking on Vita, replacing pthread-embedded's millisecond-quantized
// std::condition_variable::wait_for on hot wait paths. Falls back to std::mutex /
// std::condition_variable on non-Vita hosts.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>

#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#endif

namespace port {

#ifdef __vita__

class LwMutex {
public:
    explicit LwMutex(const char* name = "smg_lwm") {
        const char* label = name ? name : "smg_lwm";
        // SCE_KERNEL_ATTR_THREAD_PRIO (0x2000): wake highest-priority waiter first to avoid FIFO priority inversion.
        int rc = sceKernelCreateLwMutex(&work_, label, SCE_KERNEL_ATTR_THREAD_PRIO, 0, nullptr);
        if (rc < 0) rc = sceKernelCreateLwMutex(&work_, label, 0, 0, nullptr);
        ok_ = rc >= 0;
    }
    ~LwMutex() {
        if (ok_) sceKernelDeleteLwMutex(&work_);
    }
    LwMutex(const LwMutex&) = delete;
    LwMutex& operator=(const LwMutex&) = delete;

    void lock() {
        if (ok_) sceKernelLockLwMutex(&work_, 1, nullptr);
    }
    void unlock() {
        if (ok_) sceKernelUnlockLwMutex(&work_, 1);
    }
    SceKernelLwMutexWork* Native() { return &work_; }
    bool Valid() const { return ok_; }

private:
    alignas(8) SceKernelLwMutexWork work_{};
    bool ok_ = false;
};

class LwCond {
public:
    explicit LwCond(LwMutex& mtx, const char* name = "smg_lwc") {
        if (mtx.Valid()) {
            ok_ = sceKernelCreateLwCond(&work_, name ? name : "smg_lwc", 0, mtx.Native(), nullptr) >= 0;
        }
    }
    ~LwCond() {
        if (ok_) sceKernelDeleteLwCond(&work_);
    }
    LwCond(const LwCond&) = delete;
    LwCond& operator=(const LwCond&) = delete;

    // Note: on VitaOS, callers MUST hold the associated LwMutex when calling notify_one() / notify_all(),
    // because sceKernelSignalLwCond / sceKernelSignalLwCondAll return SCE_KERNEL_ERROR_LW_MUTEX_NOT_OWNED
    // (0x80028182) and drop the wakeup if the mutex is not owned by the calling thread.
    // Zero-waiter coalescing: every waiter increments waiters_ under the locked LwMutex before sleeping
    // and decrements on wake, so skipping the signal when waiters_ == 0 is race-free.
    void notify_one() {
        if (ok_ && waiters_.load(std::memory_order_relaxed) > 0) sceKernelSignalLwCond(&work_);
    }
    void notify_all() {
        if (ok_ && waiters_.load(std::memory_order_relaxed) > 0) sceKernelSignalLwCondAll(&work_);
    }

    void wait(std::unique_lock<LwMutex>& lk) {
        if (ok_) {
            WaitGuard wg(waiters_);
            sceKernelWaitLwCond(&work_, nullptr);
        } else {
            lk.unlock();
            sceKernelDelayThread(1000);
            lk.lock();
        }
    }

    template <class Pred>
    void wait(std::unique_lock<LwMutex>& lk, Pred pred) {
        while (!pred()) {
            wait(lk);
        }
    }

    template <class Rep, class Period>
    std::cv_status wait_for(std::unique_lock<LwMutex>& lk, const std::chrono::duration<Rep, Period>& dur) {
        const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(dur).count();
        if (ns <= 0) return std::cv_status::timeout;
        constexpr uint64_t kMaxChunkUs = 0x7FFFFFFFull;
        if (ns <= static_cast<int64_t>(0x7FFFFFFFull) * 1000ll) {
            SceUInt rem = static_cast<SceUInt>((ns + 999ll) / 1000ll);
            if (!ok_) {
                lk.unlock();
                sceKernelDelayThread(rem);
                lk.lock();
                return std::cv_status::timeout;
            }
            WaitGuard wg(waiters_);
            const int rc = sceKernelWaitLwCond(&work_, &rem);
            return (rc >= 0) ? std::cv_status::no_timeout : std::cv_status::timeout;
        }
        const uint64_t totalUs = (static_cast<uint64_t>(ns) + 999ull) / 1000ull;
        const uint64_t deadline = sceKernelGetProcessTimeWide() + totalUs;
        if (!ok_) {
            for (;;) {
                const uint64_t now = sceKernelGetProcessTimeWide();
                if (now >= deadline) return std::cv_status::timeout;
                const uint64_t diff = deadline - now;
                const SceUInt step = (diff > kMaxChunkUs) ? static_cast<SceUInt>(kMaxChunkUs)
                                                         : static_cast<SceUInt>(diff);
                lk.unlock();
                sceKernelDelayThread(step);
                lk.lock();
            }
        }
        WaitGuard wg(waiters_);
        for (;;) {
            const uint64_t now = sceKernelGetProcessTimeWide();
            if (now >= deadline) return std::cv_status::timeout;
            const uint64_t diff = deadline - now;
            SceUInt wait_us = (diff > kMaxChunkUs) ? static_cast<SceUInt>(kMaxChunkUs)
                                                  : static_cast<SceUInt>(diff);
            const int rc = sceKernelWaitLwCond(&work_, &wait_us);
            if (rc >= 0) return std::cv_status::no_timeout;
            if (rc != static_cast<int>(0x80028005)) return std::cv_status::timeout;
        }
    }

    // Zero clock syscalls on normal wakeup or normal timeout; reads sceKernelGetProcessTimeWide()
    // lazily only on spurious/stolen wakeups or >2147s chunks.
    template <class Rep, class Period, class Pred>
    bool wait_for(std::unique_lock<LwMutex>& lk, const std::chrono::duration<Rep, Period>& dur, Pred pred) {
        if (pred()) return true;
        const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(dur).count();
        if (ns <= 0) return false;
        const uint64_t us = (static_cast<uint64_t>(ns) + 999ull) / 1000ull;
        constexpr uint64_t kMaxChunkUs = 0x7FFFFFFFull;  // signed-safe SceUInt (~2147s)
        if (!ok_) {
            const uint64_t deadline = sceKernelGetProcessTimeWide() + us;
            while (!pred()) {
                const uint64_t now = sceKernelGetProcessTimeWide();
                if (now >= deadline) return false;
                const uint64_t diff = deadline - now;
                const SceUInt step = diff > 1000ull ? 1000u : static_cast<SceUInt>(diff);
                lk.unlock();
                sceKernelDelayThread(step);
                lk.lock();
            }
            return true;
        }
        WaitGuard wg(waiters_);
        uint64_t deadline = 0;
        uint64_t rem = us;
        while (!pred()) {
            if (deadline != 0) {
                const uint64_t now = sceKernelGetProcessTimeWide();
                if (now >= deadline) break;
                rem = deadline - now;
            }
            SceUInt wait_us = (rem > kMaxChunkUs) ? static_cast<SceUInt>(kMaxChunkUs)
                                                  : static_cast<SceUInt>(rem);
            const SceUInt asked_us = wait_us;
            const int rc = sceKernelWaitLwCond(&work_, &wait_us);
            if (pred()) return true;
            if (rc == static_cast<int>(0x80028005)) {
                if (rem <= kMaxChunkUs && deadline == 0) return false;
                if (deadline == 0) {
                    rem -= asked_us;
                    if (rem == 0) return false;
                    deadline = sceKernelGetProcessTimeWide() + rem;
                }
                continue;
            }
            if (rc < 0) return pred();
            // Woken by signal, but predicate is still false (spurious or stolen wakeup).
            if (deadline == 0) {
                const uint64_t left_in_chunk =
                    (wait_us <= asked_us) ? static_cast<uint64_t>(wait_us) : static_cast<uint64_t>(asked_us);
                const uint64_t total_left =
                    (rem > kMaxChunkUs) ? (rem - asked_us + left_in_chunk) : left_in_chunk;
                if (total_left == 0) return false;
                deadline = sceKernelGetProcessTimeWide() + total_left;
            }
        }
        return pred();
    }

private:
    struct WaitGuard {
        std::atomic<uint32_t>& w;
        explicit WaitGuard(std::atomic<uint32_t>& w_) : w(w_) { w.fetch_add(1, std::memory_order_relaxed); }
        ~WaitGuard() { w.fetch_sub(1, std::memory_order_relaxed); }
    };
    alignas(8) SceKernelLwCondWork work_{};
    std::atomic<uint32_t> waiters_{0};
    bool ok_ = false;
};

#else

class LwMutex {
public:
    explicit LwMutex(const char* = nullptr) {}
    LwMutex(const LwMutex&) = delete;
    LwMutex& operator=(const LwMutex&) = delete;

    void lock() { mtx_.lock(); }
    void unlock() { mtx_.unlock(); }
    std::mutex& StdMutex() { return mtx_; }

private:
    std::mutex mtx_;
};

class LwCond {
public:
    explicit LwCond(LwMutex& mtx, const char* = nullptr) : mtx_(mtx) {}
    LwCond(const LwCond&) = delete;
    LwCond& operator=(const LwCond&) = delete;

    void notify_one() { cv_.notify_one(); }
    void notify_all() { cv_.notify_all(); }

    void wait(std::unique_lock<LwMutex>& lk) {
        std::unique_lock<std::mutex> stdLk(mtx_.StdMutex(), std::adopt_lock);
        lk.release();
        cv_.wait(stdLk);
        stdLk.release();
        lk = std::unique_lock<LwMutex>(mtx_, std::adopt_lock);
    }

    template <class Pred>
    void wait(std::unique_lock<LwMutex>& lk, Pred pred) {
        std::unique_lock<std::mutex> stdLk(mtx_.StdMutex(), std::adopt_lock);
        lk.release();
        cv_.wait(stdLk, pred);
        stdLk.release();
        lk = std::unique_lock<LwMutex>(mtx_, std::adopt_lock);
    }

    template <class Rep, class Period>
    std::cv_status wait_for(std::unique_lock<LwMutex>& lk, const std::chrono::duration<Rep, Period>& dur) {
        std::unique_lock<std::mutex> stdLk(mtx_.StdMutex(), std::adopt_lock);
        lk.release();
        const auto st = cv_.wait_for(stdLk, dur);
        stdLk.release();
        lk = std::unique_lock<LwMutex>(mtx_, std::adopt_lock);
        return st;
    }

    template <class Rep, class Period, class Pred>
    bool wait_for(std::unique_lock<LwMutex>& lk, const std::chrono::duration<Rep, Period>& dur, Pred pred) {
        std::unique_lock<std::mutex> stdLk(mtx_.StdMutex(), std::adopt_lock);
        lk.release();
        const bool ok = cv_.wait_for(stdLk, dur, pred);
        stdLk.release();
        lk = std::unique_lock<LwMutex>(mtx_, std::adopt_lock);
        return ok;
    }

private:
    LwMutex& mtx_;
    std::condition_variable cv_;
};

#endif

}  // namespace port
