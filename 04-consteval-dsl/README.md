# Chapter 04 — `consteval` DSL: a compiler that runs at compile time (`consteval-dsl`)

> 🎯 **The one sentence:** with `consteval` *immediate functions* (C++20), the compiler
> itself becomes the runtime — this chapter builds a small DSL whose strings, expression
> trees, parse results, colors, and square roots are all computed *during compilation*
> and baked into the object file; read §4.1–§4.6 for the vocabulary, §4.7–§4.11 to watch
> a real DSL hold together, §4.12 for the proofs, and §4.14 to test yourself.

**How to read this chapter:** each section is bite-sized — a plain-English explanation,
a small snippet taken verbatim from the library, and a **Check:** question with the
answer right after it. Don't scroll past a Check without answering it in your head.

---

## 4.1 What "compile time" means here: the compiler runs your code

"Compile time" isn't a mystical phase — it's just the fact that the compiler is a
program, and that program can execute *your* functions while it works. When a call
appears in a constant context, the compiler evaluates it with its built-in interpreter
and stores the answer in the object file as a constant. Nothing of this "program"
reaches the CPU: the build itself is the runtime.

```cpp
#include "cdsl/constdsl.hpp"   // <- chapter header (compile with -I include); provides
                               //    parse, result<T>, cstring<N>
#include <array>               // <- std::array
#include <cstdio>              // <- std::printf

// parse is USER-DEFINED, not standard library: this chapter's own consteval
// parser, declared verbatim in include/cdsl/constdsl.hpp as
//   template<std::size_t N>
//   consteval result<int> parse(const char (&s)[N]);
// It parses a string LITERAL at compile time; .value reads the result (§4.8).

int main() {
    constexpr std::array<int, 5> baked = {   // <- the COMPILER ran these five parses
        parse("1+2*3").value,     // 1 + (2*3)   == 7
        parse("(1+2)*3").value,   // 9
        parse("10-3-2").value,    // (10-3)-2    == 5
        parse("-1-2").value,      // -1 then -2  == -3
        parse("8/2/2").value,     // (8/2)/2     == 2
    };
    for (int v : baked) std::printf("%d ", v);   // prints: 7 9 5 -3 2
}
```

**Check:** what actually ends up in `demo04.exe` for these five values? → *The integers
7, 9, 5, -3, 2. The parser never runs on the CPU — the compiler ran it five times during
the build and stored the answers.*

## 4.2 `constexpr` vs `consteval` vs `constinit`: three different guarantees

Three keywords, three jobs. `constexpr` is a *permission*: "this may be used in a
constant expression — and may also be called at runtime." `consteval` (*immediate
function*, C++20) is an *obligation*: "this call MUST be a constant expression" — using
it on a runtime value is a hard error. `constinit` is the odd one out: it constrains no
function at all; it guarantees a *variable* is initialized at compile time (and stays
mutable afterwards). A DSL wants the obligation: `parse("...")` should only ever see
literals.

```cpp
#include "cdsl/constdsl.hpp"   // <- chapter header (compile with -I include); provides parse_rgb, rgb_res, rgb_t
#include <cstdio>              // <- std::printf

// parse_rgb and rgb_res are USER-DEFINED, not standard library: this chapter's
// own consteval "#RRGGBB" finite-state machine, declared verbatim in
// include/cdsl/constdsl.hpp (namespace ct) as:
//   struct rgb_t  { std::uint8_t r, g, b; };
//   struct rgb_res { bool ok; rgb_t v; int bad_pos; };
//   template<std::size_t N> consteval rgb_res parse_rgb(const char (&s)[N]);

using namespace ct;   // <- the chapter's names live in namespace ct

int main() {
    static constexpr rgb_res good = parse_rgb("#FF8040");  // <- consteval call, frozen into constant storage
    static constexpr rgb_res low  = parse_rgb("#010203");
    std::printf("good: r=%d g=%d b=%d   low: r=%d g=%d b=%d\n",
                (int)good.v.r, (int)good.v.g, (int)good.v.b,
                (int)low.v.r, (int)low.v.g, (int)low.v.b);
    // prints: good: r=255 g=128 b=64   low: r=1 g=2 b=3
}
```

**Check:** what happens if you call a `consteval` function with a value only known at
runtime? → *Compile error — that's the point. `constexpr` says "may", `consteval` says
"must": the compiler refuses to emit a runtime call, so a DSL entry point can't be
accidentally used on runtime data.*

## 4.3 `cstring<N>`: strings that only exist at compile time

The standard library still doesn't ship a compile-time string (the P2278-style gap), so
this chapter builds a minimal one. `cstring<N>` stores its bytes in the type — `N` is a
template parameter, so the length is part of the type — and the only way to build one is
from a string literal via a **consteval converting constructor**: it cannot be built at
runtime, which is the whole point. Its sibling `str_span` is a `(const char*, size)`
view — the runtime side of the same data, which the parser is written against.

```cpp
#include <cstddef>   // <- std::size_t
#include <cstdio>    // <- std::printf

// cstring<N> is USER-DEFINED, not standard library: this chapter's compile-time
// string. The snippet below are its members, declared verbatim from
// include/cdsl/constdsl.hpp (namespace ct); the data member `d` and the class
// shell are the context the members live in:
template<std::size_t N>
struct cstring {
    char d[N]{};

    static_assert(N >= 1, "cstring needs at least the null terminator");

    // consteval: this constructor is usable ONLY in constant expressions.
    consteval cstring(const char (&s)[N]) {
        for (std::size_t i = 0; i < N; ++i) d[i] = s[i];
    }

    constexpr const char* data() const { return d; }
    constexpr std::size_t size() const { return N - 1; }   // <- N counts the null terminator
};

int main() {
    constexpr cstring<9> word{"concepts"};   // <- consteval ctor: only legal in constant expressions
    std::printf("size=%zu data=%s\n", word.size(), word.data());
    // prints: size=8 data=concepts
}
```

**Check:** why must `N` be a template parameter instead of a member variable? → *A type
may depend only on template parameters. If the length were a runtime member, the compiler
couldn't read the string's size from the type — and the "string as compile-time data"
trick would collapse.*

Reading the parameter `const char (&s)[N]`, from the identifier `s` outward:

1. `&s` declares `s` a **reference**; `[N]` says it refers to an **array of N
   `const char`s** — the literal itself, size included.
2. The parens are what make it legal: without them, `const char s[N]` as a parameter
   would decay to `const char*` (size lost), and `const char &s[N]` would parse as an
   *array of references* (ill-formed). `(&s)` binds the reference first, then `[N]`
   applies to it.
3. Here `N` is the class's own template parameter, so nothing is deduced: the ctor
   accepts a literal of **exactly** N bytes — `cstring<9>{"concepts"}` binds (8 chars +
   `'\0'` = 9), `cstring<9>{"hi"}` does not compile. (The sibling `str_span` ctor and
   `parse` wrap the same declarator in `template<std::size_t N>` so `N` is *deduced*
   instead.)
4. The loop copies all N bytes — terminating `'\0'` at `s[N-1]` included — into the
   member `char d[N]`; `consteval` guarantees that happens only in constant expressions.

## 4.4 The type-level AST: the expression *is* its type

Here's the trick that makes this chapter unusual: the value of an expression lives in its
*type*. `lit<2>() + lit<3>() * lit<4>()` doesn't compute 14 — it *builds a type*,
`add<num<2>, mul<num<3>, num<4>>>`, an expression tree stored in the type system. The
leaves are `lit<V>()` because a type may depend only on template parameters, never on
function arguments — so the value must enter through `<>`. The expression is now data the
compiler can inspect: fold it, measure it, or reject it.

```cpp
#include <cstdio>   // <- std::printf

// The AST machinery below is USER-DEFINED (this chapter, namespace ct). The
// snippet defines `lit` and builds an expression; its dependencies are declared
// verbatim here from include/cdsl/constdsl.hpp:
template<int V>
struct num { static constexpr int v = V; };   // <- chapter-defined, §4.4

template<class L, class R>
struct add { static constexpr int tag = 1; using left = L; using right = R; };   // <- chapter-defined

template<class L, class R>
struct mul { static constexpr int tag = 3; using left = L; using right = R; };   // <- chapter-defined

template<class T>
concept ast = requires { T::v; } || requires { T::tag; };   // <- chapter-defined, §4.5

template<class A, class B>
    requires ast<A> && ast<B>
constexpr add<A, B> operator+(A, B) { return {}; }   // <- chapter-defined, §4.5

template<class A, class B>
    requires ast<A> && ast<B>
constexpr mul<A, B> operator*(A, B) { return {}; }   // <- chapter-defined, §4.5

// --- the snippet (verbatim from the chapter) ---
// Leaf: the value goes into the type via the template argument.
template<int V>
constexpr num<V> lit() noexcept { return {}; }   // <- lit<2>() has type num<2>

constexpr auto e14 = lit<2>() + lit<3>() * lit<4>();   // 2 + (3*4) == 14

// The expression's value lives in its TYPE — prove the top node is `add`:
static_assert(decltype(e14)::tag == 1, "top node of 2+3*4 must be add");

int main() {
    std::printf("e14 is a TYPE: add<num<2>, mul<num<3>, num<4>>> (tag %d = add)\n",
                (int)decltype(e14)::tag);
    // prints: e14 is a TYPE: add<num<2>, mul<num<3>, num<4>>> (tag 1 = add)
}
```

Reading `template<int V> constexpr num<V> lit() noexcept`, part by part:

1. `template<int V>` declares a template whose parameter is a *value* — an `int`, not a
   type. Nothing is deduced: the caller spells the argument at the use site, `lit<2>()`.
2. `num<V>` is a distinct empty type for each different `V`; the value lives inside the
   type as `static constexpr int v = V` — the header's one-line definition of `num`.
3. `lit<V>()` just returns a default-constructed `num<V>`: the function exists so the leaf
   can be built with `<>` syntax, and the expression `lit<2>()` *is* the tree's leaf.

**Check:** why is the leaf `lit<2>()` and not `lit(2)`? → *A type may depend only on
template parameters, never on function arguments. The value 2 must enter via `lit<2>` —
that's the price of "the expression is its type": the DSL is spelled with `<>`.*

## 4.5 Concepts keep the DSL closed: gated operators

Chapter 01's concepts return as gatekeepers. The DSL overloads `+ - *` and unary `-` to
*build types* instead of computing — but plain `2 + 3` must still use the built-in
operator. The fix is a concept: `ast` accepts anything with `::v` (a leaf) or `::tag` (an
operator node), and the operators are constrained with `requires ast<A> && ast<B>`. A
plain `int` satisfies neither, so a runtime value can't sneak into the tree.

```cpp
#include <cstdio>   // <- std::printf

// num and add are USER-DEFINED (this chapter, namespace ct); declared verbatim
// from include/cdsl/constdsl.hpp — they are the types the gated operator builds:
template<int V>
struct num { static constexpr int v = V; };   // <- chapter-defined, §4.4

template<class L, class R>
struct add { static constexpr int tag = 1; using left = L; using right = R; };   // <- chapter-defined

// --- the snippet (verbatim from the chapter) ---
template<class T>
concept ast = requires { T::v; } || requires { T::tag; };

template<class A, class B>
    requires ast<A> && ast<B>
constexpr add<A, B> operator+(A, B) { return {}; }   // <- returns a TYPE, computes nothing

int main() {
    static_assert(ast<num<1>>);            // num has ::v  -> a DSL node
    static_assert(!ast<int>);              // int has neither ::v nor ::tag
    static_assert(decltype(num<2>{} + num<3>{})::tag == 1);   // + builds an add node
    std::printf("ast<num<1>>=%d  ast<int>=%d  (num<2>+num<3>) builds add<...> (tag 1)\n",
                (int)ast<num<1>>, (int)ast<int>);
    // prints: ast<num<1>>=1  ast<int>=0  (num<2>+num<3>) builds add<...> (tag 1)
}
```

Reading the gate, part by part:

1. `concept ast = ...` names a compile-time boolean predicate over types: `ast<T>` is
   `true` or `false`, decided without instantiating anything.
2. `requires { T::v; }` is a **requires-expression**: a probe asking "does the name `T::v`
   resolve to something valid?" — a true/false answer, no error, no instantiation. The
   `||` combines the two probes: leaf-or-node.
3. The lone `requires ast<A> && ast<B>` line under the template header is a **trailing
   requires-clause**: it constrains the `operator+` below it, so this overload only
   participates in overload resolution when both operands are AST nodes.
4. Net effect: plain `int` fails both probes, so `2 + 3` keeps the built-in `+`; the DSL's
   `+` only ever sees `num`/`add`/… nodes.

**Check:** what happens to `lit<2>() + 3`? → *Compile error. `int` has neither `::v` nor
`::tag`, so `ast<int>` is false, the DSL's `operator+` is not viable, and the built-in one
can't take a class-type left operand. The concept turns "no runtime values in the DSL"
into a type-system rule.*

## 4.6 `eval`: a type-level interpreter — and constexpr recursion

`eval<E>()` is a tiny compiler for the AST: it walks the tree by recursing into
`E::left` / `E::right`, dispatching on the node's `tag` with `if constexpr`. Note it is
`constexpr`, *not* `consteval` — so the same interpreter works in both worlds: folded away
in constant contexts, just branches on constants at runtime. C++20's relaxed constexpr
rules are what allow this kind of recursion (older standards restricted constexpr bodies
severely); the real limits are the compiler's own — recursion depth and total
constant-evaluation work (MSVC exposes them as `/constexpr:depth` and `/constexpr:steps`)
— so an over-deep tree becomes a compile error, not a hang. The same type system can even
*measure* the tree: `depth<E>` (leaf = 1, node = 1 + max child) is proven by
`static_assert(depth<add<num<2>, mul<num<3>, num<4>>>>::value == 3);`.

The answer lives in the type: `depth<E>` exposes the compile-time integer as a static
member named `value`, which is why the proof reads `depth<...>::value`.

```cpp
#include "cdsl/constdsl.hpp"   // <- chapter header; provides the AST (num, add, sub, mul, neg, ast, gated operators) and lit
#include <cstdio>              // <- std::printf

using namespace ct;   // <- the chapter's AST names live in namespace ct

// The snippet defines `eval`, a chapter function (namespace ct). It is placed
// in namespace demo so this definition does not clash with the header's own
// ct::eval — same body, verbatim. Its dependencies (num/add/... and
// std::convertible_to from <concepts>) come from the header.
namespace demo {

// --- the snippet (verbatim from the chapter) ---
template<class E>
constexpr int eval() {
    if constexpr (requires { { E::v } -> std::convertible_to<int>; }) {
        return E::v;                                   // num leaf
    } else {
        constexpr int t = E::tag;                      // operator node
        if constexpr (t == 1) return eval<typename E::left>() + eval<typename E::right>();   // <- recursion over the tree
        if constexpr (t == 2) return eval<typename E::left>() - eval<typename E::right>();
        if constexpr (t == 3) return eval<typename E::left>() * eval<typename E::right>();
        return -eval<typename E::left>();              // t == 4 (neg)
    }
}

} // namespace demo

int main() {
    constexpr int v14 = demo::eval<add<num<2>, mul<num<3>, num<4>>>>();   // <- folds the type at compile time
    std::printf("eval of add<num<2>, mul<num<3>, num<4>>> = %d\n", v14);
    // prints: eval of add<num<2>, mul<num<3>, num<4>>> = 14
}
```

Reading the interpreter's dense line, inside out:

1. `if constexpr (cond)` is a compile-time `if`: the condition must be a constant
   expression, and the branch that is false for the current `E` is *discarded* — not
   instantiated — so one function can walk leaves and nodes whose members differ.
2. `requires { ... }` is again a requires-expression (§4.5) — a yes/no probe — but its
   body holds a *compound requirement*: `{ E::v } -> std::convertible_to<int>;`. The inner
   braces `{ E::v }` wrap the expression being probed; `-> std::convertible_to<int>` adds
   a second condition: that expression's type must convert to `int`. The whole probe asks
   "does `E` have a member `v` convertible to `int`?" — true exactly for `num` leaves.
3. `typename E::left` — because `E` is a template parameter, `E::left` is a *dependent*
   name; `typename` tells the compiler it names a type, not a static member.
4. The recursion evaluates both children and combines them with the node's operator:
   `eval<typename E::left>() + eval<typename E::right>()` — the tree is walked top-down,
   one node per instantiation.

**Check:** why is `eval` `constexpr` rather than `consteval`, when everything else in the
DSL is immediate? → *An interpreter should be usable in both worlds: the header folds it
at compile time (`static_assert(eval<...>() == 14)`), and `main.cpp` also calls it at
runtime (`int v14 = eval<decltype(a14)>()`). A `consteval` eval would forbid the runtime
half.*

## 4.7 Recursive descent: one parser, three levels

`parse` is a classic recursive-descent parser for integer arithmetic, written once and run
at compile time. The grammar has three levels — `expr` handles `+ -`, `term` handles
`* /`, `factor` handles numbers, unary minus, and parentheses — and each level loops over
only its own operators. Precedence falls out of the call structure (the deeper level binds
tighter), and left-associativity comes from the loop folding left.

```cpp
#include "cdsl/constdsl.hpp"   // <- chapter header; provides parse, parse_factor, ctx, result<T>, str_span
#include <cstdio>              // <- std::printf

using namespace ct;            // <- ct::result, ct::str_span, ct::parse
using namespace ct::detail;    // <- ct::detail::parse_factor, ctx (the parser's internals)

// The grammar (verbatim comment block from the chapter):
//   expr   := term ( ('+'|'-') term )*       left-associative
//   term   := factor ( ('*'|'/') factor )*   left-associative
//   factor := '-' factor | '(' expr ')' | digits

// The unary-minus branch, verbatim from parse_factor, wrapped in a function so
// it compiles. parse_factor, ctx, result<int> are chapter-defined (namespace
// ct / ct::detail) — provided by the header include above.
constexpr result<int> unary_minus_branch(ctx& c, char c0) {
    if (c0 == '-') {                       // unary minus: factor := '-' factor
        ++c.pos;
        auto r = parse_factor(c);          // <- recursion: '(' re-enters parse_expr the same way
        return r.ok ? result<int>(-r.value) : r;
    }
    return result<int>::error();
}

int main() {
    // The real parser handles "-7" through this same branch:
    constexpr int v = parse("-7").value;   // <- consteval: the compiler ran the parser
    std::printf("parse(\"-7\") = %d\n", v);
    // prints: parse("-7") = -7
}
```

The `result<int>` in the snippet is the hand-rolled `{ok, value}` return type — §4.8 gives
it its own section.

**Check:** why does `2+3*4` give 14 and not 20? → *`parse_expr` delegates each operand to
`parse_term`, which only returns when it sees something other than `*` or `/`.
Multiplication is consumed at the deeper level, so it binds tighter. Precedence is the call
structure — no precedence table, no shunting-yard.*

## 4.8 Errors without exceptions: `result<T>`

Constant evaluation has no exceptions to throw and no runtime caller to catch them — an
exception escaping a constant expression is a hard error. So the parser reports failures
by return value: `result<T>` is a hand-rolled `{ok, value}` pair, the compile-time
ancestor of C++23's `std::expected` (project 05 uses the real thing). The result type is
the only portable error channel constant evaluation supports.

```cpp
#include <utility>   // <- std::move (used by the value ctor)
#include <cstdio>    // <- std::printf

// result<T> is USER-DEFINED, not standard library: this chapter's hand-rolled
// {ok, value} pair — the compile-time ancestor of C++23's std::expected.
// Declared verbatim from include/cdsl/constdsl.hpp (namespace ct); the closing
// brace completes the struct:
template<class T>
struct result {
    bool ok = false;
    T value{};

    // Explicit defaulted default ctor: `error()` returns `{}`, and relying
    // on the implicit default ctor is exactly what MSVC rejects here
    // (C2512 "no appropriate default constructor available").
    constexpr result() = default;
    constexpr explicit result(T v) : ok(true), value(std::move(v)) {}
    static constexpr result error() { return {}; }   // <- failure is a VALUE, not an exception
};

int main() {
    constexpr result<int> good = result<int>(42);
    constexpr result<int> bad  = result<int>::error();
    std::printf("good: ok=%d value=%d   bad: ok=%d\n",
                (int)good.ok, good.value, (int)bad.ok);
    // prints: good: ok=1 value=42   bad: ok=0
}
```

**Check:** why can't the parser just `throw` on bad input? → *A `consteval` call may be
nested inside another constant expression; an exception escaping there is a hard error,
and there is no runtime frame to catch it. Returning `{ok=false}` is the shape C++23 later
standardized as `std::expected`.*

## 4.9 One implementation, two worlds

The parser core is `constexpr` over a `str_span`, so one implementation runs in both
worlds. `parse_span` is the runtime-capable entry (it happily parses `std::string_view`
data); `parse` is a thin `consteval` wrapper for literals — its `const char (&)[N]`
parameter binds only string literals, so "compile-time only" is enforced by the signature,
not by convention. The demo proves the two agree: 100,000 runtime parses of
`"2 + 3 * 4"` all match the compile-time constant 14.

```cpp
#include "cdsl/constdsl.hpp"   // <- chapter header; provides str_span, result<T>, detail::parse_span_impl, the parser core
#include <cstdio>              // <- std::printf

using namespace ct;   // <- the chapter's names live in namespace ct

// The snippet defines parse_span and parse (chapter functions, namespace ct).
// They are placed in namespace demo so their definitions do not clash with the
// header's own ct::parse_span / ct::parse — same bodies, verbatim. (Inside
// parse, the call to parse_span is qualified demo:: to avoid ADL picking up
// the header's ct::parse_span; that is the only edit to the verbatim body.)
namespace demo {

// The "runtime-capable" entry point (constexpr: both worlds).
constexpr result<int> parse_span(str_span s) {
    return detail::parse_span_impl(s);
}

// The consteval entry point for LITERALS. This call is only legal inside a
// constant expression — which is the discipline we want from a DSL.
template<std::size_t N>
consteval result<int> parse(const char (&s)[N]) {
    return demo::parse_span(str_span{s, N - 1});   // <- N-1 strips the null terminator
}

} // namespace demo

int main() {
    constexpr int v = demo::parse("2+3*4").value;   // <- consteval: compiler ran the parser
    auto r = demo::parse_span(str_span{"2+3*4"});   // <- runtime-capable entry, same impl
    std::printf("parse(\"2+3*4\")=%d  parse_span(same impl)=%d\n", v, (int)r.value);
    // prints: parse("2+3*4")=14  parse_span(same impl)=14
}
```

**Check:** why does `parse` take `const char (&)[N]` instead of `std::string_view`? → *An
array reference binds only string literals and carries the length in the type; a
`string_view` could be built from runtime data, which would let the call escape constant
evaluation. The signature IS the enforcement.*

## 4.10 `parse_rgb`: a finite state machine at compile time

A small consteval FSM validates and decodes `"#RRGGBB"`: position 0 must be `#`,
characters 1–2 are red, 3–4 green, 5–6 blue. On failure it reports `bad_pos` — the index
of the first unacceptable character — *at compile time*, so the diagnostic is a constant.
A tiny FSM is the canonical embedded-C++ interview topic; making it `consteval` means the
machine runs while you build.

```cpp
#include "cdsl/constdsl.hpp"   // <- chapter header; provides rgb_res, rgb_t, detail::hex_val
#include <cstdio>              // <- std::printf

using namespace ct;   // <- the chapter's names live in namespace ct

// The FSM fragment below is verbatim from parse_rgb (include/cdsl/constdsl.hpp).
// It is the core of a consteval decode; rgb_res, rgb_t, and detail::hex_val are
// chapter-defined (namespace ct). Here it is wrapped in a consteval function so
// the fragment compiles and runs at compile time:
template<std::size_t N>
consteval rgb_res decode(const char (&s)[N]) {
    std::uint32_t v[3] = {0, 0, 0};          // <- the fragment's `v` (declared here)
    for (std::size_t i = 1; i < 7; ++i) {   // <- the whole FSM runs at compile time
        int h = detail::hex_val(s[i]);
        if (h < 0) return rgb_res{false, {}, static_cast<int>(i)};
        // characters 1,2 -> R ; 3,4 -> G ; 5,6 -> B : component = (i-1)/2
        v[(i - 1) / 2] = (v[(i - 1) / 2] << 4) | static_cast<std::uint32_t>(h);
    }
    return rgb_res{true, rgb_t{
        static_cast<std::uint8_t>(v[0]),
        static_cast<std::uint8_t>(v[1]),
        static_cast<std::uint8_t>(v[2])}, -1};
}

int main() {
    constexpr rgb_res r = decode("#FF8040");   // <- consteval: the FSM ran at compile time
    std::printf("decode(\"#FF8040\"): ok=%d r=%d g=%d b=%d\n",
                (int)r.ok, (int)r.v.r, (int)r.v.g, (int)r.v.b);
    // prints: decode("#FF8040"): ok=1 r=255 g=128 b=64
}
```

**Check:** what does `bad_pos == 5` mean for `"#ff80"`? → *The input is too short — the
first missing character would sit at index 5, where the string ends. The FSM pinpoints the
failing position at compile time; the header proves six failure cases with `static_assert`.*

## 4.11 `isqrt<P>`: policy dispatch with zero runtime cost

Two correct integer square-root algorithms — Newton's method (O(log log x)) and a binary
scan (O(log x)) — with one chosen by a *template argument*. The policy is not a runtime
variable: `isqrt` is `consteval`, so passing a policy by value at runtime is a compile
error. Combined with `if constexpr` this is a strategy pattern with no branch, no vtable,
no policy object: the choice is a type-level decision, and the losing algorithm isn't even
instantiated.

Reading `template<policy P>`: like §4.4's `int V`, `P` is a *value* template parameter —
not a type parameter — so the caller spells the constant inside `<>`
(`isqrt<policy::newton>(100u)`), and each distinct `P` instantiates its own copy of the
function. The `if constexpr (P == policy::newton)` inside then discards the losing branch
at compile time (§4.6).

```cpp
#include <cstdint>   // <- std::uint32_t
#include <cstdio>    // <- std::printf

// policy and isqrt are USER-DEFINED (this chapter, namespace ct). policy is
// declared verbatim; isqrt is the snippet's fragment (the Newton branch)
// completed with the rest of the header's body so it compiles and runs:
enum class policy { newton, scan };   // <- chapter-defined, §4.11

template<policy P>   // <- the algorithm is a TEMPLATE ARGUMENT: no runtime choice exists
consteval std::uint32_t isqrt(std::uint32_t x) {
    if constexpr (P == policy::newton) {
        if (x == 0) return 0;
        std::uint32_t r = x;
        for (;;) {
            std::uint32_t nr = (r + x / r) / 2;   // Newton step for sqrt
            if (nr >= r) break;                  // converged (monotone decrease)
            r = nr;
        }
        // --- rest of the header's Newton branch (addition) ---
        while (r * r > x) --r;                   // land exactly on floor
        while ((r + 1) * (r + 1) <= x) ++r;
        return r;
    } else {
        // --- the scan branch (addition) ---
        std::uint32_t lo = 0, hi = x < 46340 ? x : 46340;
        while (lo < hi) {
            std::uint32_t mid = lo + (hi - lo + 1) / 2;
            if (mid * mid <= x) lo = mid;
            else hi = mid - 1;
        }
        return lo;
    }
}

int main() {
    constexpr std::uint32_t a = isqrt<policy::newton>(10000u);
    constexpr std::uint32_t b = isqrt<policy::scan>(10000u);
    std::printf("newton(10000)=%u scan(10000)=%u agree=%d\n", a, b, (int)(a == b));
    // prints: newton(10000)=100 scan(10000)=100 agree=1
}
```

**Check:** why can't you write `isqrt(x, policy::scan)`? → *`isqrt` is consteval — every
call must be a constant expression, so a runtime policy value couldn't exist. The choice
happens at instantiation, and `static_assert`s prove both policies agree, including the
u32 edge: 46340² fits in `uint32_t`, 46341² does not.*

## 4.12 `static_assert`: the test harness that never runs

The header ends with roughly fifty compile-time proofs — every claim in this chapter is
*proven* by the build itself. If any were false, the code would not compile: the parser
accepts `2+3*4 == 14` and rejects `"2 +"`, `"1/0"`, `"(2+3"`; the FSM pinpoints bad hex
positions; both sqrt policies agree on the u32 edge. This is the DSL's test harness — it
runs on every build, for every user of the header, at zero runtime cost.

```cpp
#include "cdsl/constdsl.hpp"   // <- chapter header; provides parse, result<T>, str_span, parse_span
#include <cstdio>              // <- std::printf

using namespace ct;   // <- the chapter's names live in namespace ct

// parse is USER-DEFINED, not standard library: this chapter's consteval parser,
// declared verbatim in include/cdsl/constdsl.hpp as
//   template<std::size_t N> consteval result<int> parse(const char (&s)[N]);
// The proofs below are verbatim from the chapter's static_assert block:
static_assert(parse("2 + 3 * 4").ok && parse("2 + 3 * 4").value == 14);
static_assert(parse("(2+3)*4").ok && parse("(2+3)*4").value == 20);
static_assert(parse("1 - 2 - 3").ok && parse("1 - 2 - 3").value == -4);
static_assert(parse("-7").ok && parse("-7").value == -7);
static_assert(parse("  42 ").ok && parse("  42 ").value == 42);
static_assert(parse("8/2/2").ok && parse("8/2/2").value == 2);   // <- six accepts; seven more assert REJECTION

int main() {
    // The same parser also runs at runtime via parse_span (the constexpr core):
    auto r = parse_span(str_span{"2 + 3 * 4"});
    std::printf("parse(\"2 + 3 * 4\") = %d  (compile-time static_asserts above passed)\n", r.value);
    // prints: parse("2 + 3 * 4") = 14  (compile-time static_asserts above passed)
}
```

**Check:** why is this better than a runtime unit test? → *It runs on every build, for
every user of the header, at zero runtime cost — and a failure is a compile error at the
definition, not a mystery at 3 a.m.*

## 4.13 Run it yourself

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure   # the CTest target
.\build\Release\demo04.exe                              # the demo
```

The demo prints six sections (S1–S6: cstring facts, AST values 14/−20/5, parser
compile-time == runtime, rgb decoding, isqrt agreement, 100,000 runtime parses) and ends
with `demo04: all in-demo checks passed`; `ctest` runs `test04`, which prints
`test04: OK (all checks passed)` — any failed check exits non-zero.

## 4.14 ❓ Interview

**Q: `constexpr` vs `consteval` vs `constinit`, one sentence each?** — `constexpr`:
permission — *may* be used in constant expressions, and may also run at runtime.
`consteval` (immediate function): obligation — the call *must* be a constant expression;
runtime use is a hard error. `constinit`: a guarantee about a *variable* — it must be
initialized at compile time, but stays mutable (§4.2).

**Q: Why does this DSL store values in template arguments (`lit<2>()`) instead of function
arguments?** — A type may depend only on template parameters. The price: the DSL is spelled
with `<>`; the payoff: the expression *is* its type — foldable, measurable (`depth`), and
rejectable via concepts (§4.4–§4.6).

**Q: How do you report errors inside a constant expression?** — No exceptions: an
escaping exception is a hard error and there is no runtime caller to catch it. Return a
value — `result<T>` here, `std::expected` (C++23) in the real world (§4.8).

**Q: Why is the parser core `constexpr` while only the entry point is `consteval`?** — One
implementation, two worlds: `parse_span` also serves runtime `std::string_view` data, and
the demo proves compile-time and runtime results agree on 100,000 parses (§4.9). The
`consteval` wrapper keeps literal use disciplined.

**Q: What is "policy dispatch" in `isqrt<P>`, and what does it save?** — The algorithm is
a template argument chosen by `if constexpr` at compile time: a strategy pattern with no
branch, no vtable, no policy object — the losing algorithm is never instantiated (§4.11).

**Q: Which MSVC gotcha did this chapter hit?** — `result::error()` returns `{}`, and MSVC
rejects relying on the implicit default constructor there (C2512); an explicit
`constexpr result() = default;` fixes it (§4.8).

---

## Where the code lives

| File | What it shows |
|---|---|
| `include/cdsl/constdsl.hpp` | Everything, in order: `str_span`, `cstring<N>` (the consteval string), `result<T>`, the type-level AST (`lit`, gated operators, `eval`, `depth`), the recursive-descent parser, the `#RRGGBB` FSM, `isqrt<P>` policy dispatch — and ~50 `static_assert` proofs at the bottom. |
| `main.cpp` | `demo04` — S1–S6: cstring facts, AST values, parser compile-time vs runtime, rgb decoding, isqrt agreement, 100k runtime parses; `DEMO_CHECK`s (not `assert`) so failures survive Release builds. |
| `tests/test04.cpp` | The CTest target — re-checks the same facts through runtime-visible constants and `parse_span`, so `ctest` goes red if anything breaks. |
