# Chapter 09 — Core C++: language, object model & standard library (`core-cpp`)

> 🎯 **The one sentence:** the "core C++" interview questions are *contracts* — construction
> order, copy elision, `noexcept`, memory layout, the ODR, exception safety — and this
> chapter proves every one of them twice: a `static_assert` that fails the **build** if the
> rule is violated, and a runtime check that fails the **demo** if reality disagrees. Read
> §9.1–§9.11 for the rules, §9.12 to own a change, §9.13 to run it, §9.14 to test yourself.

**How to read this chapter:** each section is bite-sized — a plain-English explanation,
a small snippet taken verbatim from the code, and a **Check:** question with the answer
right after it. Don't scroll past a Check without answering it in your head.
Every ```cpp fence below is a complete program that compiles and runs standalone: the
chapter's own lines appear verbatim inside it, and `// <-` comments give every other
name's provenance (standard library header, or include/core/core.hpp with its section).

Everything lives in one header-only library, `include/core/core.hpp`, and is standard
library only — no dependencies. The demo (`demo09`) runs one scenario per section, S1–S11.

---

## 9.1 Construction & destruction order: declaration order wins

Here is a concrete trap: a derived class whose constructor init-list initializes `second`
*before* `first`. Intuition says "init-list order = construction order" — and that
intuition is wrong, which is exactly why interviewers ask. The rule is fixed by the
language: **base classes first, then members in DECLARATION order (not init-list order),
then the constructor body**. Destruction is the exact reverse.

```cpp
// Complete program — order_probe is verbatim from include/core/core.hpp
// (namespace core, §9.1). construction_order_log / base_traced / traced_member
// and the C5038 pragma block are verbatim from the same section — the
// scaffolding order_probe needs.
#include <print>       // <- standard library: std::print
#include <string>      // <- standard library: std::string
#include <utility>     // <- standard library: std::move (traced_member)
#include <vector>      // <- standard library: std::vector

namespace core {       // <- chapter namespace (§9.1)

inline std::vector<std::string>& construction_order_log() {
    static std::vector<std::string> log;   // function-local static (§9.7)
    return log;
}

struct base_traced {
    base_traced()  { construction_order_log().push_back("base ctor"); }
    ~base_traced() { construction_order_log().push_back("~base dtor"); }
};

struct traced_member {
    std::string name_;
    explicit traced_member(std::string n) : name_(std::move(n)) {
        construction_order_log().push_back("member " + name_);
    }
    ~traced_member() { construction_order_log().push_back("~member " + name_); }
};

// MSVC warns (C5038) that the init-list order below contradicts the
// declaration order — which is exactly the trap this demo exists to show, so
// the warning is suppressed locally and the build stays /W4 clean.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(suppress: 5038)
#endif
struct order_probe : base_traced {
    // <- init-list says SECOND first; declarations below say FIRST first.
    //    Declaration order wins: first is constructed before second.
    order_probe() : second(std::string{"second"}), first(std::string{"first"}) {
        construction_order_log().push_back("derived ctor body");
    }
    ~order_probe() { construction_order_log().push_back("~derived dtor body"); }

    traced_member first;    // <- declared FIRST  -> constructed FIRST
    traced_member second;   // <- declared SECOND -> constructed SECOND
};
#ifdef _MSC_VER
#pragma warning(pop)
#endif

} // namespace core

int main() {
    {
        core::order_probe probe;   // init-list: second(...), first(...)
    }                               // <- scope exit: destructors run, reverse order
    for (const std::string& line : core::construction_order_log())
        std::print("  {}\n", line);
    // prints 8 lines, in this order:
    //   base ctor / member first / member second / derived ctor body /
    //   ~derived dtor body / ~member second / ~member first / ~base dtor
}
```

The demo logs every construction into a global vector and asserts the exact sequence:
`base ctor` → `member first` → `member second` → `derived ctor body`, then the reverse
on scope exit. MSVC even warns about this exact situation (C5038: *"data member
'x' should be initialized before…"*), because the mismatch is almost always a bug.

**Check:** why does the compiler warn (C5038) when init-list order contradicts declaration
order, if the init-list is "just syntax"? → *Because the init-list cannot change
construction order — it only says WHAT each member is initialized WITH. If a member's
ctor reads another member and runs "early", it reads an uninitialized object. The warning
exists because that disagreement is almost always a latent bug.*

## 9.2 Copy elision: guaranteed, allowed, and the anti-pattern

Three different things get confused under the name "copy elision", and the difference is
measurable. `counted_value` counts every construction, so the demo can prove which of
the three return shapes costs what:

```cpp
// Complete program — the three return shapes are verbatim from
// include/core/core.hpp (namespace core, §9.2); counted_value is verbatim
// from the same section (it counts every construction so the counts are
// measurable). main follows demo09's S2.
#include <print>       // <- standard library: std::print
#include <utility>     // <- standard library: std::move

namespace core {       // <- chapter namespace (§9.2)

struct counted_value {
    static inline long ctor_calls = 0;
    static inline long copy_calls = 0;
    static inline long move_calls = 0;

    int payload = 0;

    counted_value(int p) : payload(p) { ++ctor_calls; }
    counted_value(const counted_value& o) : payload(o.payload) { ++copy_calls; }
    counted_value(counted_value&& o) noexcept : payload(o.payload) { ++move_calls; }

    static void reset_counts() { ctor_calls = copy_calls = move_calls = 0; }
};

// 1. returned temporary: guaranteed elision -> exactly 1 ctor, 0 move, 0 copy.
inline counted_value make_returned_temporary(int p) { return counted_value{p}; }

// 2. named local (NRVO): the compiler MAY elide; a conforming compiler may
//    also move once. Never write code whose CORRECTNESS depends on which.
inline counted_value make_named_local(int p) {
    counted_value local{p};
    return local;
}

// 3. the anti-pattern: std::move on the returned local forces a real move.
inline counted_value force_move_on_return(counted_value p) { return std::move(p); }

} // namespace core

using namespace core;  // <- so the measured calls below stay unqualified

int main() {
    counted_value::reset_counts();
    {
        counted_value a = make_returned_temporary(7);
        std::print("returned temporary    -> payload {}, ctor {}, copy {}, move {}\n",
                   a.payload, counted_value::ctor_calls, counted_value::copy_calls,
                   counted_value::move_calls);
        // prints: returned temporary    -> payload 7, ctor 1, copy 0, move 0
    }
    counted_value::reset_counts();
    {
        counted_value c = force_move_on_return(counted_value{5});
        std::print("force_move_on_return  -> payload {}, ctor {}, copy {}, move {}\n",
                   c.payload, counted_value::ctor_calls, counted_value::copy_calls,
                   counted_value::move_calls);
        // prints: force_move_on_return  -> payload 5, ctor 1, copy 0, move 1
    }
    counted_value::reset_counts();
    {
        counted_value b = make_named_local(3);
        std::print("named local (NRVO)    -> payload {}, ctor {}, copy {}, move {}\n",
                   b.payload, counted_value::ctor_calls, counted_value::copy_calls,
                   counted_value::move_calls);
        // NRVO: MSVC elides here (move 0); the standard only guarantees <= 1.
    }
}
```

1. `return counted_value{p};` — since C++17 this is **guaranteed**: the temporary *is*
   the return object. No copy/move exists at all; it is not an optimization the compiler
   may skip, it is how the language is defined. The demo measures exactly 1 ctor, 0
   moves, 0 copies.
2. `return local;` — NRVO (named return value optimization). The compiler *may*
   construct `local` directly in the caller's storage. Allowed, never guaranteed.
3. `return std::move(p);` — the anti-pattern. `std::move` turns the named local into an
   xvalue, which forces a real move ctor call and **defeats NRVO**. The demo measures
   exactly 1 move that NRVO would have been allowed to skip.

**Check:** why is `return std::move(local);` an anti-pattern rather than "being explicit
about the move"? → *A named local is already eligible for NRVO. Wrapping it in
`std::move` converts it to an xvalue, which forces the move constructor to run — you pay
a move you did not have to pay, and you suppress the optimization that might have
removed it entirely.*

## 9.3 `noexcept` move: the contract `std::vector` depends on

`std::vector` must preserve the **strong exception guarantee** across reallocation: if
growing the buffer throws halfway, the vector must be left exactly as it was. A move ctor
that can throw makes that impossible — some elements are already moved out of the old
buffer, and there is no way back. So the standard hands vector a choice, keyed off
`is_nothrow_move_constructible_v`:

```cpp
// Complete program — the move ctor is verbatim from include/core/core.hpp
// (namespace core, §9.3): good_move, the move-only type whose move is
// noexcept. The rest of the struct is verbatim from the same section. main
// follows demo09's S3: reserve() pins the reallocation point so the counts
// are exact.
#include <print>       // <- standard library: std::print
#include <utility>     // <- standard library: std::exchange
#include <vector>      // <- standard library: std::vector

namespace core {       // <- chapter namespace (§9.3)

struct good_move {
    static inline long move_calls = 0;

    int value = 0;

    good_move() = default;
    explicit good_move(int v) : value(v) {}
    good_move(const good_move&) = delete;             // <- move-only
    good_move& operator=(const good_move&) = delete;
good_move(good_move&& o) noexcept : value(std::exchange(o.value, 0)) { ++move_calls; }
    good_move& operator=(good_move&& o) noexcept {
        if (this != &o) value = std::exchange(o.value, 0);
        return *this;
    }

    static void reset_counts() { move_calls = 0; }
};

} // namespace core

using namespace core;  // <- so the measured calls below stay unqualified

int main() {
    good_move::reset_counts();
    {
        std::vector<good_move> gv;
        gv.reserve(4);
        for (int i = 0; i < 4; ++i) gv.emplace_back(i);   // fits: built in place
        std::print("moves after emplace x4: {}\n", good_move::move_calls);   // prints: 0 (no reallocation yet)
        gv.reserve(8);                                    // <- the reallocation
        std::print("moves after reserve(8): {}\n", good_move::move_calls);   // prints: 4 (all MOVED: noexcept)
        std::print("gv[3].value: {}\n", gv[3].value);     // prints: 3 (contents intact)
    }
}
```

```cpp
// Complete program — the move ctor is verbatim from include/core/core.hpp
// (namespace core, §9.3): bad_move, the copyable type whose move throws
// (noexcept(false)). The rest of the struct is verbatim from the same
// section. main follows demo09's S3: vector refuses to move a throwing type
// and COPIES instead (strong guarantee across reallocation).
#include <print>       // <- standard library: std::print
#include <utility>     // <- standard library: std::exchange
#include <vector>      // <- standard library: std::vector

namespace core {       // <- chapter namespace (§9.3)

struct bad_move {
    static inline long move_calls = 0;
    static inline long copy_calls = 0;

    int value = 0;

    bad_move() = default;
    explicit bad_move(int v) : value(v) {}
    bad_move(const bad_move& o) : value(o.value) { ++copy_calls; }
bad_move(bad_move&& o) noexcept(false) : value(std::exchange(o.value, 0)) { ++move_calls; }

    static void reset_counts() { move_calls = copy_calls = 0; }
};

} // namespace core

using namespace core;  // <- so the measured calls below stay unqualified

int main() {
    bad_move::reset_counts();
    {
        std::vector<bad_move> bv;
        bv.reserve(4);
        for (int i = 0; i < 4; ++i) bv.emplace_back(i);
        bv.reserve(8);                                    // <- the reallocation
        std::print("moves after reserve(8): {}\n", bad_move::move_calls);   // prints: 0 (vector refused to move)
        std::print("copies after reserve(8): {}\n", bad_move::copy_calls);  // prints: 4 (copied all 4 instead)
        std::print("bv[3].value: {}\n", bv[3].value);     // prints: 3
    }
}
```

(`std::exchange(o.value, 0)` reads `o.value`, writes 0 into it, and returns the old
value — the standard "take the resource, leave the source empty" idiom. `noexcept(false)`
is just the explicit spelling of "this move may throw"; both types count their calls so
the demo can see what vector did.)

The build itself proves the traits (`static_assert` in `core.hpp`):

```cpp
// Complete program — the two static_asserts are verbatim from
// include/core/core.hpp (namespace core, §9.3); good_move and bad_move are
// verbatim from the same section (the build itself proves the traits).
#include <print>              // <- standard library: std::print
#include <type_traits>        // <- standard library: std::is_nothrow_move_constructible_v
#include <utility>            // <- standard library: std::exchange

namespace core {              // <- chapter namespace (§9.3)

struct good_move {
    static inline long move_calls = 0;

    int value = 0;

    good_move() = default;
    explicit good_move(int v) : value(v) {}
    good_move(const good_move&) = delete;             // <- move-only
    good_move& operator=(const good_move&) = delete;
    good_move(good_move&& o) noexcept : value(std::exchange(o.value, 0)) { ++move_calls; }
    good_move& operator=(good_move&& o) noexcept {
        if (this != &o) value = std::exchange(o.value, 0);
        return *this;
    }

    static void reset_counts() { move_calls = 0; }
};

struct bad_move {
    static inline long move_calls = 0;
    static inline long copy_calls = 0;

    int value = 0;

    bad_move() = default;
    explicit bad_move(int v) : value(v) {}
    bad_move(const bad_move& o) : value(o.value) { ++copy_calls; }
    bad_move(bad_move&& o) noexcept(false) : value(std::exchange(o.value, 0)) { ++move_calls; }

    static void reset_counts() { move_calls = copy_calls = 0; }
};

static_assert(std::is_nothrow_move_constructible_v<good_move>);
static_assert(!std::is_nothrow_move_constructible_v<bad_move>);

} // namespace core

int main() {
    std::print("is_nothrow_move_constructible_v<good_move> = {}\n",
               std::is_nothrow_move_constructible_v<core::good_move>);   // prints: true
    std::print("is_nothrow_move_constructible_v<bad_move> = {}\n",
               std::is_nothrow_move_constructible_v<core::bad_move>);    // prints: false
}
```

The demo then pins the reallocation point with `reserve()` — *how many* moves happen
during natural growth is implementation-defined (MSVC grows capacity ~1.5×,
libstdc++/libc++ 2×) — fill 4 elements, then `reserve(8)` forces exactly one
reallocation of 4 elements. Result, measured: `good_move` → **4 moves, 0 copies**;
`bad_move` → **0 moves, 4 copies**. `std::move_if_noexcept` follows the same rule: it
yields `good_move&&` (moved, source drained to 0) but `const bad_move&` for the
copyable throwing type (source intact at 22).

**Check:** why does vector COPY when the move ctor can throw, instead of just moving and
risking it? → *Because vector promises the strong guarantee: on exception, the container
is exactly as it was before. A copy that throws leaves the old buffer untouched, so
rollback is still possible; a move that throws halfway has already drained some elements
from the old buffer — unrecoverable. So vector refuses to move and copies instead.*

## 9.4 Undefined behaviour & safe punning with `std::bit_cast`

UB is not "a crash" — it is "the standard makes NO promises", so the compiler may assume
it never happens and optimize around it. The classic list you should be able to rattle
off: signed arithmetic overflow; out-of-bounds indexing; dangling references/pointers;
reading uninitialized memory; data races; and **strict aliasing violations** — accessing
an object through an incompatible lvalue type.

The punning trap: `reinterpret_cast` a `double*` to a `uint64_t*` and dereference it.
That violates strict aliasing. C++20's `std::bit_cast` is the safe replacement — it
*copies* the bytes through a well-defined path:

```cpp
// Complete program — the two wrappers are verbatim from
// include/core/core.hpp (namespace core, §9.4). main follows demo09's S4:
// round-trip π through bits and back, and check the IEEE-754 encoding.
#include <bit>         // <- standard library: std::bit_cast (C++20)
#include <cstdint>     // <- standard library: std::uint64_t
#include <print>       // <- standard library: std::print

namespace core {       // <- chapter namespace (§9.4)

inline double bits_to_double(std::uint64_t bits) { return std::bit_cast<double>(bits); }
inline std::uint64_t double_to_bits(double d)    { return std::bit_cast<std::uint64_t>(d); }

} // namespace core

int main() {
    const double pi = 3.141592653589793;
    const std::uint64_t pi_bits = core::double_to_bits(pi);
    std::print("round-trip exact: {}\n", core::bits_to_double(pi_bits) == pi);   // prints: true
    std::print("pi bits: 0x{:016X}\n", pi_bits);                                 // prints: 0x400921FB54442D18
}
```

The demo round-trips π through bits and back — exact — and checks the famous IEEE-754
encoding: `0x400921FB54442D18`. In practice you find UB with sanitizers: Clang/GCC
`-fsanitize=address` (out-of-bounds/use-after-free), `-fsanitize=undefined` (overflow,
alignment), `-fsanitize=thread` (data races); MSVC `/fsanitize=address`.

**Check:** what does `std::bit_cast` check at compile time that `reinterpret_cast` does
not? → *That source and destination are the same size and both trivially copyable. If
either requirement fails, the build fails — instead of you reading garbage through a
mis-typed pointer at runtime.*

## 9.5 Casts & keywords: one job each

The four C++ casts each have exactly one job. `static_cast` — well-defined conversions,
no runtime check. `dynamic_cast` — runtime-checked down/cast, requires a polymorphic
type, pointer form returns `nullptr` on failure, reference form throws
`std::bad_cast`. `reinterpret_cast` — raw pointer bit reinterpretation; dereferencing
across incompatible types is strict-aliasing UB (§9.4). `const_cast` — adds/removes
`const`; its one safe use is when the underlying object is *not actually const* and a
legacy API insists on a writable buffer (the demo upper-cases a `std::string` through a
`char*` API that way).

The keywords get equal interview time. `inline` is an ODR *relaxation* (the same
definition may appear in multiple translation units — which is why this whole chapter
lives in a header), not a speed hint. `static` has four meanings: function-scope static
(§9.7), static data member (one per class), static member function (no `this`), and
namespace-scope static (internal linkage). `volatile` means "every read/write really
touches memory" — it is for memory-mapped hardware and signal handlers, and is **not** a
threading primitive. `noexcept` is a promise the compiler checks: throwing from a
`noexcept` function calls `std::terminate` (not catchable), and `noexcept(f)` is a
compile-time constant the standard library keys container behaviour off (§9.3).

`mutable` earns its own demo — a const method that does bookkeeping:

```cpp
// Complete program — memo_probe is verbatim from include/core/core.hpp
// (namespace core, §9.5). main follows demo09's S5: the mutable counter is
// incremented inside a const method.
#include <print>       // <- standard library: std::print

namespace core {       // <- chapter namespace (§9.5)

struct memo_probe {
    mutable long calls = 0;                    // <- bookkeeping survives const
    int doubled(int x) const { ++calls; return x * 2; }   // <- legal: mutable
};

} // namespace core

int main() {
    const core::memo_probe p;
    std::print("doubled(21) = {}\n", p.doubled(21));   // prints: 42
    std::print("calls = {}\n", p.calls);               // prints: 1 (mutable inside const)
}
```

**Check:** why is `mutable` the right tool for the call counter instead of just dropping
`const` from the method? → *Because the object's observable state does not change — the
counter is bookkeeping, like a cache. Dropping `const` would also let callers mutate the
payload; `mutable` confines the permission to one named member and keeps the method's
promise to callers intact.*

## 9.6 Memory layout: alignment, padding, and the empty-class rules

A struct's alignment is the max alignment of its members; its size rounds UP to a
multiple of that alignment (so arrays of the struct keep every element aligned). Padding
fills the gaps — which is why **member order matters**: declaring largest-first packs the
struct tighter. Every claim below is a `static_assert` — if the rule were violated, the
build itself would fail:

```cpp
// Complete program — the five layout structs are verbatim from
// include/core/core.hpp (namespace core, §9.6); the header static_asserts
// each size, and main prints them so the numbers are visible (demo09 S6).
#include <print>       // <- standard library: std::print

namespace core {       // <- chapter namespace (§9.6)

struct layout_small  { char a; int b; };                  // 1 + 3 pad + 4   = 8
struct layout_messy  { char a; double b; int c; };        // small-first     = 24
struct layout_sorted { double b; int c; char a; };        // largest-first   = 16
struct empty_plain   {};                                  // an object must have a size -> 1
struct empty_virtual { virtual ~empty_virtual() = default; };  // + a vptr -> 8 on x64

} // namespace core

int main() {
    std::print("{} {} {} {} {}\n",
               sizeof(core::layout_small), sizeof(core::layout_messy),
               sizeof(core::layout_sorted), sizeof(core::empty_plain),
               sizeof(core::empty_virtual));
    // prints: 8 24 16 1 8
}
```

Trace `layout_messy` byte by byte: `char a` at offset 0, then 7 padding bytes (the
`double` must start at an 8-aligned offset), `double b` at 8–15, `int c` at 16–19 — then
the struct's size rounds up to a multiple of its alignment (8), so 20 becomes **24**.
`layout_sorted` holds the same three members: `double` 0–7, `int` 8–11, `char` 12, three
bytes of tail padding — **16**. Eight bytes saved per object, same data.

An empty class still has size 1 (two distinct empty objects must have distinct
addresses); add a virtual function and a vptr appears — 8 bytes on x64. Two ways to make
an empty member cost *nothing*: empty base optimisation (`struct inherits_empty :
empty_tag { int x; }` → 4 bytes) and the C++20 attribute `[[no_unique_address]]`. Here
is a real-world wrinkle the build uncovered — **MSVC ignores the standard attribute
spelling entirely** (it would break its ABI-compatibility guarantees) and offers
`[[msvc::no_unique_address]]` instead:

```cpp
// Complete program — the macro block and the three structs are verbatim from
// include/core/core.hpp (namespace core, §9.6): MSVC ignores the standard
// [[no_unique_address]] spelling and offers [[msvc::no_unique_address]]
// instead; CORE_NO_UNIQUE_ADDRESS papers over the difference.
#include <print>       // <- standard library: std::print

#if defined(_MSC_VER) && !defined(__clang__)
#define CORE_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#define CORE_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif

struct empty_tag {};
struct has_no_unique_address { int x; CORE_NO_UNIQUE_ADDRESS empty_tag tag; };  // tag: 0 bytes
struct inherits_empty : empty_tag { int x; };             // empty base optimisation

int main() {
    std::print("sizeof(has_no_unique_address) = {}\n", sizeof(has_no_unique_address));   // prints: 4
    std::print("sizeof(inherits_empty) = {}\n", sizeof(inherits_empty));                 // prints: 4
    // both: the empty member costs zero bytes
}
```

Both structs come out at 4 bytes — the empty member costs zero. (`alignas(64)` forces
64-byte alignment for cache-line work; `std::is_trivially_copyable_v` is what makes
`std::memcpy` of a struct defined behaviour — the demo's `byte_copy` does exactly that.)

**Check:** why does `layout_messy` cost 24 bytes while `layout_sorted` — the same three
members — costs 16? → *Alignment rounds each member up to its own alignment, and the
struct's total size up to the largest member alignment. In messy order the leading
`char` forces 7 padding bytes before the `double`, and the struct rounds up again at the
end; largest-first packs the same bytes into 16.*

## 9.7 Compilation, linking & the static-initialization fiasco

The pipeline: preprocess (`#include`/`#define`) → compile (one translation unit → object
file) → assemble → link (objects → one program). A DECLARATION introduces a name; a
DEFINITION gives it storage and behavior. The **One Definition Rule**: exactly one
definition per entity across the whole program — with narrow exceptions (inline
functions/classes, templates) which is why they live in headers: every TU that uses them
must see the definition. Two classic linker errors, two different diseases: "undefined
reference / unresolved external" means a declaration with no definition linked in;
"multiple definition / LNK2005" means two definitions of the same entity. C++ encodes
signatures into symbol names (name mangling) so overloads can coexist; `extern "C"`
emits the symbol **unmangled** so C code can link — at the cost of overloading and
namespaces.

The famous hazard: namespace-scope statics in *different* translation units initialize
in unspecified order. If static A's ctor reads static B and A wins the race, A sees a
half-built B — the **static initialization order fiasco**. Two fixes, both in the demo:

```cpp
// Complete program — the_registry() and the constinit line are verbatim from
// include/core/core.hpp (namespace core, §9.7); registry_build_count() and
// struct registry are verbatim from the same section (they are what the
// function-local static builds). main follows demo09's S7.
#include <print>       // <- standard library: std::print

namespace core {       // <- chapter namespace (§9.7)

inline long& registry_build_count() {
    static long n = 0;
    return n;
}

struct registry {
    registry() { ++registry_build_count(); }   // "expensive, order-sensitive" setup
    int magic() const { return 42; }
};

inline registry& the_registry() {
    static registry instance;   // <- built exactly once, on the first call
    return instance;
}

constinit long compile_time_constant = 42;   // <- constant-init or the build fails

} // namespace core

int main() {
    std::print("magic() x3: {} {} {}\n",
               core::the_registry().magic(), core::the_registry().magic(),
               core::the_registry().magic());                      // prints: 42 42 42
    std::print("built exactly once: {}\n", core::registry_build_count() == 1);   // prints: true
    std::print("constinit constant: {}\n", core::compile_time_constant);         // prints: 42
}
```

1. The function-local static (the Meyers singleton) is initialized the *first time
   control passes through the declaration* — guaranteed exactly once, before any use,
   with no cross-TU ordering problem. The demo counts constructions: exactly 1, no
   matter how many times `the_registry()` is called.
2. `constinit` (C++20) makes the compiler **enforce** constant initialization — anything
   needing runtime state becomes a compile error, so the fiasco cannot even be expressed.

**Check:** why does the function-local static fix the fiasco that namespace-scope statics
suffer from? → *It is not initialized at program startup at all — it is initialized the
first time control passes through the declaration, guaranteed exactly once, before any
use. No other TU can observe it half-built, so cross-TU initialization order never
comes into play.*

## 9.8 Lambdas are classes; `std::function` is type erasure

A lambda EXPRESSION is an unnamed **class** with an `operator()` — the capture list
becomes its data members. (`std::is_class_v<decltype(f)>` is `true` for every lambda;
the demo static_asserts it.) The capture forms, one at a time:

1. `[x]` / `[&x]` — copy / reference capture. A by-REFERENCE capture that outlives the
   referenced object dangles — the classic trap.
2. `[p = expr]` — init-capture (C++17): `p` is initialized from `expr`, so a MOVE-ONLY
   object can be captured and *owned* by the closure. The demo moves a
   `unique_ptr<sealed_payload>` into `[p = std::move(keeper_src)]` and reads it back.
3. `[this]` — captures a pointer to the enclosing object: sees later updates, dangles
   if the object dies.
4. `[*this]` — copies the enclosing object AT CAPTURE TIME: a snapshot (C++17).

The snapshot semantics, from `readout_probe` (the demo uses a fresh object per method):

```cpp
// Complete program — via_copy() is verbatim from include/core/core.hpp
// (namespace core, §9.8), indented exactly as in the header's class; the
// sibling via_this() and the n member are verbatim from the same struct.
// main follows demo09's S8: a fresh object per method.
#include <print>       // <- standard library: std::print

namespace core {       // <- chapter namespace (§9.8)

struct readout_probe {
    int n = 1;

    int via_this() {
        ++n;
        auto f = [this] { return n; };   // <- stores a POINTER to *this
        return f();                      // reads through it: sees the update (2)
    }

    int via_copy() {
        auto f = [*this] { return n; };  // <- C++17: copies *this NOW (snapshot)
        ++n;
        return f();                      // sees the snapshot: still 1
    }
};

} // namespace core

int main() {
    core::readout_probe p_this;
    std::print("via_this() = {}\n", p_this.via_this());   // prints: 2 ([this] sees the update)
    core::readout_probe p_copy;                           // fresh object: the snapshot
    std::print("via_copy() = {}\n", p_copy.via_copy());   // prints: 1 ([*this] frozen at n == 1)
}
```

`via_this()` returns 2 (the `[this]` lambda reads through the pointer *after* the
update); `via_copy()` returns 1 (the `[*this]` lambda reads its own frozen copy).

`std::function` is **type erasure**: it holds any callable with the matching signature,
at the cost of an indirect call, a possible heap allocation (callables too big for its
small buffer), and no inlining. A template parameter keeps the concrete type —
inlinable, zero overhead:

```cpp
// Complete program — apply_through_template is verbatim from
// include/core/core.hpp (namespace core, §9.8). The counting_square lambda
// and the std::function path are verbatim from demo09's S8 (main.cpp).
#include <functional>   // <- standard library: std::function (type erasure)
#include <print>        // <- standard library: std::print

namespace core {        // <- chapter namespace (§9.8)

template<class F>
long apply_through_template(F f, long x) { return f(x); }   // <- F concrete: inlinable

} // namespace core

int main() {
    long executions = 0;                                          // <- main.cpp S8 (verbatim)
    auto counting_square = [&](long x) { ++executions; return x * x; };
    std::print("apply_through_template(counting_square, 9) = {}\n",
               core::apply_through_template(counting_square, 9));  // prints: 81 (template path: 1 execution)
    std::function<long(long)> boxed = counting_square;             // <- type erasure
    boxed(2); boxed(3); boxed(4);                                  // <- std::function path: 3 more
    std::print("executions = {}\n", executions);                   // prints: 4
}
```

The demo runs the same callable through both paths and counts executions: 1 template
call + 3 `std::function` calls = 4. Then it assigns a *different* lambda into the same
`std::function` — the erasure in action. (C++23's `std::move_only_function` is the
move-only twin.)

**Check:** why does `[this]` see later updates while `[*this]` does not? → *`[this]`
captures a pointer to the object — the lambda reads through that pointer when it is
called, so it sees the current value. `[*this]` copies the whole object at capture time;
the lambda reads its own snapshot, frozen at the moment of capture.*

## 9.9 Floating point & numeric traps

Never compare floats with `==`: binary fractions cannot represent decimal fractions, so
`0.1 + 0.2 != 0.3` — and `NaN != NaN`, even NaN == NaN is false. Compare with a
tolerance: `std::fabs(a - b) < eps`. The demo also pins down the "defined wraparound"
facts: unsigned wraparound is defined (`empty_v.size() - 1` on an empty vector is
`SIZE_MAX` — check `empty()` first), signed overflow is UB (§9.4), integer sums can
overflow `int` (accumulate in `int64_t`: the demo sums 1..100000 = 5000050000), and
integer division truncates toward zero: `7 / 2 == 3`, `-7 / 2 == -3` — toward zero, not
floor. (`-ffast-math` / `/fp:fast` lets the compiler REASSOCIATE float ops — it buys
speed by sacrificing IEEE semantics.)

The centerpiece is **Welford's algorithm** — a running mean/variance in ONE pass that is
numerically stable, versus the naive one-pass formula `E[x²] − E[x]²` that suffers
catastrophic cancellation:

```cpp
// Complete program — push() is verbatim from include/core/core.hpp
// (namespace core, §9.9), indented exactly as in the header's struct; n /
// mean / m2 and sample_variance() are verbatim from the same struct. main
// feeds a fixed, hand-checkable data set: 2, 4, 4, 4, 5.
#include <print>       // <- standard library: std::print

namespace core {       // <- chapter namespace (§9.9)

struct welford_accumulator {
    long n = 0;
    double mean = 0.0;
    double m2 = 0.0;   // running sum of (x - mean)^2

    void push(double x) {
        ++n;
        const double delta = x - mean;
        mean += delta / n;          // <- update the mean first...
        m2 += delta * (x - mean);   // <- ...then use the NEW mean here
    }

    double sample_variance() const { return n >= 2 ? m2 / (n - 1) : 0.0; }
};

} // namespace core

int main() {
    core::welford_accumulator w;
    for (double x : {2.0, 4.0, 4.0, 4.0, 5.0}) w.push(x);   // <- a fixed, hand-checkable set
    std::print("mean = {}\n", w.mean);                       // prints: 3.8 (=(2+4+4+4+5)/5)
    std::print("sample_variance = {}\n", w.sample_variance()); // prints: 1.2000000000000002
    // (= 4.8/4; the trailing ...0002 is ordinary double rounding, not an error)
}
```

The demo feeds it two deterministic data sets (seeded `mt19937`, so every run agrees).
On plain data, Welford matches the stable two-pass reference within 1e-9. On data offset
by 1e9, the naive formula **collapses**: the demo prints
`one-pass var=-2624.06 vs two-pass=0.351111 vs Welford=0.351111` — a negative variance,
where Welford stays accurate.

**Check:** why does `E[x²] − E[x]²` produce a negative variance on 1e9-offset data? →
*Catastrophic cancellation: `x²` and `E[x]²` are both huge (~1e18) and nearly equal, so
their difference keeps only a few significant digits — the subtraction destroys the
answer. Welford never forms that difference; it tracks deviations from the running mean.*

## 9.10 STL internals: what the containers actually are

- **`vector`** — a CONTIGUOUS heap array behind THREE pointers (begin, end,
  capacity-end — 24 bytes on x64). `push_back` is amortised O(1); when capacity runs
  out it REALLOCATES (move or copy per §9.3) and every pointer/iterator/reference into
  the old buffer is invalidated. `clear()` destroys the elements but KEEPS the buffer —
  capacity is unchanged.
- **`list`** — one allocation per node: iterators/references are STABLE across
  insertions, and `splice()` moves nodes in O(1) — no element is copied. The demo's
  `tail_it` keeps pointing at its node after the splice.
- **`map`/`set`** — red-black trees: ordered iteration, O(log n) insert/find, iterators
  stable across insertions.
- **`unordered_map`** — separate chaining (a bucket array of node lists): O(1) average
  find, NO order. Rehashing invalidates iterators — but REFERENCES to elements stay
  valid (nodes never move). The demo holds `int& ref = um["alpha"]` across a rehash of
  200 inserts and the reference survives.
- **`string`** — SMALL STRING OPTIMIZATION: short strings live INSIDE the string object
  (MSVC: up to 15 chars), so no heap allocation happens at all.
- **`vector<bool>`** — BIT-PACKED: one bit per element. Its `reference` is a PROXY
  class, not `bool&` — there is no per-element address, which is why `&v[0]` is not even
  expressible on implementations like MSVC's:

```cpp
// Complete program — the guarded static_assert and the two proxy asserts are
// verbatim from include/core/core.hpp (namespace core, §9.10); the
// CORE_STL_INFLATED_BY_ITERATOR_DEBUGGING macro block is verbatim from the
// same section (iterator debugging inflates sizeof(vector) in MSVC Debug).
#include <print>        // <- standard library: std::print
#include <type_traits>  // <- standard library: std::is_class_v, std::is_same_v
#include <vector>       // <- standard library: std::vector

#if defined(_MSC_VER) && defined(_ITERATOR_DEBUG_LEVEL) && (_ITERATOR_DEBUG_LEVEL != 0)
#define CORE_STL_INFLATED_BY_ITERATOR_DEBUGGING 1
#else
#define CORE_STL_INFLATED_BY_ITERATOR_DEBUGGING 0
#endif

#if !CORE_STL_INFLATED_BY_ITERATOR_DEBUGGING
static_assert(sizeof(std::vector<int>) == 3 * sizeof(void*));   // begin/end/cap-end
#endif
static_assert(std::is_class_v<std::vector<bool>::reference>);        // <- proxy class
static_assert(!std::is_same_v<std::vector<bool>::reference, bool&>); // <- NOT bool&

int main() {
    std::vector<bool> bits(8, false);
    bits[0] = true;
    std::print("bits[0] through the proxy = {}\n", bits[0]);   // prints: true (write/read via proxy)
    std::print("vector inflated by iterator debugging: {}\n",
               CORE_STL_INFLATED_BY_ITERATOR_DEBUGGING != 0);  // false in this (Release-like) build
}
```

The SSO claim is *measured*, not asserted: the demo replaces the global `operator new`
with a counting version, then builds a 10-char string and a 64-char string — Release
measures **0 allocs** vs **1 alloc**. (One honest wrinkle: MSVC's Debug configuration
turns iterator debugging on, which adds a bookkeeping allocation to *every* container —
unrelated to SSO — so the strict zero-check is guarded by `CORE_STL_INFLATED_BY_ITERATOR_DEBUGGING`
and the relative check holds in both configurations.)

**Check:** why does `vector<bool>` have no `bool&` at all? → *Elements are packed as
individual bits — there is no per-element address for a reference to bind to. `v[i]`
returns a proxy class that reads and writes the bit on assignment and conversion; that
is also why `&v[0]` will not even compile on such implementations.*

## 9.11 Exception safety: basic, strong, nothrow — and copy-and-swap

Three guarantees a function can offer: **NOTHROW** — never lets an exception escape
(`swap`, `vector::clear` for trivially destructible T). **BASIC** — on exception the
object is left VALID but unspecified; no leaks, no corruption. **STRONG** —
commit-or-rollback: on exception the state is EXACTLY as it was before the call.

The copy-and-swap idiom delivers STRONG with ONE assignment operator:

```cpp
// Complete program — the by-value operator= is verbatim from
// include/core/core.hpp (namespace core, §9.11), indented exactly as in the
// header's struct; the rest of strong_buffer (data_, ctors, data(), the
// friend swap) and the noexcept static_assert are verbatim from the same
// section. main follows demo09's S11: a large-payload copy throws, and the
// target is byte-for-byte unchanged (the STRONG guarantee, observed).
#include <print>        // <- standard library: std::print
#include <stdexcept>    // <- standard library: std::runtime_error
#include <utility>      // <- standard library: std::move, std::swap, std::declval
#include <vector>       // <- standard library: std::vector

namespace core {        // <- chapter namespace (§9.11)

struct strong_buffer {
    std::vector<int> data_;

    explicit strong_buffer(std::vector<int> d) : data_(std::move(d)) {}

    // Copying a LARGE payload fails (simulated allocation failure): the throw
    // happens in the by-value PARAMETER of operator=, never inside *this.
    strong_buffer(const strong_buffer& o) : data_(o.data_) {
        if (o.data_.size() > 500) throw std::runtime_error("simulated copy failure");
    }
    strong_buffer(strong_buffer&&) = default;   // noexcept: vector's move is noexcept

    strong_buffer& operator=(strong_buffer other) {   // <- copy-or-move happens HERE
        swap(*this, other);                           // <- swap is noexcept
        return *this;
    }

    const std::vector<int>& data() const { return data_; }

    friend void swap(strong_buffer& a, strong_buffer& b) noexcept {
        using std::swap;
        swap(a.data_, b.data_);   // vector::swap exchanges pointers: noexcept
    }
};

static_assert(noexcept(swap(std::declval<strong_buffer&>(), std::declval<strong_buffer&>())));

} // namespace core

int main() {
    std::vector<int> small{1, 2, 3};
    std::vector<int> big(1000, 7);
    core::strong_buffer target{std::move(small)};
    core::strong_buffer big_src{std::move(big)};
    core::strong_buffer mover{std::vector<int>{4, 5, 6}};

    bool threw = false;
    try { target = big_src; }                    // <- by-value copy throws
    catch (const std::runtime_error&) { threw = true; }
    std::print("copy threw: {}\n", threw);       // prints: true
    std::print("target unchanged: {}\n",         // prints: true (STRONG: commit-or-rollback)
               target.data() == std::vector<int>{1, 2, 3});

    target = std::move(mover);                   // move path: cannot throw
    std::print("after move-assign: {}\n",        // prints: true
               target.data() == std::vector<int>{4, 5, 6});
}
```

Step by step: 1) the parameter `other` is taken **by value** — for `target = big_src;`
that copy-constructs `other` from the source, and for `target = std::move(mover);` it
move-constructs it. The copy is the only throwing step, and it happens in the PARAMETER:
if it throws, `*this` was never touched. 2) `swap(*this, other)` then exchanges the two
objects' state — and `vector::swap` only exchanges pointers, so it is `noexcept`
(static_asserted in the header). 3) `other` dies at the end of the statement, releasing
the old state. One operator serves both copy and move assignment.

```cpp
// Complete program — the friend swap is verbatim from
// include/core/core.hpp (namespace core, §9.11), indented exactly as in the
// header's struct; the data_ member, the ctor and data() are verbatim from
// the same struct, and the noexcept static_assert is verbatim from the same
// section. main exercises the swap through ADL.
#include <print>        // <- standard library: std::print
#include <utility>      // <- standard library: std::swap, std::declval
#include <vector>       // <- standard library: std::vector

namespace core {        // <- chapter namespace (§9.11)

struct strong_buffer {
    std::vector<int> data_;

    explicit strong_buffer(std::vector<int> d) : data_(std::move(d)) {}

    const std::vector<int>& data() const { return data_; }

    friend void swap(strong_buffer& a, strong_buffer& b) noexcept {
        using std::swap;
        swap(a.data_, b.data_);   // vector::swap exchanges pointers: noexcept
    }
};

static_assert(noexcept(swap(std::declval<strong_buffer&>(), std::declval<strong_buffer&>())));

} // namespace core

int main() {
    core::strong_buffer a{std::vector<int>{1, 2, 3}};
    core::strong_buffer b{std::vector<int>{4, 5, 6}};
    swap(a, b);   // <- unqualified: ADL finds the friend swap above
    std::print("a holds b's old state: {}\n", a.data() == std::vector<int>{4, 5, 6});   // prints: true
    std::print("b holds a's old state: {}\n", b.data() == std::vector<int>{1, 2, 3});   // prints: true
}
```

The demo makes the copy of a large payload throw (simulated allocation failure) and
checks the target is byte-for-byte unchanged — the STRONG guarantee, observed.

**Check:** why does taking the parameter BY VALUE give the strong guarantee, when a
normal `operator=(const strong_buffer&)` would not? → *In the by-value form, the copy —
the only step that can throw — happens in the parameter, before the assignment body
touches `*this` at all. If it throws, `*this` was never modified. In the reference form,
the copy happens after you may have already started mutating `*this`.*

## Security: language safety is one layer

A text field asks for a record by index. Before reading it, the program must
answer two separate questions: **is this a valid index, and is this caller
allowed to read that record?** C++ can help enforce the first check; the
application still has to enforce the second.

Herb Sutter's [C++ safety, in context](https://herbsutter.com/2024/03/11/safety-in-context/)
distinguishes **software security** (protecting assets against deliberate
misuse), **software safety** (avoiding unintended harm), and **language
safety** (the guarantees the language and library provide). Language safety
supports both goals. The article groups common C++ risks into four areas:

1. **Type.** Operate on the object as the type it actually has. When a
   polymorphic downcast depends on the runtime type, `dynamic_cast<T*>(p)`
   checks it and returns null on failure (§9.5); an unchecked downcast
   leaves that responsibility with you.
2. **Bounds.** Keep a sequence's length with its data and check any position
   supplied from outside. `std::span<T>` from `<span>` carries the extent
   of a contiguous sequence, but portable code cannot assume `operator[]`
   rejects an invalid index.
3. **Initialization.** Give an object a meaningful initial state and
   verify that operations such as parsing succeeded. Initializing an index
   to zero makes it usable as an object; it does not make zero a valid
   substitute for a failed parse.
4. **Lifetime.** Keep the owner alive for the entire access. A span or
   string view borrows storage; neither keeps it alive. Returning a small
   value by copy can avoid handing the caller a reference into that storage.

Here the allowed format is a whole unsigned decimal index. `std::from_chars`
from `<charconv>` parses the character range and returns a stopping pointer
and an error code. Require both a successful code (`std::errc{}` from
`<system_error>`) and consumption of the whole field. The result is
`std::optional<int>` from `<optional>`: a copied record value or no value.

```cpp
#include <charconv>     // std::from_chars
#include <cstddef>      // std::size_t
#include <optional>     // std::optional, std::nullopt (no value)
#include <span>         // std::span: borrows contiguous records and their size
#include <string_view>  // std::string_view: borrows the request text
#include <system_error> // std::errc

std::optional<int> read_record(std::span<const int> records,
                               std::string_view request) {
    if (request.empty()) return std::nullopt;

    std::size_t index{};
    const char* end = request.data() + request.size();
    const auto [next, error] = std::from_chars(request.data(), end, index);
    if (error != std::errc{} || next != end || index >= records.size())
        return std::nullopt;

    return records[index]; // <- parsed completely, in bounds, copied by value
}

int main() {
    const int records[]{10, 42}; // <- lives throughout every call
    const auto value = read_record(records, "1");
    return value && *value == 42
        && !read_record(records, "2") && !read_record(records, "1x")
        && !read_record(records, "-1") && !read_record(records, "") ? 0 : 1;
}
```

The parser rejects a partial match like `"1x"` even though the initial digit
is valid. It rejects `"2"` because two records give valid indices `0` and `1`.
The rejection is ordinary control flow, so it remains active in Release.

**Check:** if `"1"` passes, is it safe to send record 1 to the caller? →
*The example has shown that reading the element is in bounds. The application
must still authenticate the caller and check permission to read that record.*

### Safer defaults and what tools can verify

Sutter argues for making established rules the default and requiring
deliberate opt-outs. His article discusses proposals such as automatic
bounds checks and stricter lifetime checks; these are not guarantees you can
assume on every C++ toolchain.

- **At build time**, enable compiler warnings and static analysis. They
  can catch some uninitialized reads and dangling references without having
  to execute the particular path.
- **In tests**, run sanitizers supported by your toolchain. AddressSanitizer
  can catch many out-of-bounds and use-after-free accesses on executed paths;
  UndefinedBehaviorSanitizer checks selected cases of undefined behavior.
  Passing a sanitizer run does not establish that untested paths are safe.
- **At the application boundary**, enforce authorization, keep credentials
  out of source, patch dependencies, and limit process permissions. Those
  controls still matter in a memory-safe language.

**Check:** what should you test here in addition to the happy path? →
*Empty input, a negative index, trailing characters, an index too large to
represent, and the first index past the end. Separately test that a caller
without permission cannot retrieve a record even when its index is valid.*

## 9.12 Your turn: make the compiler grade your layout prediction

One small task, five minutes, in `include/core/core.hpp`:

1. **Predict first.** Look at `struct layout_sorted { double b; int c; char a; };` —
   16 bytes (§9.6). If you added `int extra;` right after `char a;`, what would
   `sizeof(layout_sorted)` become? Write the number down BEFORE touching the code.
2. **Insert.** The insertion point is the declaration line itself:
   `struct layout_sorted { double b; int c; char a; };` → add `int extra;` inside the
   braces, after `char a;`.
3. **Assert your prediction.** Directly below the struct, add
   `static_assert(sizeof(layout_sorted) == <your number>);`
4. **Verify.** `cmake --build build --config Release` — the existing
   `static_assert(sizeof(layout_sorted) == 16)` fails with C2607, and so does yours if
   your number was wrong. The compiler is the grader: think about where `extra`'s
   alignment forces padding and about the struct's final size rounding, then adjust
   until both asserts pass.

## 9.13 Run it yourself

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure   # the CTest target
.\build\Release\demo09.exe                              # the demo
```

The demo prints the §9.1 construction log, then one line per scenario S1–S11 —
including `S4: bit_cast round-trips pi exactly (bits 0x400921FB54442D18)`,
`SSO measured: 10-char string = 0 allocs, 64-char string = 1 allocs`, and
`S9: one-pass var=-2624.06 vs two-pass=0.351111 vs Welford=0.351111` — and finishes
with `demo09: all in-demo checks passed`, exiting 0. Every claim is checked with
`DEMO_CHECK` — a real runtime check, not `assert`, so it survives Release builds (which
define `NDEBUG` and compile `assert` out); a failing check prints the condition and
exits 1. `ctest` prints `test09: OK (all checks passed)` when the same behavior holds
under the test harness.

## 9.14 ❓ Interview

**Q: What is the construction order of a derived class, and does the init-list order
matter?** — Bases first, then members in DECLARATION order, then the ctor body;
destruction is the exact reverse. The init-list cannot change any of it — it only says
what each member is initialized WITH, which is why MSVC warns (C5038) when the two
orders disagree (§9.1).

**Q: Guaranteed copy elision vs. NRVO — and why must you never write
`return std::move(local)`?** — Since C++17, `return T{...}` constructs the return object
directly: no copy/move exists, guaranteed. NRVO (returning a named local) is allowed,
not guaranteed. `return std::move(local)` converts an NRVO-eligible local into an xvalue,
forcing a real move and defeating the optimization (§9.2).

**Q: Why does `std::vector` only move elements on reallocation when the move ctor is
`noexcept`?** — Because vector must keep the strong guarantee across reallocation: a
move that throws halfway cannot roll back elements already drained from the old buffer,
while a copy that throws leaves the old buffer untouched. `std::move_if_noexcept` keys
off the same trait (§9.3).

**Q: `reinterpret_cast` vs `std::bit_cast` for reinterpreting a double's bits — what is
the actual difference?** — `reinterpret_cast` reinterprets the pointer, and dereferencing
across incompatible types is strict-aliasing UB; `bit_cast` copies the bytes through a
defined path and requires equal size + trivially copyable types, checked at compile
time (§9.4).

**Q: What does `std::vector` look like inside, and what survives `clear()`?** — Three
pointers over one contiguous heap array (begin, end, capacity-end — 24 bytes on x64).
Reallocation moves the storage and invalidates every pointer into the old buffer;
`clear()` destroys the elements but keeps the buffer, so capacity is unchanged (§9.10).

**Q: How does copy-and-swap give the strong exception guarantee with one
`operator=`?** — The source is taken BY VALUE: the copy — the only throwing step —
happens in the parameter, so `*this` is never touched if it throws; a `noexcept` swap
then moves the new state in. The same operator serves copy and move assignment (§9.11).

---

## Where the code lives

| File | What it shows |
|---|---|
| `include/core/core.hpp` | The whole library, header-only: the §9.1 `order_probe` (init-list deliberately reversed), §9.2 `counted_value` + the three return shapes, §9.3 `good_move`/`bad_move`, §9.4 `bit_cast` wrappers, §9.5 `memo_probe`/casts, §9.6 layout structs with a `static_assert` per claim (incl. the MSVC `[[msvc::no_unique_address]]` quirk), §9.7 Meyers-singleton registry + `constinit` + `extern "C"`, §9.8 `readout_probe`/`sealed_payload`, §9.9 Welford vs one-pass variance, §9.10 the STL-internals asserts, §9.11 `strong_buffer` copy-and-swap. |
| `main.cpp` | `demo09` — scenarios S1–S11, one per section; always-active `DEMO_CHECK`s (not `assert`) so failures survive Release builds; a counting global `operator new` that measures the §9.10 SSO claim. |
| `tests/test09.cpp` | The CTest target — re-checks every claim at runtime with a plain `check()` counter; prints `test09: OK (all checks passed)` or lists failures and exits non-zero. |
| `CMakeLists.txt` | Builds `demo09` + `test09` with `/std:c++latest /W4 /EHsc /permissive-` under MSVC and registers `test09` with CTest. |
