// demo01 — runs the geo library and prints what each C++20 concept does.
//
// NOTE: this build uses /std:c++latest in Release, where <cassert>'s assert()
// compiles out (NDEBUG). So the "in-demo checks" below are a small always-active
// checker (not assert) — they run in every configuration and make the process
// exit non-zero if the library misbehaves. The exhaustive suite lives in
// tests/test01.cpp (the CTest target).
#include "geo/geo.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>

namespace {
[[noreturn]] void check_failed(const char* cond) {
    std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", cond);
    std::exit(1);
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)
bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }
} // namespace

int main() {
    using namespace geo;

    // --- concept-constrained math ------------------------------------------
    const Vec2<double> a{3.0, 4.0};
    const Vec2<double> b{1.0, 2.0};

    std::cout << "length(a)        = " << length(a)          << "\n";
    std::cout << "dot(a,b)         = " << dot(a, b)         << "\n";
    std::cout << "distance(a,b)    = " << distance(a, b)    << "  (sqrt(8))\n";
    std::cout << "is_origin(0,0)   = " << is_origin(Vec2<double>{0, 0}) << "\n";
    std::cout << "round_component  = " << round_component(3.7)
              << " / " << round_component(2) << "  (if-constexpr branch)\n";

    // --- three-way comparison (hand-written, constexpr spaceship) ----------
    const Vec2<double> p{1, 2}, q{1, 3}, r{0, 9};
    std::cout << "p < q  = " << (p < q)   << "\n";
    std::cout << "p > r  = " << (p > r)   << "\n";
    std::cout << "p == p = " << (p == p)  << "\n";

    // --- shapes: open/closed extension via the `shape` concept --------------
    std::cout << "circle(2)   = " << describe(Circle{2.0})          << "\n";
    std::cout << "rect(2,3)   = " << describe(Rectangle{2.0, 3.0})  << "\n";

    // --- partial ordering: more-constrained overload wins ------------------
    std::cout << "process(Vec2<double>) = " << process(Vec2<double>{1, 1}) << "  (floating_point)\n";
    std::cout << "process(Vec2<int>)    = " << process(Vec2<int>{1, 1})    << "  (scalar)\n";

    // --- SFINAE twin still works (opaque errors if misused) -----------------
    std::cout << "dot_sfinae(a,b)       = " << dot_sfinae(a, b) << "\n";

    // --- in-demo checks (always active, unlike assert in Release) ----------
    DEMO_CHECK(near(length(a), 5.0));
    DEMO_CHECK(dot(a, b) == 11.0);
    DEMO_CHECK(near(distance(a, b), std::sqrt(8.0)));   // {3,4}->{1,2}: dx=2,dy=2
    DEMO_CHECK(is_origin(Vec2<double>{0, 0}));
    DEMO_CHECK(round_component(3.7) == 4.0);
    DEMO_CHECK(round_component(2) == 2);
    DEMO_CHECK(p < q && p > r);
    DEMO_CHECK(process(Vec2<double>{1, 1}) == "float-vec");
    DEMO_CHECK(process(Vec2<int>{1, 1}) == "scalar-vec");
    DEMO_CHECK(dot_sfinae(a, b) == 11.0);

    std::cout << "demo01: all in-demo checks passed\n";
    return 0;
}
