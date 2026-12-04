// deadlock.hpp — deadlock prevention via std::scoped_lock.
//
// The four Coffman conditions for deadlock (ALL must hold):
//   1. mutual exclusion   2. hold and wait   3. no preemption
//   4. circular wait
// Kill ANY ONE and deadlock is impossible. Consistent lock ordering kills
// condition 4 (circular wait) by decree: everyone takes the locks in the
// same order, so no cycle can ever form. std::scoped_lock is the OTHER
// answer — it locks a SET of mutexes deadlock-free regardless of order
// (it arbitrates via a global try-and-back-off protocol), so you do not
// have to promise ordering discipline.
//
// This struct is the demo's stage: two threads take the SAME two mutexes in
// OPPOSITE orders. With plain std::lock_guard that is the textbook deadlock
// (T1 holds m1, wants m2; T2 holds m2, wants m1). With std::scoped_lock
// both orders are safe.
#pragma once

#include <atomic>
#include <mutex>

namespace conc {

struct two_lock_counters {
    std::mutex m1;
    std::mutex m2;
    std::atomic<long long> sum{0};

    void bump_from_left(long long n) {        // lock order: m1 -> m2
        std::scoped_lock lock(m1, m2);
        sum.fetch_add(n, std::memory_order_relaxed);
    }

    void bump_from_right(long long n) {       // lock order: m2 -> m1  <- REVERSED
        std::scoped_lock lock(m2, m1);
        sum.fetch_add(n, std::memory_order_relaxed);
    }
};

} // namespace conc