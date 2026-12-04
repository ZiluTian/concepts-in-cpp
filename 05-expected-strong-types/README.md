# Chapter 05 — `std::expected` and strong types (`expected-strong-types`)

> 🎯 **The one sentence:** failure is a *value you can name* — `std::expected<T, E>` is
> the `optional` that tells you **why** it is empty, and a **strong type** (`Meters` is
> not a `double`) turns a domain rule into a compile error. Read §5.1–§5.4 for the
> error-as-value half, §5.5–§5.7 for the newtype half, §5.8–§5.9 to chain them into a
> flat pipeline, §5.12 to test yourself.

**How to read this chapter:** each section is bite-sized — a plain-English explanation,
a small snippet taken verbatim from the library, and a **Check:** question with the
answer right after it. Don't scroll past a Check without answering it in your head.

---

## 5.1 Exceptions vs. error-as-value

C++ gives you two ways to say "this failed": throw (the stack unwinds and the caller may
never see it) or return an error code (easy to ignore). `std::expected<T, E>` picks the
second road but makes it hard to ignore: the error is a *value*, and its type `E` is part
of the function's signature — `expected<int, err>` and `expected<int, other_err>` are
unrelated types, so a caller cannot quietly drop the failure channel. This chapter uses
one enum for both parse failures and business failures: in a pipeline the error type
travels with the value, and one type is simpler than converting at every hop.

```cpp
#include <cstdio>   // <- std::printf

// err is USER-DEFINED, not standard library: this chapter's one error type for
// the whole pipeline, declared verbatim in include/strong/strong.hpp (it lives
// in namespace exs there; shown here at global scope so the snippet stands alone):
enum class err {            // <- one error type for the whole pipeline
    empty,        // input was empty
    trailing,     // something after the number (also: no match at all)
    out_of_range, // overflow/underflow (from_chars' result_out_of_range)
    not_found,    // business lookup failed
};

int main() {
    std::printf("err cases: empty=%d trailing=%d out_of_range=%d not_found=%d\n",
                (int)err::empty, (int)err::trailing, (int)err::out_of_range, (int)err::not_found);
    // prints: err cases: empty=0 trailing=1 out_of_range=2 not_found=3
}
```

**Check:** when is an exception still the right tool? → *For truly exceptional states —
things with no sensible recovery at the call site (allocation failure, a broken
invariant). For **expected** failures like bad input or a missing key, return `expected`:
the failure becomes part of the API instead of an unwound stack.*

## 5.2 `std::expected<T, E>`: the optional that names WHY

Three accessors define the type: `has_value()` (which state am I in?), `value()` (the
`T`), and `error()` (the `E`). You build the error state with `std::unexpected(err)` and
switch back with `emplace`. One surprise for interviews: a default-constructed
`expected<std::string, err>` is **not** valueless — when `T` is not `void`, the default
constructor puts you in the *value* state with `T` value-initialized. (C++23 also
specifies a free `std::unexpect` for the one-step form; this MSVC build predates it, so
the code uses `= std::unexpected(...)` instead.)

```cpp
#include "strong/strong.hpp"   // <- chapter header (compile with -I include); provides err
#include <cstdio>              // <- std::printf

using namespace exs;   // <- err lives in namespace exs

// check and failures are chapter-defined (tests/test05.cpp), declared verbatim
// here so the excerpt's check(...) calls resolve:
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}

int main() {
    // --- the snippet (verbatim from the chapter) ---
    std::expected<std::string, err> box;              // <- default ctor: VALUE state
    check(box.has_value() && box.value().empty(), "default expected is the value state");
    box = std::unexpected(err::empty);                // <- switches to the error state
    check(!box.has_value(), "std::unexpected switches to the valueless state");
    box.emplace(std::string("hi"));
    check(box.has_value() && box.value() == "hi", "emplace value");
    box = std::unexpected(err::not_found);
    check(!box.has_value(), "assignment switches to error state");
    std::printf("state transitions checked; failures=%d\n", failures);
    // prints: state transitions checked; failures=0
}
```

**Check:** what state is a default-constructed `expected<std::string, err>` in —
valueless or holding a value? → *The **value** state: `has_value()` is true and `value()`
is the empty string. Even `expected<void, E>` defaults to the value state (success),
because there is no value to hold.*

## 5.3 The trap: `value()` on a valueless expected

`value()` is the happy-path accessor — and calling it on a valueless expected throws
`std::bad_expected_access<E>`. Note the template argument: it is the **error** type, not
the value type, because the exception carries the error out. It is a catchable, named
exception — not a precondition crash — but it still means you skipped the `has_value()`
check. The demo proves the throw and the exact type to catch:

```cpp
#include "strong/strong.hpp"   // <- chapter header (compile with -I include); provides err
#include <cstdio>              // <- std::printf

using namespace exs;   // <- err lives in namespace exs

int main() {
    // --- the snippet (verbatim from the chapter) ---
    std::expected<int, err> e4 = std::unexpected(err::not_found);
    bool threw = false;
    try {
        (void)e4.value();                         // <- throws bad_expected_access<err>
    } catch (const std::bad_expected_access<err>&) {
        threw = true;
    }
    std::printf("caught bad_expected_access<err>: threw=%d\n", (int)threw);
    // prints: caught bad_expected_access<err>: threw=1
}
```

**Check:** why is it `bad_expected_access<err>` and not `bad_expected_access<int>`?
→ *The template parameter is `E`, the error type — the exception carries the error value
out of the throw site, so you catch `<err>`, not `<int>`.*

## 5.4 `std::from_chars`: allocation-free parsing (and its quirks)

`std::from_chars` is the textbook producer of an `expected`: `noexcept`, no allocation,
no exceptions — it reports failure as a pair of *where it stopped* (`ptr`) and *why it
stopped* (`ec`, a `std::errc`). Two failure modes map onto the enum, and a third check
catches everything else. It is also **strict**: it does not skip leading whitespace, and
it recognizes only the minus sign, never `'+'` — so `"+7"` and `" 12"` both land in the
trailing-junk check, and an unsigned type simply matches nothing for `"-1"` (rejection,
not wraparound).

```cpp
#include <charconv>      // <- std::from_chars
#include <expected>      // <- std::expected, std::unexpected
#include <string_view>   // <- std::string_view
#include <type_traits>   // <- std::integral
#include <cstdio>        // <- std::printf

// err is USER-DEFINED (this chapter, namespace exs); declared verbatim from
// include/strong/strong.hpp:
enum class err {
    empty,        // input was empty
    trailing,     // something after the number (also: no match at all)
    out_of_range, // overflow/underflow (from_chars' result_out_of_range)
    not_found,    // business lookup failed
};

// parse_int is chapter-defined (include/strong/strong.hpp). The snippet below is
// its from_chars core, verbatim; the empty-check and `Int v{}` are parse_int's
// remaining lines, added here so the excerpt compiles as a whole:
template<class Int>
    requires std::integral<Int>
std::expected<Int, err> parse_int(std::string_view sv) noexcept {
    if (sv.empty()) return std::unexpected(err::empty);
    Int v{};
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), v, 10);
    //      ^ structured binding: where it stopped + why
    if (ec == std::errc::result_out_of_range) return std::unexpected(err::out_of_range);
    if (ptr != sv.data() + sv.size())         return std::unexpected(err::trailing);
    // NOTE (verified against cppreference + MSVC 14.44): from_chars is strict —
    // it does NOT skip leading whitespace (" 12" yields ptr == first char), and
    // it recognizes ONLY the minus sign, never '+' ("+7" matches nothing; even
    // '-' is accepted only for signed types). Both land in the trailing check.
    return v;
}

int main() {
    std::printf("parse_int<int>(\"123\")=%d;  \"12x\" trailing=%d;  \"\" empty=%d\n",
                parse_int<int>("123").value_or(-1),
                (int)(parse_int<int>("12x").error() == err::trailing),
                (int)(parse_int<int>("").error() == err::empty));
    // prints: parse_int<int>("123")=123;  "12x" trailing=1;  "" empty=1
}
```

Reading that first line piece by part:

1. `std::from_chars` takes four arguments: where the text starts (`sv.data()`), one past its end (`sv.data() + sv.size()`), the variable to write the parsed number into (`v`), and the numeric base (`10`).
2. It returns *one* struct with two fields; `const auto [ptr, ec]` is a **structured binding** that splits that single return value into two names — `ptr` points at the first character that was *not* parsed, `ec` is the `std::errc` saying why.
3. The two `if`s classify the failure: `ec == result_out_of_range` → overflow; `ptr` short of the end → trailing junk; anything else falls through to `return v`, the success path.

**Check:** what error does `parse_int<int>("+7")` return, and why? →
*`err::trailing`. `from_chars` recognizes only the minus sign — never `'+'` — so the
`+` matches nothing and falls into the trailing-junk check. `tests/test05.cpp` proves
this (and `" 12"`, and unsigned `"-1"`).*

## 5.5 Strong types: a `Meters` that is not a `double`

The newtype pattern: `strong<T, Id>` wraps a value in a distinct type keyed by an empty
tag. The compiler enforces the domain rule by finding **no** matching operator —
`Meters + Seconds` is a compile error, not a runtime bug. The wrapper never leaks: the
constructor is `explicit` and there is no conversion operator back, so `value()` is the
only, greppable boundary. The header even proves the absence at compile time with
`static_assert(!std::convertible_to<Meters, double>)`.

```cpp
#include <cstdio>   // <- std::printf

// strong<T, Id> is USER-DEFINED, not standard library: this chapter's newtype.
// Declared verbatim from include/strong/strong.hpp; the snippet shows the class
// head through value(), and the closing brace completes it (the +,-,*,/,...
// operators the header also defines are §5.6):
template<class T, class Id>
class strong {
    T v_;

public:
    using value_type = T;

    constexpr explicit strong(T v) noexcept : v_(v) {}   // <- explicit: no implicit escape
    // The only way out: explicit, named, greppable.
    constexpr T value() const noexcept { return v_; }    // <- the only boundary out
};

struct meter_tag;   // <- a domain tag (the Meters domain; the full set is §5.6)
using Meters = strong<double, meter_tag>;

int main() {
    Meters m{3.0};        // <- explicit ctor: the value must be spelled out
    // Meters bad = 3.0;  // <- ILL-FORMED: no implicit double -> Meters conversion
    std::printf("Meters{3.0}.value() = %g\n", m.value());
    // prints: Meters{3.0}.value() = 3
}
```

## 5.6 Domains: tags make unrelated types

Each domain is a distinct empty struct. `Meters` and `Seconds` wrap the same `double`
but are unrelated types, so operations exist only *within* a domain: `+`/`-` for the same
type, `*` with a plain scalar, and `/` of two same-domain operands — whose result is a
plain `double`, because the unit cancels. Cross-domain operations simply have no candidate
overload; the type system says no at compile time.

```cpp
#include <compare>   // <- std::strong_ordering (operator<=> below)
#include <cstdio>    // <- std::printf

// strong<T, Id> is USER-DEFINED (this chapter), declared verbatim from
// include/strong/strong.hpp — the newtype the domains below are built from:
template<class T, class Id>
class strong {
    T v_;

public:
    using value_type = T;

    constexpr explicit strong(T v) noexcept : v_(v) {}

    // The only way out: explicit, named, greppable.
    constexpr T value() const noexcept { return v_; }

    // Same-domain arithmetic (same type => same unit, by construction).
    friend constexpr strong operator+(strong a, strong b) noexcept { a.v_ += b.v_; return a; }
    friend constexpr strong operator-(strong a, strong b) noexcept { a.v_ -= b.v_; return a; }

    // Scalar mixing: Meters * 2.5 is still Meters.
    friend constexpr strong operator*(strong a, double s) noexcept { a.v_ *= s; return a; }
    friend constexpr strong operator*(double s, strong a) noexcept { return a * s; }

    // Same-unit ratio: the unit cancels, the result is a plain double.
    friend constexpr double operator/(strong a, strong b) noexcept { return a.v_ / b.v_; }

    // C++20 is supposed to synthesize ==/!= from a user-declared
    // operator<=>, but MSVC 14.44 does not (verified with a standalone
    // probe): hand-write ==, and != falls out of it via the standard
    // rewrite rule (a user-declared == generates a candidate !=).
    friend constexpr bool operator==(strong a, strong b) noexcept { return a.v_ == b.v_; }

    constexpr auto operator<=>(const strong& o) const noexcept { return v_ <=> o.v_; }
};

// --- the snippet (verbatim from the chapter) ---
// Concrete domains (tags are distinct types => distinct strong types):
struct meter_tag;
struct second_tag;
struct user_id_tag;
struct order_id_tag;

using Meters  = strong<double, meter_tag>;   // <- unrelated to Seconds and UserId
using Seconds = strong<double, second_tag>;
using UserId  = strong<int, user_id_tag>;
using OrderId = strong<int, order_id_tag>;

int main() {
    const Meters sum = Meters{3.0} + Meters{4.0};      // same-domain + : 7 m
    const double ratio = Meters{10.0} / Meters{4.0};   // same-unit / : unit cancels -> 2.5
    std::printf("3m + 4m = %g m;  10m / 4m = %g (unit cancels)\n", sum.value(), ratio);
    // prints: 3m + 4m = 7 m;  10m / 4m = 2.5 (unit cancels)
    // Meters{1.0} + Seconds{1.0} is a COMPILE ERROR (no candidate overload) —
    // the type system says no; that absence is the proof and cannot be written
    // in compilable code.
}
```

Why every operation is written by hand, piece by part:

1. None of the operators listed above is synthesized by the compiler — each is a hand-written `friend` function declared inside `strong` (the header defines `+`, `-`, `*`, `/`, `==`, `<=>`). The built-in operators of the wrapped `double` do not apply: `Meters` is a distinct class type, not a `double`.
2. Each body applies the built-in operator to the two wrapped values — `a.v_ + b.v_` — and wraps the result back into the same domain.
3. The domain rule is therefore enforced by *absence*: `Meters + Seconds` has no hand-written candidate and no built-in one either — the call has no viable overload, which is a compile error.

**Check:** what is the type of `Meters{10.0} / Meters{4.0}`, and why is that legal?
→ *A plain `double` (`2.5`). Dividing two same-unit quantities cancels the unit — `/`
is the only operator allowed to escape the domain, and the demo checks it equals `2.5`.*

## 5.7 Strong IDs as map keys

A strong type costs one `value()` call and buys compile-time domain rules — and it still
works as an `unordered_map` key once you specialize `std::hash`. The specialization
delegates to `std::hash<int>` through the explicit `value()` boundary. One MSVC rule:
the specialization must live in `namespace std` — the namespace of the *primary*
template — or the compiler rejects it.

```cpp
#include <functional>      // <- std::hash
#include <string>          // <- std::string (map value)
#include <unordered_map>   // <- std::unordered_map
#include <cstdio>          // <- std::printf

namespace exs {
// strong<T, Id> and the UserId domain are chapter-defined
// (include/strong/strong.hpp); minimal form here — the explicit ctor and
// value() (which the specialization below calls), plus the same-domain ==
// that an unordered_map key needs:
template<class T, class Id>
class strong {
    T v_;
public:
    constexpr explicit strong(T v) noexcept : v_(v) {}
    constexpr T value() const noexcept { return v_; }
    friend constexpr bool operator==(strong a, strong b) noexcept { return a.v_ == b.v_; }
};
struct user_id_tag;
using UserId = strong<int, user_id_tag>;
} // namespace exs

// --- the snippet (verbatim from the chapter) ---
namespace std {                                   // <- must be std: it specializes std::hash
template<>
struct hash<exs::UserId> {
    std::size_t operator()(const exs::UserId& u) const noexcept {
        return std::hash<int>{}(u.value());       // <- through the explicit boundary
    }
};
} // namespace std

int main() {
    std::unordered_map<exs::UserId, std::string> people;
    people[exs::UserId{7}]  = "alice";
    people[exs::UserId{11}] = "bob";
    std::printf("map size=%zu;  map[UserId{7}]=%s (hash makes UserId a valid key)\n",
                people.size(), people[exs::UserId{7}].c_str());
    // prints: map size=2;  map[UserId{7}]=alice (hash makes UserId a valid key)
}
```

Reading the specialization piece by part:

1. `template<>` — an empty template parameter list — marks a **full specialization**: this definition replaces `std::hash` for exactly one type, `exs::UserId`, which the class head `hash<exs::UserId>` names.
2. `std::hash<int>{}` builds a temporary `std::hash<int>` object — the `{}` is braced initialization of a functor.
3. `(u.value())` then immediately calls that object's `operator()`: the hash of the raw `int`, extracted through the explicit boundary.

**Check:** why must the `std::hash` specialization live in `namespace std`? → *Because
it specializes the primary template `std::hash`, which lives in `std`. Nested inside
another namespace it would become `exs::std::hash`, which MSVC rejects (C2888 — the
header comments record this).*

## 5.8 Monadic combinators: the layer the standard doesn't ship

`std::expected` was deliberately kept minimal: **no** `map`, **no** `and_then`, **no**
`or_else` members. Three small *free* functions cover the pipeline — each written against
the public API only (`has_value`, `value()`, `error()`), so it would work identically on
a hand-rolled expected:

- `map(e, f)` — `f: T -> U`. Transforms the value; the error passes through **unchanged**.
- `and_then(e, f)` — `f: T -> expected<U, E>`. The continuation may itself fail, and its
  result is returned *flat* — no `expected<expected<...>>` nesting.
- `or_else(e, f)` — `f: E -> expected<T, E>`. A typed fallback: recover from the error
  with another expected of the same shape.

```cpp
#include <expected>     // <- std::expected, std::unexpected
#include <functional>   // <- std::invoke, std::invoke_result_t
#include <utility>      // <- std::move
#include <type_traits>  // <- std::is_same_v
#include <cstdio>       // <- std::printf

// err is chapter-defined (include/strong/strong.hpp): one error type for the
// whole pipeline. Declared verbatim:
enum class err {
    empty,        // input was empty
    trailing,     // something after the number (also: no match at all)
    out_of_range, // overflow/underflow (from_chars' result_out_of_range)
    not_found,    // business lookup failed
};

// --- the snippet (verbatim from the chapter) ---
template<class T, class E, class F>
std::invoke_result_t<F, T> and_then(std::expected<T, E> e, F f) {
    using R = std::invoke_result_t<F, T>;
    static_assert(std::is_same_v<R, std::expected<typename R::value_type, typename R::error_type>>,
                  "and_then requires the continuation to return an expected");
    if (!e.has_value()) return std::unexpected(e.error());   // <- error short-circuits
    return std::invoke(std::move(f), std::move(e).value());
}

int main() {
    std::expected<int, err> ok{21};
    auto doubled = and_then(ok, [](int v) -> std::expected<int, err> { return v * 2; });
    std::expected<int, err> bad = std::unexpected(err::trailing);
    auto skipped = and_then(bad, [](int v) -> std::expected<int, err> { return v * 2; });
    std::printf("and_then(ok)=%d;  and_then(bad) short-circuited (has_value=%d)\n",
                doubled.value(), (int)skipped.has_value());
    // prints: and_then(ok)=42;  and_then(bad) short-circuited (has_value=0)
}
```

Reading the signature and body piece by part:

1. `F` is the type of the callable passed in as `f`. `std::invoke_result_t<F, T>` is a trait naming "the type produced by calling an `F` on a `T`" — for `and_then` that is the continuation's `expected<U, E>`, which is why the return type can be written without naming `U`.
2. `using R = ...` gives that computed type a short name, and the `static_assert` proves `R` really is an `expected`: `R::value_type` and `R::error_type` (spelled `typename R::...` because they are dependent member types) are the member aliases every `expected` exposes.
3. On the success path, `std::invoke(std::move(f), std::move(e).value())` calls `f` with the value moved out of `e` — `std::move(e)` selects the rvalue `value()` overload, so the `T` is moved, not copied.
4. On the error path, `std::unexpected(e.error())` copies the error out of `e` and returns it — the short-circuit.

**Check:** how does `and_then` differ from `map`? → *`map`'s `f` returns a plain `U`;
`and_then`'s `f` returns an `expected` — and `and_then` returns it directly instead of
nesting it. That flatness is the whole point: pipelines stay flat instead of becoming
`if (!e)` pyramids.*

## 5.9 The pipeline: parse → scale → lookup, flat

One concrete chain through the chapter's pieces: parse an int, scale it ×10, look up a
user (the demo's business rule: only ids divisible by 3 exist). Errors short-circuit
automatically — `map` carries the parse error through, and `and_then` skips the
continuation entirely. `or_else` can then attach a default without a second if-block:
`run("3")` yields `UserId{30}`, `run("4")` yields `err::not_found`, `run("1x")` yields
`err::trailing`, `run("")` yields `err::empty`.

```cpp
#include "strong/strong.hpp"   // <- chapter header (compile with -I include); provides parse_int, map, and_then, err, UserId
#include <string_view>         // <- std::string_view
#include <cstdio>              // <- std::printf

using namespace exs;   // <- the chapter's names live in namespace exs

int main() {
    // id_to_user is the demo's business rule (only ids divisible by 3 exist),
    // verbatim from main.cpp (S4):
    auto id_to_user = [](int v) -> std::expected<UserId, err> {
        if (v % 3 != 0) return std::unexpected(err::not_found);
        return UserId{v};
    };

    // --- the snippet (verbatim from the chapter) ---
    auto run = [&](std::string_view raw) {
        return and_then(                              // <- flat chain, no nesting
            map(parse_int<int>(raw), [](int v) { return v * 10; }),
            id_to_user);
    };

    auto ok  = run("3");   // 3*10=30, 30%3==0 -> UserId{30}
    auto bad = run("4");   // 4*10=40, 40%3!=0 -> err::not_found
    std::printf("run(\"3\") -> UserId{%d};  run(\"4\") is error not_found=%d\n",
                ok.value().value(), (int)(bad.error() == err::not_found));
    // prints: run("3") -> UserId{30};  run("4") is error not_found=1
}
```

Reading the chain piece by part:

1. `auto run = [&](std::string_view raw) { ... };` makes `run` a **lambda** — a callable object with a *capture list*. `[&]` lets the body use enclosing-scope variables *by reference*; here that is `id_to_user`, the lookup rule defined just above in `main.cpp`.
2. The inner `[](int v) { return v * 10; }` has an *empty* capture list: the scaling lambda needs nothing from the enclosing scope.
3. `parse_int<int>(raw)` names its template argument explicitly — `Int` appears in no parameter of `parse_int` (the argument is a `string_view`), so the compiler cannot deduce it from the call.

**Check:** what does `run("1x")` produce, and why does `id_to_user` never run? →
*`err::trailing`. `map` passes the parse error through unchanged; `and_then` sees
`has_value() == false` and returns the error without invoking `f`. The demo checks
exactly this ("parse error survives the map").*

## 5.10 `expected` vs `optional` vs `variant`

Three "maybe" types, three different questions. `std::optional<T>` — "maybe a `T`, and
if not, no reason given" (absence *is* the answer). `std::expected<T, E>` — "a `T`, or a
**named** failure" (the caller must know why). `std::variant<A, B>` — "one of several
*valid* outcomes" (an int or a double — both are successes). Rule of thumb: absence that
is itself the answer → `optional`; failure the caller must explain → `expected`; several
success shapes → `variant`.

```cpp
#include "strong/strong.hpp"   // <- chapter header (compile with -I include); provides err
#include <cstdio>              // <- std::fprintf (check_failed)
#include <cstdlib>             // <- std::exit (check_failed)
#include <iostream>            // <- std::cout

// check_failed and DEMO_CHECK are chapter-defined (main.cpp), declared verbatim:
[[noreturn]] void check_failed(const char* c) {
    std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c);
    std::exit(1);
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)

using namespace exs;   // <- err lives in namespace exs

int main() {
    // --- the snippet (verbatim from the chapter) ---
    std::expected<double, err> d{std::in_place, 2.5};  // <- unambiguous value state
    DEMO_CHECK(*d == 2.5);                       // operator*
    DEMO_CHECK(d.value() == 2.5);
    std::cout << "S6: operator*: *d == " << *d << " (optional has no error to name)\n";

    // expected<void, E>: there is no value to hold, so the default
    // constructor IS the value state ("success") — `return {};` works.
    std::expected<void, err> done;
    DEMO_CHECK(done.has_value());
    done = std::unexpected(err::not_found);
    DEMO_CHECK(!done.has_value());
    // expected output: the S6 line above; every DEMO_CHECK passes silently.
}
```

Two spellings in that snippet, piece by part:

1. `std::in_place` is a tag argument: it tells `expected`'s constructor "build the value in place from what follows" (`2.5`) — the value-state constructor, chosen unambiguously.
2. `*d` is `operator*` — a reference to the contained `double`, meaningful only in the value state; the next line's `d.value()` is the alternative that would throw if the state were ever wrong (§5.3).

**Check:** when would you reach for `optional` instead of `expected`? → *When absence
itself is the answer — `find` returning "not there" is complete information. The moment
the caller must distinguish *why* it failed (parse vs overflow vs not found), that is
`expected` territory.*

## 5.11 Run it yourself

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\demo05.exe
```

The demo prints six sections (S1–S6): unit arithmetic (`3m + 4m = 7m`, `10m / 4m = 2.5`),
per-input parse results, a `UserId`-keyed map, the flat pipeline's results, the
value/error state transitions, and a caught `bad_expected_access` — ending with
`demo05: all in-demo checks passed`. `ctest` runs `test05`, which re-checks everything
at runtime and prints `test05: OK (all checks passed)`. Both use `DEMO_CHECK`/`check`
rather than `assert`, so failures survive Release builds.

## 5.12 ❓ Interview

**Q: `expected` vs `optional` — one sentence each?** — `optional<T>` says "maybe a
value." `expected<T, E>` says "a value, or a *named* reason it isn't" — and because `E`
is in the signature, the caller cannot silently drop the failure channel. (§5.2)

**Q: What happens when you call `value()` on a valueless `expected`?** — It throws
`std::bad_expected_access<E>` — catchable and named, templated on the *error* type
because it carries the error out. Unlike a precondition crash it is recoverable, but it
still signals a skipped `has_value()` check. (§5.3)

**Q: Why not just throw for expected failures like parse errors?** — Exceptions unwind
silently and their type is not in the signature; `expected` makes failure a value the
caller must handle, and the error categories become API surface. Reserve exceptions for
truly exceptional states. (§5.1)

**Q: What is a strong type, and why is implicit conversion a lie?** — A newtype
(`strong<T, Id>`) wraps a value in a distinct type so the compiler rejects cross-domain
operations by finding *no* overload. An implicit conversion operator would silently widen
back to the raw type at every call site — leaking the exact rule the type exists to
enforce — so `value()` is the explicit, greppable boundary. (§5.5–§5.6)

**Q: What does `std::from_chars` return, and why prefer it over `std::stoi`?** — A pair
`(ptr, ec)`: where parsing stopped and a `std::errc` for why. It is `noexcept`,
allocation-free, exception-free — and strict: no whitespace skipping, no `'+'` sign.
`stoi` throws and allocates. (§5.4)

**Q: Does `std::expected` ship `map`/`and_then`?** — No — the standard kept it minimal.
You write the combinators as free functions; three shapes to memorize: `T -> U` (`map`),
`T -> expected<U, E>` (`and_then`, flat), and `E -> expected<T, E>` (`or_else`). (§5.8)

---

## Where the code lives

| File | What it shows |
|---|---|
| `include/strong/strong.hpp` | Everything: the `strong<T, Id>` newtype with its `static_assert` proofs, the `err` enum, `parse_int` built on `std::from_chars`, the `map`/`and_then`/`or_else` free functions, and the `std::hash` specializations. |
| `main.cpp` | `demo05` — six demo sections (S1–S6): unit arithmetic, parsing, `UserId` map keys, the flat pipeline, error-as-value state transitions, and a caught `bad_expected_access`. `DEMO_CHECK` (not `assert`) so failures survive Release. |
| `tests/test05.cpp` | The CTest target — re-checks the strong-type operators, the `from_chars` quirks (`+`, leading whitespace, unsigned `-1`), pipeline behavior, and state transitions at runtime; `ctest` goes red if anything breaks. |
| `CMakeLists.txt` | Builds both executables with `/std:c++latest` (where MSVC ships `<expected>`), `/W4`, `/EHsc`. |