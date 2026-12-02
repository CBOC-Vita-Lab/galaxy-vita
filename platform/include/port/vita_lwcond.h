#pragma once
// Native PS Vita SceKernelLwMutexWork / SceKernelLwCondWork wrapper (3.0.4).
// Provides true microsecond-resolution timed waits (sceKernelWaitLwCond) and low-overhead
// userland uncontended locking on Vita, replacing pthread-embedded's millisecond-quantized
// std::condition_variable::wait_for on hot wait paths. Falls back to std::mutex /
// std::condition_variable on non-Vita hosts.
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
        ok_ = sceKernelCreateLwMutex(&work_, name ? name : "smg_lwm", 0, 0, nullptr) >= 0;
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
    void notify_one() {
        if (ok_) sceKernelSignalLwCond(&work_);
    }
    void notify_all() {
        if (ok_) sceKernelSignalLwCondAll(&work_);
    }

    void wait(std::unique_lock<LwMutex>& lk) {
        if (ok_) {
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
        const uint64_t totalUs = ns >= 0x7FFFFFFF000LL ? 0x7FFFFFFFull : static_cast<uint64_t>((ns + 999) / 1000);
        unsigned int rem = static_cast<unsigned int>(totalUs);
        if (!ok_) {
            lk.unlock();
            sceKernelDelayThread(rem);
            lk.lock();
            return std::cv_status::timeout;
        }
        const int rc = sceKernelWaitLwCond(&work_, &rem);
        return (rc >= 0) ? std::cv_status::no_timeout : std::cv_status::timeout;
    }

    template <class Rep, class Period, class Pred>
    bool wait_for(std::unique_lock<LwMutex>& lk, const std::chrono::duration<Rep, Period>& dur, Pred pred) {
        if (pred()) return true;
        const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(dur).count();
        if (ns <= 0) return pred();
        const uint64_t totalUs = ns >= 0x7FFFFFFF000LL ? 0x7FFFFFFFull : static_cast<uint64_t>((ns + 999) / 1000);
        const uint64_t deadline = sceKernelGetProcessTimeWide() + totalUs;
        while (!pred()) {
            const uint64_t now = sceKernelGetProcessTimeWide();
            if (now >= deadline) return false;
            const uint64_t diff = deadline - now;
            unsigned int rem = diff > 0x7FFFFFFFull ? 0x7FFFFFFFu : static_cast<unsigned int>(diff);
            if (!ok_) {
                lk.unlock();
                sceKernelDelayThread(rem > 1000u ? 1000u : rem);
                lk.lock();
                continue;
            }
            const int rc = sceKernelWaitLwCond(&work_, &rem);
            if (pred()) return true;
            if (rc == static_cast<int>(0x80028005)) {
                if (sceKernelGetProcessTimeWide() >= deadline) return false;
                continue;
            }
            if (rc < 0) return pred();
        }
        return true;
    }

private:
    alignas(8) SceKernelLwCondWork work_{};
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
