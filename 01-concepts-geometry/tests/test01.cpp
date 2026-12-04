// test01 — the CTest target. Compile-time proofs live in the header (static_assert);
// this executable re-checks the *behavior* at runtime and returns non-zero on any
// failure, so `ctest` turns red if a concept or function is wrong.
#include "geo/geo.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}
bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }
} // namespace

// Compile-time: re-assert the constraint matrix (also proven in the header).
static_assert(geo::scalar<double> && geo::scalar<int> && geo::scalar<float>);
static_assert(geo::vec2_like<geo::Vec2<double>> && geo::vec2_like<geo::Vec2<int>>);
static_assert(geo::shape<geo::Circle> && geo::shape<geo::Rectangle>);
static_assert(!geo::vec2_like<int>);   // int has no .x/.y
static_assert(!geo::shape<int>);

int main() {
    using namespace geo;

    // concept-constrained math
    check(near(length(Vec2<double>{3, 4}), 5.0), "length(3,4)==5");
    check(dot(Vec2<double>{1, 2}, Vec2<double>{3, 4}) == 11.0, "dot==11");
    check(dot(Vec2<int>{1, 2}, Vec2<int>{3, 4}) == 11, "dot int==11");
    check(near(distance(Vec2<double>{0, 0}, Vec2<double>{3, 4}), 5.0), "distance==5");
    check(is_origin(Vec2<double>{0, 0}), "is_origin");

    // if-constexpr branching
    check(round_component(3.7) == 4.0, "round_component double");
    check(round_component(2.2) == 2.0, "round_component double down");
    check(round_component(5) == 5, "round_component int identity");

    // three-way comparison
    check(Vec2<double>{1, 2} <  Vec2<double>{1, 3}, "lexicographic <");
    check(Vec2<double>{1, 3} >  Vec2<double>{1, 2}, "lexicographic >");
    check(Vec2<double>{1, 2} <= Vec2<double>{1, 2}, "lexicographic <=");
    check(Vec2<double>{1, 3} >= Vec2<double>{1, 2}, "lexicographic >=");
    check(Vec2<double>{1, 2} != Vec2<double>{1, 3}, "lexicographic !=");

    // shapes
    check(near(Circle{1.0}.area(), 3.14159265358979), "circle area");
    check(near(Rectangle{2.0, 3.0}.area(), 6.0), "rect area");
    check(near(Rectangle{2.0, 3.0}.perimeter(), 10.0), "rect perimeter");

    // generic shape dispatch
    check(describe(Circle{1.0}).find("shape(") == 0, "describe dispatch");

    // partial ordering (constraint ranking)
    check(process(Vec2<double>{1, 1}) == std::string("float-vec"), "double -> floating_point");
    check(process(Vec2<int>{1, 1}) == std::string("scalar-vec"), "int -> scalar");

    // SFINAE twin
    check(dot_sfinae(Vec2<double>{1, 1}, Vec2<double>{2, 2}) == 4.0, "dot_sfinae");

    if (failures == 0) {
        std::printf("test01: OK (all checks passed)\n");
        return EXIT_SUCCESS;
    }
    std::printf("test01: %d check(s) FAILED\n", failures);
    return EXIT_FAILURE;
}
