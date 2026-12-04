// bounded_buffer.hpp — the condition_variable pattern done right: EVERY
// wait carries a PREDICATE.
//
// Interview topics covered:
//  * spurious wakeup: wait() may return without anyone notifying it — a
//    predicate loop re-checks the condition and goes back to sleep if it is
//    still false.
//  * lost wakeup: a notify can land between "condition false" and "parked
//    in wait()". The predicate is evaluated UNDER the same mutex the producer
//    holds, so a notify that lands in that window is still seen.
//    Both hazards vanish with wait(lock, pred): checked before sleeping,
//    re-checked after every wake.
//  * why std::unique_lock and NOT std::lock_guard here: cv.wait() must
//    temporarily UNLOCK the mutex and relock it on the way out — only
//    unique_lock can move between locked/unlocked states. unique_lock is
//    also the DEFERRABLE guard (defer_lock / try_to_lock / adopt_lock),
//    which is what makes it work with condition variables; lock_guard is
//    the cheap always-locks-now guard.
#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <utility>

namespace conc {

template<class T, std::size_t N>
class bounded_buffer {
    std::mutex m_;
    std::condition_variable not_full_;
    std::condition_variable not_empty_;
    std::deque<T> buf_;

public:
    void push(T v) {
        std::unique_lock lock(m_);
        not_full_.wait(lock, [this] { return buf_.size() < N; });  // <- predicate, not if
        buf_.push_back(std::move(v));
        not_empty_.notify_one();
    }

    T pop() {
        std::unique_lock lock(m_);
        not_empty_.wait(lock, [this] { return !buf_.empty(); });   // <- predicate
        T v = std::move(buf_.front());
        buf_.pop_front();
        not_full_.notify_one();
        return v;
    }

    std::size_t size() {                        // not const: locking needs a mutable mutex
        std::unique_lock lock(m_);
        return buf_.size();
    }
};

} // namespace conc