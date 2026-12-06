# Chapter 11 — Value categories, the smallest honest probe (`value-categories`)

> 🎯 **The one sentence:** a value category is a property of an *expression*, not of a
> *type*, so `<type_traits>` has no query for it — and this chapter builds the smallest
> honest reader (forwarding-reference deduction plus `decltype` at the call site) and
> proves every claim twice: with `static_assert` in the header, and with always-active
> run-time checks in the demo and the test. Read §11.1–§11.7 for the seven ideas, §11.8
> to own a change, §11.9 to run it, §11.10 to test yourself.

**How to read this chapter:** each section is bite-sized — the concrete problem, the
reader that answers it, and a **Check:** question with the answer right after it. Don't
scroll past a Check without answering it in your head. Every ```cpp fence below is a
complete program that compiles and runs standalone: the chapter's own lines appear
verbatim inside it (from `include/vcat/value_categories.hpp`), and `// <-` comments give
every other name's provenance (standard-library header, or the snippet's own proof line).

Everything lives in one header-only library, `include/vcat/value_categories.hpp`,
standard library only — no dependencies. Its `static_assert`s are the verification: the
compiler checks every claim in every translation unit that includes it. The demo
(`demo11`) runs a guided tour S1–S7; the CTest target (`test11`) re-checks every claim
plus the edges.

---

## 11.1 The problem: a value category is a property of an expression, not a type

Ask the standard library "is this an lvalue?" and you get nothing, because every trait in
`<type_traits>` is parameterized by a **type** — `std::is_lvalue_reference_v<T>` answers
"is the *type* `T` an lvalue reference?" A value category, by contrast, is a property of
an **expression**: `reading` is an lvalue, `reading + 1` is a prvalue, `std::move(reading)`
is an xvalue — three different categories, none of them a type you can hand to a trait.
There is no `std::is_rvalue_v<expr>`. The only portable readers of an expression's
category are the language's own: what template deduction does with it (§11.2), and
`decltype` at the call site (§11.4).

```cpp
// Complete program — the §11.1 teaching probe. <type_traits> asks about types;
// nothing in it asks about expressions. (All names below are standard library.)
#include <cstdio>       // <- standard library: std::printf
#include <type_traits>  // <- standard library: std::is_lvalue_reference_v

int main() {
    // A trait is parameterized by a TYPE. These are compile-time constants...
    std::printf("int& is an lvalue reference: %s\n", std::is_lvalue_reference_v<int&> ? "yes" : "no");
    std::printf("int  is an lvalue reference: %s\n", std::is_lvalue_reference_v<int>  ? "yes" : "no");
    // ...but there is no std::is_rvalue_v<expr>. `reading + 1` is an EXPRESSION; it
    // has no type to hand a trait. Its category is read by what deduction does with
    // it (§11.2) or by decltype at the call site (§11.4).
    return 0;
}
```

**Check:** why can't you write `std::is_rvalue_v<reading + 1>`? → *Every trait in
`<type_traits>` takes a **type** as its template argument, and `reading + 1` is an
expression, not a type. Its category can only be read by what template deduction does
with it (§11.2) or by `decltype` at the call site (§11.4).*

## 11.2 The reader: forwarding-reference deduction (`of`)

A **forwarding reference** is a function-template parameter written `T&&` where `T` is
deduced: an lvalue argument deduces `T` as `T1&`, an rvalue argument deduces `T` as `T1`.
That deduction is the one portable place an expression's category becomes visible as a
type — so a function template can read it back. `vcat::of` is exactly that: it takes
`T&&` and returns `category::lvalue` when the deduced `T` is an lvalue reference, else
`category::rvalue`. This is the chapter's core reader; everything else is a wrapper or a
cross-check of it.

```cpp
// Complete program — vcat::category and vcat::of are verbatim from
// include/vcat/value_categories.hpp (§11.2).
#include <cstdio>       // <- standard library: std::printf (this snippet's output)
#include <type_traits>  // <- standard library: std::is_lvalue_reference_v (of reads it)
#include <utility>      // <- standard library: std::move (an xvalue subject)

namespace vcat {

enum class category { lvalue, rvalue };

template<class T>
constexpr category of(T&&) {
    return std::is_lvalue_reference_v<T> ? category::lvalue : category::rvalue;
}

inline constexpr int seed = 42;

constexpr int make_seed() { return 42; }  // <- the chapter's own function; not a standard-library name.

} // namespace vcat

int main() {
    using namespace vcat;
    auto show = [](category c) { return c == category::lvalue ? "lvalue" : "rvalue"; };
    std::printf("seed            -> %s\n", show(of(seed)));
    std::printf("42              -> %s\n", show(of(42)));
    std::printf("std::move(seed) -> %s\n", show(of(std::move(seed))));
    std::printf("make_seed()     -> %s\n", show(of(make_seed())));
    return 0;
}
```

**Check:** for `of(seed)` and `of(42)`, what does `T` deduce to in each case? → *For the
lvalue `seed`, `T` deduces to `const int&` (an lvalue reference, because `seed` is
`constexpr int`); for the prvalue `42`, `T` deduces to `int`. `of` reads
`is_lvalue_reference_v<T>`: true for the first, false for the second.*

## 11.3 The two halves — and the rvalue trap (`is_lvalue` / `is_rvalue`)

`of` answers with an enum; `is_lvalue` and `is_rvalue` are the two boolean halves of the
same answer. The lvalue half is the obvious one: `is_lvalue_reference_v<T>` is true
exactly when the argument was an lvalue. The rvalue half is where a first attempt fails,
and it is the reason this chapter exists. For an rvalue argument the forwarding reference
deduces `T` as the **plain** type — the rvalue-ness is recorded in the parameter type
*after collapsing* (`int&&`), not in `T`. So `std::is_rvalue_reference_v<T>` asks "is `T`
itself of the form `X&&`?", answers `false` for `T = int`, and a `static_assert` built on
it does not compile. The fix reads the collapsed parameter: `is_rvalue_reference_v<T&&>`.

```cpp
// Complete program — vcat::is_lvalue and vcat::is_rvalue are verbatim from
// include/vcat/value_categories.hpp (§11.3).
#include <cstdio>       // <- standard library: std::printf
#include <type_traits>  // <- standard library: std::is_lvalue_reference_v, std::is_rvalue_reference_v
#include <utility>      // <- standard library: std::move

namespace vcat {

template<class T>
constexpr bool is_lvalue(T&&) {
    return std::is_lvalue_reference_v<T>;
}

template<class T>
constexpr bool is_rvalue(T&&) {
    return std::is_rvalue_reference_v<T&&>;  // <- the collapsed parameter type, not T
}

inline constexpr int seed = 42;

} // namespace vcat

int main() {
    using namespace vcat;
    std::printf("is_lvalue(seed)            = %s\n", is_lvalue(seed) ? "true" : "false");
    std::printf("is_rvalue(seed)            = %s\n", is_rvalue(seed) ? "true" : "false");
    std::printf("is_rvalue(std::move(seed)) = %s\n", is_rvalue(std::move(seed)) ? "true" : "false");
    // The trap this exists for: the rvalue half reads the COLLAPSED parameter T&&.
    // Bare T for an rvalue argument is the plain type, so is_rvalue_reference_v<T>
    // would answer false and the static_assert below would not compile.
    static_assert(is_rvalue(std::move(seed)), "an xvalue is an rvalue");
    return 0;
}
```

**Check:** why does `is_rvalue` read `T&&` instead of `T`? → *For an rvalue argument the
forwarding reference deduces `T` as the plain type (`int` for `std::move(seed)`); the
rvalue-ness lives in the parameter type after collapsing (`int&&`). `is_rvalue_reference_v<T>`
asks "is `T` itself `X&&`?" — false for `T = int`. `is_rvalue_reference_v<T&&>` reads the
collapsed parameter, which is `int&&` — true. (`takes_lvalue` only works by coincidence:
an lvalue's lvalue-ness *is* recorded in `T` as `int&`; no matching coincidence exists
for rvalues.)*

## 11.4 The finer split — `decltype` at the call site (and the id-expression trap)

A function parameter cannot see the finer split inside rvalues: `std::move(seed)` is an
**xvalue** (an object whose resources can be moved) and `make_seed()` is a **prvalue** (a
fresh value materialized here), yet both deduce `T` to the plain type, so `of` calls both
`rvalue`. To tell them apart you read `decltype` at the call site. One trap guards this:
a bare name is an *id-expression*, so `decltype(seed)` is the **declared** type
(`const int`), not a reference. Parenthesize to read the expression's category:
`decltype((seed))` is `const int&`. `std::move(seed)` and `make_seed()` are already
expressions, so one set of parens reads them correctly.

```cpp
// Complete program — the §11.4 teaching probe: decltype at the call site reads the
// finer split a parameter cannot see. (All std names are standard library.)
#include <cstdio>       // <- standard library: std::printf
#include <type_traits>  // <- standard library: std::is_reference_v, std::is_rvalue_reference_v, std::is_same_v
#include <utility>      // <- standard library: std::move

inline constexpr int seed = 42;

int make_seed() { return 42; }  // <- the chapter's own function; not a standard-library name.

int main() {
    // The id-expression trap: a bare name is an id-expression, so decltype(seed)
    // is the DECLARED type (const int), not a reference. Parenthesize to read the
    // expression's category: decltype((seed)) is const int&.
    std::printf("decltype(seed)           is a reference: %s\n", std::is_reference_v<decltype(seed)>       ? "yes" : "no");
    std::printf("decltype((seed))         is a reference: %s\n", std::is_reference_v<decltype((seed))>     ? "yes" : "no");
    // The finer split inside rvalues: a parameter sees both as rvalue, but decltype
    // at the call site still tells an xvalue from a prvalue.
    std::printf("decltype(std::move(seed)) is int&&:     %s\n", std::is_rvalue_reference_v<decltype(std::move(seed))> ? "yes" : "no");
    std::printf("decltype(make_seed())    is plain int:  %s\n", std::is_same_v<decltype(make_seed()), int>             ? "yes" : "no");
    return 0;
}
```

**Check:** why does `decltype(seed)` give `const int` but `decltype((seed))` give `const int&`?
→ *A bare name is an id-expression, and `decltype` of an id-expression yields the declared
type (`const int`). Wrapping it in parentheses makes it a general expression, and
`decltype` of any expression that names an object yields a reference — `const int&` for
the lvalue `seed`.*

## 11.5 The language's own dispatcher (`dispatch`)

You don't even need a trait to route by category — overload resolution does it. Two
function-template overloads, `dispatch(T&)` and `dispatch(T&&)`, form the language's own
category switch: on an lvalue both are viable but `T&` is more specialized (partial
ordering), so `T&` wins; on an rvalue only `T&&` is viable. Both must be `constexpr` so
the result can be checked with `static_assert`. This is the same machinery the standard
library's own tags and `std::forward` rely on.

```cpp
// Complete program — vcat::dispatch is verbatim from
// include/vcat/value_categories.hpp (§11.5).
#include <cstdio>       // <- standard library: std::printf
#include <utility>      // <- standard library: std::move

namespace vcat {

enum class category { lvalue, rvalue };

template<class T> constexpr category dispatch(T&) { return category::lvalue; }
template<class T> constexpr category dispatch(T&&) { return category::rvalue; }

inline constexpr int seed = 42;

constexpr int make_seed() { return 42; }  // <- the chapter's own function; not a standard-library name.

} // namespace vcat

int main() {
    using namespace vcat;
    auto show = [](category c) { return c == category::lvalue ? "lvalue" : "rvalue"; };
    std::printf("dispatch(seed)            -> %s\n", show(dispatch(seed)));
    std::printf("dispatch(std::move(seed)) -> %s\n", show(dispatch(std::move(seed))));
    std::printf("dispatch(make_seed())     -> %s\n", show(dispatch(make_seed())));
    static_assert(dispatch(seed) == category::lvalue, "T& wins on an lvalue");
    static_assert(dispatch(std::move(seed)) == category::rvalue, "T&& wins on an rvalue");
    return 0;
}
```

**Check:** why does `dispatch(seed)` pick the `T&` overload and not the `T&&` one? → *On
an lvalue both overloads are viable, but `T&` is more specialized than `T&&` (partial
ordering of the function templates: `T&&` can bind everything `T&` can and more), so `T&`
wins for lvalues; `T&&` only for rvalues, where `T&` is not viable.*

## 11.6 Forwarding and the strict knob (`relay`, `proven`)

`relay` is the shape of every `std::forward`-based wrapper in the standard library: it
takes `T&&`, hands the argument on with `std::forward<T>(x)` — which **restores the
argument's original value category** — and classifies what actually arrived. An lvalue
stays an lvalue, an rvalue stays an rvalue; nothing is lost in the hop. `proven` is the
strict knob: the same body, but `consteval`, so it refuses any call that is not a constant
expression and the decision cannot be deferred to run time. `std::forward<T>(x)` is the
standard library's category-restoring cast (from `<utility>`): for a deduced `T` that is
an lvalue reference it yields an lvalue, otherwise an rvalue reference.

```cpp
// Complete program — vcat::of, vcat::proven, and vcat::relay are verbatim from
// include/vcat/value_categories.hpp (§11.6).
#include <cstdio>       // <- standard library: std::printf
#include <type_traits>  // <- standard library: std::is_lvalue_reference_v
#include <utility>      // <- standard library: std::move, std::forward

namespace vcat {

enum class category { lvalue, rvalue };

template<class T>
constexpr category of(T&&) {
    return std::is_lvalue_reference_v<T> ? category::lvalue : category::rvalue;
}

template<class T>
consteval category proven(T&& x) {
    return of(std::forward<T>(x));
}

template<class T>
constexpr category relay(T&& x) {
    return of(std::forward<T>(x));
}

inline constexpr int seed = 42;

constexpr int make_seed() { return 42; }  // <- the chapter's own function; not a standard-library name.

} // namespace vcat

int main() {
    using namespace vcat;
    auto show = [](category c) { return c == category::lvalue ? "lvalue" : "rvalue"; };
    // relay: perfect forwarding preserves the caller's category.
    std::printf("relay(seed)            -> %s\n", show(relay(seed)));
    std::printf("relay(std::move(seed)) -> %s\n", show(relay(std::move(seed))));
    // proven: consteval — compile-time subjects only. These compile because the
    // subjects are constant expressions; a runtime subject would not.
    static_assert(proven(seed) == category::lvalue, "consteval lvalue");
    static_assert(proven(std::move(seed)) == category::rvalue, "consteval xvalue");
    std::printf("proven(...)            -> checked by static_assert (compile-time)\n");
    return 0;
}
```

**Check:** what does `std::forward<T>(x)` do inside `relay` that makes it "perfect"? →
*It restores the argument's original value category as the argument is handed on: an
lvalue argument stays an lvalue, an rvalue argument stays an rvalue. So `relay` classifies
(and could forward) without losing the caller's category.*

## 11.7 The compile-time boundary — what `static_assert` can see

Every reader above is `constexpr`, so it is tempting to prove a category with
`static_assert`. But `static_assert` demands a **constant expression**, and that is a
stricter bar than "the function is `constexpr`". `edit + 1` is genuinely a prvalue and
`of` classifies it correctly — but `+` must read `edit`'s value, and `edit` aliases the
run-time variable `reading`, whose value is only known at run time. Reading a run-time
value inside a constant expression is ill-formed, so `static_assert(of(edit + 1) ==
category::rvalue)` does not compile — *even though the predicate would answer `true`*.
The contrast is the lesson: `std::move(x)` and a bare `x` do not read the value, so *they*
can be `static_assert`ed. An expression carrying a run-time value can only be checked at
run time, or over a `constexpr` subject.

```cpp
// Complete program — the §11.7 teaching probe: an arithmetic result on a runtime object
// is an rvalue, but static_assert cannot read a runtime value. (The chapter readers
// of() and is_rvalue() are verbatim from include/vcat/value_categories.hpp.)
#include <cstdio>       // <- standard library: std::printf
#include <type_traits>  // <- standard library: std::is_rvalue_reference_v
#include <utility>      // <- standard library: std::move

namespace vcat {

enum class category { lvalue, rvalue };

template<class T>
constexpr category of(T&&) {
    return std::is_lvalue_reference_v<T> ? category::lvalue : category::rvalue;
}

template<class T>
constexpr bool is_rvalue(T&&) {
    return std::is_rvalue_reference_v<T&&>;
}

} // namespace vcat

int main() {
    using namespace vcat;
    int reading = 42;          // <- a RUNTIME object: its value is not a constant expression.
    int& edit = reading;       // <- an alias for that runtime object.
    // At run time, of() classifies the arithmetic result (a prvalue) correctly:
    category got = of(edit + 1);
    std::printf("of(edit + 1)        -> %s\n", got == category::lvalue ? "lvalue" : "rvalue");
    std::printf("is_rvalue(edit + 1) = %s\n", is_rvalue(edit + 1) ? "true" : "false");
    // But static_assert(of(edit + 1) == category::rvalue) would NOT compile:
    // edit + 1 reads reading's value, and reading is not usable in a constant
    // expression. std::move(x) and a bare x do not read the value, so THEY can be
    // static_asserted. The run-time check above is the honest proof here.
    return 0;
}
```

**Check:** why does `static_assert(of(edit + 1) == category::rvalue)` fail with "non-constant
condition" even though `of` is `constexpr`? → *Because `static_assert` requires its
condition to be a constant expression, and `edit + 1` reads the value of `edit` — which
aliases the run-time variable `reading`. Reading a run-time value is not allowed in a
constant expression, so the argument itself disqualifies the call, before `of`'s body is
ever considered. The fix: check at run time, or use a `constexpr` subject.*

## 11.8 Your turn: forward an arithmetic result

One small task, five minutes, in `main.cpp`:

1. **Predict first.** S7 checks that `of(edit + 1)` is an rvalue. Predict: is
   `relay(edit + 1)` also an rvalue? (Write the answer down BEFORE building.)
2. **Insert.** In S7's block in `main.cpp`, add one line:
   `DEMO_CHECK(relay(edit + 1) == category::rvalue);`
3. **Verify.** `cmake --build build --config Release` then
   `.\build\Release\demo11.exe`. It should still print `demo11: all in-demo checks passed`.
   If your prediction was wrong, remember that `relay` restores the argument's category
   with `std::forward` — a prvalue stays a prvalue (§11.6).

## 11.9 Run it yourself

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure   # the CTest target
.\build\Release\demo11.exe                              # the demo
```

The demo prints one line per scene S1–S7 — including
`S3: dispatch — T& and T&& overloads; partial ordering picks T& on lvalues` and
`S7: edit+1 is an rvalue at run time, but static_assert cannot read a run-time value` —
and finishes with `demo11: all in-demo checks passed`, exiting 0. Every claim is checked
with `DEMO_CHECK` — a real runtime check, not `assert`, so it survives Release builds
(which define `NDEBUG` and compile `assert` out); a failing check prints the condition and
exits 1. `ctest` prints `test11: OK (all checks passed)` when the same behavior holds
under the test harness. The header's `static_assert`s are the compile-time half: they run
in every translation unit, including the demo and the test.

## 11.10 ❓ Interview

**Q: What is the difference between an lvalue, an rvalue, and an xvalue?** → *An lvalue
names an existing object (it has identity); an rvalue is a value that can be moved from;
an xvalue is an object whose resources can be stolen — the result of `std::move`, or a
non-reference member access. A function parameter sees lvalue vs. rvalue but cannot see
the xvalue/prvalue split (§11.1, §11.4).*

**Q: Why does `std::move(x)` not move anything?** → *It is only a cast to an rvalue
reference (`static_cast<remove_reference_t<T>&&>`). It makes `x` eligible for a move
constructor but performs no move itself; the actual move happens when a constructor or
assignment binds to that rvalue reference (§11.4).*

**Q: What is a forwarding reference, and how do you detect an rvalue in one?** → *A
function-template parameter `T&&` with deduced `T`: an lvalue deduces `T` as `T&`, an
rvalue as `T`. Read the category with `is_lvalue_reference_v<T>` — or, for the rvalue
half, `is_rvalue_reference_v<T&&>`, because bare `T` is the plain type for an rvalue
argument (§11.2, §11.3).*

**Q: Why does `static_assert(f(x))` sometimes fail with "not a constant expression" even
when `f` is `constexpr`?** → *Because the argument expression must itself be a constant
expression. If `x` reads the value of a run-time variable, the argument is disqualified
before `f`'s body is considered. Check such expressions at run time, or over a `constexpr`
subject (§11.7).*

**Q: What does `decltype((x))` give that `decltype(x)` does not?** → *`decltype((x))` is
always a reference reflecting the expression's category (`int&` for an lvalue, `int&&` for
`std::move(x)`); `decltype(x)` for a bare name is the declared type, not a reference. The
extra parentheses turn the id-expression into a general expression (§11.4).*

**Q: How does perfect forwarding preserve an argument's category?** → *`std::forward<T>(x)`
in a forwarding reference restores the original category — an lvalue stays an lvalue, an
rvalue stays an rvalue — as the argument is handed on, so a wrapper never loses the
caller's category (§11.6).*

---

## Where the code lives

| File | What it shows |
|---|---|
| `include/vcat/value_categories.hpp` | The whole reader, header-only: `category`, `of` (§11.2), `is_lvalue`/`is_rvalue` (§11.3), `dispatch` (§11.5), `proven`/`relay` (§11.6), and the `static_assert` suite that verifies every claim at compile time — including the `decltype` cross-checks (§11.4). |
| `main.cpp` | `demo11` — a guided tour S1–S7: the four expression shapes, the two halves, dispatch, the consteval knob, forwarding, `decltype` at the call site, and the compile-time boundary; always-active `DEMO_CHECK`s (not `assert`) so failures survive Release builds. |
| `tests/test11.cpp` | The CTest target — re-checks every demo claim at runtime plus the edges the demo skips (string literals, arrays, function designators, pointers, member/lambda calls, arithmetic results); prints `test11: OK (all checks passed)` or lists failures and exits non-zero. |
| `CMakeLists.txt` | Builds `demo11` + `test11` with `/std:c++latest /W4 /EHsc /permissive-` under MSVC and registers `test11` with CTest. |