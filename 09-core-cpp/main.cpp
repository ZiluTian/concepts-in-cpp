// demo09 — Core C++: the language rules, the object model, and what the
// standard library does underneath. One scenario (S1..S11) per README section.
//
// Every claim is checked with DEMO_CHECK — a real runtime check, NOT assert,
// so it survives Release builds (which define NDEBUG and compile assert out).
// A failing check prints the condition and exits 1.
#include "core/core.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

using namespace core;

namespace {
[[noreturn]] void check_failed(const char* c) {
    std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c);
    std::exit(1);
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)

// ---------------------------------------------------------------------------
// A counting global allocator (demo09/test09 only): every operator new goes
// through here, so §9.10's small-string demo can SEE whether std::string
// touched the heap. Teaching code: intentionally minimal (a production
// replacement should also throw std::bad_alloc on failure). Each executable
// here is a single translation unit, so one definition per program is fine.
// ---------------------------------------------------------------------------
long g_alloc_count = 0;
bool g_count_allocs = false;
} // namespace

void* operator new(std::size_t size) {
    if (g_count_allocs) ++g_alloc_count;
    return std::malloc(size == 0 ? 1 : size);
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

int main() {
    // ------------------------------------------------------------------
    // S1 (§9.1) — construction & destruction order: base first, then members
    // in DECLARATION order (the init-list below says the opposite!), then the
    // ctor body. Destruction is the exact reverse.
    // ------------------------------------------------------------------
    construction_order_log().clear();
    {
        order_probe probe;   // init-list: second(...), first(...)
    }                        // <- scope exit: destructors run, reverse order
    const std::vector<std::string>& log = construction_order_log();
    // (extra parens: the braced list's commas must not split the macro argument)
    DEMO_CHECK((log == std::vector<std::string>{
        "base ctor", "member first", "member second", "derived ctor body",
        "~derived dtor body", "~member second", "~member first", "~base dtor"}));
    for (const std::string& line : log) std::cout << "  " << line << "\n";
    std::cout << "S1: bases -> members (DECLARATION order) -> body; reverse on destruction\n";

    // ------------------------------------------------------------------
    // S2 (§9.2) — copy elision: a returned temporary is elided GUARANTEED
    // (0 moves); `return std::move(local)` forces a move (never do it);
    // NRVO on a named local is allowed, not guaranteed (move <= 1).
    // ------------------------------------------------------------------
    counted_value::reset_counts();
    {
        counted_value a = make_returned_temporary(7);
        DEMO_CHECK(a.payload == 7);
        DEMO_CHECK(counted_value::ctor_calls == 1);
        DEMO_CHECK(counted_value::copy_calls == 0);
        DEMO_CHECK(counted_value::move_calls == 0);   // <- guaranteed elision
    }
    counted_value::reset_counts();
    {
        counted_value c = force_move_on_return(counted_value{5});
        DEMO_CHECK(c.payload == 5);
        DEMO_CHECK(counted_value::move_calls == 1);   // <- the anti-pattern, measured
        DEMO_CHECK(counted_value::copy_calls == 0);
    }
    counted_value::reset_counts();
    {
        counted_value b = make_named_local(3);
        DEMO_CHECK(b.payload == 3);
        DEMO_CHECK(counted_value::move_calls <= 1);   // NRVO: may or may not happen
    }
    std::cout << "S2: returned temporary = 0 moves (guaranteed); "
              << "`return std::move(local)` = 1 move (never do it); NRVO <= 1\n";

    // ------------------------------------------------------------------
    // S3 (§9.3) — vector only MOVES on reallocation if the move ctor is
    // noexcept. HOW MANY moves happen while growing is implementation-
    // defined (MSVC grows ~1.5x, libstdc++/libc++ 2x), so reserve() pins
    // the reallocation point and the counts become exact: good_move
    // (noexcept) -> moved; bad_move (throwing) -> copied.
    // move_if_noexcept follows the same rule.
    // ------------------------------------------------------------------
    good_move::reset_counts();
    {
        std::vector<good_move> gv;
        gv.reserve(4);
        for (int i = 0; i < 4; ++i) gv.emplace_back(i);   // fits: built in place
        DEMO_CHECK(good_move::move_calls == 0);           // no reallocation yet
        gv.reserve(8);                                    // <- the reallocation
        DEMO_CHECK(good_move::move_calls == 4);           // all 4 MOVED (noexcept)
        DEMO_CHECK(gv[3].value == 3);                     // contents intact
    }
    bad_move::reset_counts();
    {
        std::vector<bad_move> bv;
        bv.reserve(4);
        for (int i = 0; i < 4; ++i) bv.emplace_back(i);
        bv.reserve(8);                                    // <- the reallocation
        DEMO_CHECK(bad_move::move_calls == 0);            // <- vector refused to move
        DEMO_CHECK(bad_move::copy_calls == 4);            // <- copied all 4 instead
        DEMO_CHECK(bv[3].value == 3);
    }
    {
        good_move gsrc(11);
        std::vector<good_move> g2;
        g2.push_back(std::move_if_noexcept(gsrc));        // -> good_move&&: moved
        DEMO_CHECK(gsrc.value == 0);                      // source drained
        DEMO_CHECK(g2[0].value == 11);

        bad_move bsrc(22);
        std::vector<bad_move> b2;
        b2.push_back(std::move_if_noexcept(bsrc));        // -> const bad_move&: copied
        DEMO_CHECK(bsrc.value == 22);                     // source intact
        DEMO_CHECK(b2[0].value == 22);
    }
    std::cout << "S3: noexcept move -> vector moves (4 moves, 0 copies); "
              << "throwing move -> vector copies (0 moves, 4 copies)\n";

    // ------------------------------------------------------------------
    // S4 (§9.4) — safe punning with std::bit_cast: exact byte round-trip,
    // and the famous IEEE-754 encoding of pi. reinterpret_cast + dereference
    // would be strict-aliasing UB; bit_cast copies through a defined path.
    // ------------------------------------------------------------------
    {
        const double pi = 3.141592653589793;
        const std::uint64_t pi_bits = double_to_bits(pi);
        DEMO_CHECK(bits_to_double(pi_bits) == pi);            // exact round-trip
        DEMO_CHECK(pi_bits == 0x400921FB54442D18ull);          // pi's IEEE-754 bits
        std::cout << "S4: bit_cast round-trips pi exactly (bits 0x400921FB54442D18)\n";
        std::cout << "    common UB sources:";
        for (const char* s : ub_sources) std::cout << " " << s << ";";
        std::cout << "\n";
    }

    // ------------------------------------------------------------------
    // S5 (§9.5) — casts & keywords: mutable bookkeeping in a const method,
    // dynamic_cast (polymorphic only; nullptr on wrong target), the safe
    // const_cast use. The noexcept promise is proven by static_assert in
    // core.hpp (noexcept(never_throws()) is true, !noexcept(throws_by_design())).
    // ------------------------------------------------------------------
    {
        const memo_probe p;
        DEMO_CHECK(p.doubled(21) == 42);
        DEMO_CHECK(p.calls == 1);                    // <- mutable inside const

        circle c;
        shape* base = &c;
        DEMO_CHECK(dynamic_cast<circle*>(base) != nullptr);
        DEMO_CHECK(dynamic_cast<square*>(base) == nullptr);   // wrong type -> nullptr

        std::string text = "core09";
        render_uppercased(text);
        DEMO_CHECK(text == "CORE09");                // const_cast's one safe use
    }
    std::cout << "S5: mutable-in-const, dynamic_cast nullptr-on-mismatch, "
              << "const_cast only on non-const objects\n";

    // ------------------------------------------------------------------
    // S6 (§9.6) — layout, alignment & padding, proved by static_assert in
    // core.hpp; printed here so the numbers are visible. Largest-first packs
    // tighter: 24 -> 16 bytes. Trivially copyable => memcpy is defined.
    // ------------------------------------------------------------------
    {
        std::cout << "S6: sizeof(layout_small)=" << sizeof(layout_small)
                  << " (1+3 pad+4), layout_messy=" << sizeof(layout_messy)
                  << ", layout_sorted=" << sizeof(layout_sorted)
                  << ", empty_plain=" << sizeof(empty_plain)
                  << ", empty_virtual=" << sizeof(empty_virtual) << " (vptr)\n";
        std::size_t measured_align = alignof(cache_line);   // non-const: a runtime read
        DEMO_CHECK(measured_align == 64);

        packed_line src{1.0, 2.0, 3.0, 4.0};
        packed_line dst{};
        byte_copy(dst, src);                         // memcpy: legal, trivially copyable
        DEMO_CHECK(dst.x0 == 1.0 && dst.y1 == 4.0);
    }
    std::cout << "   memcpy of a trivially-copyable struct copied all 4 fields\n";

    // ------------------------------------------------------------------
    // S7 (§9.7) — function-local static initialised EXACTLY once (the fix for
    // the static-initialisation-order fiasco); constinit forces constant
    // initialisation; extern "C" emits an unmangled symbol.
    // ------------------------------------------------------------------
    {
        DEMO_CHECK(the_registry().magic() == 42);
        DEMO_CHECK(the_registry().magic() == 42);
        DEMO_CHECK(the_registry().magic() == 42);
        DEMO_CHECK(registry_build_count() == 1);     // <- built once, on first call
        DEMO_CHECK(compile_time_constant == 42);     // constinit: compile-time init
        DEMO_CHECK(core_c_style_add(2, 3) == 5);     // extern "C" symbol
    }
    std::cout << "S7: function-local static built exactly once; constinit enforced "
              << "at compile time; extern \"C\" links unmangled\n";

    // ------------------------------------------------------------------
    // S8 (§9.8) — lambdas: init-capture owns a moved-only payload; [this]
    // sees updates, [*this] snapshots; a lambda is an unnamed CLASS; the
    // template path and the std::function (type-erased) path both run the
    // body — counted.
    // ------------------------------------------------------------------
    {
        auto keeper_src = std::make_unique<sealed_payload>(7);
        auto keeper = [p = std::move(keeper_src)] { return p->value; };
        DEMO_CHECK(keeper_src == nullptr);           // <- ownership left the source
        DEMO_CHECK(keeper() == 7);                   // <- payload alive in the closure
    }
    {
        readout_probe p_this;
        DEMO_CHECK(p_this.via_this() == 2);        // [this]: sees the update
        readout_probe p_copy;                      // fresh object: the snapshot
        DEMO_CHECK(p_copy.via_copy() == 1);        // [*this] is taken at n == 1
    }
    {
        auto square_lambda = [](long x) { return x * x; };
        static_assert(std::is_class_v<decltype(square_lambda)>);  // lambda = class type

        long executions = 0;
        auto counting_square = [&](long x) { ++executions; return x * x; };
        apply_through_template(counting_square, 9);   // template path: 1 execution
        std::function<long(long)> boxed = counting_square;
        boxed(2); boxed(3); boxed(4);                 // std::function path: 3 more
        DEMO_CHECK(executions == 4);

        boxed = [](long x) { return x * 1000; };      // type erasure: swap contents
        DEMO_CHECK(boxed(3) == 3000);
    }
    std::cout << "S8: init-capture owns moved payload; [this]=2 vs [*this]=1; "
              << "1 template call + 3 std::function calls counted\n";

    // ------------------------------------------------------------------
    // S9 (§9.9) — floating point & numeric traps: 0.1+0.2 != 0.3, NaN != NaN,
    // size()-1 wraps, int64 sums, truncating division, and Welford's stable
    // running variance vs the naive one-pass formula on offset data.
    // ------------------------------------------------------------------
    {
        // (non-const locals: these are RUNTIME float facts, not compile-time constants)
        double a = 0.1 + 0.2, b = 0.3;
        DEMO_CHECK(a != b);                          // <- exact == on floats: never
        DEMO_CHECK(std::fabs(a - b) < 1e-9);         // compare with a tolerance

        double nan_v = std::numeric_limits<double>::quiet_NaN();
        DEMO_CHECK(!(nan_v == nan_v));               // NaN != NaN
        DEMO_CHECK(std::isnan(nan_v));

        const std::vector<int> empty_v;
        DEMO_CHECK(empty_v.size() - 1 == std::numeric_limits<std::size_t>::max());

        long long safe_sum = 0;
        for (long long i = 1; i <= 100000; ++i) safe_sum += i;
        DEMO_CHECK(safe_sum == 5000050000LL);        // an int sum would overflow (UB)

        int dividend = 7;                            // runtime ints, not constant exprs
        DEMO_CHECK(dividend / 2 == 3);               // integer division truncates
        int neg_dividend = -7;
        DEMO_CHECK(neg_dividend / 2 == -3);          // toward zero, not floor

        // A: plain data — Welford agrees with the stable two-pass reference.
        const std::vector<double> xs = deterministic_samples(1000, 0.0, 12345u);
        welford_accumulator w;
        for (double x : xs) w.push(x);
        DEMO_CHECK(std::fabs(w.mean - two_pass_mean(xs)) < 1e-9);
        DEMO_CHECK(std::fabs(w.sample_variance() - two_pass_variance(xs)) < 1e-9);

        // B: offset data (1e9 + jitter) — the one-pass formula collapses.
        const std::vector<double> ys = deterministic_samples(1000, 1e9, 999u);
        welford_accumulator w2;
        for (double x : ys) w2.push(x);
        const double t_var2 = two_pass_variance(ys);
        const double o_var = one_pass_variance(ys);
        DEMO_CHECK(std::fabs(w2.sample_variance() - t_var2) < 1e-6);
        DEMO_CHECK(std::fabs(o_var - t_var2) > 1.0); // <- the naive formula is garbage
        std::cout << "S9: one-pass var=" << o_var << " vs two-pass=" << t_var2
                  << " vs Welford=" << w2.sample_variance() << " (offset data)\n";
    }
    std::cout << "   Welford matches two-pass on plain data; one-pass formula "
              << "collapses on offset data\n";

    // ------------------------------------------------------------------
    // S10 (§9.10) — STL internals: vector = 3 pointers over a contiguous
    // heap array; reallocation invalidates every pointer; clear() keeps
    // capacity; list iterators are stable and splice is O(1); map is ordered
    // with stable iterators; unordered_map references survive rehash; string
    // SSO means short strings never allocate; vector<bool> refs are proxies.
    // ------------------------------------------------------------------
    {
        std::vector<int> v{1, 2, 3};
        DEMO_CHECK(&v[2] - &v[0] == 2);              // contiguous heap array

        std::vector<int> g;
        g.push_back(1);
        const int* first_addr = g.data();
        const std::size_t cap_before = g.capacity();
        while (g.capacity() == cap_before) g.push_back(static_cast<int>(g.size()));
        DEMO_CHECK(g.data() != first_addr);          // <- storage moved: old ptrs stale
        DEMO_CHECK(g.capacity() > cap_before);

        std::vector<int> w;
        for (int i = 0; i < 100; ++i) w.push_back(i);
        const std::size_t cap = w.capacity();
        w.clear();
        DEMO_CHECK(w.size() == 0);
        DEMO_CHECK(w.capacity() == cap);             // <- clear() keeps the buffer

        std::list<int> l{1, 2, 3};
        auto it = l.begin();                         // points at the node holding 1
        l.push_front(0);
        DEMO_CHECK(*it == 1);                        // iterator still valid
        std::list<int> tail{9, 10};
        auto tail_it = tail.begin();                 // points at the node holding 9
        l.splice(l.end(), tail);                     // O(1): nodes re-linked, not copied
        DEMO_CHECK(*tail_it == 9);                   // <- the iterator followed its NODE
        DEMO_CHECK(tail.empty());
        DEMO_CHECK(l.size() == 6);                    // 3 + 1 push_front + 2 spliced

        std::map<int, std::string> m;
        for (int x : {5, 3, 9, 1, 7}) m[x] = "v" + std::to_string(x);
        DEMO_CHECK(std::is_sorted(m.begin(), m.end()));   // red-black tree: ordered
        auto it5 = m.find(5);
        for (int x = 100; x < 110; ++x) m[x] = "x";
        DEMO_CHECK(it5->first == 5);                 // tree insert: iterators stay valid

        std::unordered_map<std::string, int> um;
        um["alpha"] = 1;
        int& ref = um["alpha"];                      // reference to the stored value
        const std::size_t buckets_before = um.bucket_count();
        for (int i = 0; i < 200; ++i) um["k" + std::to_string(i)] = i;  // forces rehash
        DEMO_CHECK(um.bucket_count() > buckets_before);   // rehashing happened
        DEMO_CHECK(ref == 1);                        // <- reference survived (nodes stay)
        DEMO_CHECK(um.at("alpha") == 1);

        // Small-string optimization, measured with the counting allocator above:
        // MSVC keeps strings of up to 15 chars INSIDE the string object — the
        // character data never touches the heap. (Iterator debugging — MSVC's
        // Debug default — adds a _Container_proxy allocation to EVERY
        // container; that bookkeeping is unrelated to SSO, so the strict
        // zero-allocation check only runs when it is off.)
        g_count_allocs = true;
        std::string short_s(10, 'x');                // 10 chars: fits the SSO buffer
        const long short_allocs = g_alloc_count;
        g_alloc_count = 0;
        std::string long_s(64, 'x');                 // 64 chars: exceeds SSO -> heap
        const long long_allocs = g_alloc_count;
        g_count_allocs = false;
#if !CORE_STL_INFLATED_BY_ITERATOR_DEBUGGING
        DEMO_CHECK(short_allocs == 0);               // <- SSO: zero allocs for the buffer
#endif
        DEMO_CHECK(long_allocs > short_allocs);      // the long string pays for a buffer
        std::cout << "   SSO measured: 10-char string = " << short_allocs
                  << " allocs, 64-char string = " << long_allocs << " allocs\n";

        std::vector<bool> bits(8, false);
        bits[0] = true;
        bits[7] = true;
        DEMO_CHECK(bits[0] && bits[7] && !bits[1]);  // reads/writes go through a proxy
        // core.hpp's static_asserts prove reference is a proxy class, not bool&:
        // there is no per-element address, so &v[0] is not even expressible.
    }
    std::cout << "S10: vector=3 ptrs, reallocation moves storage, clear keeps capacity; "
              << "list splice O(1); map ordered; umap refs survive rehash; "
              << "SSO: short strings never allocate; vector<bool> refs are proxies\n";

    // ------------------------------------------------------------------
    // S11 (§9.11) — exception safety: copy-and-swap gives the STRONG
    // guarantee. When the by-value copy throws, *this was never touched.
    // ------------------------------------------------------------------
    {
        std::vector<int> small{1, 2, 3};
        std::vector<int> big(1000, 7);
        strong_buffer target{std::move(small)};
        strong_buffer big_src{std::move(big)};
        strong_buffer mover{std::vector<int>{4, 5, 6}};

        bool threw = false;
        try { target = big_src; }                    // <- by-value copy throws
        catch (const std::runtime_error&) { threw = true; }
        DEMO_CHECK(threw);
        DEMO_CHECK((target.data() == std::vector<int>{1, 2, 3}));   // unchanged: STRONG

        target = std::move(mover);                   // move path: cannot throw
        DEMO_CHECK((target.data() == std::vector<int>{4, 5, 6}));
    }
    std::cout << "S11: copy-and-swap: failed copy left target untouched (strong "
              << "guarantee); move path works\n";

    std::cout << "demo09: all in-demo checks passed\n";
    return 0;
}