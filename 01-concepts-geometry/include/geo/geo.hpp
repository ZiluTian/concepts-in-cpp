// geo.hpp — a concepts-driven MINI GEOMETRY ANIMATION ENGINE.
//
// The domain changed from "static shapes" to a running engine: bodies carry
// local vertices plus kinematics (position / velocity / spin), the engine
// integrates them each tick, bounces them off the bounds, and rasterises an
// ASCII frame. But the *teaching* is unchanged — every C++20 concept idea is
// demonstrated on the engine's own math and shape abstraction:
//
//   1. atomic vs. composite concepts            (scalar)
//   2. requires-expression concepts             (vec2_like, renderable)
//   3. constrained functions / `requires`       (rotate, distance, damping)
//   4. std::same_as / std::convertible_to
//   5. three-way comparison + the MSVC defaulting quirk
//   6. `if constexpr` compile-time branching    (quantize)
//   7. partial ordering of constraints          (damping overloads)
//   8. SFINAE vs. concepts                      (dot_sfinae contrast)
//   9. static_assert as compile-time proof
//
// The engine is generic over any type that satisfies `renderable` (open/closed
// extension), exactly how a real renderer would be written against a concept.
#pragma once

#include <concepts>
#include <type_traits>
#include <numbers>
#include <cmath>
#include <string>
#include <vector>
#include <array>
#include <span>
#include <utility>

namespace geo {

// ===========================================================================
// 1) ATOMIC / COMPOSITE CONCEPTS
// ===========================================================================
template<class T>
concept scalar = std::floating_point<T> || std::integral<T>;

// A "vec2_like" exposes readable .x/.y convertible to double. This is a
// requires-expression concept: the body is a requirements list.
template<class T>
concept vec2_like = requires(const T& v) {
    { v.x } -> std::convertible_to<double>;
    { v.y } -> std::convertible_to<double>;
};

// ===========================================================================
// 2) THE VECTOR
// ===========================================================================
template<scalar T>
struct Vec2 {
    T x{};
    T y{};
    static constexpr int dim = 2;

    // MSVC QUIRK: `= default` spaceship is AMBIGUOUS for two comparable members
    // (C2610/C2666). Hand-write the lexicographic comparison. Real quirk.
    constexpr auto operator<=>(const Vec2& o) const {
        if (auto c = x <=> o.x; c != 0) return c;
        return y <=> o.y;
    }
    constexpr bool operator==(const Vec2& o) const { return x == o.x && y == o.y; }

    constexpr Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(T s)         const { return {x * s, y * s}; }
    friend constexpr Vec2 operator*(T s, const Vec2& v) { return {v.x * s, v.y * s}; }
};

// ===========================================================================
// 3) CONSTRAINED TRANSFORMS  (the engine's per-tick math)
// ===========================================================================
template<scalar T>
constexpr double length(const Vec2<T>& v) {
    return std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y);
}

template<scalar T>
constexpr T dot(const Vec2<T>& a, const Vec2<T>& b) {
    return a.x * b.x + a.y * b.y;
}

// `requires` beyond the auto-constraints: distance needs identical point types.
template<vec2_like A, vec2_like B>
    requires std::same_as<A, B>
constexpr double distance(const A& p, const B& q) {
    double dx = static_cast<double>(p.x) - static_cast<double>(q.x);
    double dy = static_cast<double>(p.y) - static_cast<double>(q.y);
    return std::sqrt(dx * dx + dy * dy);
}

// Rotation matrix applied to any vec2_like (not just Vec2) — the engine spins
// bodies with this. Returns Vec2<double>.
template<vec2_like V>
constexpr Vec2<double> rotate(const V& v, double rad) {
    const double c = std::cos(rad), s = std::sin(rad);
    const double dx = static_cast<double>(v.x), dy = static_cast<double>(v.y);
    return {dx * c - dy * s, dx * s + dy * c};
}

// `if constexpr`: integral types snap exactly; floating types round. The
// discarded branch is never instantiated, so std::round is only built for double.
template<scalar T>
T quantize(const T& v, T grid) {
    if constexpr (std::is_integral_v<T>) {
        return (v / grid) * grid;
    } else {
        return static_cast<T>(std::round(static_cast<double>(v) / static_cast<double>(grid))
                              * static_cast<double>(grid));
    }
}

// ===========================================================================
// 4) THE SHAPE ABSTRACTION — a concept the ENGINE is written against
// ===========================================================================
// Anything that hands back its local vertices as a span of Vec2<double> is
// renderable. Body, Triangle, Square all satisfy it; a generic consumer works
// on all of them (open/closed extension — the renderer never names a type).
template<class R>
concept renderable = requires(const R& r) {
    { r.vertices() } -> std::same_as<std::span<const Vec2<double>>>;
};

struct Triangle {
    std::array<Vec2<double>, 3> v{{ {0, 0}, {1, 0}, {0, 1} }};
    std::span<const Vec2<double>> vertices() const {
        return std::span<const Vec2<double>>(v.data(), v.size());
    }
};

struct Square {
    std::array<Vec2<double>, 4> v{{ {0, 0}, {1, 0}, {1, 1}, {0, 1} }};
    std::span<const Vec2<double>> vertices() const {
        return std::span<const Vec2<double>>(v.data(), v.size());
    }
};

// Generic consumer constrained by the concept — works on any renderable.
template<renderable R>
std::string describe(const R& r) {
    return "renderable(vertices=" + std::to_string(r.vertices().size()) + ")";
}

// ===========================================================================
// 5) PARTIAL ORDERING OF CONSTRAINTS
// ===========================================================================
// floating_point is stricter than scalar, so Vec2<double> picks the float
// overload and Vec2<int> falls through to the scalar one.
template<scalar T>
std::string damping(const Vec2<T>&) { (void)sizeof(T); return "scalar-damp"; }

template<std::floating_point T>
std::string damping(const Vec2<T>&) { (void)sizeof(T); return "float-damp"; }

// ===========================================================================
// 6) SFINAE vs. CONCEPTS — the contrast (opaque vs. readable errors)
// ===========================================================================
template<class T, class = std::enable_if_t<std::is_arithmetic_v<T>>>
T dot_sfinae(const Vec2<T>& a, const Vec2<T>& b) {
    return a.x * b.x + a.y * b.y;
}

// ===========================================================================
// 7) THE ANIMATION ENGINE
// ===========================================================================
// A body = local vertices + kinematics. step() integrates and bounces; world()
// applies the rotation matrix + translation. The engine owns many bodies and
// rasterises frames.
struct Body {
    std::vector<Vec2<double>> local;
    Vec2<double> pos{}, vel{};
    double angle{0.0};   // radians
    double spin{0.0};    // radians / second

    std::span<const Vec2<double>> vertices() const {
        return std::span<const Vec2<double>>(local.data(), local.size());
    }

    // One fixed-timestep tick: integrate, then reflect off the bounds.
    void step(double dt, double w, double h) {
        pos = pos + vel * dt;
        angle += spin * dt;
        if (pos.x < 0.0) { pos.x = 0.0; vel.x = -vel.x; }
        if (pos.x > w)   { pos.x = w;   vel.x = -vel.x; }
        if (pos.y < 0.0) { pos.y = 0.0; vel.y = -vel.y; }
        if (pos.y > h)   { pos.y = h;   vel.y = -vel.y; }
    }

    // World-space vertices: rotate each local vertex, then translate.
    std::vector<Vec2<double>> world() const {
        std::vector<Vec2<double>> out;
        out.reserve(local.size());
        for (const auto& p : local) out.push_back(rotate(p, angle) + pos);
        return out;
    }
};
static_assert(renderable<Body>);
static_assert(renderable<Triangle>);
static_assert(renderable<Square>);
static_assert(!renderable<int>);

class Scene {
    std::vector<Body> bodies_;
    double w_, h_;
    int    gw_, gh_;

public:
    Scene(double w, double h, int gw, int gh) : w_(w), h_(h), gw_(gw), gh_(gh) {}

    void add(Body b) { bodies_.push_back(std::move(b)); }
    std::size_t count() const { return bodies_.size(); }

    void advance(double dt) {
        for (auto& b : bodies_) b.step(dt, w_, h_);
    }

    // Rasterise every world vertex into an ASCII grid (a crude "renderer").
    std::string frame() const {
        std::vector<std::string> grid(gh_, std::string(gw_, ' '));
        for (const auto& b : bodies_) {
            for (const auto& v : b.world()) {
                const int cx = static_cast<int>(std::lround(v.x));
                const int cy = static_cast<int>(std::lround(v.y));
                if (cx >= 0 && cx < gw_ && cy >= 0 && cy < gh_) grid[cy][cx] = '*';
            }
        }
        std::string s;
        for (auto& row : grid) { s += row; s += '\n'; }
        return s;
    }

    // True when every world vertex stays inside the physics bounds (a culling /
    // containment invariant the demo and test both check).
    bool all_inside() const {
        for (const auto& b : bodies_)
            for (const auto& v : b.world())
                if (v.x < -1e-9 || v.x > w_ + 1e-9 || v.y < -1e-9 || v.y > h_ + 1e-9)
                    return false;
        return true;
    }
};

// ===========================================================================
// 8) COMPILE-TIME PROOFS
// ===========================================================================
static_assert(scalar<double>);
static_assert(scalar<int>);
static_assert(!scalar<std::string>);
static_assert(vec2_like<Vec2<double>>);
static_assert(vec2_like<Vec2<int>>);
static_assert(!vec2_like<int>);
static_assert(std::same_as<Vec2<double>, Vec2<double>>);
static_assert(std::convertible_to<int, double>);
static_assert(Vec2<double>{1, 2} <  Vec2<double>{1, 3});
static_assert(Vec2<double>{2, 0} >  Vec2<double>{1, 9});
static_assert(Vec2<int>{0, 0} == Vec2<int>{0, 0});

} // namespace geo
