// test09 — CTest target: core C++ (language, object model & standard library).
// Re-checks every claim the demo makes, with a plain check() counter; prints
// "test09: OK (all checks passed)" or lists failures and exits non-zero.
#include "core/core.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

using namespace core;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}

// Same counting global allocator as demo09 (single-TU executable): lets the
// SSO check below SEE whether std::string touched the heap.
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
    // --- §9.1 construction & destruction order -----------------------------
    {
        construction_order_log().clear();
        { order_probe probe; }
        const std::vector<std::string>& log = construction_order_log();
        check(log == std::vector<std::string>{
            "base ctor", "member first", "member second", "derived ctor body",
            "~derived dtor body", "~member second", "~member first", "~base dtor"},
            "bases -> members (declaration order) -> body; reverse on destruction");
    }

    // --- §9.2 copy elision & NRVO -------------------------------------------
    {
        counted_value::reset_counts();
        {
            counted_value a = make_returned_temporary(7);
            check(a.payload == 7, "returned temporary: value arrives");
            check(counted_value::ctor_calls == 1, "returned temporary: 1 ctor");
            check(counted_value::copy_calls == 0 && counted_value::move_calls == 0,
                  "returned temporary: guaranteed elision (0 copy, 0 move)");
        }
        counted_value::reset_counts();
        {
            counted_value c = force_move_on_return(counted_value{5});
            check(c.payload == 5, "forced move: value arrives");
            check(counted_value::move_calls == 1, "`return std::move(local)` forces 1 move");
        }
        counted_value::reset_counts();
        {
            counted_value b = make_named_local(3);
            check(b.payload == 3 && counted_value::move_calls <= 1,
                  "NRVO: allowed, not guaranteed (move <= 1)");
        }
    }

    // --- §9.3 noexcept move & move_if_noexcept --------------------------------
    {
        good_move::reset_counts();
        {
            std::vector<good_move> gv;
            gv.reserve(4);
            for (int i = 0; i < 4; ++i) gv.emplace_back(i);
            check(good_move::move_calls == 0, "noexcept move: filling a reserved vector moves nothing");
            gv.reserve(8);
            check(good_move::move_calls == 4, "noexcept move: vector MOVES on reallocation (4)");
            check(gv[3].value == 3, "noexcept move: contents intact");
        }
        bad_move::reset_counts();
        {
            std::vector<bad_move> bv;
            bv.reserve(4);
            for (int i = 0; i < 4; ++i) bv.emplace_back(i);
            bv.reserve(8);
            check(bad_move::move_calls == 0, "throwing move: vector never moves");
            check(bad_move::copy_calls == 4, "throwing move: vector COPIES on reallocation (4)");
            check(bv[3].value == 3, "throwing move: contents intact");
        }
        {
            good_move gsrc(11);
            std::vector<good_move> g2;
            g2.push_back(std::move_if_noexcept(gsrc));
            check(gsrc.value == 0 && g2[0].value == 11,
                  "move_if_noexcept: move-only noexcept type is MOVED");
            bad_move bsrc(22);
            std::vector<bad_move> b2;
            b2.push_back(std::move_if_noexcept(bsrc));
            check(bsrc.value == 22 && b2[0].value == 22,
                  "move_if_noexcept: copyable throwing-move type is COPIED");
        }
    }

    // --- §9.4 undefined behaviour & safe punning ------------------------------
    {
        const double pi = 3.141592653589793;
        const std::uint64_t pi_bits = double_to_bits(pi);
        check(bits_to_double(pi_bits) == pi, "bit_cast round-trips a double exactly");
        check(pi_bits == 0x400921FB54442D18ull, "pi's IEEE-754 bit pattern");
    }

    // --- §9.5 casts & keywords -------------------------------------------------
    {
        const memo_probe p;
        check(p.doubled(21) == 42 && p.calls == 1,
              "mutable member modifiable inside a const method");
        circle c;
        shape* base = &c;
        check(dynamic_cast<circle*>(base) != nullptr, "dynamic_cast: correct target");
        check(dynamic_cast<square*>(base) == nullptr, "dynamic_cast: wrong target -> nullptr");
        std::string text = "core09";
        render_uppercased(text);
        check(text == "CORE09", "const_cast: safe only on a non-const underlying object");
    }

    // --- §9.6 layout, alignment & padding (static_asserts in core.hpp) --------
    {
        check(sizeof(layout_small) == 8 && sizeof(layout_messy) == 24 &&
              sizeof(layout_sorted) == 16, "padding: char+int=8, messy=24, sorted=16");
        check(sizeof(empty_plain) == 1 && sizeof(empty_virtual) == 8,
              "empty class = 1 byte; empty with vptr = 8");
        check(alignof(cache_line) == 64, "alignas(64) forces 64-byte alignment");
        check(sizeof(has_no_unique_address) == 4 && sizeof(inherits_empty) == 4,
              "[[no_unique_address]] and empty base optimisation cost 0 bytes");
        packed_line src{1.0, 2.0, 3.0, 4.0};
        packed_line dst{};
        byte_copy(dst, src);
        check(dst.x0 == 1.0 && dst.y1 == 4.0,
              "trivially copyable: memcpy copies every field");
    }

    // --- §9.7 compilation, linking & the ODR -----------------------------------
    {
        check(the_registry().magic() == 42, "registry works");
        check(the_registry().magic() == 42 && the_registry().magic() == 42,
              "registry callable repeatedly");
        check(registry_build_count() == 1,
              "function-local static initialised EXACTLY once (fiasco fix)");
        check(compile_time_constant == 42, "constinit: constant initialisation");
        check(core_c_style_add(2, 3) == 5, "extern \"C\" symbol links and works");
    }

    // --- §9.8 lambdas & std::function -------------------------------------------
    {
        auto keeper_src = std::make_unique<sealed_payload>(7);
        auto keeper = [p = std::move(keeper_src)] { return p->value; };
        check(keeper_src == nullptr, "init-capture: ownership left the source");
        check(keeper() == 7, "init-capture: closure owns the moved payload");

        readout_probe p_this;
        check(p_this.via_this() == 2, "[this] capture sees later updates");
        readout_probe p_copy;
        check(p_copy.via_copy() == 1, "[*this] capture snapshots the object");

        auto square_lambda = [](long x) { return x * x; };
        static_assert(std::is_class_v<decltype(square_lambda)>);
        check(square_lambda(6) == 36, "lambda behaves like a callable class");

        long executions = 0;
        auto counting_square = [&](long x) { ++executions; return x * x; };
        apply_through_template(counting_square, 9);
        std::function<long(long)> boxed = counting_square;
        boxed(2); boxed(3); boxed(4);
        check(executions == 4, "1 template call + 3 std::function calls = 4 executions");
        boxed = [](long x) { return x * 1000; };
        check(boxed(3) == 3000, "std::function is type-erased: contents swappable");
    }

    // --- §9.9 floating point & numeric traps ------------------------------------
    {
        const double a = 0.1 + 0.2, b = 0.3;
        check(a != b, "0.1 + 0.2 != 0.3 (never == on floats)");
        check(std::fabs(a - b) < 1e-9, "compare floats with a tolerance");
        const double nan_v = std::numeric_limits<double>::quiet_NaN();
        check(!(nan_v == nan_v) && std::isnan(nan_v), "NaN != NaN");
        const std::vector<int> empty_v;
        check(empty_v.size() - 1 == std::numeric_limits<std::size_t>::max(),
              "size()-1 on empty wraps (defined for unsigned)");
        long long safe_sum = 0;
        for (long long i = 1; i <= 100000; ++i) safe_sum += i;
        check(safe_sum == 5000050000LL, "int64 sum of 1..100000 (int would overflow)");
        check(7 / 2 == 3 && (-7) / 2 == -3, "integer division truncates toward zero");

        const std::vector<double> xs = deterministic_samples(1000, 0.0, 12345u);
        welford_accumulator w;
        for (double x : xs) w.push(x);
        check(std::fabs(w.mean - two_pass_mean(xs)) < 1e-9 &&
              std::fabs(w.sample_variance() - two_pass_variance(xs)) < 1e-9,
              "Welford matches two-pass on plain data");
        const std::vector<double> ys = deterministic_samples(1000, 1e9, 999u);
        welford_accumulator w2;
        for (double x : ys) w2.push(x);
        const double t_var2 = two_pass_variance(ys);
        check(std::fabs(w2.sample_variance() - t_var2) < 1e-6,
              "Welford stays accurate on offset data");
        check(std::fabs(one_pass_variance(ys) - t_var2) > 1.0,
              "one-pass E[x^2]-E[x]^2 formula collapses on offset data");
    }

    // --- §9.10 STL internals & complexity ---------------------------------------
    {
        std::vector<int> v{1, 2, 3};
        check(&v[2] - &v[0] == 2, "vector is a contiguous heap array");
#if !CORE_STL_INFLATED_BY_ITERATOR_DEBUGGING
        check(sizeof(std::vector<int>) == 3 * sizeof(void*),
              "vector = 3 pointers (begin/end/capacity-end)");
#endif

        std::vector<int> g;
        g.push_back(1);
        const int* first_addr = g.data();
        const std::size_t cap_before = g.capacity();
        while (g.capacity() == cap_before) g.push_back(static_cast<int>(g.size()));
        check(g.data() != first_addr && g.capacity() > cap_before,
              "reallocation moves storage: old pointers invalidated");

        std::vector<int> w;
        for (int i = 0; i < 100; ++i) w.push_back(i);
        const std::size_t cap = w.capacity();
        w.clear();
        check(w.size() == 0 && w.capacity() == cap, "clear() keeps capacity");

        std::list<int> l{1, 2, 3};
        auto it = l.begin();
        l.push_front(0);
        check(*it == 1, "list: iterators stable across push_front");
        std::list<int> tail{9, 10};
        auto tail_it = tail.begin();
        l.splice(l.end(), tail);
        check(*tail_it == 9 && tail.empty() && l.size() == 6,
              "list: splice moves nodes in O(1), iterators follow");

        std::map<int, std::string> m;
        for (int x : {5, 3, 9, 1, 7}) m[x] = "v" + std::to_string(x);
        check(std::is_sorted(m.begin(), m.end()), "map: red-black tree keeps order");
        auto it5 = m.find(5);
        for (int x = 100; x < 110; ++x) m[x] = "x";
        check(it5->first == 5, "map: iterators stable across insertions");

        std::unordered_map<std::string, int> um;
        um["alpha"] = 1;
        int& ref = um["alpha"];
        const std::size_t buckets_before = um.bucket_count();
        for (int i = 0; i < 200; ++i) um["k" + std::to_string(i)] = i;
        check(um.bucket_count() > buckets_before, "unordered_map: rehashing happened");
        check(ref == 1 && um.at("alpha") == 1,
              "unordered_map: references survive rehash (iterators do not)");

        // SSO, measured with the counting allocator. With MSVC's iterator
        // debugging ON (Debug default) every container also allocates a
        // _Container_proxy, so the strict zero check is guarded; the relative
        // check (long string pays one MORE allocation than the short one)
        // holds in every configuration.
        g_count_allocs = true;
        std::string short_s(10, 'x');
        const long short_allocs = g_alloc_count;
        g_alloc_count = 0;
        std::string long_s(64, 'x');
        const long long_allocs = g_alloc_count;
        g_count_allocs = false;
#if !CORE_STL_INFLATED_BY_ITERATOR_DEBUGGING
        check(short_allocs == 0, "string SSO: 10-char string never allocates");
#endif
        check(long_allocs > short_allocs,
              "string: 64-char string hits the heap (one more alloc than SSO)");

        std::vector<bool> bits(8, false);
        bits[0] = true;
        bits[7] = true;
        check(bits[0] && bits[7] && !bits[1],
              "vector<bool>: bit-packed, reads/writes through a proxy reference");
        static_assert(std::is_class_v<std::vector<bool>::reference>);
        static_assert(!std::is_same_v<std::vector<bool>::reference, bool&>);
    }

    // --- §9.11 exception safety --------------------------------------------------
    {
        std::vector<int> small{1, 2, 3};
        std::vector<int> big(1000, 7);
        strong_buffer target{std::move(small)};
        strong_buffer big_src{std::move(big)};
        strong_buffer mover{std::vector<int>{4, 5, 6}};

        bool threw = false;
        try { target = big_src; }
        catch (const std::runtime_error&) { threw = true; }
        check(threw, "copy of a large payload throws");
        check(target.data() == std::vector<int>{1, 2, 3},
              "copy-and-swap: failed copy left target untouched (STRONG guarantee)");
        target = std::move(mover);
        check(target.data() == std::vector<int>{4, 5, 6},
              "copy-and-swap: move path works");
        static_assert(noexcept(swap(std::declval<strong_buffer&>(),
                                    std::declval<strong_buffer&>())));
    }

    if (failures == 0) { std::printf("test09: OK (all checks passed)\n"); return EXIT_SUCCESS; }
    std::printf("test09: %d check(s) FAILED\n", failures);
    return EXIT_FAILURE;
}