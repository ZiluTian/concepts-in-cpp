// demo01 — runs the mini geometry ANIMATION ENGINE and prints what each C++20
// concept does along the way.
//
// NOTE: /std:c++latest in Release compiles assert() out (NDEBUG), so the
// "in-demo checks" below are an always-active checker (not assert): the process
// exits non-zero if the engine or the concept math misbehaves. The exhaustive
// suite lives in tests/test01.cpp (the CTest target).
#include "geo/geo.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>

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

    // --- concept-constrained transform math --------------------------------
    const Vec2<double> a{3.0, 4.0};
    const Vec2<double> b{1.0, 2.0};
    std::cout << "length(a)      = " << length(a)  << "\n";
    std::cout << "dot(a,b)       = " << dot(a, b)  << "\n";
    std::cout << "distance(a,b)  = " << distance(a, b) << "  (sqrt(8))\n";

    // rotation matrix (the engine spins bodies with this)
    const auto r90 = rotate(Vec2<double>{1.0, 0.0}, std::numbers::pi / 2);
    std::cout << "rotate((1,0),90deg) = (" << r90.x << ", " << r90.y << ")\n";
    DEMO_CHECK(near(r90.x, 0.0) && near(r90.y, 1.0));
    DEMO_CHECK(near(length(rotate(a, 0.7)), length(a)));   // rotation preserves length

    // if-constexpr branching
    std::cout << "quantize(3.7,1)=" << quantize(3.7, 1.0)
              << "   quantize(7,2)=" << quantize(7, 2) << "  (int snap)\n";
    DEMO_CHECK(quantize(3.7, 1.0) == 4.0);
    DEMO_CHECK(quantize(7, 2) == 6);

    // partial ordering: more-constrained overload wins
    std::cout << "damping(double)=" << damping(Vec2<double>{1, 1})
              << "   damping(int)=" << damping(Vec2<int>{1, 1}) << "\n";
    DEMO_CHECK(damping(Vec2<double>{1, 1}) == "float-damp");
    DEMO_CHECK(damping(Vec2<int>{1, 1}) == "scalar-damp");

    // SFINAE twin still works
    DEMO_CHECK(dot_sfinae(a, b) == 11.0);

    // generic renderer over the `renderable` concept
    std::cout << "describe(Triangle)=" << describe(Triangle{}) << "\n";
    DEMO_CHECK(describe(Square{}).rfind("renderable(", 0) == 0);

    // --- the ANIMATION ENGINE ----------------------------------------------
    // Physics box 40x20; raster grid 40x20.
    Scene scene(40.0, 20.0, 40, 20);

    Body tri;   // spinning triangle (local verts scaled up)
    tri.local = { {0, 0}, {6, 0}, {0, 6} };
    tri.pos = {10, 10}; tri.vel = {4, 3}; tri.spin = 2.0;
    scene.add(std::move(tri));

    Body sq;    // drifting square
    sq.local = { {0, 0}, {4, 0}, {4, 4}, {0, 4} };
    sq.pos = {30, 5}; sq.vel = {-5, 2};
    scene.add(std::move(sq));

    DEMO_CHECK(scene.count() == 2);

    // Integrate 10 fixed steps of dt=0.1 on the whole scene.
    for (int i = 0; i < 10; ++i) scene.advance(0.1);

    // Containment invariant: nothing escaped the bounds.
    DEMO_CHECK(scene.all_inside());

    // Exact kinematics on a lone free body (never touched a wall):
    // pos == pos0 + vel*t.
    Body f;
    f.local = { {0, 0} };
    f.pos = {0, 0}; f.vel = {10, 0};
    for (int i = 0; i < 10; ++i) f.step(0.1, 40.0, 20.0);
    DEMO_CHECK(near(f.pos.x, 10.0) && near(f.pos.y, 0.0));   // 10 * 0.1 * 10 = 10

    // A frame rasterises (the engine "renders").
    const std::string frame = scene.frame();
    DEMO_CHECK(!frame.empty());
    std::cout << "\nframe after 10 ticks (40x20):\n" << frame;

    std::cout << "demo01: all in-demo checks passed\n";
    return 0;
}
