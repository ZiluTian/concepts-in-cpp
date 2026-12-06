// demo11 — value categories: the smallest honest probe.
//
// The chapter's claim, in one line: a value category is a property of an
// *expression*, not of a *type*, so no <type_traits> trait can ask about one.
// The only portable readers are the language's own — forwarding-reference
// deduction and decltype at the call site. This demo walks every reader in
// include/vcat/value_categories.hpp and checks each claim at run time with
// DEMO_CHECK (a real runtime check, NOT assert, so it survives Release
// builds). The header's static_asserts are the compile-time half: they ran
// in this very translation unit before main() ever started.
//
// A failing check prints the condition and exits 1.
#include "vcat/value_categories.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <type_traits>
#include <utility>

using namespace vcat;

namespace {
[[noreturn]] void check_failed(const char* c) {
    std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c);
    std::exit(1);
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)
} // namespace

int main() {
    // --- S1: of() — the four expression shapes -----------------------------
    {
        std::printf("S1: of() classifies the four shapes: a name, a literal, std::move, a call\n");
        // A named object is an lvalue; it identifies an existing object.
        DEMO_CHECK(of(seed) == category::lvalue);
        // A literal is a prvalue: it computes a fresh value.
        DEMO_CHECK(of(42) == category::rvalue);
        // std::move of a name is an xvalue: still that object, offered as a move source.
        DEMO_CHECK(of(std::move(seed)) == category::rvalue);
        // A call result is a prvalue: a fresh value materialized here.
        DEMO_CHECK(of(make_seed()) == category::rvalue);
        // The two categories are exhaustive and exclusive — a function sees one or the other.
        DEMO_CHECK(of(seed) != of(std::move(seed)));
    }

    // --- S2: is_lvalue / is_rvalue — the two halves agree ------------------
    {
        std::printf("S2: is_lvalue and is_rvalue are the two halves of the same answer\n");
        DEMO_CHECK(is_lvalue(seed) && !is_rvalue(seed));
        DEMO_CHECK(is_rvalue(std::move(seed)) && !is_lvalue(std::move(seed)));
        DEMO_CHECK(is_rvalue(make_seed()) && !is_lvalue(make_seed()));
        // The trap this chapter exists for: the rvalue half must read the
        // COLLAPSED parameter (T&&), never bare T. Bare T is the plain type
        // for an rvalue argument, so is_rvalue_reference_v<T> would answer
        // false and the assertion above would not compile. See the primer's
        // type-deduction card, step 4.
        DEMO_CHECK(is_rvalue(std::move(seed))); // <- reads T&&, not T
    }

    // --- S3: dispatch — overload resolution routes by category -------------
    {
        std::printf("S3: dispatch — T& and T&& overloads; partial ordering picks T& on lvalues\n");
        // The language's own dispatcher: two overloads, no trait involved.
        DEMO_CHECK(dispatch(seed) == category::lvalue);            // T& binds the lvalue
        DEMO_CHECK(dispatch(std::move(seed)) == category::rvalue); // T&& binds the xvalue
        DEMO_CHECK(dispatch(make_seed()) == category::rvalue);     // T&& binds the prvalue
        // Runtime subjects behave identically to compile-time ones.
        int reading = 42;
        DEMO_CHECK(dispatch(reading) == category::lvalue);
        DEMO_CHECK(dispatch(std::move(reading)) == category::rvalue);
    }

    // --- S4: proven — the consteval knob -----------------------------------
    {
        std::printf("S4: proven is consteval — compile-time subjects only; std::forward restores the category\n");
        // consteval refuses any call that is not a constant expression, so the
        // decision cannot be deferred to run time. These subjects are constexpr.
        // The results are stored in mutable locals on purpose: a const or
        // constexpr binding would make DEMO_CHECK(p == ...) a constant
        // expression, which MSVC flags as C4127. A mutable automatic is a
        // run-time read, so the check stays a genuine run-time check.
        category p_lvalue  = proven(seed);
        category p_xvalue  = proven(std::move(seed));
        category p_prvalue = proven(make_seed());
        DEMO_CHECK(p_lvalue == category::lvalue);
        DEMO_CHECK(p_xvalue == category::rvalue);
        DEMO_CHECK(p_prvalue == category::rvalue);
        // A runtime subject will not compile here — that is the point of consteval.
    }

    // --- S5: relay — perfect forwarding keeps the caller's category --------
    {
        std::printf("S5: relay hands the argument on; std::forward preserves the caller's category\n");
        // The shape of every std::forward-based wrapper in the standard library.
        DEMO_CHECK(relay(seed) == category::lvalue);
        DEMO_CHECK(relay(std::move(seed)) == category::rvalue);
        DEMO_CHECK(relay(42) == category::rvalue);
        std::string text = "hello";
        DEMO_CHECK(relay(text) == category::lvalue);
        DEMO_CHECK(relay(std::move(text)) == category::rvalue);
    }

    // --- S6: decltype at the call site — the finer split -------------------
    {
        std::printf("S6: decltype agrees; the id-expression trap needs decltype((x)), and move/ prvalue are invisible to a parameter\n");
        int reading = 42;
        // The id-expression trap: a bare name is an id-expression, so
        // decltype(reading) is the DECLARED type (int), not a reference.
        // Parenthesize to read the expression's category: decltype((reading)).
        // The comma inside is_same_v<A, B> must not reach the macro's argument
        // splitter, so the whole condition is wrapped in an extra paren pair.
        DEMO_CHECK((std::is_same_v<decltype(reading), int>));          // declared type
        DEMO_CHECK(std::is_lvalue_reference_v<decltype((reading))>); // the expression: int&
        // The two readers never disagree on the same subject:
        DEMO_CHECK((of(reading) == category::lvalue) == std::is_lvalue_reference_v<decltype((reading))>);
        DEMO_CHECK((of(std::move(reading)) == category::rvalue) == std::is_rvalue_reference_v<decltype(std::move(reading))>);
        // The finer split inside rvalues is invisible through a parameter:
        // std::move(seed) is an xvalue, make_seed() a prvalue, yet of() calls
        // both rvalue. decltype at the call site still tells them apart.
        DEMO_CHECK(of(std::move(seed)) == of(make_seed()));            // both rvalue to a function
        DEMO_CHECK(std::is_rvalue_reference_v<decltype(std::move(seed))>); // xvalue: int&&
        DEMO_CHECK((std::is_same_v<decltype(make_seed()), int>));      // prvalue: plain int
    }

    // --- S7: the compile-time boundary — static_assert sees constant expressions
    {
        std::printf("S7: edit+1 is an rvalue at run time, but static_assert cannot read a run-time value\n");
        int reading = 42;
        int& edit = reading;               // <- an alias for a run-time object.
        // At run time, of() classifies the arithmetic result (a prvalue) correctly.
        // The result is stored in a MUTABLE local so the check below is a genuine
        // run-time check: a const or constexpr binding would make the condition a
        // constant expression, which MSVC flags as C4127.
        category got = of(edit + 1);
        DEMO_CHECK(got == category::rvalue);
        // But static_assert(of(edit + 1) == category::rvalue) would NOT compile:
        // edit + 1 reads reading's value, and reading is a run-time variable, so
        // the expression is not a constant expression. std::move(x) and a bare x
        // do not read the value, so THEY can be static_asserted. See README §11.7.
    }

    std::printf("demo11: all in-demo checks passed\n");
    return 0;
}