// spinlock.hpp — a test-and-test-and-set (TTAS) spinlock with a CPU pause,
// plus an RAII guard.
//
// Interview topics covered:
//  * why a plain test-and-set spinlock hammers the cache line (every
//    spinning thread issues a read-modify-write that invalidates the other
//    cores' copies), and how TEST-AND-TEST-AND-SET fixes it: spin on a
//    plain LOAD first, pay for the atomic RMW only when the lock LOOKS free.
//  * why the loop needs a PAUSE instruction (_mm_pause on x86, yield
//    elsewhere): it yields the pipeline, calms the bus, and saves power.
//  * when a spinlock beats a mutex: short critical sections, low
//    contention, and threads that are already running on every core.
//
// C++ standard notes:
//  - std::atomic<bool> + exchange = the atomic "test-and-set" word.
//  - The pause is compiler-specific; the fallback is std::this_thread::yield().
#pragma once

#include <atomic>
#include <thread>

#if defined(_M_X64) || defined(__x86_64__)
#  include <immintrin.h>   // _mm_pause — always available on x64, no /arch flag needed
#endif

namespace conc {

class spinlock {
    std::atomic<bool> locked_{false};

    // CPU pause: hint the processor to yield the pipeline while we spin.
    // x64 gets _mm_pause(); every other platform falls back to yield().
    static void cpu_pause() noexcept {
#if defined(_M_X64) || defined(__x86_64__)
        _mm_pause();
#else
        std::this_thread::yield();
#endif
    }

public:
    // A user-declared (even deleted) copy ctor suppresses the implicit
    // default ctor — same reason std::mutex declares one explicitly.
    spinlock() = default;

    spinlock(const spinlock&) = delete;
    spinlock& operator=(const spinlock&) = delete;

    // TEST-AND-TEST-AND-SET:
    //   1. TEST    — plain relaxed load, spun on with pauses: no bus traffic,
    //                no cache-line invalidation while the lock is held.
    //   2. TEST    — keep loading until it reads false.
    //   3. AND SET — only now do the expensive atomic RMW (exchange).
    void lock() noexcept {
        for (;;) {
            while (locked_.load(std::memory_order_relaxed))  // TEST: plain load
                cpu_pause();                                 // <- PAUSE between tests
            if (!locked_.exchange(true, std::memory_order_acquire))  // SET: acquire the lock
                return;
        }
    }

    void unlock() noexcept {
        locked_.store(false, std::memory_order_release);     // publishes the critical section
    }

    bool try_lock() noexcept {
        return !locked_.exchange(true, std::memory_order_acquire);
    }
};

// RAII guard: locks on construction, unlocks on every exit path.
class spinlock_guard {
    spinlock& lk_;

public:
    explicit spinlock_guard(spinlock& lk) : lk_(lk) { lk.lock(); }
    ~spinlock_guard() { lk_.unlock(); }

    spinlock_guard(const spinlock_guard&) = delete;
    spinlock_guard& operator=(const spinlock_guard&) = delete;
};

} // namespace conc