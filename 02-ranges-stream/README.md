# Chapter 02 — Ranges, one pipe at a time (`ranges-stream`)

> 🎯 **The one sentence:** a C++20 ranges pipeline is a *lazy description* of work —
> this chapter builds a data-stream engine where every stage composes through `|`, and
> ends by writing a **custom sliding-window view** that plugs into the pipe exactly
> like the standard ones. Read §2.1–§2.6 for the standard vocabulary, §2.7–§2.10 to
> build your own view, §2.11 to consume ranges generically, §2.13 to test yourself.

**How to read this chapter:** each section is bite-sized — a plain-English explanation,
a small snippet taken verbatim from the library, and a **Check:** question with the
answer right after it. Don't scroll past a Check without answering it in your head.
Every snippet below is a **complete program**: it compiles as shown (each fence starts
with the compile line), the chapter's own lines are verbatim from `include/stream/views.hpp`
and `main.cpp`, and the includes, macros, wrappers, and `main()` added to make a fence
stand alone are marked as such with their provenance (standard library vs. this chapter).

---

## 2.1 The pipeline: `filter | transform | take`

The `|` operator turns a range into a *pipeline description*. `filter` drops elements
that fail a predicate, `transform` applies a function to whatever survives, and `take`
stops after *n* — chained together they describe "evens, squared, first three" without
computing any of it. Each stage is itself a range, so stages compose in any order; that
is the whole idea behind ranges. This chapter tracks one example the whole way:
`nums = {1 … 10}`.

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include <ranges>      // <- standard library: operator|, views::filter/transform/take
#include <vector>      // <- standard library: std::vector
#include <iostream>    // <- standard library: std::cout

std::vector<int> nums{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};

// --- 1) filter -> transform -> take, then OWN the result ----------------
auto pipeline = nums
    | std::ranges::views::filter([](int n) { return n % 2 == 0; })
    | std::ranges::views::transform([](int n) { return n * n; })
    | std::ranges::views::take(3);   // <- a description of work, not work

int main() {
    // Building `pipeline` computed nothing (§2.2 proves it with a counter);
    // consuming it is what runs the stages:
    for (int x : pipeline) std::cout << x << " ";
    std::cout << "\n";
    // expected output:
    // 4 16 36
}
```

Reading the pipe piece by piece:
1. `views::filter(pred)` — a *call* that builds an adaptor object (a "closure") with `pred` captured inside; it does not touch `nums` yet.
2. `nums | adaptor` — the pipe operator `operator|` feeds `nums` into the adaptor and returns a new lazy view; each `|` adds one stage.
3. So `pipeline` is the view you get after routing `nums` through filter → transform → take — a description, not data (§2.10 shows how a custom stage plugs in the same way).

**Check:** what has the program computed by the time `pipeline` exists? → *Nothing.
`pipeline` is a lightweight view object borrowing `nums`; not one lambda call has
happened. Work happens only when something consumes the range (§2.2, §2.3).*

## 2.2 Lazy vs. eager: views do nothing until consumed

Containers are **eager**: a `std::vector` stores every element now. Views are **lazy**:
building `nums | transform(f)` copies a pointer and a lambda and performs zero
per-element work. The demo proves it with a side-effect counter — the transform
increments `work`, and `work` is still `0` before anyone iterates.

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "stream/views.hpp"   // <- chapter-defined: stream::sum (§2.11)
#include <ranges>             // <- standard library: views::transform, operator|
#include <vector>             // <- standard library: std::vector
#include <iostream>           // <- standard library: std::cout
#include <cstdio>             // <- standard library: std::fprintf
#include <cstdlib>            // <- standard library: std::exit

// <- chapter-defined, main.cpp — the demo's always-active checker (verbatim):
namespace {
[[noreturn]] void check_failed(const char* c) { std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c); std::exit(1); }
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)

int main() {
    std::vector<int> nums{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};   // <- the chapter's running example (§2.1)

    int work = 0;
    auto lazy = nums | std::ranges::views::transform([&](int n) { ++work; return n * 2; });
    std::cout << "7) before consumption, work done = " << work << "\n";
    DEMO_CHECK(work == 0);                                   // building the view is O(1)
    (void)stream::sum(lazy);                                 // consume
    std::cout << "   after consumption, work done = " << work << "\n";   // <- addition: main.cpp's next line
    DEMO_CHECK(work == 10);                                  // <- addition: main.cpp's matching check
    // expected output:
    // 7) before consumption, work done = 0
    //    after consumption, work done = 10
}
```

**Check:** why does `take(3)` never pay for the elements it discards? → *Lazy views are
pulled element-by-element: `take` stops asking after three, so the stages below it run
at most three times per pulled element. Eager code would have built everything first.*

## 2.3 `ranges::to`: where laziness becomes ownership

`ranges::to<C>()` is the boundary where a description becomes data. It iterates the
view once and constructs a container `C` holding real elements — here a
`std::vector<int>` of `{4, 16, 36}`, summing to 56. Reach for it when the result must
outlive the source range or be handed to code that demands a container.

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "stream/views.hpp"   // <- chapter-defined: stream::sum (§2.11)
#include <ranges>             // <- standard library: views::filter/transform/take, ranges::to
#include <vector>             // <- standard library: std::vector
#include <iostream>           // <- standard library: std::cout
#include <cstdio>             // <- standard library: std::fprintf
#include <cstdlib>            // <- standard library: std::exit

// <- chapter-defined, main.cpp — the demo's always-active checker (verbatim):
namespace {
[[noreturn]] void check_failed(const char* c) { std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c); std::exit(1); }
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)

int main() {
    std::vector<int> nums{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};   // <- the chapter's running example (§2.1)

    // <- the §2.1 pipeline, rebuilt here so this fence stands alone:
    auto pipeline = nums
        | std::ranges::views::filter([](int n) { return n % 2 == 0; })
        | std::ranges::views::transform([](int n) { return n * n; })
        | std::ranges::views::take(3);

    auto owned = pipeline | std::ranges::to<std::vector>();   // materialize
    std::cout << "1) evens^2 take3 = ";
    for (int x : owned) std::cout << x << " ";
    std::cout << " (sum " << stream::sum(owned) << ")\n";
    DEMO_CHECK(owned.size() == 3 && owned[0] == 4 && owned[1] == 16 && owned[2] == 36);
    DEMO_CHECK(stream::sum(owned) == 56);                     // <- addition: main.cpp's matching check
    // expected output:
    // 1) evens^2 take3 = 4 16 36  (sum 56)
}
```

Reading `pipeline | std::ranges::to<std::vector>()` piece by piece:
1. `std::ranges::to` — a customization point (a function-like object) that finishes a pipeline by building a container from it.
2. `<std::vector>` — an *explicit template argument* naming the target container type to build.
3. The trailing `()` — mandatory when `to` is the right operand of `|`; it completes the `to<...>` call and yields the pipeable adaptor.
4. Piping `pipeline` into it iterates the view once and inserts each surviving element into a fresh `std::vector`.

**Check:** why can't `owned` just be an alias for `pipeline`? → *`pipeline` borrows
`nums` — it's a description, not storage. `to<std::vector>()` copies the three surviving
elements into fresh memory, so `owned` survives even if `nums` changes or dies.*

## 2.4 `zip`: pairing two ranges

`views::zip` pairs elements of two ranges positionally, yielding tuples of
*references* — nothing is copied. The demo zips `ids` and `vals`, destructures each
pair, and adds them; `take(2)` keeps the output short. Note that zip truncates to the
shortest input — silent, well-defined behavior worth knowing before an interview.

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "stream/views.hpp"   // <- chapter-defined: stream::sum (§2.11)
#include <ranges>             // <- standard library: views::zip/transform/take, operator|
#include <vector>             // <- standard library: std::vector
#include <iostream>           // <- standard library: std::cout

// <- chapter-defined, main.cpp — §2.4's two input ranges (verbatim):
std::vector<int>    ids{10, 11, 12, 13, 14};
std::vector<double> vals{1.5, 2.5, 3.5, 4.5, 5.5};

auto zipped = std::ranges::views::zip(ids, vals)
           | std::ranges::views::transform([](auto&& pr) {
                 auto [id, val] = pr;
                 return double(id) + val;               // e.g. 10 + 1.5 = 11.5
             })
           | std::ranges::views::take(2);

int main() {
    // <- addition: consume the view (zip truncates to the shortest input):
    std::cout << stream::sum(zipped) << "\n";
    // expected output:
    // 25        (10 + 1.5 + 11 + 2.5)
}
```

**Check:** why does `auto [id, val] = pr;` work if the zip view never stores pairs? → *
Each element of `zipped` is a tuple of references into `ids` and `vals`; the structured
binding reads through those references. zip holds two iterators and nothing else.*

## 2.5 `chunk`: C++23 grouping with a ragged tail

`views::chunk(n)` (C++23) slices a range into consecutive groups of *n* — and the last
group may be shorter. Ten elements become four chunks: three full, one of size one.
Ranges handle the ragged tail for you; no index arithmetic, no leftover handling.

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "stream/views.hpp"   // <- chapter-defined: stream::sum (§2.11)
#include <ranges>             // <- standard library: views::chunk, operator|
#include <vector>             // <- standard library: std::vector
#include <cstddef>            // <- standard library: std::size_t
#include <iostream>           // <- standard library: std::cout
#include <cstdio>             // <- standard library: std::fprintf
#include <cstdlib>            // <- standard library: std::exit

// <- chapter-defined, main.cpp — the demo's always-active checker (verbatim):
namespace {
[[noreturn]] void check_failed(const char* c) { std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c); std::exit(1); }
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)

int main() {
    std::vector<int> nums{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};   // <- the chapter's running example (§2.1)

    auto chunks = nums | std::ranges::views::chunk(3);
    std::size_t nchunks = 0; int first_sum = 0;
    for (auto ch : chunks) {                                  // ch is a prvalue view
        if (nchunks == 0) first_sum = stream::sum(ch);
        ++nchunks;
    }
    DEMO_CHECK(nchunks == 4 && first_sum == 6);              // [1,2,3],[4,5,6],[7,8,9],[10]
    // <- addition: main.cpp's matching output line:
    std::cout << "3) chunk(3): " << nchunks << " chunks, first-chunk sum = " << first_sum << "\n";
    // expected output:
    // 3) chunk(3): 4 chunks, first-chunk sum = 6
}
```

**Check:** what is `ch` inside the loop, and why does the comment call it a prvalue
view? → *chunk's iterator hands back a fresh sub-view per group, by value. `nums` is
untouched; each chunk is a cheap borrowed window onto it, which is why `stream::sum(ch)`
works directly on it.*

## 2.6 `join`: flattening a range of ranges

`views::join` is chunk's cousin run backwards: given a range of ranges, it presents
them concatenated as one flat range. The demo joins two `std::array<int, 3>` groups
into six ints — sum 21 — without copying a single element. It's the tool for
flattening `vector<vector<T>>`-shaped data lazily.

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "stream/views.hpp"   // <- chapter-defined: stream::sum, stream::count (§2.11)
#include <ranges>             // <- standard library: views::join, operator|
#include <vector>             // <- standard library: std::vector
#include <array>              // <- standard library: std::array
#include <iostream>           // <- standard library: std::cout
#include <cstdio>             // <- standard library: std::fprintf
#include <cstdlib>            // <- standard library: std::exit

// <- chapter-defined, main.cpp — the demo's always-active checker (verbatim):
namespace {
[[noreturn]] void check_failed(const char* c) { std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c); std::exit(1); }
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)

int main() {
    std::vector<std::array<int, 3>> groups{{{1, 2, 3}, {4, 5, 6}}};
    auto joined = groups | std::ranges::views::join;
    std::cout << "4) join sum = " << stream::sum(joined)
              << " (size " << stream::count(joined) << ")\n";
    DEMO_CHECK(stream::sum(joined) == 21 && stream::count(joined) == 6);
    // expected output:
    // 4) join sum = 21 (size 6)
}
```

**Check:** why does `stream::count(joined)` return 6 when `groups` has two elements? → *
`count` iterates the view, and the view presents each inner array's three elements in
turn: 2 groups × 3 = 6. join changes what iteration sees, not what is stored.*

## 2.7 The custom view: a class, not a container

Now the deep cut — writing your **own** view. `sliding_window_view<T>` yields a
`std::span<const T>` for each run of N consecutive elements of a contiguous source. To
be a first-class view it does exactly two things: it inherits `std::ranges::view_base`
(which is what the `view` concept detects), and it stores only a borrowed span plus two
counters — no element copying, O(1) to construct and copy.

```cpp
// Compile & run (from the chapter root, MSVC — no chapter header needed here):
//   cl /std:c++latest /W4 /EHsc fence.cpp
#include <ranges>      // <- standard library: std::ranges::view_base
#include <span>        // <- standard library: std::span
#include <cstddef>     // <- standard library: std::size_t
#include <type_traits> // <- standard library: std::is_base_of_v

// <- chapter-defined, §2.7 — verbatim from include/stream/views.hpp (namespace stream):
template<class T>
class sliding_window_view : public std::ranges::view_base {  // <- this base is what makes it a view
    std::span<const T> base_;   // non-owning contiguous view of the source data
    std::size_t N_;             // window size (elements per window)
    std::size_t count_;         // number of windows = base_.size() - N + 1
};   // <- addition: closing brace so this fence compiles standalone

int main() {
    // view_base is exactly what std::ranges::view's enable_view detects:
    static_assert(std::is_base_of_v<std::ranges::view_base, sliding_window_view<int>>);
    sliding_window_view<int> w{};   // <- construction stores no elements: O(1), borrowed only
    (void)w;
    // begin()/end() arrive in §2.9 — until then this is not yet a range, and
    // that is the point of this section.
}
```

**Check:** why inherit `view_base` instead of just writing `begin()`/`end()`? → *
`std::ranges::view` means range + movable + `enable_view`, and `enable_view<T>` is true
iff T derives from `view_base` (or specializes `view_interface`). Without the base the
type is a range but not a view — the STL can't tell it apart from a container.*

## 2.8 The view's iterator: minimal by design

The iterator walks *windows*, not elements: dereferencing it builds a span of N
consecutive source elements — a pointer plus a length, zero computation. It implements
only what a range needs — dereference, increment, equality — no iterator-category
machinery. And it hand-writes `<=>`, because MSVC's defaulted spaceship is ambiguous on
multi-member structs (the same C2610/C2666 trap as chapter 01).

```cpp
// Compile & run (from the chapter root, MSVC — no chapter header needed here):
//   cl /std:c++latest /W4 /EHsc fence.cpp
#include <span>        // <- standard library: std::span
#include <cstddef>     // <- standard library: std::size_t
#include <iostream>    // <- standard library: std::cout

// <- chapter-defined, §2.8 — the operator lines below are verbatim from
//    include/stream/views.hpp (the real const_iterator is nested inside
//    sliding_window_view<T>); here it stands alone with the three members it
//    reads — also verbatim from the header:
template<class T>
struct const_iterator {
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

int main() {
    const int src[5]{1, 2, 3, 4, 5};
    const_iterator<int> it{src, 0, 3};       // window at src[0..2]
    const auto first = *it;                  // <- dereference materializes the span
    ++it;                                    // <- one integer increment
    std::cout << "first window: ";
    for (int v : first) std::cout << v << " ";
    std::cout << "\nsecond window: ";
    for (int v : *it) std::cout << v << " ";
    std::cout << "\n";
    // expected output:
    // first window: 1 2 3
    // second window: 2 3 4
}
```

About the final line, `auto operator<=>(const const_iterator& o) const { return i <=> o.i; }`:
1. `<=>` is C++20's three-way comparison operator; `i <=> o.i` compares the two window indices and yields an ordering result.
2. `auto` lets the compiler deduce that result's type — `std::strong_ordering` here, since `i` and `o.i` are integers — so no ordering type has to be named.

**Check:** what does one `++it` cost, and what does that buy you? → *One integer
increment. The window itself materializes only on dereference — and even then just as a
span header. That's why the view is O(1) to copy and composes inside bigger pipelines.*

## 2.9 `begin`/`end`/`size`: proving the protocol at compile time

Three members make the view fully standard: `begin()`/`end()` return the same iterator
type (so it's a `common_range`), and `size()` computes the window count arithmetically —
`base.size() - N + 1` — so it's a `sized_range` without iterating. The header then
*proves* the protocol with `static_assert`s: if any were false, the build dies.

```cpp
// Compile & run (from the chapter root, MSVC — no chapter header needed here):
//   cl /std:c++latest /W4 /EHsc fence.cpp
#include <ranges>      // <- standard library: view_base, range/sized_range/common_range/view
#include <span>        // <- standard library: std::span
#include <concepts>    // <- standard library
#include <cstddef>     // <- standard library: std::size_t, std::ptrdiff_t
#include <iostream>    // <- standard library: std::cout

// <- chapter-defined, §2.9 — the COMPLETE class, verbatim from
//    include/stream/views.hpp (§2.7's state + §2.8's iterator + the members
//    below; the header's namespace is stream):
template<class T>
class sliding_window_view : public std::ranges::view_base {
    std::span<const T> base_;   // non-owning contiguous view of the source data
    std::size_t N_;             // window size (elements per window)
    std::size_t count_;         // number of windows = base_.size() - N + 1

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

int main() {
    const int nums[6]{1, 2, 3, 4, 5, 6};
    sliding_window_view<int> w{std::span<const int>{nums, 6}, 3};
    std::cout << w.size() << " windows; first = ";
    for (int v : *w.begin()) std::cout << v << " ";
    std::cout << "\n";
    // expected output:
    // 4 windows; first = 1 2 3     (6 - 3 + 1 windows)
}
```

**Check:** why are the `static_assert`s outside the class body? → *The compiler
checks the completed class, with its full interface available to the range concepts.*

## 2.10 The pipe needs a closure: `range_adaptor_closure`

`nums | stream::windows(3)` compiles only because the right operand is a **range
adaptor closure** — a class deriving from `std::ranges::range_adaptor_closure<Self>`.
That's the two-stage idiom every standard view uses: `windows(3)` captures the parameter
into a factory (returned by the `windows` CPO object), and the factory's `operator()`
applies it to a range and returns the view. Forgetting the CRTP base is the #1 custom-
view bug: overload resolution finds no suitable `|` for the factory.

The real factory accepts a contiguous, sized source, such as a built-in array, and
requires `std::ranges::borrowed_range<Base>`. Here that means the argument is an
lvalue or a range, such as a `std::span`, whose iterators can outlive the range
object itself. A temporary vector is rejected: it would destroy its elements at
the end of the expression and leave the returned view dangling. Even for an
accepted span, the backing storage must outlive the windows. A width of zero or
a width greater than the source length produces no windows.

```cpp
// Compile & run (from the chapter root, MSVC — no chapter header needed here):
//   cl /std:c++latest /W4 /EHsc fence.cpp
#include <ranges>      // <- standard library: std::ranges::range_adaptor_closure
#include <cstddef>     // <- standard library: std::size_t
#include <type_traits> // <- standard library: std::is_base_of_v
#include <iostream>    // <- standard library: std::cout

// <- chapter-defined, §2.10 — verbatim from include/stream/views.hpp (namespace stream):
struct windows_factory : std::ranges::range_adaptor_closure<windows_factory> {  // <- the CRTP base makes `|` legal
    std::size_t n;

    // User-declared ctor matters: with a base class, `windows_factory{n}` as
    // AGGREGATE init would send `n` to the (empty) base subobject. The STL's
    // own closures (_Range_closure) do the same for this reason.
    constexpr explicit windows_factory(std::size_t n_) noexcept : n{n_} {}
};   // <- addition: closing brace so this fence compiles standalone

int main() {
    static_assert(std::is_base_of_v<std::ranges::range_adaptor_closure<windows_factory>,
                                      windows_factory>);
    windows_factory f{3};                       // <- the user-declared ctor: n lands in the member
    std::cout << "n = " << f.n << "\n";
    // expected output:
    // n = 3
}
```

**Check:** why does aggregate-init `windows_factory{n}` misbehave once the CRTP base is
present? → *Aggregate initialization treats the base subobject as the first thing to
initialize, so `n` would be sent to the empty base instead of the member. A
user-declared constructor fixes it — which is exactly why the STL's own `_Range_closure`
has one.*

## 2.11 Generic consumers: one fold for containers *and* views

MSVC 14.44 doesn't yet ship the C++23 *ranged* numeric algorithms
(`std::accumulate(range, init)`, `std::reduce`), and `std::ranges` has no `count_if` —
so the header rolls its own tiny folds (`sum`, plus `count`/`count_if` in the same
shape). Each is constrained on `std::ranges::input_range`, the weakest concept that
guarantees iteration, so the same `sum` works on containers (`owned`) and views
(`zipped`, `means`) alike.

```cpp
// Compile & run (from the chapter root, MSVC — no chapter header needed here):
//   cl /std:c++latest /W4 /EHsc fence.cpp
#include <ranges>      // <- standard library: std::ranges::input_range, range_value_t, views::transform
#include <vector>      // <- standard library: std::vector
#include <iostream>    // <- standard library: std::cout

// <- chapter-defined, §2.11 — verbatim from include/stream/views.hpp (namespace stream):
template<std::ranges::input_range R>
auto sum(const R& r) {   // <- weakest concept a fold needs: container OR view
    using Value = std::ranges::range_value_t<R>;
    Value acc{};
    for (const auto& e : r) acc += e;
    return acc;
}

int main() {
    std::vector<int> v{1, 2, 3, 4, 5};
    std::cout << "sum(container) = " << sum(v) << "\n";
    auto doubled = v | std::ranges::views::transform([](int n) { return n * 2; });
    std::cout << "sum(view)      = " << sum(doubled) << "\n";
    // expected output:
    // sum(container) = 15
    // sum(view)      = 30
}
```

Reading the template line by line:
1. `template<std::ranges::input_range R>` — `R` is *deduced* from the argument and constrained by the concept `input_range`; the concept name sits where `class` would.
2. `auto sum(...)` — the return type is *deduced* from `return acc;` below, not written out.
3. `using Value = std::ranges::range_value_t<R>;` — a type alias: `range_value_t<R>` names the element type of `R` (`int` for a `std::vector<int>`), and `Value` gives it a short name.
4. `acc` starts as `Value{}` and accumulates, so `sum` hands back the element type.

**Check:** why constrain on `input_range` rather than `forward_range` or a container? → *
`input_range` promises only that you can iterate once forward — the minimum a fold
needs. Constraining weaker accepts every range in this chapter, including views that
live for a single expression.*

## 2.12 Run it yourself

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\demo02.exe
```

The demo runs seven live checks over `nums = {1…10}` — evens² take 3 (sum 56), zip
(sum 25), chunk (4 groups), join (sum 21, size 6), count_if (5), eight sliding-window
means (2 … 9), and the lazy work counter going 0 → 10 — then prints
`demo02: all in-demo checks passed`; `ctest` prints `test02: OK (all checks passed)`.
Any `DEMO_CHECK` failure prints to stderr and exits non-zero (not `assert`, so it
survives Release builds).

## 2.13 ❓ Interview

**Q: Lazy vs. eager — what actually happens when you write `nums | filter | transform`?**
— A: Nothing per element. You build view objects in O(1) that *describe* the work;
elements are produced only when the final range is consumed — §2.2 proves it with a
side-effect counter.

**Q: What does it take for a type to be a `std::ranges::view`?** — A: Derive from
`view_base` (that's what `enable_view` detects), provide `begin()`/`end()`, add `size()`
if you want `sized_range` — and prove it with `static_assert` (§2.7, §2.9).

**Q: Why would `nums | stream::windows(3)` fail to compile without the CRTP base?** — A:
The right operand of `|` must be a range adaptor closure — a class deriving from
`range_adaptor_closure<Self>`. Without it the pipe's `operator|` SFINAEs out and MSVC
lists unrelated `|` overloads (§2.10).

**Q: When do you reach for `ranges::to`?** — A: At the boundary where laziness must
become ownership: a view borrows its source, while `to<std::vector>()` materializes the
elements into a container you own (§2.3).

**Q: `chunk` vs. `join`?** — A: `chunk(n)` splits one range into consecutive subranges
of *n* (last one possibly shorter); `join` flattens a range-of-ranges into one flat
range. Both are lazy views (§2.5, §2.6).

**Q: What MSVC quirks does this chapter document?** — A: Hand-written `<=>` on the view's
iterator (defaulted spaceship is ambiguous on multi-member structs — same trap as
chapter 01, §2.8); no ranged `accumulate`/`reduce`/`ranges::count_if` in MSVC 14.44, so
the header rolls its own folds (§2.11); and this toolchain's `std::span` has no
`operator==`, so `tests/test02.cpp` compares `data()`/`size()` instead.

---

## Where the code lives

| File | What it shows |
|---|---|
| `include/stream/views.hpp` | The whole custom stack: `sliding_window_view` (lazy, sized, common-range view) with its minimal iterator, the `range_adaptor_closure` factory + `stream::windows` CPO, the `sum`/`count`/`count_if` folds, and the namespace-scope `static_assert` proofs of the view protocol. |
| `main.cpp` | `demo02` — seven live demos: filter/transform/take + `to<vector>`, zip, chunk, join, count_if/drop/reverse, the sliding-window mean pipeline, and the lazy work counter; `DEMO_CHECK`s (not `assert`) so failures survive Release builds. |
| `tests/test02.cpp` | The CTest target — re-proves the view protocol with `static_assert`s and re-checks every pipeline at runtime; `ctest` goes red if anything breaks. |
