# 04 — `consteval` DSL: a compiler that runs at compile time

A compile-time domain-specific language built on **`consteval`** (C++20
*immediate functions*). Everything "computed" in this project is computed by
the compiler: the object file contains answers, not code to find them. The
pieces:

- a minimal **`cstring<N>`** (the standard has no compile-time string —
  P2278-style),
- a **type-level expression AST** (`2 + 3 * 4` is a *type*),
- a **`consteval` recursive-descent parser** for integer arithmetic,
- a **`consteval` FSM** that validates `#RRGGBB` with a failing-position
  report,
- **`consteval` policy dispatch** (integer sqrt, two algorithms chosen at
  compile time).

## Concepts illustrated

| # | Feature | Where |
|---|---------|-------|
| 1 | `consteval` vs `constexpr` (immediate functions; non-constant use is a hard error) | `ct::parse`, `ct::parse_rgb`, `ct::isqrt` |
| 2 | compile-time string: `cstring<N>` (consteval converting ctor) + `str_span` view | `include/cdsl/constdsl.hpp` |
| 3 | **the type system as storage**: `lit<2>() + lit<3>() * lit<4>()` has type `add<num<2>, mul<num<3>, num<4>>>` | `main.cpp` S2 + header |
| 4 | a type-level interpreter: `eval<T>()` walks the AST type; `depth<T>` measures it | header + S2 |
| 5 | concepts-gated operator overloads (a runtime `int` cannot enter the DSL) | `concept ast` |
| 6 | **one implementation, two worlds**: `constexpr parse_span()` runs at compile time AND on runtime `std::string_view` | S3, S6 |
| 7 | error handling that works inside constant evaluation: hand-rolled `result<T>` (preview of C++23 `std::expected`) | parser, `parse_rgb` |
| 8 | `consteval` + `if constexpr` policy dispatch (zero runtime dispatch cost) | `ct::isqrt<policy>` |
| 9 | values-in-types: why leaves are `lit<V>()` (template argument) — a type may only depend on template parameters, never on function arguments | header comment |
| 10 | `static_assert` as the test harness: ~30 compile-time proofs in the header | header bottom |

## The deep cut: "the expression is its type"

```cpp
constexpr auto e = lit<2>() + lit<3>() * lit<4>();
//   e has the type  add<num<2>, mul<num<3>, num<4>>>
//   the value 14 is encoded in the TYPE arguments, not in any object

static_assert(ct::eval<decltype(e)>() == 14);
static_assert(ct::depth<decltype(e)>::value == 3);   // the tree's shape, at compile time
```

- `lit<V>()` puts a value into a type (the value **must** be a template
  argument — a type can never depend on a runtime argument).
- The operators are *constrained* (`requires ast<A> && ast<B>`), so `2 + 3`
  on plain `int` still uses the built-in operator: the DSL cannot silently
  mix in a runtime value.
- `eval<T>()` is the interpreter: a recursive walk over the type tree
  (`if constexpr` on the node's `tag`). It is `constexpr`, not `consteval`:
  in a constant context the compiler folds the whole walk into a constant;
  at runtime it is just branches on constants. Same code, both worlds.

## The deep cut #2: a parser in constant evaluation

`ct::parse("2 + 3 * 4")` runs a full recursive-descent parser
(`expr → term → factor`, left-associative, unary minus, parens, div-by-zero
rejected) **during compilation**. The interesting constraints:

- a `consteval` error path **cannot throw** to a potentially-constant
  caller — so the API returns `result<T> { ok, value }` (the shape of
  C++23 `std::expected`, which project 05 uses for real).
- the *implementation* is `constexpr` over a `(const char*, size)` span, so
  the exact same parser handles runtime `std::string_view` input — the demo
  proves the two worlds agree on 100,000 runtime parses.

## Build & run (standalone)

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\demo04.exe
```

One-line no-CMake build:

```powershell
cmd /c "call ""C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"" >NUL && cl /nologo /std:c++latest /EHsc /W4 main.cpp /I include /Fe:demo04.exe && demo04.exe"
```

## Demo transcript (what the checks assert)

- **S1 — `cstring`:** `"concepts"`: size 8, `starts_with("con")`, `substr(3,4)` == `"cept"`.
- **S2 — AST:** `2+3*4 == 14` (top tag = add, depth 3), `-(2+3)*4 == -20`,
  `10-3-2 == 5` (left-associativity), `ast<int>` is false.
- **S3 — parser:** compile-time values `{7, 9, 5, -3, 2}` == runtime values;
  `1/0`, `2 +`, `(2+3` rejected.
- **S4 — rgb FSM:** `#FF8040 → (255,128,64)`; failing positions: `#GG0000→1`,
  `##ff8040→1`, `#ff80→5`, `#ff80401→7`, `x000000→0`.
- **S5 — isqrt:** newton and scan agree on `0/1/2/15/9999/10000`, and the
  u32 edge `2147395600 → 46340` (largest `n` with `n²` fitting in `uint32_t`).
- **S6 — scale:** 100,000 runtime parses, zero mismatches vs the compile-time 14.

## Key interview takeaways

- **`consteval` is a contract, `constexpr` is a permission.** `constexpr`
  says "you *may* use me at compile time"; `consteval` says "you *must*".
  A DSL wants the must: using `ct::parse` on a runtime variable is a
  compile error, not a performance surprise.
- **Constant evaluation has no exceptions and no `std::string`.** Error
  reporting is by return value (`result<T>`); text is by owned bytes
  (`cstring`) or a borrowed span. This is why `std::expected` (C++23) is the
  natural runtime cousin of everything in this project.
- **Values live in template arguments.** `lit<2>()` (not `lit(2)`) because
  a type can only depend on *template parameters*. The price: the DSL is
  spelled with `<>`; the payoff: the expression *is* its type, and the
  compiler can reason about it (fold it, measure its `depth`, reject
  illegal mixes via concepts).
- **One `constexpr` core, many entry points.** The parser is `constexpr`;
  `parse` is a thin `consteval` wrapper for literals. You get compile-time
  proofs *and* runtime behavior from a single implementation — and the
  "zero cost of the abstraction" claim becomes demonstrable (S6).
- **`if constexpr` + a policy template = compile-time strategy pattern.**
  Two correct integer-sqrt algorithms, one instantiated, no branch, no
  vtable, no policy object: the choice is a type-level decision.
