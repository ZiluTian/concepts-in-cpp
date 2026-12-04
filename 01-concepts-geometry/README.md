# 01 — Concepts-driven geometry animation engine (`geo`)

A small **mini geometry animation engine** used to teach **C++20 concepts** on a
concrete, *running* domain. Bodies carry local vertices plus kinematics
(position / velocity / spin); the engine integrates them each fixed tick, bounces
them off the bounds, and rasterises an ASCII frame. The engine is written against
a concept (`renderable`), so it never names a concrete shape type — the same
open/closed discipline a real renderer uses.

Every construct maps to a real interview question.

## Concepts illustrated

| # | Feature | Where |
|---|---------|-------|
| 1 | atomic vs. composite concepts (`scalar`) | `geo.hpp` §1 |
| 2 | **requires-expression** concepts (`vec2_like`, `renderable`) | `geo.hpp` §1, §4 |
| 3 | constrained functions + `requires` clauses (`rotate`, `distance`) | `geo.hpp` §3 |
| 4 | `std::same_as` / `std::convertible_to` | `geo.hpp` §1, §4, §8 |
| 5 | three-way comparison + the **MSVC defaulting quirk** | `Vec2::operator<=>` |
| 6 | `if constexpr` compile-time branching (`quantize`) | `geo.hpp` §3 |
| 7 | partial ordering of constraints (`damping` overloads) | `geo.hpp` §5 |
| 8 | SFINAE vs. concepts (the `dot_sfinae` contrast) | `geo.hpp` §6 |
| 9 | `static_assert` as compile-time proof | `geo.hpp` §8, tests |

## The engine (the deep cut)

```cpp
template<class R>
concept renderable = requires(const R& r) {
    { r.vertices() } -> std::same_as<std::span<const Vec2<double>>>;
};
```

`Body`, `Triangle`, and `Square` all satisfy `renderable`; the engine's
`Scene` stores `Body`s, integrates them (`step`), and rasterises them (`frame`).
Because the consumer is constrained by the concept, you can add a new shape type
later **without touching the engine** — that is open/closed extension, enforced
by the type system instead of by inheritance.

The per-tick math is also concept-constrained: `rotate` works on any
`vec2_like` (not just `Vec2`), and `distance` carries a `requires std::same_as`
clause so a distance is only meaningful between identical point types.

### The MSVC spaceship quirk

`auto operator<=>(const Vec2&) = default;` is **ambiguous** for a struct with two
comparable members (MSVC offers both the rewritten and synthesized forms and
cannot rank them — C2610/C2666). The fix is a hand-written lexicographic
comparison. This is a real, reproducible compiler limitation.

## Build & run (standalone)

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\demo01.exe
```

The demo prints the concept math, then steps the engine and rasterises a frame.

## Key interview takeaways

- **A concept is a compile-time contract.** `renderable<Body>` being true is a
  fact the compiler checks, not a convention you hope holds.
- **Concepts beat SFINAE** for readability: a violated constraint says
  "`renderable<R>` is false", not a wall of substitution failures.
- **Partial ordering** makes the *most* constrained overload win
  (`floating_point` over `scalar`), which is how you dispatch on precision.
- **`if constexpr`** discards the untaken branch entirely, so you can call
  type-specific functions (like `std::round`) without SFINAE tricks.
- **`static_assert` is a test that runs at compile time** — the build is the
  first line of defence.
