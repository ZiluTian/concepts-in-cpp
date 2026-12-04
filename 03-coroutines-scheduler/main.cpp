// demo03 — a single-threaded coroutine scheduler in action.
//
// Demonstrates: lazy task<T> (promise_type, initial/final_suspend,
// from_promise), a ready-queue event loop with a VIRTUAL clock, yield(),
// sleep(), structured concurrency (gather_group), exception propagation
// through co_await, move-only futures, std::move_only_function (C++23),
// and the pull-based twin of a task: std::generator (C++23).
#include "coro/coro.hpp"

#include <generator>
#include <iostream>
#include <vector>
#include <string>
#include <stdexcept>
#include <cstdio>
#include <cstdlib>

namespace {
[[noreturn]] void check_failed(const char* c) {
    std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c);
    std::exit(1);
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)

std::vector<std::string> LOG;
void say(const std::string& s) { std::cout << "  " << s << "\n"; LOG.push_back(s); }
} // namespace

// ---- scenario 1: FIFO interleaving through yield() -------------------------
coro::task<void> A() { say("A-1"); co_await coro::yield(); say("A-2"); }
coro::task<void> B() { say("B-1"); co_await coro::yield(); say("B-2"); }

// ---- scenario 2: virtual-clock sleep ----------------------------------------
coro::task<void> T1() { co_await coro::sleep(std::chrono::milliseconds(10)); say("T1@10"); }
coro::task<void> T2() { co_await coro::sleep(std::chrono::milliseconds(5));  say("T2@5");  co_await coro::yield(); say("T2@5y"); }
coro::task<void> T0() { say("T0-now"); co_await coro::yield(); say("T0-later"); }

// ---- scenario 3: gather (structured concurrency) + exception path ----------
coro::task<int> compute(int v) { co_await coro::yield(); co_return v; }  // C++26: co_return, not return
coro::task<int> boom()         { throw std::runtime_error("boom"); }

coro::task<void> gather_demo(coro::scheduler& s, std::vector<int>& out, std::size_t& failures) {
    coro::gather_group g(&s);
    g.spawn([&]() -> coro::task<void> { int v = co_await compute(1); out.push_back(v); co_return; });
    g.spawn([&]() -> coro::task<void> { int v = co_await compute(2); out.push_back(v); co_return; });
    g.spawn([&]() -> coro::task<void> { co_await boom(); co_return; });   // throws -> counted
    co_await g;                                                          // wait for ALL three
    failures = g.failures();                                             // report back
}

// ---- scenario 4: co_await a task with a value / with an exception ----------
coro::task<int> make_value(int x) { co_await coro::yield(); co_return x; }

coro::task<void> root(coro::scheduler& s) {
    // S1: spawn order is FIFO, so the two tasks interleave A-1 B-1 A-2 B-2.
    {
        LOG.clear();
        coro::gather_group g(&s);
        g.spawn([] { return A(); });
        g.spawn([] { return B(); });
        co_await g;
    }
    DEMO_CHECK(LOG == (std::vector<std::string>{"A-1", "B-1", "A-2", "B-2"}));
    std::cout << "S1: FIFO interleaving OK\n";

    // S2: the ready queue drains before the virtual clock advances;
    // T2's shorter deadline fires first.
    {
        LOG.clear();
        coro::gather_group g(&s);
        g.spawn([] { return T1(); });
        g.spawn([] { return T2(); });
        g.spawn([] { return T0(); });
        co_await g;
    }
    DEMO_CHECK(LOG == (std::vector<std::string>{"T0-now", "T0-later", "T2@5", "T2@5y", "T1@10"}));
    DEMO_CHECK(s.now().time_since_epoch() == std::chrono::milliseconds(10));
    std::cout << "S2: virtual-clock scheduling OK (now = "
              << std::chrono::duration_cast<std::chrono::milliseconds>(s.now().time_since_epoch()).count()
              << "ms virtual)\n";

    // S3: three children, one throws; the group reports success + failures.
    {
        std::vector<int> out;
        std::size_t failures = 0;
        co_await gather_demo(s, out, failures);
        DEMO_CHECK(out == (std::vector<int>{1, 2}));
        DEMO_CHECK(failures == 1);
    }
    std::cout << "S3: gather + exception counting OK\n";

    // S4: co_await a task with a value, then one that throws.
    int v = co_await make_value(7);
    DEMO_CHECK(v == 7);
    bool caught = false;
    try {
        co_await boom();
        DEMO_CHECK(false); // must not reach
    } catch (std::runtime_error const& e) {
        caught = true;
        DEMO_CHECK(std::string(e.what()) == "boom");
    }
    DEMO_CHECK(caught);
    std::cout << "S4: value + exception through co_await OK\n";
}

// ---- scenario 5: std::generator — the PULL-based lazy twin ------------------
std::generator<int> fib() {
    int a = 0, b = 1;
    for (;;) { co_yield a; int next = a + b; a = b; b = next; }
}

int produced = 0;
std::generator<int> counted() {
    ++produced; co_yield 1;
    ++produced; co_yield 2;
    ++produced; co_yield 3;
}

int main() {
    // 1-4: run the scheduler-driven scenarios.
    coro::scheduler sched;
    auto r = root(sched);            // fresh LAZY task: nothing has run yet
    sched.spawn(std::move(r));
    sched.run_until_complete();

    // 5: generators need no scheduler — they are pulled, not pushed.
    std::vector<int> vals;
    {
        auto gen = fib();
        auto it = gen.begin();
        for (int i = 0; i < 6; ++i) { vals.push_back(*it); ++it; }
    }
    DEMO_CHECK(vals == (std::vector<int>{0, 1, 1, 2, 3, 5}));
    std::cout << "S5: std::generator fib = " << vals[0];
    for (int i = 1; i < (int)vals.size(); ++i) std::cout << " " << vals[i];
    std::cout << "  (lazy pull)\n";

    // Laziness proof for generators: the body runs only when pulled.
    produced = 0;
    {
        auto g2 = counted();
        DEMO_CHECK(produced == 0);   // constructing the generator runs no body
        auto it = g2.begin();
        DEMO_CHECK(produced == 1);   // first resume ran up to the first co_yield
        (void)*it; ++it;
        DEMO_CHECK(produced == 2);
    }
    DEMO_CHECK(produced == 2);       // destroying the generator stops it (no leak)
    std::cout << "S6: generator laziness + cleanup OK\n";

    std::cout << "demo03: all in-demo checks passed\n";
    return 0;
}
