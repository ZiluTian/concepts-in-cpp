// test06 — CTest target: SPSC queue + jthread/stop_token pool.
#include "spsc/spsc.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace conc;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}
} // namespace

int main() {
    // --- SPSC: capacity + FIFO (single-threaded) ---------------------------
    {
        spsc_queue<int, 8> q;                     // 8 slots => 7 usable
        check(q.capacity() == 7, "capacity is N-1");
        int pushed = 0;
        while (q.try_push(pushed + 1)) ++pushed;   // pushed counts SUCCESSES
        check(pushed == 7, "ring fills to N-1");
        check(!q.try_push(100), "push into full ring fails");
        int v = 0, last = 0;
        for (int i = 0; i < 7; ++i) {
            check(q.try_pop(v), "pop succeeds while non-empty");
            check(v == i + 1, "FIFO order");
            last = v;
        }
        check(last == 7, "last item");
        check(!q.try_pop(v), "pop from empty ring fails");
    }

    // --- SPSC: index wrap (many full/empty cycles, single thread) ------------
    {
        spsc_queue<long long, 4> q;               // 3 usable
        long long pushed = 0, popped = 0, in_order = 0;
        for (long long i = 1; i <= 10000; ++i) {
            if (pushed - popped == 3) {          // full: make room first
                long long v;
                if (q.try_pop(v) && v == popped + 1) ++in_order;
                ++popped;
            }
            if (!q.try_push(i)) { check(false, "push should not fail with room"); break; }
            ++pushed;
        }
        long long v = 0;
        while (q.try_pop(v)) {
            if (v == popped + 1) ++in_order;
            ++popped;
        }
        check(popped == 10000, "all 10k items pushed and popped");
        check(in_order == 10000, "FIFO across 10k index wraps");
    }

    // --- SPSC: two threads ---------------------------------------------------
    {
        constexpr int total = 50000;
        spsc_queue<int, 512> q;
        std::atomic<bool> done{false};
        std::thread producer([&] {
            for (int i = 1; i <= total; ++i)
                while (!q.try_push(i)) { std::this_thread::yield(); }
            done.store(true);
        });
        int consumed = 0;
        int v = 0;
        long long sum = 0;
        while (consumed < total) {
            if (q.try_pop(v)) {
                if (v == consumed + 1) sum += v; else sum = -1;
                ++consumed;
            } else std::this_thread::yield();
        }
        producer.join();
        long long expected = (long long)total * (total + 1) / 2;
        check(done.load(), "producer finished");
        check(sum == expected, "two-thread transfer: complete and ordered");
    }

    // --- worker pool ----------------------------------------------------------
    {
        worker_pool pool(3);
        std::atomic<int> ran{0};
        for (int i = 0; i < 500; ++i)
            pool.submit([&] { ran.fetch_add(1, std::memory_order_relaxed); });
        pool.request_stop_and_join();
        check(ran.load() == 500, "all pre-stop tasks ran");
        std::atomic<int> late{0};
        check(!pool.submit([&] { late.fetch_add(1); }), "submit after stop rejected");
        check(late.load() == 0, "rejected task never ran");
    }
    {
        // cancellation observed via stop_callback; task finishes cleanly
        worker_pool pool(2);
        const std::stop_token st = pool.stop_token();
        std::mutex m;
        std::condition_variable cv;
        bool woken = false;
        std::atomic<bool> finished{false};
        std::stop_callback on_stop(st, [&] {
            std::lock_guard lock(m);
            woken = true;
            cv.notify_all();
        });
        pool.submit([&] {
            std::unique_lock lock(m);
            cv.wait(lock, [&] { return woken; });
            finished.store(true);
        });
        pool.request_stop_and_join();
        check(woken, "stop_callback fired");
        check(finished.load(), "blocked task completed after wake");
    }

    // --- message passing --------------------------------------------------------
    {
        message m;
        std::thread sender([&] { send_message(m, 1, 2, 3, 4); });
        int got[4] = {0, 0, 0, 0};
        recv_message(m, got);
        sender.join();
        check(got[0] == 1 && got[1] == 2 && got[2] == 3 && got[3] == 4,
              "release/acquire message transfer");
    }

    if (failures == 0) { std::printf("test06: OK (all checks passed)\n"); return EXIT_SUCCESS; }
    std::printf("test06: %d check(s) FAILED\n", failures);
    return EXIT_FAILURE;
}
