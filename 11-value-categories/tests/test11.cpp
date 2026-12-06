// test11 — CTest target: value categories, the smallest honest probe.
// Re-checks every claim the demo makes (plus the edges the demo skips), with
// a plain check() counter; prints "test11: OK (all checks passed)" or lists
// failures and exits non-zero.
//
// The compile-time half of the proof lives in the header's static_asserts,
// which ran in this translation unit before main(). What is left here is the
// run-time half and the edges: string literals, arrays, function designators,
// member calls, lambdas, and the agreement of all five readers.
#include "vcat/value_categories.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <type_traits>
#include <utility>

using namespace vcat;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}

// The five readers must agree on every subject. The macro re-evaluates the
// subject at the original call site for each reader (dispatch does overload
// resolution on the expression, so it must see the raw argument, never a copy
// bound to a local). Every subject below is pure, so re-evaluation is safe.
#define CHECK_AGREES(expr, what)                                                     \
    do {                                                                             \
        const category c_ = of(expr);                                                \
        check(dispatch(expr) == c_, what ": dispatch agrees");                       \
        check(relay(expr) == c_, what ": relay agrees");                             \
        check(is_lvalue(expr) == (c_ == category::lvalue), what ": is_lvalue agrees"); \
        check(is_rvalue(expr) == (c_ == category::rvalue), what ": is_rvalue agrees"); \
    } while (0)
} // namespace

int main() {
    // --- S1: of() — the four expression shapes -----------------------------
    {
        check(of(seed) == category::lvalue, "a named object is an lvalue");
        check(of(42) == category::rvalue, "a literal is a prvalue");
        check(of(std::move(seed)) == category::rvalue, "std::move of a name is an xvalue");
        check(of(make_seed()) == category::rvalue, "a call result is a prvalue");
        check(of(seed) != of(std::move(seed)), "the two categories are distinct");
    }

    // --- S2: is_lvalue / is_rvalue agree -----------------------------------
    {
        check(is_lvalue(seed) && !is_rvalue(seed), "is_lvalue/is_rvalue split lvalues");
        check(is_rvalue(std::move(seed)) && !is_lvalue(std::move(seed)), "is_lvalue/is_rvalue split xvalues");
        check(is_rvalue(make_seed()) && !is_lvalue(make_seed()), "is_lvalue/is_rvalue split prvalues");
    }

    // --- S3: dispatch — overload resolution routes by category -------------
    {
        check(dispatch(seed) == category::lvalue, "dispatch: T& binds the lvalue");
        check(dispatch(std::move(seed)) == category::rvalue, "dispatch: T&& binds the xvalue");
        check(dispatch(make_seed()) == category::rvalue, "dispatch: T&& binds the prvalue");
        int reading = 42;
        check(dispatch(reading) == category::lvalue, "dispatch: runtime lvalue");
        check(dispatch(std::move(reading)) == category::rvalue, "dispatch: runtime xvalue");
    }

    // --- S4: proven — the consteval knob (compile-time subjects only) ------
    {
        check(proven(seed) == category::lvalue, "proven: consteval lvalue");
        check(proven(std::move(seed)) == category::rvalue, "proven: consteval xvalue");
        check(proven(make_seed()) == category::rvalue, "proven: consteval prvalue");
    }

    // --- S5: relay — perfect forwarding keeps the caller's category --------
    {
        check(relay(seed) == category::lvalue, "relay: lvalue preserved");
        check(relay(std::move(seed)) == category::rvalue, "relay: xvalue preserved");
        check(relay(42) == category::rvalue, "relay: prvalue preserved");
        std::string text = "hello";
        check(relay(text) == category::lvalue, "relay: runtime lvalue preserved");
        check(relay(std::move(text)) == category::rvalue, "relay: runtime xvalue preserved");
    }

    // --- S6: decltype at the call site ------------------------------------
    {
        int reading = 42;
        // The id-expression trap: a bare name is an id-expression, so
        // decltype(reading) is the DECLARED type (int), not a reference.
        check(std::is_same_v<decltype(reading), int>, "decltype(reading) is the declared type");
        check(std::is_lvalue_reference_v<decltype((reading))>, "decltype((reading)) is a reference");
        // The two readers never disagree on the same subject:
        check((of(reading) == category::lvalue) == std::is_lvalue_reference_v<decltype((reading))>,
              "of and decltype agree on an lvalue");
        check((of(std::move(reading)) == category::rvalue) == std::is_rvalue_reference_v<decltype(std::move(reading))>,
              "of and decltype agree on an xvalue");
        // The finer split inside rvalues is invisible through a parameter...
        check(of(std::move(seed)) == of(make_seed()), "xvalue and prvalue are both rvalue to a function");
        // ...but decltype at the call site still tells them apart.
        check(std::is_rvalue_reference_v<decltype(std::move(seed))>, "xvalue: decltype is a reference");
        check(std::is_same_v<decltype(make_seed()), int>, "prvalue: decltype is a plain type");
    }

    // --- Edges the demo skips ---------------------------------------------
    {
        // A string literal is an lvalue (it names an array object).
        check(of("hello") == category::lvalue, "string literal is an lvalue");
        // An array is an lvalue.
        int arr[3] = {1, 2, 3};
        check(of(arr) == category::lvalue, "array is an lvalue");
        // A function designator binds as a reference-to-function: an lvalue.
        check(of(make_seed) == category::lvalue, "function designator is an lvalue");
        // A pointer is an lvalue.
        int reading = 42;
        int* p = &reading;
        check(of(p) == category::lvalue, "pointer is an lvalue");
        // An arithmetic result on a runtime object is a prvalue. This can only be
        // checked at run time: static_assert(of(edit + 1) == ...) would not compile,
        // because edit + 1 reads a run-time value. See the README §11.7.
        int& edit = reading;
        check(of(edit + 1) == category::rvalue, "arithmetic result is a prvalue");
        check(is_rvalue(edit + 1), "is_rvalue agrees on an arithmetic result");
        // A member call returns a prvalue.
        std::string s = "x";
        check(of(s.c_str()) == category::rvalue, "member call is a prvalue");
        // A lambda object is an lvalue; calling it yields a prvalue.
        auto f = [] { return 1; };
        check(of(f) == category::lvalue, "lambda object is an lvalue");
        check(of(f()) == category::rvalue, "lambda call is a prvalue");
    }

    // --- The five readers agree on a battery of subjects ------------------
    {
        int reading = 42;
        const int frozen = 7;
        std::string text = "hello";
        CHECK_AGREES(seed, "seed");
        CHECK_AGREES(42, "literal");
        CHECK_AGREES(std::move(seed), "std::move(seed)");
        CHECK_AGREES(make_seed(), "make_seed()");
        CHECK_AGREES(reading, "reading");
        CHECK_AGREES(std::move(reading), "std::move(reading)");
        CHECK_AGREES(frozen, "frozen (const lvalue)");
        CHECK_AGREES(text, "text");
        CHECK_AGREES(std::move(text), "std::move(text)");
        CHECK_AGREES("hello", "string literal");
        CHECK_AGREES(make_seed, "function designator");
    }

    if (failures != 0) {
        std::printf("test11: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("test11: OK (all checks passed)\n");
    return 0;
}