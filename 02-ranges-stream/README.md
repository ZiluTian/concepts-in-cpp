# 02 — Ranges data-stream engine

A lazy data-processing pipeline built entirely on **C++20/23 ranges**, plus a
**custom view adapter** (a sliding window) that the standard library does not
provide — wired into the `|`-pipeline exactly like a standard view.

## Concepts illustrated

| # | Feature | Where |
|---|---------|-------|
| 1 | lazy views vs. eager containers (work only on consumption) | `main.cpp` §7 |
| 2 | the view protocol / `std::ranges::view` concept | `static_assert`s in header + tests |
| 3 | a **custom view**: `sliding_window_view<T>` (lazy, sized, common-range) | `include/stream/views.hpp` |
| 4 | a **custom view factory** + the C++23 `range_adaptor_closure` CRTP base | `include/stream/views.hpp` |
| 5 | `std::views`: `filter/transform/take/drop/reverse` | `main.cpp` |
| 6 | `std::views::zip` (pair two ranges) | `main.cpp` §2 |
| 7 | `std::views::chunk` (**C++23**) + `std::views::join` | `main.cpp` §3–4 |
| 8 | `std::ranges::to<std::vector>` (transfer ownership) | `main.cpp` §1 |
| 9 | `sized_range` / `common_range` / `input_range` concepts | header + tests |
| 10 | generic consumers: one `sum/count/count_if` that works on containers *and* views | `include/stream/views.hpp` |

## The custom view (the deep cut)

`sliding_window_view<T>` yields a `std::span<const T>` for each run of `N`
consecutive elements of a contiguous range. It is a proper, composable view:
lazy, `sized_range`, `common_range`, and a `std::ranges::view` — all proven by
`static_assert` at namespace scope (inside the class body the type is still
incomplete, so protocol proofs must live *after* the class).

```cpp
auto means = nums
    | stream::windows(3)                // custom view factory -> sliding_window_view<int>
    | std::ranges::views::transform([](std::span<const int> w) {
          double s = 0; for (int v : w) s += v; return s / 3.0;      // running mean
      });
```

### How `range | factory` actually works on MSVC

The `|` operator that makes `nums | stream::windows(3)` compile is
`std::ranges::_Pipe::operator|`, and its **right operand must be a "range
adaptor closure object"** — MSVC's concept `_Range_adaptor_closure_object`,
satisfied only by classes that derive from `std::ranges::range_adaptor_closure`
(it detects the base through the `_Pipe::_Base<Self>` CRTP tag). Every standard
factory (what `std::views::take(3)`, `std::views::filter(p)` return) derives
from it. So a custom adapter needs two pieces:

```cpp
struct sliding_window_view : std::ranges::view_base { ... };          // the VIEW
struct windows_factory : std::ranges::range_adaptor_closure<windows_factory> {
    std::size_t n;
    constexpr explicit windows_factory(std::size_t n_) noexcept : n{n_} {}
    template<std::ranges::contiguous_range Base>
    auto operator()(const Base& b) const { /* return sliding_window_view<T> */ }
};
inline constexpr struct { windows_factory operator()(std::size_t n) const; } windows{};
```

Two traps we hit, for your interview file:

1. **Forgetting the `range_adaptor_closure` base** → `no operator found for
   '|'` (the standard pipe silently SFINAEs out; the error lists unrelated
   `|` operators for `byte`, filesystem flags, …).
2. **Aggregate-initializing a closure with a base** → `windows_factory{n}` is
   *aggregate init*, and the first initializer is consumed by the (empty) base
   subobject → `too many initializers`. Fix: a user-declared constructor (this
   is why the STL's own `_Range_closure` has one).

### MSVC 14.44 gaps this project documents

- `std::span` has **no `operator==` / `<=>`** here (the standard's [span.comp]
  provides them) — compare `data()` and `size()` instead.
- The C++23 **ranged** numeric algorithms (`std::accumulate(range, init)`,
  `std::reduce(range)`) are absent, and `std::ranges` has no `count_if` —
  hence the tiny generic `stream::sum/count/count_if` helpers (a nice
  consumer-side template lesson in their own right).
- `std::ranges::views::distinct` (C++23 P2214) is not in this toolset.

## Build & run (standalone)

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\demo02.exe
```

One-line no-CMake build:

```powershell
cmd /c "call ""C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"" >NUL && cl /nologo /std:c++latest /EHsc /W4 main.cpp /I include /Fe:demo02.exe && demo02.exe"
```

## Key interview takeaways

- **Lazy vs. eager:** a `|`-pipeline is a *description* of work, not work.
  Nothing runs until the final range is consumed (`to<vector>`, a loop, a fold).
  This is why `filter | transform | take(3)` never computes the elements it
  will throw away — the demo proves it by counting side-effects before/after
  consumption.
- **A view is a range you can own cheaply.** It holds a pointer + size, copies
  in O(1), and is composable. The `view` concept is what lets the library
  enforce that a custom type participates correctly — and it is *checkable at
  compile time* (`static_assert(std::ranges::view<...>)`), which is the whole
  point of a protocol-based design.
- **The two-stage factory idiom** (CPO → closure capturing parameters → view)
  is how *every* standard view is built, and the `range_adaptor_closure` base
  is what makes a custom factory a legal `|` operand.
- **`ranges::to`** is the boundary where laziness becomes ownership.
- **`chunk` (C++23)** makes grouping trivial: `nums | views::chunk(3)` yields
  4 chunks of 10, the last one shorter — ranges handle ragged grouping for you.
