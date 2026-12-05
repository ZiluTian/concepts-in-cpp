// views.hpp — custom ranges views + tiny generic folds for the data-stream engine.
//
// The deep cut of this project: writing your OWN view. MSVC's `std::ranges::view`
// concept is:
//
//     concept view = range<T> && movable<T> && enable_view<T>;
//
// and `enable_view<T>` is true iff T derives from `std::ranges::view_base` (or a
// `view_interface` specialization). So the simplest, most robust way to make a
// type a first-class view is to (a) inherit `view_base`, and (b) provide public
// `begin()` / `end()` / `size()`. We do exactly that below.
//
// The view is composed exactly like a standard view, e.g. `std::views::take(3)`:
//     nums | stream::windows(3)
//   stream::windows(3)  -> captures N, returns a windows_factory (a view factory)
//   nums | <factory>    -> operator| applies it to nums  ->  sliding_window_view<int>
//
// NOTE: the `static_assert`s that PROVE the protocol live at namespace scope
// (after the class), NOT inside the class body. Inside the body the type is
// still incomplete; wait until its full interface is available to check the concept.
#pragma once

#include <compare>
#include <concepts>
#include <cstddef>
#include <ranges>
#include <span>

namespace stream {

// ---------------------------------------------------------------------------
// sliding_window_view<T>: a lazy, sized, common-range VIEW that yields a
// std::span<const T> (dynamic extent) for each run of N consecutive elements of
// a contiguous source. N (the window size) is a runtime value captured by the
// view, matching the std::views idiom (like std::views::take(n)).
// ---------------------------------------------------------------------------
template<class T>
class sliding_window_view : public std::ranges::view_base {
    std::span<const T> base_;   // non-owning contiguous view of the source data
    std::size_t N_;             // window size (elements per window)
    std::size_t count_;         // zero for width 0 or a source shorter than N

    // A forward iterator over the windows. Dereferencing returns a span of N
    // consecutive source elements.
    struct const_iterator {
        using value_type      = std::span<const T>;
        using difference_type = std::ptrdiff_t;

        const T*    p = nullptr;
        std::size_t i = 0;
        std::size_t N = 0;

        std::span<const T> operator*() const { return std::span<const T>(p + i, N); }
        const_iterator& operator++()      { ++i; return *this; }
        const_iterator  operator++(int)   { auto t = *this; ++i; return t; }
        bool operator==(const const_iterator& o) const { return i == o.i; }
        // MSVC: hand-write the spaceship; a defaulted <=> on a multi-member
        // struct can be ambiguous (see project 01).
        auto operator<=>(const const_iterator& o) const { return i <=> o.i; }
    };

public:
    sliding_window_view(std::span<const T> b, std::size_t n)
        : base_{b}, N_{n}, count_(n != 0 && b.size() >= n ? b.size() - n + 1 : 0) {}

    const_iterator begin() const { return const_iterator{base_.data(), 0, N_}; }
    const_iterator end()   const { return const_iterator{base_.data(), count_, N_}; }
    std::size_t    size()  const { return count_; }
};

// PROVE the view protocol at compile time — at namespace scope, where the class
// is complete. If any of these is wrong, the build fails here.
static_assert(std::ranges::range<sliding_window_view<int>>);
static_assert(std::ranges::sized_range<sliding_window_view<int>>);
static_assert(std::ranges::common_range<sliding_window_view<int>>);
static_assert(std::ranges::view<sliding_window_view<int>>);
static_assert(std::ranges::view<sliding_window_view<double>>);

// ---------------------------------------------------------------------------
// The view factory (two stages, exactly like std::views::take / filter).
//
// KEY POINT: for `nums | stream::windows(3)` to compile, the RIGHT operand of
// `|` must be a "range adaptor closure object" (MSVC's concept
// `ranges::_Pipe::_Range_adaptor_closure_object`). That concept is satisfied
// only by classes that derive from `std::ranges::range_adaptor_closure<Self>`
// (it detects the base via the `_Pipe::_Base<Self>` CRTP tag). The standard
// factories (e.g. what `std::views::take(3)` returns) all derive from it — so
// our custom factory must too. Forgetting this is the #1 bug when writing a
// custom view adapter.
// ---------------------------------------------------------------------------
struct windows_factory : std::ranges::range_adaptor_closure<windows_factory> {
    std::size_t n;

    // User-declared ctor matters: with a base class, `windows_factory{n}` as
    // AGGREGATE init would send `n` to the (empty) base subobject. The STL's
    // own closures (_Range_closure) do the same for this reason.
    constexpr explicit windows_factory(std::size_t n_) noexcept : n{n_} {}

    template<std::ranges::contiguous_range Base>
        requires std::ranges::sized_range<Base> && std::ranges::borrowed_range<Base> &&
                 std::convertible_to<std::ranges::range_reference_t<Base>,
                                     const std::ranges::range_value_t<Base>&>
    auto operator()(Base&& b) const {
        using T = std::ranges::range_value_t<Base>;
        return sliding_window_view<T>(
            std::span<const T>{std::ranges::data(b), std::ranges::size(b)}, n);
    }
};

struct windows_fn {
    constexpr windows_factory operator()(std::size_t n) const { return windows_factory{n}; }
};

inline constexpr windows_fn windows{};   // use as:  nums | stream::windows(3)

// ---------------------------------------------------------------------------
// Tiny generic folds over ANY range (container OR view).
//
// These loops illustrate how a generic consumer traverses a range.
// For library alternatives, see std::ranges::fold_left (C++23),
// std::ranges::distance, and std::ranges::count_if.
// ---------------------------------------------------------------------------
template<std::ranges::input_range R>
auto sum(const R& r) {
    using Value = std::ranges::range_value_t<R>;
    Value acc{};
    for (const auto& e : r) acc += e;
    return acc;
}

template<std::ranges::input_range R>
std::size_t count(const R& r) {
    std::size_t c = 0;
    for (const auto& e : r) { (void)e; ++c; }
    return c;
}

template<std::ranges::input_range R, class Pred>
std::size_t count_if(const R& r, Pred p) {
    std::size_t c = 0;
    for (const auto& e : r) if (p(e)) ++c;
    return c;
}

} // namespace stream
