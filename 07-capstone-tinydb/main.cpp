// demo07 — capstone: tinydb.
// One small table, every modern-C++ front door: expected, mdspan,
// span/ranges, std::generator, std::format, and a jthread bulk-import
// path over an SPSC op queue.
#include "tinydb/tinydb.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <ranges>
#include <vector>

using namespace tdb;

namespace {
[[noreturn]] void check_failed(const char* c) {
    std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c);
    std::exit(1);
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)

// set() returns expected<void, err>, and MSVC marks std::expected
// [[nodiscard]] — so even the demo's "cannot fail" setup calls must USE
// the result. This helper turns that into an explicit, always-active check.
void set_expect_ok(table& t, std::size_t r, std::size_t c, int v) {
    DEMO_CHECK(t.set(r, c, v).has_value());
}
} // namespace

int main() {
    // ------------------------------------------------------------------
    // S1 — expected access: success, not_found, out_of_range.
    // ------------------------------------------------------------------
    {
        table t;
        auto ok = t.set(0, 1, 42);
        DEMO_CHECK(ok.has_value());               // void expected: success
        auto g = t.get(0, 1);
        DEMO_CHECK(g.has_value() && g.value() == 42);
        DEMO_CHECK(!t.get(3, 0).has_value() && t.get(3, 0).error() == err::not_found);
        DEMO_CHECK(t.get(ROWS, 0).error() == err::out_of_range);
        DEMO_CHECK(t.get(0, COLS).error() == err::out_of_range);
        std::cout << "S1: set/get: (0,1)=42; unset row -> not_found; "
                  << "(ROWS,0)/(0,COLS) -> out_of_range\n";
    }

    // ------------------------------------------------------------------
    // S2 — parse_row: from_chars under the hood, exactly COLS fields.
    // ------------------------------------------------------------------
    {
        table t;
        DEMO_CHECK(t.parse_row(5, "10, 20, 30, -40").has_value());
        DEMO_CHECK(t.get(5, 0).value() == 10);
        DEMO_CHECK(t.get(5, 3).value() == -40);
        DEMO_CHECK(t.parse_row(6, "1, 2, 3").error() == err::parse_error);     // too few
        DEMO_CHECK(t.parse_row(6, "1, 2, 3, 4, 5").error() == err::parse_error); // too many
        DEMO_CHECK(t.parse_row(6, "1, 2, x, 4").error() == err::parse_error);   // junk
        DEMO_CHECK(t.parse_row(6, "1,2,3,4 tail").error() == err::parse_error); // trailing
        DEMO_CHECK(t.parse_row(ROWS, "1,2,3,4").error() == err::out_of_range);
        std::cout << "S2: parse_row(5, \"10, 20, 30, -40\") ok; too few / too many / "
                  << "junk / trailing all -> parse_error\n";
    }

    // ------------------------------------------------------------------
    // S3 — ranges front door: column spans + pipelines.
    // ------------------------------------------------------------------
    {
        table t;
        set_expect_ok(t, 0, 0, 1);  set_expect_ok(t, 0, 1, 2);  set_expect_ok(t, 0, 2, 3);  set_expect_ok(t, 0, 3, 4);
        set_expect_ok(t, 1, 0, 50); set_expect_ok(t, 1, 1, 60); set_expect_ok(t, 1, 2, 70); set_expect_ok(t, 1, 3, 80);
        set_expect_ok(t, 2, 0, 5);  set_expect_ok(t, 2, 1, 6);  set_expect_ok(t, 2, 2, 7);  set_expect_ok(t, 2, 3, 8);

        // column(0) is a CONTIGUOUS span (column-major storage):
        auto col0 = t.column(0);
        long count_gt40 = 0;
        for (int v : std::views::filter(col0, [](int x) { return x > 40; })) {
            DEMO_CHECK(v > 40);          // the filter's contract, checked at runtime
            ++count_gt40;
        }
        DEMO_CHECK(count_gt40 == 1);              // only the 50

        // transform + a manual reduce (std::ranges::reduce is not in this
        // MSVC — rolling your own is the documented fallback):
        long twice_col1 = 0;
        for (int v : std::views::transform(t.column(1), [](int x) { return 2 * x; }))
            twice_col1 += v;
        DEMO_CHECK(twice_col1 == 2 * (2 + 60 + 6));   // unset rows contribute 0
        std::cout << "S3: ranges: column(0) has " << count_gt40 << " value > 40; "
                  << "sum(2 * column(1)) = " << twice_col1 << "\n";
    }

    // ------------------------------------------------------------------
    // S4 — generator front door: lazy row streaming + early exit.
    // ------------------------------------------------------------------
    {
        table t;
        set_expect_ok(t, 2, 0, 200); set_expect_ok(t, 5, 0, 500); set_expect_ok(t, 9, 0, 900);
        DEMO_CHECK(t.valid_rows() == 3);

        std::vector<std::size_t> seen;
        for (auto rv : t.rows()) {                 // valid rows, in order
            seen.push_back(rv.r);
            if (seen.size() == 3) break;           // early exit: no work after
        }
        DEMO_CHECK(seen.size() == 3);
        DEMO_CHECK(seen[0] == 2 && seen[1] == 5 && seen[2] == 9);
        const auto first = *t.rows().begin();       // begin() resumes to the 1st yield
        DEMO_CHECK(first[0] == 200);                // spot-check the value

        // Laziness, made explicit: the body only runs as far as consumed.
        int body_executed = 0;
        auto lazy = [&]() -> std::generator<int> {
            for (int i = 0; i < 10; ++i) { ++body_executed; co_yield i; }
        };
        auto g = lazy();
        auto it = g.begin();                        // resumes to i=0 (body: 1)
        ++it;                                       // i=1  (body: 2)
        ++it;                                       // i=2  (body: 3)
        DEMO_CHECK(body_executed == 3);             // NOT 10
        std::cout << "S4: generator: rows {2,5,9} streamed; hand-rolled generator "
                  << "ran its body " << body_executed << "/10 times (lazy)\n";
    }

    // ------------------------------------------------------------------
    // S5 — format front door: aligned rendering.
    // ------------------------------------------------------------------
    {
        table t;
        set_expect_ok(t, 0, 0, 1); set_expect_ok(t, 0, 1, 2); set_expect_ok(t, 0, 2, 3); set_expect_ok(t, 0, 3, 4);
        set_expect_ok(t, 3, 0, 10); set_expect_ok(t, 3, 1, 20); set_expect_ok(t, 3, 2, 30); set_expect_ok(t, 3, 3, 40);
        std::string s = format_table(t);
        std::cout << "S5: formatted table:\n" << s;
        long lines = 0;
        for (char ch : s) lines += (ch == '\n');
        DEMO_CHECK(lines == t.valid_rows() + 1);   // header + one line/row
        DEMO_CHECK(s.find("v0") != std::string::npos &&
                   s.find("v3") != std::string::npos);
        // each cell is {:>8} right-aligned: "      10      20      30      40"
        DEMO_CHECK(s.find("10      20      30      40") != std::string::npos);
    }

    // ------------------------------------------------------------------
    // S6 — concurrency front door: bulk import on a jthread via SPSC.
    // ------------------------------------------------------------------
    {
        constexpr int NOPS = 1000;
        table store;
        op_queue<128> q;
        std::atomic<bool> all_pushed{false};
        std::atomic<long> bad_sets{0};

        std::jthread writer = std::jthread([&] {
            op o;
            for (;;) {
                if (q.try_pop(o)) {
                    if (!store.set(o.r, o.c, o.v).has_value()) ++bad_sets;
                } else if (all_pushed.load(std::memory_order_acquire)) {
                    break;                          // queue drained, all in
                } else {
                    std::this_thread::yield();
                }
            }
        });

        for (int i = 0; i < NOPS; ++i) {
            const op o{static_cast<std::size_t>(i % ROWS),
                       static_cast<std::size_t>(i % COLS), i};
            while (!q.try_push(o)) std::this_thread::yield();
        }
        all_pushed.store(true, std::memory_order_release);
        writer.join();

        // The last write to each cell wins: recompute that and verify.
        bool all_ok = true;
        for (std::size_t r = 0; r < ROWS; ++r) {
            for (std::size_t c = 0; c < COLS; ++c) {
                int expect = 0;
                for (int i = 0; i < NOPS; ++i)
                    if (i % ROWS == (int)r && i % COLS == (int)c) expect = i;
                auto g = store.get(r, c);
                if (!g.has_value() || g.value() != expect) all_ok = false;
            }
        }
        DEMO_CHECK(all_ok);
        DEMO_CHECK(bad_sets.load() == 0);          // every set() succeeded
        DEMO_CHECK(store.valid_rows() == ROWS);    // every row was touched
        std::cout << "S6: " << NOPS << " ops imported by a jthread over the SPSC "
                  << "queue; every cell holds its last value\n";
    }

    std::cout << "demo07: all in-demo checks passed\n";
    return 0;
}
