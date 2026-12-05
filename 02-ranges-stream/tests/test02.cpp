// test02 — CTest target for the ranges stream engine.
// Compile-time: proves the view protocol. Runtime: verifies each pipeline.
#include "stream/views.hpp"
#include <ranges>
#include <span>
#include <utility>
#include <vector>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cmath>

namespace {
int failures = 0;
void check(bool ok, const char* what) { if (!ok) { ++failures; std::printf("FAIL: %s\n", what); } }
bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }
} // namespace

// Compile-time protocol proofs.
using V = std::vector<int>;
static_assert(std::ranges::view<decltype(std::declval<V>() | std::views::reverse)>);
static_assert(std::ranges::sized_range<decltype(std::declval<V>() | std::views::take(5))>);
static_assert(std::ranges::view<stream::sliding_window_view<int>>);
static_assert(std::ranges::sized_range<stream::sliding_window_view<int>>);
static_assert(std::ranges::common_range<stream::sliding_window_view<int>>);
static_assert(std::ranges::view<stream::sliding_window_view<double>>);

template<class R>
concept CanWindow = requires(R&& range) {
    std::forward<R>(range) | stream::windows(2);
};
static_assert(CanWindow<V&>);
static_assert(CanWindow<const V&>);
static_assert(!CanWindow<V>);
static_assert(CanWindow<std::span<int>>);

int main() {
    std::vector<int> nums{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};

    // filter/transform/take + to<vector>
    auto owned = (nums
        | std::ranges::views::filter([](int n) { return n % 2 == 0; })
        | std::ranges::views::transform([](int n) { return n * n; })
        | std::ranges::views::take(3))
        | std::ranges::to<std::vector>();
    check(owned.size() == 3 && owned[0] == 4 && owned[1] == 16 && owned[2] == 36, "filter/transform/take");
    check(stream::sum(owned) == 56, "sum==56");

    // zip
    std::vector<int>    ids{10, 11, 12};
    std::vector<double> vals{1.5, 2.5, 3.5};
    auto zipped = std::ranges::views::zip(ids, vals)
        | std::ranges::views::transform([](auto&& p) { auto [id, v] = p; return double(id) + v; });
    check(near(stream::sum(zipped), 11.5 + 13.5 + 15.5), "zip sum");

    // chunk (C++23)
    std::size_t nchunks = 0;
    for (auto c : (nums | std::ranges::views::chunk(3))) (void)c, ++nchunks;
    check(nchunks == 4, "chunk(3) -> 4 groups");

    // join
    std::vector<std::array<int, 3>> groups{{{1, 2, 3}, {4, 5, 6}}};
    check(stream::sum(groups | std::ranges::views::join) == 21, "join sum");
    check(stream::count(groups | std::ranges::views::join) == 6, "join size");

    // count_if / drop / reverse
    check(stream::count_if(nums, [](int n) { return n % 2 == 0; }) == 5, "count_if");
    check(stream::count(nums | std::ranges::views::drop(5)) == 5, "drop");
    check(stream::count(nums | std::ranges::views::reverse) == 10, "reverse");

    // custom sliding-window view
    auto w = nums | stream::windows(3);
    check(stream::count(w) == 8, "window size");
    check((nums | stream::windows(0)).size() == 0, "zero-width windows are empty");
    check((nums | stream::windows(11)).size() == 0, "oversized windows are empty");
    const int samples[]{4, 5, 6};
    auto array_windows = samples | stream::windows(2);
    check(array_windows.size() == 2 && (*array_windows.begin())[1] == 5, "built-in array source");
    // Check that the span aliases the source by comparing its address and size.
    {
        auto w0 = *w.begin();
        check(w0.data() == nums.data() && w0.size() == 3, "window[0] is first 3");
    }
    double first_mean = 0;
    {
        auto it = w.begin();
        for (int v : *it) first_mean += v;
        first_mean /= 3.0;
    }
    check(near(first_mean, 2.0), "window[0] mean==2");

    // lazy: constructing a view performs no transform work
    int work = 0;
    auto lazy = nums | std::ranges::views::transform([&](int n) { ++work; return n; });
    check(work == 0, "lazy: no work at construction");
    (void)stream::sum(lazy);
    check(work == 10, "lazy: work only on consumption");

    if (failures == 0) { std::printf("test02: OK (all checks passed)\n"); return EXIT_SUCCESS; }
    std::printf("test02: %d check(s) FAILED\n", failures);
    return EXIT_FAILURE;
}
