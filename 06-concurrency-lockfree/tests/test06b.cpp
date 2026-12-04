// test06b — CTest target: spinlock (TTAS), seqlock, Treiber stack,
// scoped_lock deadlock prevention, bounded buffer with condvar predicates.
#include "sync/bounded_buffer.hpp"
#include "sync/deadlock.hpp"
#include "sync/seqlock.hpp"
#include "sync/spinlock.hpp"
#include "sync/treiber.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

using namespace conc;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}
} // namespace

int main() {
    // --- spinlock: exact total under contention -----------------------------
    {
        spinlock lk;
        check(lk.try_lock(), "try_lock acquires when free");
        check(!lk.try_lock(), "try_lock fails while held");
        lk.unlock();

        long long counter = 0;                     // plain: touched only under the lock
        constexpr int per_thread = 20000;
        std::jthread t1([&] {
            for (int i = 0; i < per_thread; ++i) {
                spinlock_guard g(lk);
                ++counter;
            }
        });
        std::jthread t2([&] {
            for (int i = 0; i < per_thread; ++i) {
                spinlock_guard g(lk);
                ++counter;
            }
        });
        t1.join();
        t2.join();
        check(counter == 2LL * per_thread, "spinlock: 2 threads x N increments = exact total");
    }

    // --- seqlock: zero torn reads across threads ----------------------------
    {
        seqlock<triple> sl;
        constexpr int updates = 3000;
        std::atomic<int> torn{0};
        std::atomic<bool> saw_final{false};
        std::jthread writer([&] {
            for (int i = 1; i <= updates; ++i)
                sl.write(triple{i, 2 * i, 3 * i});
        });
        std::jthread reader([&] {
            triple t;
            for (;;) {
                sl.read(t);
                if (t.b != 2 * t.a || t.c != 3 * t.a) ++torn;
                else if (t.a == updates) { saw_final.store(true); break; }
            }
        });
        writer.join();
        reader.join();
        check(torn.load() == 0, "seqlock: zero torn reads");
        check(saw_final.load(), "seqlock: final value observed");
    }

    // --- Treiber stack: every element exactly once --------------------------
    {
        constexpr int threads = 3;
        constexpr int per_thread = 1000;
        treiber_stack<int> stk;
        std::vector<std::vector<int>> popped(threads);
        std::vector<std::jthread> workers;
        workers.reserve(threads);
        for (int tid = 0; tid < threads; ++tid) {
            workers.emplace_back([&, tid] {
                std::vector<int> mine;
                for (int i = 0; i < per_thread; ++i)
                    stk.push(tid * per_thread + i);
                for (;;) {
                    int v = 0;
                    if (!stk.try_pop(v)) break;
                    mine.push_back(v);
                }
                popped[tid] = std::move(mine);
            });
        }
        for (auto& w : workers) w.join();

        std::vector<int> all;
        all.reserve((std::size_t)threads * per_thread);
        for (auto& p : popped)
            for (int v : p) all.push_back(v);
        std::sort(all.begin(), all.end());

        check(all.size() == (std::size_t)threads * per_thread,
              "Treiber: total popped == total pushed");
        bool each_exactly_once = true;
        for (std::size_t i = 0; i < all.size(); ++i)
            if (all[i] != (int)i) { each_exactly_once = false; break; }
        check(each_exactly_once, "Treiber: every element returned exactly once");
        check(stk.empty(), "Treiber: stack empty after drain");
    }

    // --- scoped_lock: reverse lock orders, no deadlock ----------------------
    {
        two_lock_counters counters;
        constexpr int iters = 10000;
        std::jthread a([&] {
            for (int i = 0; i < iters; ++i) counters.bump_from_left(1);
        });
        std::jthread b([&] {
            for (int i = 0; i < iters; ++i) counters.bump_from_right(1);
        });
        a.join();
        b.join();
        check(counters.sum.load() == 2LL * iters,
              "scoped_lock: reverse orders, exact sum (no deadlock)");
    }

    // --- bounded buffer: blocking producers + strict FIFO -------------------
    {
        constexpr int total = 2000;
        bounded_buffer<int, 4> buf;            // tiny capacity: push() MUST block
        std::jthread producer([&] {
            for (int i = 0; i < total; ++i) buf.push(i);
        });
        int got = 0;
        int mismatches = 0;
        while (got < total) {
            const int v = buf.pop();
            if (v != got) ++mismatches;
            ++got;
        }
        producer.join();
        check(mismatches == 0, "bounded_buffer: strict FIFO across threads");
        check(got == total, "bounded_buffer: all items delivered");

        bounded_buffer<int, 4> single;         // single-threaded size/contents check
        for (int i = 0; i < 4; ++i) single.push(i);
        check(single.size() == 4, "bounded_buffer: size() after filling to capacity");
        int v = -1;
        for (int i = 0; i < 4; ++i) { v = single.pop(); check(v == i, "bounded_buffer: pop order"); }
        check(single.size() == 0, "bounded_buffer: empty after drain");
    }

    if (failures == 0) { std::printf("test06b: OK (all checks passed)\n"); return EXIT_SUCCESS; }
    std::printf("test06b: %d check(s) FAILED\n", failures);
    return EXIT_FAILURE;
}