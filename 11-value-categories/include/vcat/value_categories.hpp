// concepts-in-cpp — chapter 11: value categories, the smallest honest probe.
//
// The standard library has no expression-level value-category query: every
// trait in <type_traits> asks about a *type*, and a value category is a
// property of an *expression*. The only portable readers are the language's
// own: forwarding-reference deduction (the function templates below) and
// decltype at the call site. This header is that reader. Its static_asserts
// are the verification: the compiler checks every claim below in every
// translation unit that includes it — the demo, the test, and any fence in
// the README.
#ifndef VCAT_VALUE_CATEGORIES_HPP
#define VCAT_VALUE_CATEGORIES_HPP

#include <type_traits>
#include <utility>

namespace vcat {

// The two categories a function can see. The finer split inside rvalues
// (xvalue vs prvalue) is invisible through a parameter: both deduce T to
// the plain type, so no function can tell them apart. Read that split with
// decltype at the call site instead (README section 11.4).
enum class category { lvalue, rvalue };

// The function. T&& is a forwarding reference: an lvalue argument deduces
// T as T1&, an rvalue argument deduces T as T1. The trait reads the category
// back off the deduced type. This is the answer to "is this expression an
// lvalue or an rvalue?", portable and constexpr.
template<class T>
constexpr category of(T&&) {
    return std::is_lvalue_reference_v<T> ? category::lvalue : category::rvalue;
}

// Thin wrappers for the two halves of the answer.
template<class T>
constexpr bool is_lvalue(T&&) {
    return std::is_lvalue_reference_v<T>;
}

template<class T>
constexpr bool is_rvalue(T&&) {
    return std::is_rvalue_reference_v<T&&>;  // <- the collapsed parameter type, not T
}

// The language's own dispatcher: overload resolution routes by category.
// T& binds only lvalues; T&& binds everything, and on an lvalue loses to T&
// by partial ordering of the function templates. Both must be constexpr so
// the result can be checked with static_assert.
template<class T> constexpr category dispatch(T&) { return category::lvalue; }
template<class T> constexpr category dispatch(T&&) { return category::rvalue; }

// The strict knob: consteval refuses any call that is not a constant
// expression, so the decision cannot be deferred to run time. std::forward
// restores the argument's original category inside the function.
template<class T>
consteval category proven(T&& x) {
    return of(std::forward<T>(x));
}

// Perfect forwarding in action: relay hands its argument on to another
// function, restoring the argument's original value category with
// std::forward. This is the shape of every std::forward-based wrapper in
// the standard library — the category of the caller survives the hop.
template<class T>
constexpr category relay(T&& x) {
    return of(std::forward<T>(x));
}

// Named objects are lvalues in a constant expression; a literal is a prvalue;
// std::move of a named object is an xvalue. These are the subjects the
// static_asserts below classify. seed is constexpr, hence const int — still
// an lvalue, which is the point: constness is orthogonal to value category.
inline constexpr int seed = 42;

constexpr int make_seed() { return 42; }  // <- the chapter's own function; not a standard-library name.

// --- static verification --------------------------------------------------
// The compiler checks every claim below in every translation unit. There is
// no run-time switch that can turn them off: a violated claim is a build
// error, not a failing test.
static_assert(of(seed) == category::lvalue, "an lvalue argument classifies as lvalue");
static_assert(of(42) == category::rvalue, "a prvalue argument classifies as rvalue");
static_assert(of(std::move(seed)) == category::rvalue, "an xvalue argument classifies as rvalue");
static_assert(of(make_seed()) == category::rvalue, "a function call's prvalue classifies as rvalue");
static_assert(is_lvalue(seed) && !is_rvalue(seed), "is_lvalue agrees with is_rvalue on lvalues");
static_assert(is_rvalue(std::move(seed)) && !is_lvalue(std::move(seed)), "is_rvalue agrees with is_lvalue on rvalues");
static_assert(dispatch(seed) == category::lvalue, "the T& overload wins on an lvalue");
static_assert(dispatch(std::move(seed)) == category::rvalue, "the T&& overload wins on an rvalue");
static_assert(proven(seed) == category::lvalue, "the consteval knob classifies lvalues at compile time");
static_assert(proven(std::move(seed)) == category::rvalue, "the consteval knob classifies rvalues at compile time");
static_assert(relay(seed) == category::lvalue, "forwarding an lvalue keeps it an lvalue");
static_assert(relay(std::move(seed)) == category::rvalue, "forwarding an rvalue keeps it an rvalue");
static_assert(relay(42) == category::rvalue, "forwarding a prvalue keeps it an rvalue");

// --- static verification, part 2: decltype agrees -------------------------
// The language's own reader agrees with the function on every case. Gotcha:
// a bare name is an id-expression, so decltype(seed) is the *declared* type
// (const int here), not a reference. To read the value category of the
// expression `seed`, parenthesize it: decltype((seed)) is const int&.
// std::move(seed) and make_seed() are expressions already, so one set of
// parens reads them correctly.
static_assert(std::is_lvalue_reference_v<decltype((seed))>,   "decltype((seed)) is a reference");
static_assert(std::is_rvalue_reference_v<decltype(std::move(seed))>, "std::move(seed) is an xvalue");
static_assert(std::is_same_v<decltype(make_seed()), int>,      "a call yields a prvalue: plain int");
// The two readers never disagree:
static_assert((of(seed) == category::lvalue) == std::is_lvalue_reference_v<decltype((seed))>);
static_assert((of(std::move(seed)) == category::rvalue) == std::is_rvalue_reference_v<decltype(std::move(seed))>);

} // namespace vcat

#endif // VCAT_VALUE_CATEGORIES_HPP