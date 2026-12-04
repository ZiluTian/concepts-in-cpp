// test07 — CTest target: tinydb capstone.
#include "tinydb/tinydb.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ranges>
#include <string>
#include <thread>
#include <vector>

using namespace tdb;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}
// expected is [[nodiscard]]: setup sets must use the result.
void set_ok(table& t, std::size_t r, std::size_t c, int v) {
    check(t.set(r, c, v).has_value(), "setup set() succeeded");
}
} // namespace

int main() {
    // --- expected access ----------------------------------------------------
    {
        table t;
        check(t.set(0, 1, 42).has_value(), "set success (void expected)");
        auto g = t.get(0, 1);
        check(g.has_value() && g.value() == 42, "get success");
        check(t.get(3, 0).error() == err::not_found, "unset row -> not_found");
        check(t.get(ROWS, 0).error() == err::out_of_range, "row OOB");
        check(t.get(0, COLS).error() == err::out_of_range, "col OOB");
        check(t.set(ROWS, 0, 1).error() == err::out_of_range, "set row OOB");
    }

    // --- parse_row ------------------------------------------------------------
    {
        table t;
        check(t.parse_row(0, "1,2,3,4").has_value(), "parse 4 fields");
        check(t.get(0, 0).value() == 1 && t.get(0, 3).value() == 4, "parsed values");
        check(t.parse_row(1, " 10, 20 , 30, -40").has_value(), "spaces ok");
        check(t.get(1, 3).value() == -40, "negative parsed");
        check(t.parse_row(2, "1,2,3").error() == err::parse_error, "too few");
        check(t.parse_row(2, "1,2,3,4,5").error() == err::parse_error, "too many");
        check(t.parse_row(2, "1,2,x,4").error() == err::parse_error, "junk field");
        check(t.parse_row(2, "1,2,3,4 junk").error() == err::parse_error, "trailing text");
        check(t.parse_row(2, "").error() == err::parse_error, "empty record");
        check(t.parse_row(ROWS, "1,2,3,4").error() == err::out_of_range, "row OOB");
    }

    // --- ranges pipelines -------------------------------------------------------
    {
        table t;
        set_ok(t, 0, 0, 1); set_ok(t, 0, 1, 2);
        set_ok(t, 1, 0, 50); set_ok(t, 1, 1, 60);
        set_ok(t, 2, 0, 5); set_ok(t, 2, 1, 6);
        auto col0 = t.column(0);
        long n = 0;
        for (int v : std::views::filter(col0, [](int x) { return x > 40; })) {
            check(v > 40, "filter contract");
            ++n;
        }
        check(n == 1, "filter pipeline counts 1");
        long s = 0;
        for (int v : std::views::transform(t.column(1), [](int x) { return x * 3; })) s += v;
        check(s == 3 * (2 + 60 + 6), "transform + reduce");
    }

    // --- generator streaming + laziness ------------------------------------------
    {
        table t;
        set_ok(t, 2, 0, 200); set_ok(t, 5, 0, 500); set_ok(t, 9, 0, 900);
        check(t.valid_rows() == 3, "valid row count");
        std::vector<std::size_t> idx;
        std::vector<int> vals;
        for (auto rv : t.rows()) { idx.push_back(rv.r); vals.push_back(rv[0]); }
        check(idx.size() == 3 && idx[0] == 2 && idx[1] == 5 && idx[2] == 9, "row order");
        check(vals[0] == 200 && vals[1] == 500 && vals[2] == 900, "row values");

        int body = 0;
        auto lazy = [&]() -> std::generator<int> {
            for (int i = 0; i < 10; ++i) { ++body; co_yield i; }
        };
        auto g = lazy();
        auto it = g.begin();   // i=0
        ++it;                  // i=1
        ++it;                  // i=2
        check(body == 3, "generator is lazy (3 of 10)");
    }

    // --- format -------------------------------------------------------------------
    {
        table t;
        set_ok(t, 0, 0, 1); set_ok(t, 0, 1, 2); set_ok(t, 0, 2, 3); set_ok(t, 0, 3, 4);
        set_ok(t, 3, 0, 10); set_ok(t, 3, 1, 20); set_ok(t, 3, 2, 30); set_ok(t, 3, 3, 40);
        std::string s = format_table(t);
        long lines = 0;
        for (char ch : s) lines += (ch == '\n');
        check(lines == t.valid_rows() + 1, "header + one line per row");
        check(s.find("v0") != std::string::npos, "header has v0");
        check(s.find("10      20      30      40") != std::string::npos, "row rendered");
    }

    // --- concurrent bulk import (SPSC + jthread) ------------------------------------
    {
        constexpr int NOPS = 500;
        table store;
        op_queue<128> q;
        std::atomic<bool> all_pushed{false};
        std::atomic<long> bad_sets{0};
        std::jthread writer = std::jthread([&] {
            op o;
            for (;;) {
                if (q.try_pop(o)) {
                    if (!store.set(o.r, o.c, o.v).has_value()) ++bad_sets;
                } else if (all_pushed.load(std::memory_order_acquire)) break;
                else std::this_thread::yield();
            }
        });
        for (int i = 0; i < NOPS; ++i) {
            const op o{static_cast<std::size_t>(i % ROWS),
                       static_cast<std::size_t>(i % COLS), i};
            while (!q.try_push(o)) std::this_thread::yield();
        }
        all_pushed.store(true, std::memory_order_release);
        writer.join();
        bool all_ok = true;
        for (std::size_t r = 0; r < ROWS; ++r)
            for (std::size_t c = 0; c < COLS; ++c) {
                int expect = 0;
                for (int i = 0; i < NOPS; ++i)
                    if (i % ROWS == (int)r && i % COLS == (int)c) expect = i;
                auto g = store.get(r, c);
                if (!g.has_value() || g.value() != expect) all_ok = false;
            }
        check(bad_sets.load() == 0, "no failed sets");
        check(all_ok, "all concurrent writes applied, last-writer-wins");
        check(store.valid_rows() == ROWS, "every row touched");
    }

    if (failures == 0) { std::printf("test07: OK (all checks passed)\n"); return EXIT_SUCCESS; }
    std::printf("test07: %d check(s) FAILED\n", failures);
    return EXIT_FAILURE;
}
