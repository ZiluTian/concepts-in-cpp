// constdsl.hpp — a compile-time domain-specific language built on `consteval`.
//
// The whole point of this header: the "programs" here run AT COMPILE TIME.
// The compiler is the runtime; `static_assert` is the test harness; and a
// value that depends on a string literal becomes a constant baked into the
// object file. That is what `consteval` (immediate functions, C++20) buys
// you over `constexpr`: the promise that a call is ALWAYS evaluated at
// compile time — using it in a non-constant context is a hard error, which
// is exactly the discipline a DSL wants.
//
// Contents (each is a classic interview topic):
//
//  * cstring<N>    — a minimal P2278-style compile-time string (the stdlib
//                    does not ship one; this is the foundation of any
//                    literal-based DSL).
//  * str_span      — a constexpr (const char*, size) view the parser works on.
//  * result<T>     — a hand-rolled, constexpr-usable {ok, value} — the
//                    compile-time ancestor of C++23's std::expected
//                    (project 05 uses the real thing).
//  * Type-level AST — `lit<2>() + lit<3>() * lit<4>()` builds a TYPE
//                    (add<num<2>, mul<num<3>, num<4>>>); the expression is
//                    data, living in the type system. `eval` is a
//                    type-level interpreter (a tiny compiler for our AST).
//  * parse         — a consteval recursive-descent parser for integer
//                    arithmetic. One `constexpr` implementation; a
//                    `consteval` entry point for literals, so the same code
//                    also runs at runtime on std::string_view.
//  * parse_rgb     — a consteval finite-state machine that validates and
//                    decodes "#RRGGBB", reporting the failing position.
//  * isqrt<P>      — consteval with if-constexpr policy dispatch: two
//                    algorithms, one chosen at compile time, zero runtime.
//
// C++ standard notes:
//  - `consteval` is C++20. A consteval function MUST be a constant expression
//    whenever it is called; it is implicitly noexcept.
//  - A type may depend only on TEMPLATE parameters, never on function
//    arguments — that is why leaves are `lit<V>()` (the value is a template
//    argument), not `lit(v)`.
//  - `consteval` can call `constexpr` functions, never the reverse
//    (a constexpr function may call consteval only from a constant context).
#pragma once

#include <cstddef>
#include <cstdint>
#include <concepts>
#include <type_traits>

namespace ct {

// ============================================================================
// str_span — a constexpr (pointer, length) view. This is the "runtime"
// side of the same data: the parser is written against it, so ONE
// implementation serves consteval literals AND runtime std::string_view.
// ============================================================================
struct str_span {
    const char* p = nullptr;
    std::size_t n = 0;

    constexpr str_span() = default;
    constexpr str_span(const char* p_, std::size_t n_) noexcept : p(p_), n(n_) {}

    template<std::size_t N>
    constexpr str_span(const char (&s)[N]) noexcept : p(s), n(N - 1) {}

    constexpr char operator[](std::size_t i) const { return p[i]; }
    constexpr std::size_t size() const { return n; }
    constexpr const char* data() const { return p; }

    // Content comparison (two spans of different pointers can hold the same
    // text — exactly the substr case).
    constexpr bool operator==(const str_span& o) const {
        if (n != o.n) return false;
        for (std::size_t i = 0; i < n; ++i)
            if (p[i] != o.p[i]) return false;
        return true;
    }
    constexpr bool operator!=(const str_span& o) const { return !(*this == o); }
};

// ============================================================================
// cstring<N> — compile-time string.
//
// N counts the null terminator (as array decay does). size() == N - 1.
// The only way to make one is from a string literal (consteval converting
// constructor) — it cannot be built at runtime, which is the whole point.
// ============================================================================
template<std::size_t N>
struct cstring {
    char d[N]{};

    static_assert(N >= 1, "cstring needs at least the null terminator");

    // consteval: this constructor is usable ONLY in constant expressions.
    consteval cstring(const char (&s)[N]) {
        for (std::size_t i = 0; i < N; ++i) d[i] = s[i];
    }

    constexpr const char* data() const { return d; }
    constexpr std::size_t size() const { return N - 1; }
    constexpr char operator[](std::size_t i) const { return d[i]; }
    constexpr const char* begin() const { return d; }
    constexpr const char* end() const { return d + (N - 1); }

    // Slice [pos, pos+len) as a span view (pos+len must be <= size(); the
    // view borrows this cstring — in constant expressions the address is
    // stable for the whole evaluation).
    constexpr str_span substr(std::size_t pos, std::size_t len) const {
        return str_span{d + pos, len};
    }

    template<std::size_t P>
    constexpr bool starts_with(const cstring<P>& pre) const {
        if (size() < P - 1) return false;
        for (std::size_t i = 0; i + 1 < P; ++i)
            if (d[i] != pre.d[i]) return false;
        return true;
    }
};

template<std::size_t N, std::size_t M>
constexpr bool operator==(const cstring<N>& a, const cstring<M>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i] != b[i]) return false;
    return true;
}
template<std::size_t N, std::size_t M>
constexpr bool operator!=(const cstring<N>& a, const cstring<M>& b) {
    return !(a == b);
}

// View of a cstring (the cstring's address outlives any constant expression
// that borrows it, so this is always safe).
template<std::size_t N>
constexpr str_span make_str_span(const cstring<N>& c) noexcept {
    return str_span{c.data(), c.size()};
}

// ============================================================================
// result<T> — {ok, value}. A constexpr drop-in preview of std::expected
// (C++23): the stdlib version is project 05; here we need one that lives in
// constant evaluation, where the usual "throw or use std::optional" options
// are awkward (throwing inside a constant expression is not recoverable).
// ============================================================================
template<class T>
struct result {
    bool ok = false;
    T value{};

    // Explicit defaulted default ctor: `error()` returns `{}`, and relying
    // on the implicit default ctor is exactly what MSVC rejects here
    // (C2512 "no appropriate default constructor available").
    constexpr result() = default;
    constexpr explicit result(T v) : ok(true), value(std::move(v)) {}
    static constexpr result error() { return {}; }

    constexpr bool operator==(const result& o) const {
        return ok == o.ok && (!ok || value == o.value);
    }
    constexpr bool operator!=(const result& o) const { return !(*this == o); }
};

// ============================================================================
// Type-level expression AST.
//
// The VALUE of the expression is a TEMPLATE ARGUMENT: the expression tree
// IS its type. `lit<2>() + lit<3>() * lit<4>()` has the type
//
//     add<num<2>, mul<num<3>, num<4>>>
//
// and `eval` interprets that type. This is the "the type system as a
// second storage mechanism" trick — the interview question is usually
// "why would you ever want this?" (identity of data with its type, zero
// runtime representation, and a playground for template metaprogramming).
// ============================================================================
template<int V>
struct num { static constexpr int v = V; };

// NOTE: template parameter names are in scope INSIDE the class body only —
// from outside, `mul<X,Y>::L` is ill-formed. The `left`/`right` aliases
// publish the child types as real members, so the interpreter can write
// `E::left` / `E::right` from the outside. (MSVC rejects a self-alias
// `using L = L;` with C2386 — the alias must have a new name.)
template<class L, class R>
struct add { static constexpr int tag = 1; using left = L; using right = R; };
template<class L, class R>
struct sub { static constexpr int tag = 2; using left = L; using right = R; };
template<class L, class R>
struct mul { static constexpr int tag = 3; using left = L; using right = R; };
template<class L>
struct neg { static constexpr int tag = 4; using left = L; };

// A legal DSL node: either a num leaf (has .v) or an operator node (has .tag).
// (int has neither — that is what keeps the built-in operators out of the DSL.)
template<class T>
concept ast = requires { T::v; } || requires { T::tag; };

// Leaf: the value goes into the type via the template argument.
template<int V>
constexpr num<V> lit() noexcept { return {}; }

// Operator overloads, CONSTRAINED to AST nodes — so `2 + 3` (plain ints)
// still uses the built-in operator and a DSL expression cannot silently
// mix in a runtime int.
template<class A, class B>
    requires ast<A> && ast<B>
constexpr add<A, B> operator+(A, B) { return {}; }

template<class A, class B>
    requires ast<A> && ast<B>
constexpr sub<A, B> operator-(A, B) { return {}; }

template<class A, class B>
    requires ast<A> && ast<B>
constexpr mul<A, B> operator*(A, B) { return {}; }

template<class A>
    requires ast<A>
constexpr neg<A> operator-(A) { return {}; }

// The type-level interpreter. constexpr (NOT consteval) so it is usable in
// BOTH worlds: in a constant context the compiler folds it away (the whole
// tree is evaluated at compile time and nothing is emitted); at runtime it
// is just a few branches on constants.
template<class E>
constexpr int eval() {
    if constexpr (requires { { E::v } -> std::convertible_to<int>; }) {
        return E::v;                                   // num leaf
    } else {
        constexpr int t = E::tag;                      // operator node
        if constexpr (t == 1) return eval<typename E::left>() + eval<typename E::right>();
        if constexpr (t == 2) return eval<typename E::left>() - eval<typename E::right>();
        if constexpr (t == 3) return eval<typename E::left>() * eval<typename E::right>();
        return -eval<typename E::left>();              // t == 4 (neg)
    }
}

// A compile-time measure of the tree (leaf == 1, node == 1 + max(children)).
template<class E>
struct depth;
template<int V>
struct depth<num<V>> : std::integral_constant<int, 1> {};
template<class L, class R>
struct depth<add<L, R>> : std::integral_constant<int, 1 + (depth<L>::value > depth<R>::value ? depth<L>::value : depth<R>::value)> {};
template<class L, class R>
struct depth<sub<L, R>> : std::integral_constant<int, 1 + (depth<L>::value > depth<R>::value ? depth<L>::value : depth<R>::value)> {};
template<class L, class R>
struct depth<mul<L, R>> : std::integral_constant<int, 1 + (depth<L>::value > depth<R>::value ? depth<L>::value : depth<R>::value)> {};
template<class L>
struct depth<neg<L>> : std::integral_constant<int, 1 + depth<L>::value> {};

// ============================================================================
// parse — recursive-descent parser for integer arithmetic.
//
//   expr   := term ( ('+'|'-') term )*        (left-associative)
//   term   := factor ( ('*'|'/') factor )*    (left-associative)
//   factor := '-' factor | '(' expr ')' | digits
//
// The implementation is `constexpr` over str_span — so it runs in constant
// evaluation AND at runtime. `parse` (below) is the `consteval` entry point
// for string literals. Errors (bad token, unbalanced paren, div-by-zero,
// trailing garbage, empty input) produce result{ok=false}; note what a
// consteval error path CANNOT do: it cannot throw to a caller that might be
// a constant expression — so the result type is the right shape.
// ============================================================================
namespace detail {

struct ctx {
    str_span s;
    std::size_t pos = 0;
};

constexpr bool is_digit(char c) { return c >= '0' && c <= '9'; }
constexpr bool is_ws(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

constexpr void skip_ws(ctx& c) {
    while (c.pos < c.s.size() && is_ws(c.s[c.pos])) ++c.pos;
}

// Grammar (classic, precedence-climbing via recursion):
//   expr   := term ( ('+'|'-') term )*       left-associative
//   term   := factor ( ('*'|'/') factor )*   left-associative
//   factor := '-' factor | '(' expr ')' | digits
//
// Each level loops ONLY over its own operators, which is what makes
// "8/2/2" == (8/2)/2 and "2+3*4" == 2+(3*4).

constexpr result<int> parse_expr(ctx& c);
constexpr result<int> parse_term(ctx& c);

constexpr result<int> parse_factor(ctx& c) {
    skip_ws(c);
    if (c.pos >= c.s.size()) return result<int>::error();
    char c0 = c.s[c.pos];
    if (c0 == '-') {                       // unary minus: factor := '-' factor
        ++c.pos;
        auto r = parse_factor(c);
        return r.ok ? result<int>(-r.value) : r;
    }
    if (c0 == '(') {
        ++c.pos;
        auto r = parse_expr(c);
        skip_ws(c);
        if (!r.ok || c.pos >= c.s.size() || c.s[c.pos] != ')')
            return result<int>::error();   // unbalanced '('
        ++c.pos;
        return r;
    }
    if (is_digit(c0)) {
        int v = 0;
        while (c.pos < c.s.size() && is_digit(c.s[c.pos]))
            v = v * 10 + (c.s[c.pos++] - '0');
        return result<int>(v);
    }
    return result<int>::error();           // any other token
}

constexpr result<int> parse_term(ctx& c) {
    auto f = parse_factor(c);
    if (!f.ok) return f;
    for (;;) {
        skip_ws(c);
        if (c.pos < c.s.size() && (c.s[c.pos] == '*' || c.s[c.pos] == '/')) {
            char op = c.s[c.pos++];
            auto r = parse_factor(c);
            if (!r.ok) return r;
            if (op == '/') {
                if (r.value == 0) return result<int>::error();  // div by zero
                f.value /= r.value;
            } else {
                f.value *= r.value;
            }
        } else {
            break;
        }
    }
    return f;
}

constexpr result<int> parse_expr(ctx& c) {
    auto f = parse_term(c);
    if (!f.ok) return f;
    for (;;) {
        skip_ws(c);
        if (c.pos < c.s.size() && (c.s[c.pos] == '+' || c.s[c.pos] == '-')) {
            char op = c.s[c.pos++];
            auto r = parse_term(c);
            if (!r.ok) return r;
            f.value = (op == '+') ? f.value + r.value : f.value - r.value;
        } else {
            break;
        }
    }
    return f;
}

// Top level: exactly one expr, nothing after.
constexpr result<int> parse_span_impl(str_span s) {
    ctx c{s};
    auto r = parse_expr(c);
    if (!r.ok) return r;
    skip_ws(c);
    if (c.pos != c.s.size()) return result<int>::error();   // trailing garbage
    return r;
}

} // namespace detail

// The "runtime-capable" entry point (constexpr: both worlds).
constexpr result<int> parse_span(str_span s) {
    return detail::parse_span_impl(s);
}

// The consteval entry point for LITERALS. This call is only legal inside a
// constant expression — which is the discipline we want from a DSL.
template<std::size_t N>
consteval result<int> parse(const char (&s)[N]) {
    return parse_span(str_span{s, N - 1});
}

// ============================================================================
// parse_rgb — a consteval finite-state machine over "#RRGGBB".
//
// States by index: 0:'#', 1-2:R, 3-4:G, 5-6:B. On failure, `bad_pos` is the
// index of the first unacceptable character (or the length if too short, or
// 7 if too long). A tiny FSM is the canonical "embedded C++" interview
// topic; making it consteval means the machine runs at compile time.
// ============================================================================
struct rgb_t {
    std::uint8_t r = 0, g = 0, b = 0;
    constexpr bool operator==(const rgb_t& o) const {
        return r == o.r && g == o.g && b == o.b;
    }
};

struct rgb_res {
    bool ok = false;
    rgb_t v{};
    int bad_pos = -1;
};

namespace detail {
constexpr int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
} // namespace detail

template<std::size_t N>
consteval rgb_res parse_rgb(const char (&s)[N]) {
    std::size_t len = N - 1;
    if (len < 7)
        return rgb_res{false, {}, static_cast<int>(len)};  // too short: first missing char
    if (s[0] != '#')
        return rgb_res{false, {}, 0};
    std::uint32_t v[3] = {0, 0, 0};
    for (std::size_t i = 1; i < 7; ++i) {
        int h = detail::hex_val(s[i]);
        if (h < 0) return rgb_res{false, {}, static_cast<int>(i)};
        // characters 1,2 -> R ; 3,4 -> G ; 5,6 -> B : component = (i-1)/2
        v[(i - 1) / 2] = (v[(i - 1) / 2] << 4) | static_cast<std::uint32_t>(h);
    }
    if (len > 7)
        return rgb_res{false, {}, 7};  // too long: trailing junk starts at 7
    return rgb_res{true, rgb_t{
        static_cast<std::uint8_t>(v[0]),
        static_cast<std::uint8_t>(v[1]),
        static_cast<std::uint8_t>(v[2])}, -1};
}

// ============================================================================
// isqrt<P> — consteval with compile-time policy dispatch.
//
// Two correct algorithms, one chosen by the template (a compile-time
// decision): Newton's method (O(log log x)) or a binary scan (O(log x)).
// The policy is NOT a runtime variable — `isqrt` is consteval, so passing a
// policy by value at runtime is a compile error. That is the point: zero
// runtime dispatch cost, no virtual table, no branch on a policy enum.
//
// (u32 note: the largest n with n*n fitting in u32 is 46340 — 46340^2 ==
// 2147395600 <= UINT32_MAX, 46341^2 does not. Both algorithms stay in range.)
// ============================================================================
enum class policy { newton, scan };

template<policy P>
consteval std::uint32_t isqrt(std::uint32_t x) {
    if constexpr (P == policy::newton) {
        if (x == 0) return 0;
        std::uint32_t r = x;
        for (;;) {
            std::uint32_t nr = (r + x / r) / 2;   // Newton step for sqrt
            if (nr >= r) break;                  // converged (monotone decrease)
            r = nr;
        }
        while (r * r > x) --r;                   // land exactly on floor
        while ((r + 1) * (r + 1) <= x) ++r;
        return r;
    } else {
        std::uint32_t lo = 0, hi = x < 46340 ? x : 46340;
        while (lo < hi) {
            std::uint32_t mid = lo + (hi - lo + 1) / 2;
            if (mid * mid <= x) lo = mid;
            else hi = mid - 1;
        }
        return lo;
    }
}

} // namespace ct

// ============================================================================
// Compile-time proofs (the "tests" that never run).
// ============================================================================
namespace {
using namespace ct;

// --- cstring ---------------------------------------------------------------
static_assert(cstring<9>{"concepts"}.size() == 8);
static_assert(cstring<9>{"concepts"}.starts_with(cstring<4>{"con"}));
static_assert(cstring<9>{"concepts"} == cstring<9>{"concepts"});
static_assert(cstring<9>{"concepts"} != cstring<10>{"concepts!"});
static_assert(make_str_span(cstring<9>{"concepts"}).size() == 8);
static_assert(make_str_span(cstring<9>{"concepts"})[3] == 'c');
static_assert(cstring<9>{"concepts"}.substr(3, 4) == make_str_span(cstring<5>{"cept"}));

// --- type-level AST: the value of the tree is in its TYPE -------------------
constexpr auto e14 = lit<2>() + lit<3>() * lit<4>();      // 2 + (3*4) == 14
constexpr auto e20 = -(lit<2>() + lit<3>()) * lit<4>();   // -(2+3) * 4 == -20
constexpr auto e5  = lit<10>() - lit<3>() - lit<2>();     // (10-3)-2 == 5

static_assert(decltype(e14)::tag == 1, "top node of 2+3*4 must be add");
static_assert(decltype(e5)::tag == 2,  "10-3-2 is left-associative: sub on top");
static_assert(eval<decltype(e14)>() == 14);
static_assert(eval<decltype(e20)>() == -20);
static_assert(eval<decltype(e5)>() == 5);
static_assert(eval<num<7>>() == 7);
static_assert(eval<neg<add<num<2>, num<3>>>>() == -5);

// Tree shape is measurable at compile time (leaf == 1, node == 1 + max child):
//        add                      depth 3
//       /   \                      (num 1, mul 2)
//     num   mul
//          /   \
//        num   num
static_assert(depth<add<num<2>, mul<num<3>, num<4>>>>::value == 3);
static_assert(depth<num<1>>::value == 1);
static_assert(depth<neg<add<num<2>, num<3>>>>::value == 3);

// The DSL operators are constrained to AST nodes: a plain int cannot
// sneak in and turn the built-in operator into a DSL node.
static_assert(!ast<int>);
static_assert(ast<num<1>>);
static_assert(ast<add<num<1>, num<2>>>);

// --- parse: a compiler that runs at compile time ----------------------------
static_assert(parse("2 + 3 * 4").ok && parse("2 + 3 * 4").value == 14);
static_assert(parse("(2+3)*4").ok && parse("(2+3)*4").value == 20);
static_assert(parse("1 - 2 - 3").ok && parse("1 - 2 - 3").value == -4);
static_assert(parse("-7").ok && parse("-7").value == -7);
static_assert(parse("  42 ").ok && parse("  42 ").value == 42);
static_assert(parse("8/2/2").ok && parse("8/2/2").value == 2);
static_assert(!parse("2 +").ok,        "dangling operator");
static_assert(!parse("2 3").ok,        "two numbers, no operator");
static_assert(!parse("").ok,          "empty input");
static_assert(!parse("(2+3").ok,      "unbalanced '('");
static_assert(!parse("2+3)").ok,      "unbalanced ')'");
static_assert(!parse("1/0").ok,       "division by zero");
static_assert(!parse("2 + x").ok,     "non-numeric token");

// --- parse_rgb: the compile-time FSM ----------------------------------------
static_assert(parse_rgb("#FF8040").ok &&
             parse_rgb("#FF8040").v == rgb_t{255, 128, 64});
static_assert(parse_rgb("#ff8040").ok &&
             parse_rgb("#ff8040").v == rgb_t{255, 128, 64});
static_assert(parse_rgb("#010203").ok &&
             parse_rgb("#010203").v == rgb_t{1, 2, 3});
static_assert(!parse_rgb("#GG0000").ok && parse_rgb("#GG0000").bad_pos == 1);
static_assert(!parse_rgb("##ff8040").ok && parse_rgb("##ff8040").bad_pos == 1);
static_assert(!parse_rgb("#ff80").ok   && parse_rgb("#ff80").bad_pos == 5);
static_assert(!parse_rgb("#ff804").ok  && parse_rgb("#ff804").bad_pos == 6);
static_assert(!parse_rgb("#ff80401").ok && parse_rgb("#ff80401").bad_pos == 7);
static_assert(!parse_rgb("x000000").ok  && parse_rgb("x000000").bad_pos == 0);

// --- isqrt: both policies agree, at compile time ----------------------------
static_assert(isqrt<policy::newton>(0u) == 0u);
static_assert(isqrt<policy::scan>(0u) == 0u);
static_assert(isqrt<policy::newton>(1u) == 1u && isqrt<policy::scan>(1u) == 1u);
static_assert(isqrt<policy::newton>(15u) == 3u && isqrt<policy::scan>(15u) == 3u);
static_assert(isqrt<policy::newton>(10000u) == 100u &&
              isqrt<policy::scan>(10000u) == 100u);
static_assert(isqrt<policy::newton>(9999u) == 99u &&
              isqrt<policy::scan>(9999u) == 99u);
// Largest u32 whose square still fits in u32: 46340^2 == 2147395600.
static_assert(isqrt<policy::newton>(2147395600u) == 46340u &&
              isqrt<policy::scan>(2147395600u) == 46340u);
} // namespace
