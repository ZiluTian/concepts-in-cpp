// test03 — CTest target for the coroutine scheduler.
// Every scenario is deterministic (FIFO ready queue + virtual clock), so the
// whole event loop's behavior is checked as an exact transcript.
#include "coro/coro.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <generator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}

std::vector<std::string> LOG;
void say(const std::string& s) { LOG.push_back(s); }

coro::task<void> A() { say("A-1"); co_await coro::yield(); say("A-2"); }
coro::task<void> B() { say("B-1"); co_await coro::yield(); say("B-2"); }

coro::task<void> T1() { co_await coro::sleep(std::chrono::milliseconds(10)); say("T1@10"); }
coro::task<void> T2() { co_await coro::sleep(std::chrono::milliseconds(5));  say("T2@5");  co_await coro::yield(); say("T2@5y"); }
coro::task<void> T0() { say("T0-now"); co_await coro::yield(); say("T0-later"); }

coro::task<int> compute(int v) { co_await coro::yield(); co_return v; }
coro::task<int> boom()         { throw std::runtime_error("boom"); }
coro::task<int> make_value(int x) { co_await coro::yield(); co_return x; }

// Runs inside the scheduler: S1, S2, S4, S5.
coro::task<void> root(coro::scheduler& s) {
    // S1 — FIFO interleaving
    {
        LOG.clear();
        coro::gather_group g(&s);
        g.spawn([] { return A(); });
        g.spawn([] { return B(); });
        co_await g;
    }
    check(LOG == (std::vector<std::string>{"A-1", "B-1", "A-2", "B-2"}), "S1 FIFO order");

    // S2 — virtual clock: ready queue drains first, then deadlines in order
    {
        LOG.clear();
        coro::gather_group g(&s);
        g.spawn([] { return T1(); });
        g.spawn([] { return T2(); });
        g.spawn([] { return T0(); });
        co_await g;
    }
    check(LOG == (std::vector<std::string>{"T0-now", "T0-later", "T2@5", "T2@5y", "T1@10"}), "S2 clock order");
    check(s.now().time_since_epoch() == std::chrono::milliseconds(10), "S2 virtual now == 10ms");

    // S4 — value + exception through co_await
    {
        int v = co_await make_value(7);
        check(v == 7, "S4 co_await value == 7");
        bool caught = false;
        try {
            co_await boom();
            check(false, "S4 exception not thrown");
        } catch (std::runtime_error const& e) {
            caught = true;
            check(std::string(e.what()) == "boom", "S4 exception message");
        }
        check(caught, "S4 caught");
    }

    // S5 — fire-and-forget spawn (no gather) still runs and completes
    {
        LOG.clear();
        s.spawn([]() -> coro::task<void> { say("fire"); co_return; }());
        s.spawn([]() -> coro::task<void> { say("free"); co_return; }());
        co_await coro::sleep(std::chrono::milliseconds(1)); // let them drain
        check(LOG == (std::vector<std::string>{"fire", "free"}), "S5 fire-and-forget");
    }
}

std::generator<int> fib() {
    int a = 0, b = 1;
    for (;;) { co_yield a; int next = a + b; a = b; b = next; }
}
} // namespace

int main() {
    coro::scheduler sched;

    // S3 — gather with one throwing child; the group's failure count.
    {
        std::vector<int> out;
        std::size_t fails = 0;
        auto gr = [&]() -> coro::task<void> {
            coro::gather_group g(&sched);
            g.spawn([&]() -> coro::task<void> { int v = co_await compute(1); out.push_back(v); co_return; });
            g.spawn([&]() -> coro::task<void> { int v = co_await compute(2); out.push_back(v); co_return; });
            g.spawn([&]() -> coro::task<void> { co_await boom(); co_return; });
            co_await g;
            fails = g.failures();
            co_return;
        }();
        sched.spawn(std::move(gr));
        sched.run_until_complete();
        check(out == (std::vector<int>{1, 2}), "S3 results == [1,2]");
        check(fails == 1, "S3 one failure counted");
    }

    // Main root with the in-scheduler scenarios.
    {
        auto root_task = root(sched);
        sched.spawn(std::move(root_task));
        sched.run_until_complete();
    }

    // Generator: lazy pull, no scheduler involved.
    {
        auto gen = fib();
        auto it = gen.begin();
        std::vector<int> vals;
        for (int i = 0; i < 6; ++i) { vals.push_back(*it); ++it; }
        check(vals == (std::vector<int>{0, 1, 1, 2, 3, 5}), "generator fib");
    }

    if (failures == 0) { std::printf("test03: OK (all checks passed)\n"); return EXIT_SUCCESS; }
    std::printf("test03: %d check(s) FAILED\n", failures);
    return EXIT_FAILURE;
}
