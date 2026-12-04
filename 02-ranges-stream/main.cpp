// demo02 — a lazy data-stream engine built on std::ranges.
//
// Demonstrates: lazy vs. eager, the view protocol, ranges::to (ownership), and a
// CUSTOM view adapter (sliding_window_view) composed with the standard views.
#include "stream/views.hpp"
#include <ranges>
#include <vector>
#include <array>
#include <iostream>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
[[noreturn]] void check_failed(const char* c) { std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c); std::exit(1); }
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)
bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }
} // namespace

// Compile-time proof that the standard view pipelines are real views/sized.
using V = std::vector<int>;
static_assert(std::ranges::view<decltype(std::declval<V>() | std::views::reverse)>);
static_assert(std::ranges::sized_range<decltype(std::declval<V>() | std::views::take(5))>);
static_assert(std::ranges::view<stream::sliding_window_view<int>>);
static_assert(std::ranges::sized_range<stream::sliding_window_view<int>>);

int main() {
    std::vector<int> nums{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};

    // --- 1) filter -> transform -> take, then OWN the result ----------------
    auto pipeline = nums
        | std::ranges::views::filter([](int n) { return n % 2 == 0; })
        | std::ranges::views::transform([](int n) { return n * n; })
        | std::ranges::views::take(3);
    auto owned = pipeline | std::ranges::to<std::vector>();   // materialize
    std::cout << "1) evens^2 take3 = ";
    for (int x : owned) std::cout << x << " ";
    std::cout << " (sum " << stream::sum(owned) << ")\n";
    DEMO_CHECK(owned.size() == 3 && owned[0] == 4 && owned[1] == 16 && owned[2] == 36);
    DEMO_CHECK(stream::sum(owned) == 56);

    // --- 2) zip two ranges, project ----------------------------------------
    std::vector<int>    ids{10, 11, 12, 13, 14};
    std::vector<double> vals{1.5, 2.5, 3.5, 4.5, 5.5};
    auto zipped = std::ranges::views::zip(ids, vals)
               | std::ranges::views::transform([](auto&& pr) {
                     auto [id, val] = pr;
                     return double(id) + val;               // e.g. 10 + 1.5 = 11.5
                 })
               | std::ranges::views::take(2);
    double zsum = stream::sum(zipped);
    std::cout << "2) zip id+val (first 2) sum = " << zsum << "\n";
    DEMO_CHECK(near(zsum, 11.5 + 13.5));

    // --- 3) chunk (C++23) into groups of 3 ---------------------------------
    auto chunks = nums | std::ranges::views::chunk(3);
    std::size_t nchunks = 0; int first_sum = 0;
    for (auto ch : chunks) {                                  // ch is a prvalue view
        if (nchunks == 0) first_sum = stream::sum(ch);
        ++nchunks;
    }
    std::cout << "3) chunk(3): " << nchunks << " chunks, first-chunk sum = " << first_sum << "\n";
    DEMO_CHECK(nchunks == 4 && first_sum == 6);              // [1,2,3],[4,5,6],[7,8,9],[10]

    // --- 4) join nested ranges ---------------------------------------------
    std::vector<std::array<int, 3>> groups{{{1, 2, 3}, {4, 5, 6}}};
    auto joined = groups | std::ranges::views::join;
    std::cout << "4) join sum = " << stream::sum(joined)
              << " (size " << stream::count(joined) << ")\n";
    DEMO_CHECK(stream::sum(joined) == 21 && stream::count(joined) == 6);

    // --- 5) count_if (predicate) + reverse/drop (views) ---------------------
    std::cout << "5) count_if even in nums = "
              << stream::count_if(nums, [](int n) { return n % 2 == 0; }) << "\n";
    DEMO_CHECK(stream::count_if(nums, [](int n) { return n % 2 == 0; }) == 5);
    DEMO_CHECK(stream::count(nums | std::ranges::views::drop(5)) == 5);
    DEMO_CHECK(stream::count(nums | std::ranges::views::reverse) == 10);

    // --- 6) CUSTOM view: sliding window of 3 -> running mean ---------------
    auto means = nums
        | stream::windows(3)
        | std::ranges::views::transform([](std::span<const int> w) {
              double s = 0; for (int v : w) s += v; return s / 3.0;
          });
    std::cout << "6) window(3) means: ";
    int wi = 0;
    for (double m : means) { std::cout << m << " "; ++wi; }
    std::cout << "\n";
    DEMO_CHECK(wi == 8);                                     // 10 - 3 + 1 windows
    DEMO_CHECK(near(*means.begin(), 2.0));                   // (1+2+3)/3

    // --- 7) LAZY vs EAGER: the pipeline does NO work until consumed --------
    int work = 0;
    auto lazy = nums | std::ranges::views::transform([&](int n) { ++work; return n * 2; });
    std::cout << "7) before consumption, work done = " << work << "\n";
    DEMO_CHECK(work == 0);                                   // building the view is O(1)
    (void)stream::sum(lazy);                                 // consume
    std::cout << "   after consumption, work done  = " << work << "\n";
    DEMO_CHECK(work == 10);

    std::cout << "demo02: all in-demo checks passed\n";
    return 0;
}
