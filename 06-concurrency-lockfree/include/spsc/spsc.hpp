// spsc.hpp — a lock-free single-producer/single-consumer ring buffer, plus
// a std::jthread worker pool driven by std::stop_token.
//
// Interview topics covered:
//  * std::atomic with explicit memory orders: why the "other side's" index
//    is loaded with ACQUIRE and the "own" index is stored with RELEASE.
//    (Relaxed is fine for reading your own index — you own it.)
//  * why SPSC needs NO compare-and-swap: two threads, two indices, strict
//    ownership (producer writes tail, consumer writes head) => plain
//    loads/stores are enough.
//  * the "message passing" pattern: release-store of a flag publishes all
//    prior writes; the consumer's acquire-load orders them in.
//  * std::jthread vs std::thread: a destructor that does
//    request_stop() + join() for you, and a stop_source/stop_token/
//    stop_callback trio for cooperative cancellation.
//
// C++ standard notes:
//  - C++17 atomics are used here (no C++20 <atomic> improvements needed).
//  - SPSC is the only lock-free shape that is trivially correct; MPMC
//    queues need CAS and careful ABA handling (mention, don't build).
#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace conc {

// ============================================================================
// spsc_queue<T, N> — lock-free single-producer, single-consumer FIFO.
//
// Ownership model (THE reason no lock is needed):
//     producer: WRITES tail_, READS head_
//     consumer: WRITES head_, READS tail_
// Each thread reads the OTHER thread's index with memory_order_acquire and
// writes its OWN index with memory_order_release. The acquire/release pair
// across the two threads is what orders the payload write in the slot
// (producer) before the payload read (consumer) — this IS the memory model
// doing the work, not luck.
//
// Capacity: head and tail are MONOTONICALLY increasing counters; only the
// SLOT they select (`index & (N - 1)`) wraps. The ring is "empty" when
// head == tail, and "full" when tail - head == N - 1 (one slot is always
// left empty so full and empty are distinguishable). So a ring of N slots
// holds N - 1 items. N must be a power of two so that `index & (N - 1)`
// selects the slot. (NOTE: `tail + 1 == head` is the classic *wrapping*
// test from textbooks where indices live in [0, N]; it is WRONG here,
// because unbounded counters never satisfy it.)
// ============================================================================
template<class T, std::size_t N>
class spsc_queue {
    static_assert(N >= 2 && (N & (N - 1)) == 0, "N must be a power of two, >= 2");

    std::array<std::optional<T>, N> buf_;
    std::atomic<std::size_t> head_{0};   // next slot the consumer reads
    std::atomic<std::size_t> tail_{0};   // next slot the producer writes

public:
    static constexpr std::size_t capacity() noexcept { return N - 1; }

    // Producer thread ONLY. Returns false when the queue is full.
    bool try_push(T v) noexcept {
        const std::size_t h = head_.load(std::memory_order_acquire);  // other's index
        const std::size_t t = tail_.load(std::memory_order_relaxed);  // own index
        if (t - h == N - 1) return false;                   // full (N-1 in flight)
        buf_[t & (N - 1)] = std::move(v);                 // write payload
        tail_.store(t + 1, std::memory_order_release);    // PUBLISH the payload
        return true;
    }

    // Consumer thread ONLY. Returns false when the queue is empty.
    bool try_pop(T& out) noexcept {
        const std::size_t t = tail_.load(std::memory_order_acquire);  // other's index
        const std::size_t h = head_.load(std::memory_order_relaxed);  // own index
        if (h == t) return false;                           // empty
        out = std::move(*buf_[h & (N - 1)]);                // read payload
        buf_[h & (N - 1)].reset();                          // slot is reusable
        head_.store(h + 1, std::memory_order_release);      // PUBLISH the free slot
        return true;
    }
};

// ============================================================================
// worker_pool — a std::jthread pool with std::stop_token cancellation.
//
// Shutdown is DRAINING: request_stop_and_join() stops new tasks from being
// accepted, but workers process the ALREADY-queued tasks before terminating
// (a submitted task is never silently dropped). An ABORTIVE variant
// (discard the queue on stop) is a one-line change: `if (st.stop_requested())
// return;` immediately after the cv_.wait, before the pop.
//
// What each C++20 part buys:
//   std::jthread       — the destructor requests stop + joins; a pool that
//                        forgets to join is not a leak of threads.
//   std::stop_source   — one call (request_stop) broadcasts to every
//                        std::stop_token derived from it.
//   std::stop_token    — what a task (or this pool's wait predicate)
//                        observes; stop_requested() is a cheap atomic read.
//   std::stop_callback — a resource reacts to cancellation WITHOUT polling
//                        (the demo's "server-style" task blocks on a cv that
//                        the callback wakes).
// ============================================================================
class worker_pool {
public:
    explicit worker_pool(std::size_t n) {
        for (std::size_t i = 0; i < n; ++i)
            workers_.emplace_back([this] { run(); });
    }

    worker_pool(const worker_pool&) = delete;
    worker_pool& operator=(const worker_pool&) = delete;

    ~worker_pool() { request_stop_and_join(); }

    // Accepts the task unless the pool is already stopping.
    bool submit(std::function<void()> task) {
        {
            std::lock_guard lock(mutex_);
            if (stop_source_.stop_requested()) return false;   // dropped, not queued
            tasks_.push_back(std::move(task));
        }
        cv_.notify_one();
        return true;
    }

    void request_stop_and_join() {
        stop_source_.request_stop();
        cv_.notify_all();
        for (auto& w : workers_)
            w.join();                       // (jthread's dtor would join too)
        workers_.clear();
    }

    // get_token() returns BY VALUE, so this must too: returning a reference
    // to the temporary triggers C4172 ("address of local or temporary") and
    // dangles the moment the call completes.
    std::stop_token stop_token() const noexcept {
        return stop_source_.get_token();
    }

private:
    void run() {
        const std::stop_token st = stop_source_.get_token();
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock lock(mutex_);
                // Wake only on a new task OR a stop request — this is what
                // makes shutdown prompt (no worker can sit parked in wait()).
                cv_.wait(lock, [this, &st] {
                    return st.stop_requested() || !tasks_.empty();
                });
                if (tasks_.empty()) return;   // stop requested AND queue drained
                task = std::move(tasks_.front());
                tasks_.pop_front();
            }
            task();
        }
    }

    std::vector<std::jthread> workers_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> tasks_;
    std::stop_source stop_source_;
};

// ============================================================================
// Message-passing pattern: release/acquire across threads WITHOUT a flag's
// "value" carrying any meaning beyond "the data is ready".
// ============================================================================
struct message {
    std::atomic<bool> ready{false};
    int payload[4]{};          // written by the sender, read by the receiver
};

// Sender (one thread): write payload, THEN publish.
inline void send_message(message& m, int a, int b, int c, int d) {
    m.payload[0] = a; m.payload[1] = b; m.payload[2] = c; m.payload[3] = d;
    m.ready.store(true, std::memory_order_release);   // publishes payload[]
}

// Receiver (another thread): wait for the publication, THEN read payload.
inline bool recv_message(const message& m, int (&out)[4]) {
    while (!m.ready.load(std::memory_order_acquire)) {   // orders in payload[]
        std::this_thread::yield();
    }
    for (int i = 0; i < 4; ++i) out[i] = m.payload[i];
    return true;
}

} // namespace conc
