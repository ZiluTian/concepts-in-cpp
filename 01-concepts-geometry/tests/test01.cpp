// test01 — the CTest target. Compile-time proofs live in the header (static_assert);
// this executable re-checks the *behavior* at runtime and returns non-zero on any
// failure, so `ctest` turns red if a concept or the engine is wrong.
#include "geo/geo.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <string>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}
bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }
} // namespace

// Compile-time: re-assert the constraint matrix (also proven in the header).
static_assert(geo::scalar<double> && geo::scalar<int>);
static_assert(!geo::scalar<std::string>);
static_assert(geo::vec2_like<geo::Vec2<double>> && geo::vec2_like<geo::Vec2<int>>);
static_assert(!geo::vec2_like<int>);
static_assert(geo::renderable<geo::Body>);
static_assert(geo::renderable<geo::Triangle>);
static_assert(geo::renderable<geo::Square>);
static_assert(!geo::renderable<int>);

int main() {
    using namespace geo;

    // concept-constrained math
    check(near(length(Vec2<double>{3, 4}), 5.0), "length(3,4)==5");
    check(dot(Vec2<double>{1, 2}, Vec2<double>{3, 4}) == 11.0, "dot double==11");
    check(dot(Vec2<int>{1, 2}, Vec2<int>{3, 4}) == 11, "dot int==11");
    check(near(distance(Vec2<double>{0, 0}, Vec2<double>{3, 4}), 5.0), "distance==5");

    // rotation matrix
    const auto r = rotate(Vec2<double>{1, 0}, std::numbers::pi / 2);
    check(near(r.x, 0.0) && near(r.y, 1.0), "rotate 90deg");
    check(near(length(rotate(Vec2<double>{3, 4}, 1.234)), 5.0), "rotation preserves length");

    // if-constexpr branching
    check(quantize(3.7, 1.0) == 4.0, "quantize double up");
    check(quantize(3.2, 1.0) == 3.0, "quantize double down");
    check(quantize(7, 2) == 6, "quantize int snap");

    // three-way comparison
    check(Vec2<double>{1, 2} <  Vec2<double>{1, 3}, "lexicographic <");
    check(Vec2<double>{1, 3} >  Vec2<double>{1, 2}, "lexicographic >");
    check(Vec2<int>{0, 0} == Vec2<int>{0, 0}, "lexicographic ==");

    // partial ordering (constraint ranking)
    check(damping(Vec2<double>{1, 1}) == std::string("float-damp"), "double -> floating_point");
    check(damping(Vec2<int>{1, 1}) == std::string("scalar-damp"), "int -> scalar");

    // SFINAE twin
    check(dot_sfinae(Vec2<double>{1, 1}, Vec2<double>{2, 2}) == 4.0, "dot_sfinae");

    // generic renderable dispatch
    check(describe(Triangle{}).rfind("renderable(", 0) == 0, "describe dispatch");

    // --- the engine ---------------------------------------------------------
    // world() = rotate(local, angle) + pos
    Body b;
    b.local = { {1, 0} };
    b.angle = std::numbers::pi / 2;
    b.pos = {5, 5};
    const auto w = b.world();
    check(w.size() == 1 && near(w[0].x, 5.0) && near(w[0].y, 6.0), "world = rotate+translate");

    // bounce: a body pushed past the right wall reflects and is clamped
    Body c;
    c.local = { {0, 0} };
    c.pos = {39.5, 0}; c.vel = {10, 0};
    c.step(0.1, 40.0, 20.0);           // pos.x would be 40.5 -> clamp+reflect
    check(near(c.pos.x, 40.0) && c.vel.x < 0, "bounce reflects + clamps");

    // containment over many steps
    Scene scene(40.0, 20.0, 40, 20);
    Body t; t.local = { {0, 0}, {6, 0}, {0, 6} };
    t.pos = {10, 10}; t.vel = {4, 3}; t.spin = 2.0;
    scene.add(std::move(t));
    for (int i = 0; i < 200; ++i) scene.advance(0.05);
    check(scene.all_inside(), "engine keeps everything inside");
    check(!scene.frame().empty(), "frame rasterises");

    if (failures == 0) {
        std::printf("test01: OK (all checks passed)\n");
        return EXIT_SUCCESS;
    }
    std::printf("test01: %d check(s) FAILED\n", failures);
    return EXIT_FAILURE;
}
