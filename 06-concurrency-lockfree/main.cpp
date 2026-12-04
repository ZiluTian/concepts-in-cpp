// demo06 — lock-free SPSC ring buffer + std::jthread / stop_token worker pool,
// plus the synchronization toolbelt: spinlock (TTAS), seqlock, Treiber stack,
// scoped_lock deadlock prevention, and condition_variable predicate waits.
#include "spsc/spsc.hpp"
#include "sync/bounded_buffer.hpp"
#include "sync/deadlock.hpp"
#include "sync/seqlock.hpp"
#include "sync/spinlock.hpp"
#include "sync/treiber.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <vector>

using namespace conc;

namespace {
[[noreturn]] void check_failed(const char* c) {
    std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c);
    std::exit(1);
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)
} // namespace

int main() {
    // ------------------------------------------------------------------
    // S1 — SPSC single-threaded pump: FIFO order across full/empty cycles.
    // ------------------------------------------------------------------
    {
        spsc_queue<int, 16> q;                    // 16 slots => 15 usable
        DEMO_CHECK(q.capacity() == 15);

        // Fill to capacity: 15 push, 16th must fail.
        int pushed = 0;
        while (q.try_push(pushed + 1)) ++pushed;   // pushed counts SUCCESSES
        DEMO_CHECK(pushed == 15);
        DEMO_CHECK(!q.try_push(9999));            // full: no 16th item

        // Drain, verifying strict FIFO.
        int v = 0;
        for (int i = 0; i < 15; ++i) {
            DEMO_CHECK(q.try_pop(v));
            DEMO_CHECK(v == i + 1);
        }
        DEMO_CHECK(!q.try_pop(v));                // empty
        std::cout << "S1: 16-slot ring: capacity " << q.capacity()
                  << " (N-1); push-15 OK, 16th rejected; drain in FIFO order\n";
    }

    // ------------------------------------------------------------------
    // S2 — real producer/consumer threads over the SPSC queue: 100k items,
    // zero loss, zero reordering.
    // ------------------------------------------------------------------
    {
        constexpr int total = 100000;
        spsc_queue<int, 1024> q;
        std::atomic<bool> producer_done{false};
        long long sum = 0;

        std::thread producer([&] {
            for (int i = 1; i <= total; ++i) {
                while (!q.try_push(i)) { std::this_thread::yield(); }
            }
            producer_done.store(true, std::memory_order_release);
        });

        int consumed = 0;
        long long expected_sum = 0;
        int v = 0;
        while (consumed < total) {
            if (q.try_pop(v)) {
                DEMO_CHECK(v == consumed + 1);    // strict order, per-item
                sum += v;
                ++consumed;
            } else {
                std::this_thread::yield();
            }
        }
        producer.join();

        for (int i = 1; i <= total; ++i) expected_sum += i;
        std::cout << "S2: " << total << " items across threads: all present, "
                  << "in order, sum = " << sum << " (expected " << expected_sum << ")\n";
        DEMO_CHECK(producer_done.load());
        DEMO_CHECK(sum == expected_sum);
    }

    // ------------------------------------------------------------------
    // S3 — jthread worker pool: work, draining shutdown, stop_callback.
    // ------------------------------------------------------------------
    {
        // (a) 1000 fast tasks all run before shutdown.
        {
            worker_pool pool(4);
            std::atomic<int> done{0};
            for (int i = 0; i < 1000; ++i)
                pool.submit([&] { done.fetch_add(1, std::memory_order_relaxed); });
            pool.request_stop_and_join();
            DEMO_CHECK(done.load() == 1000);
            // (b) after shutdown, submit is rejected — deterministically not run.
            std::atomic<int> late{0};
            DEMO_CHECK(!pool.submit([&] { late.fetch_add(1); }));
            DEMO_CHECK(late.load() == 0);
            std::cout << "S3a: pool(4) ran all 1000 tasks; submit-after-stop rejected\n";
        }

        // (b) a "server-style" task observes cancellation via stop_callback:
        //     it blocks until the pool requests stop, then exits cleanly.
        {
            worker_pool pool(2);
            const std::stop_token st = pool.stop_token();
            std::mutex m;
            std::condition_variable cv;
            bool woken = false;
            std::atomic<bool> finished{false};

            std::stop_callback on_stop(st, [&] {          // reacts WITHOUT polling
                std::lock_guard lock(m);
                woken = true;
                cv.notify_all();
            });
            pool.submit([&] {
                std::unique_lock lock(m);
                cv.wait(lock, [&] { return woken; });
                finished.store(true);              // task body ran to the end
            });
            pool.request_stop_and_join();          // fires the callback, joins
            DEMO_CHECK(woken && finished.load());
            std::cout << "S3b: stop_callback woke the blocked task; it finished cleanly\n";
        }
    }

    // ------------------------------------------------------------------
    // S4 — the message-passing pattern: release publishes, acquire orders.
    // ------------------------------------------------------------------
    {
        message m;
        std::thread sender([&] {
            send_message(m, 11, 22, 33, 44);
        });
        int got[4] = {0, 0, 0, 0};
        recv_message(m, got);
        sender.join();
        DEMO_CHECK(got[0] == 11 && got[1] == 22 && got[2] == 33 && got[3] == 44);
        std::cout << "S4: message {11,22,33,44} transferred; release-store "
                  << "published, acquire-load ordered\n";
    }

    // ------------------------------------------------------------------
    // S5 — spinlock (test-and-test-and-set): two jthreads increment a
    // shared counter under a spinlock; the total must come out exact.
    // ------------------------------------------------------------------
    {
        spinlock lk;
        long long counter = 0;                  // plain: touched only under the lock
        constexpr int per_thread = 50000;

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
        DEMO_CHECK(counter == 2LL * per_thread);
        std::cout << "S5: spinlock (TTAS + pause): 2 threads x " << per_thread
                  << " locked increments -> counter = " << counter << " (exact)\n";
    }

    // ------------------------------------------------------------------
    // S6 — seqlock: a publisher writes triples; a reader collects them and
    // asserts no torn read ever passes the invariant b == 2a, c == 3a.
    // ------------------------------------------------------------------
    {
        seqlock<triple> sl;
        constexpr int updates = 20000;
        std::atomic<int> torn_reads{0};
        std::atomic<long long> consistent{0};
        std::atomic<bool> saw_final{false};

        std::jthread writer([&] {
            for (int i = 1; i <= updates; ++i)
                sl.write(triple{i, 2 * i, 3 * i});
        });
        std::jthread reader([&] {
            triple t;
            for (;;) {
                sl.read(t);                              // returns only consistent snapshots
                if (t.b != 2 * t.a || t.c != 3 * t.a)
                    ++torn_reads;                        // a mix of two writes: protocol broke
                else if (t.a == updates) {
                    saw_final.store(true);
                    break;
                } else {
                    ++consistent;
                }
            }
        });
        writer.join();
        reader.join();
        DEMO_CHECK(torn_reads.load() == 0);
        DEMO_CHECK(saw_final.load());
        std::cout << "S6: seqlock: " << consistent.load()
                  << " consistent triples observed, " << torn_reads.load()
                  << " torn reads, final value observed\n";
    }

    // ------------------------------------------------------------------
    // S7 — lock-free Treiber stack: 4 threads push/pop; every element must
    // come back exactly once (and the stack must end up empty).
    // ------------------------------------------------------------------
    {
        constexpr int threads = 4;
        constexpr int per_thread = 2500;
        treiber_stack<int> stk;
        std::vector<std::vector<int>> popped(threads);
        std::vector<std::jthread> workers;
        workers.reserve(threads);

        for (int tid = 0; tid < threads; ++tid) {
            workers.emplace_back([&, tid] {
                std::vector<int> mine;
                for (int i = 0; i < per_thread; ++i)
                    stk.push(tid * per_thread + i);      // unique values: tid*2500 + i
                for (;;) {
                    int v = 0;
                    if (!stk.try_pop(v)) break;          // drain what is there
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

        DEMO_CHECK(all.size() == (std::size_t)threads * per_thread);
        bool each_exactly_once = true;
        for (std::size_t i = 0; i < all.size(); ++i)
            if (all[i] != (int)i) { each_exactly_once = false; break; }
        DEMO_CHECK(each_exactly_once);
        DEMO_CHECK(stk.empty());

        std::cout << "S7: Treiber stack: " << all.size() << " pushes/pops across "
                  << threads << " threads: every element returned exactly once\n";
    }

    // ------------------------------------------------------------------
    // S8 — deadlock prevention: two jthreads take the SAME two mutexes in
    // REVERSE order via std::scoped_lock — deadlock-free by construction.
    // ------------------------------------------------------------------
    {
        two_lock_counters counters;
        constexpr int iters = 20000;

        std::jthread left([&] {
            for (int i = 0; i < iters; ++i) counters.bump_from_left(1);
        });
        std::jthread right([&] {
            for (int i = 0; i < iters; ++i) counters.bump_from_right(1);
        });
        left.join();
        right.join();
        DEMO_CHECK(counters.sum.load() == 2LL * iters);
        std::cout << "S8: scoped_lock, two threads in REVERSE lock order: sum = "
                  << counters.sum.load() << " (exact, no deadlock)\n";
    }

    // ------------------------------------------------------------------
    // S9 — condition_variable with predicate: a bounded buffer; the
    // consumer's wait re-checks its predicate on every wake.
    // ------------------------------------------------------------------
    {
        constexpr int total = 5000;
        bounded_buffer<int, 64> buf;
        std::jthread producer([&] {
            for (int i = 0; i < total; ++i) buf.push(i);
        });
        int got = 0;
        while (got < total) {
            const int v = buf.pop();
            DEMO_CHECK(v == got);                       // strict FIFO, per item
            ++got;
        }
        producer.join();
        DEMO_CHECK(got == total);
        std::cout << "S9: bounded_buffer<64>: " << total << " items pushed/popped "
                  << "across threads: strict FIFO, predicate waits never lost a wakeup\n";
    }

    std::cout << "demo06: all in-demo checks passed\n";
    return 0;
}
