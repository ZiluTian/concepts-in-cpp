// seqlock.hpp — a sequence lock: one writer, many readers, readers NEVER
// block on the writer.
//
// Interview topics covered:
//  * the odd/even sequence protocol: the writer bumps the counter to ODD
//    before touching the payload and back to EVEN when done; a reader that
//    sees ODD (or a counter that changed between its two reads) retries.
//  * why readers can read a plain payload: the fences + the even/odd counter
//    make the snapshot consistent — the reader either sees a stable snapshot
//    or detects the write and retries. (A strict-C++ variant puts the
//    payload behind relaxed atomics; the protocol is identical.)
//  * seqlock vs mutex: readers pay retries instead of waiting — good when
//    reads dominate and writes are short.
//
// C++ standard notes:
//  - std::atomic<unsigned> counter + std::atomic_thread_fence on both sides.
//  - Exactly ONE writer may call write(); readers may call read() freely.
#pragma once

#include <atomic>
#include <utility>

namespace conc {

// Payload used by this chapter's seqlock demos/tests: three fields that a
// reader must observe as ONE consistent snapshot (never a mix of two writes).
struct triple {
    int a{};
    int b{};
    int c{};
};

template<class T>
class seqlock {
    std::atomic<unsigned> seq_{0};   // EVEN = stable, ODD = write in flight
    T payload_;                      // plain storage (see caveat above)

public:
    // Single writer only. Bumps the counter ODD, writes the payload, bumps
    // it back EVEN. The release fences stop the counter bumps from sliding
    // past the payload writes in either direction.
    void write(const T& v) {
        seq_.fetch_add(1, std::memory_order_relaxed);        // -> ODD: "writing"
        std::atomic_thread_fence(std::memory_order_release);
        payload_ = v;                                        // mutate the payload
        std::atomic_thread_fence(std::memory_order_release);
        seq_.fetch_add(1, std::memory_order_relaxed);        // -> EVEN: "done"
    }

    // Any number of readers. Retries internally while a write is in flight;
    // returns true only once a CONSISTENT snapshot has been copied out.
    bool read(T& out) const {
        for (;;) {
            const unsigned s1 = seq_.load(std::memory_order_acquire);
            if (s1 & 1u) continue;                    // ODD: write in flight -> retry
            const T snapshot = payload_;              // read the payload
            std::atomic_thread_fence(std::memory_order_acquire);
            const unsigned s2 = seq_.load(std::memory_order_relaxed);
            if (s1 == s2) {                          // counter unchanged -> stable
                out = std::move(snapshot);
                return true;
            }
            // s2 != s1: a write slipped in between — retry from scratch.
        }
    }
};

} // namespace conc