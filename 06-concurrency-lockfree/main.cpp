// demo06 — lock-free SPSC ring buffer + std::jthread / stop_token worker pool.
#include "spsc/spsc.hpp"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <thread>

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

    std::cout << "demo06: all in-demo checks passed\n";
    return 0;
}
