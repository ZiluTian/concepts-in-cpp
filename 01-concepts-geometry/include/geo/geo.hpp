// geo.hpp — a concepts-driven geometry micro-library.
//
// Goal: illustrate C++20 concepts on a small, concrete domain (2D/3D vectors
// and shapes). Every idea below maps to a question you will actually be asked
// in a C++ interview.
//
//   1. atomic vs. composite concepts
//   2. requires-expression concepts
//   3. constrained functions (auto-constraints, `requires` clauses)
//   4. std::same_as / std::convertible_to
//   5. three-way comparison (operator<=>) + the MSVC defaulting quirk
//   6. `if constexpr` (compile-time branch) vs. concept dispatch
//   7. partial ordering of constraints (which overload wins)
//   8. SFINAE vs. concepts (why concepts win: error messages + clarity)
//   9. static_assert as compile-time proof
#pragma once

#include <concepts>
#include <type_traits>
#include <numbers>
#include <cmath>
#include <limits>
#include <string>

namespace geo {

// ===========================================================================
// 1) ATOMIC CONCEPTS — the indivisible building blocks.
// ===========================================================================

// A "scalar" is any arithmetic type we are willing to do math with.
// Composite: built from the standard library's atomic concepts.
template<class T>
concept scalar = std::floating_point<T> || std::integral<T>;

// A type is "vec2_like" if it exposes readable `x` and `y` members whose
// values convert to double. This is a requires-expression concept: the body
// is a *requirements list*. Each `{ expr } -> C` line asserts that `expr` is
// well-formed and that its type satisfies the type-constraint `C`.
template<class T>
concept vec2_like = requires(const T& v) {
    { v.x } -> std::convertible_to<double>;
    { v.y } -> std::convertible_to<double>;
};

// A "shape" is anything that reports an area and a perimeter as a double.
// Note the nested constraint on the *return type* via `-> std::convertible_to`.
template<class S>
concept shape = requires(const S& s) {
    { s.area() }       -> std::convertible_to<double>;
    { s.perimeter() }  -> std::convertible_to<double>;
};

// ===========================================================================
// 2) GEOMETRY TYPES
// ===========================================================================

template<scalar T>
struct Vec2 {
    T x{};
    T y{};
    static constexpr int dim = 2;

    // MSVC QUIRK: `auto operator<=>(const Vec2&) = default;` is AMBIGUOUS for a
    // struct with two comparable members (C2610/C2666). MSVC offers both the
    // "rewritten" (0 < (a<=>b)) and the "synthesized" ((b<=>a) < 0) forms and
    // cannot rank them. Hand-writing the lexicographic spaceship removes the
    // ambiguity. This is a real, reproducible compiler limitation worth knowing.
    constexpr auto operator<=>(const Vec2& o) const {
        if (auto c = x <=> o.x; c != 0) return c;
        return y <=> o.y;
    }
    constexpr bool operator==(const Vec2& o) const { return x == o.x && y == o.y; }
};

template<scalar T>
struct Vec3 {
    T x{};
    T y{};
    T z{};
    static constexpr int dim = 3;

    constexpr auto operator<=>(const Vec3& o) const {
        if (auto c = x <=> o.x; c != 0) return c;
        if (auto c = y <=> o.y; c != 0) return c;
        return z <=> o.z;
    }
    constexpr bool operator==(const Vec3& o) const { return x == o.x && y == o.y && z == o.z; }
};

// ---------------------------------------------------------------------------
// Shapes that satisfy the `shape` concept.
// ---------------------------------------------------------------------------
struct Circle {
    double radius{};
    double area()      const { return std::numbers::pi * radius * radius; }
    double perimeter() const { return 2 * std::numbers::pi * radius; }
};

struct Rectangle {
    double w{};
    double h{};
    double area()      const { return w * h; }
    double perimeter() const { return 2 * (w + h); }
};

// ===========================================================================
// 3) CONSTRAINED FUNCTIONS
// ===========================================================================

// Auto-constraint: `scalar T` is sugar for `template<scalar T>`. The
// constraint participates in overload resolution; a violation is a hard,
// readable error (contrast the SFINAE twin at the bottom).
template<scalar T>
constexpr double length(const Vec2<T>& v) {
    return std::sqrt(v.x * v.x + v.y * v.y);
}

// Same auto-constraint; returns T so integer dot products stay exact.
template<scalar T>
constexpr T dot(const Vec2<T>& a, const Vec2<T>& b) {
    return a.x * b.x + a.y * b.y;
}

// `requires` clause: adds a constraint *beyond* the auto-constraints. We need
// the two points to be the same type before a distance is meaningful.
template<vec2_like A, vec2_like B>
    requires std::same_as<A, B>
constexpr double distance(const A& p, const B& q) {
    double dx = static_cast<double>(p.x - q.x);
    double dy = static_cast<double>(p.y - q.y);
    return std::sqrt(dx * dx + dy * dy);
}

// Constrained on duck-typed "has x and y" types, not on Vec2 specifically.
template<vec2_like V>
constexpr bool is_origin(const V& v) {
    return v.x == 0 && v.y == 0;
}

// `if constexpr`: a compile-time branch. When this template is instantiated
// for a specific T, `std::is_integral_v<T>` is a constant expression, so the
// compiler DISCARDS the other branch entirely — it is not even instantiated.
// That is why the floating-point branch may call `std::round`, which does not
// exist for integral types: the compiler never tries to build it for an int.
// (Note: `if constexpr` does not need a `constexpr` function; it only needs a
// constant-expression condition, which template parameters provide.)
template<scalar T>
T round_component(const T& v) {
    if constexpr (std::is_integral_v<T>) {
        return v;  // already integral: nothing to round
    } else {
        return static_cast<T>(std::round(static_cast<double>(v)));  // double-only
    }
}

// A generic function constrained by the `shape` concept. Any type exposing
// area()/perimeter() works — open/closed extension.
template<shape S>
std::string describe(const S& s) {
    return "shape(area=" + std::to_string(s.area())
         + ", perimeter=" + std::to_string(s.perimeter()) + ")";
}

// ===========================================================================
// 4) PARTIAL ORDERING OF CONSTRAINTS
// ===========================================================================
// When two function templates are both viable for a call, the MORE CONSTRAINED
// one wins. `std::floating_point<T>` is a stricter constraint than
// `scalar<T>`, so a Vec2<double> resolves to the floating-point overload and a
// Vec2<int> falls through to the scalar one. This is genuine constraint
// partial ordering (both are templates), not template-vs-non-template.
template<scalar T>
std::string process(const Vec2<T>& v) {
    (void)v;
    return "scalar-vec";
}

template<std::floating_point T>
std::string process(const Vec2<T>& v) {
    (void)v;
    return "float-vec";
}

// ===========================================================================
// 5) SFINAE vs. CONCEPTS — the "why" contrast.
// ===========================================================================
// The SFINAE version below does the same job as `dot`, but with the classic
// enable_if idiom. If you call it with a non-scalar, the compiler dumps a wall
// of "substitution failure in deduced contexts" (SFINAE is opaque). The
// concepts version (`dot` above) instead says, plainly: "constraints not
// satisfied: geo::scalar<T> is false". Concepts are the modern, readable way.
template<class T, class = std::enable_if_t<std::is_arithmetic_v<T>>>
T dot_sfinae(const Vec2<T>& a, const Vec2<T>& b) {
    return a.x * b.x + a.y * b.y;
}

// ===========================================================================
// 6) COMPILE-TIME PROOF
// ===========================================================================
// These static_asserts are the "tests" that run at compile time. If any
// constraint is wrong, the build fails here — before a single line runs.
static_assert(scalar<double>);
static_assert(scalar<int>);
static_assert(scalar<float>);
static_assert(scalar<bool>);                    // bool is an integral type
static_assert(!scalar<std::string>);
static_assert(vec2_like<Vec2<double>>);
static_assert(vec2_like<Vec2<int>>);
static_assert(shape<Circle>);
static_assert(shape<Rectangle>);
static_assert(std::same_as<Vec2<double>, Vec2<double>>);
static_assert(!std::same_as<Vec2<double>, Vec2<float>>);
static_assert(std::convertible_to<int, double>);
// Three-way comparison is a compile-time-usable relation:
static_assert(Vec2<double>{1, 2} <  Vec2<double>{1, 3});
static_assert(Vec2<double>{2, 0} >  Vec2<double>{1, 9});
static_assert(Vec2<int>{0, 0} == Vec2<int>{0, 0});

} // namespace geo
