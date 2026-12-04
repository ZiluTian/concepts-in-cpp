// strong.hpp — std::expected (C++23) as the error-carrying value type, plus
// strong (newtype) quantities and IDs, and the monadic combinators the
// standard does not ship.
//
// Interview topics covered:
//  * std::expected<T, E> — the optional that names WHY: the error type is
//    part of the type. has_value()/value()/error(); a valueless state is
//    legal (unlike an optional, it can hold an error); value() on a
//    valueless expected throws std::bad_expected_access.
//  * std::from_chars — noexcept, allocation-free, returns a pointer to the
//    first bad char and a std::errc: the natural producer of an expected.
//  * strong types (newtypes) — Meters is not a double, UserId is not an
//    int: the compiler enforces the domain rule by finding NO matching
//    operator (Meters + Seconds is a compile error, not a runtime bug).
//  * monadic layer — map / and_then / or_else as free functions.
//    std::expected has no such members (the standard kept it minimal);
//    this is the "flatMap" pattern without nested if (!e) pyramids.
//
// C++ standard notes:
//  - expected is C++23 (<expected>); MSVC 14.4x ships it with /std:c++latest.
//  - The error branch is in the TYPE: expected<int, err> and
//    expected<int, other_err> are unrelated types even though the value
//    side is identical — that is the "you can't drop the error" guarantee.
#pragma once

#include <charconv>
#include <compare>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <type_traits>

namespace exs {

// ============================================================================
// strong<T, Id> — the newtype pattern.
//
// Id is an empty tag type. Two strongs with different Ids are simply
// different types, so `Meters + Seconds` has no candidate overload and
// fails to compile. The wrapped value is never exposed implicitly —
// `value()` is the explicit boundary. (An implicit conversion operator
// would silently widen Meters back to double at every call site, which
// is the exact bug strong types exist to prevent.)
// ============================================================================
template<class T, class Id>
class strong {
    T v_;

public:
    using value_type = T;

    constexpr explicit strong(T v) noexcept : v_(v) {}

    // The only way out: explicit, named, greppable.
    constexpr T value() const noexcept { return v_; }

    // Same-domain arithmetic (same type => same unit, by construction).
    friend constexpr strong operator+(strong a, strong b) noexcept { a.v_ += b.v_; return a; }
    friend constexpr strong operator-(strong a, strong b) noexcept { a.v_ -= b.v_; return a; }

    // Scalar mixing: Meters * 2.5 is still Meters.
    friend constexpr strong operator*(strong a, double s) noexcept { a.v_ *= s; return a; }
    friend constexpr strong operator*(double s, strong a) noexcept { return a * s; }

    // Same-unit ratio: the unit cancels, the result is a plain double.
    friend constexpr double operator/(strong a, strong b) noexcept { return a.v_ / b.v_; }

    // C++20 is supposed to synthesize ==/!= from a user-declared
    // operator<=>, but MSVC 14.44 does not (verified with a standalone
    // probe): hand-write ==, and != falls out of it via the standard
    // rewrite rule (a user-declared == generates a candidate !=).
    friend constexpr bool operator==(strong a, strong b) noexcept { return a.v_ == b.v_; }

    constexpr auto operator<=>(const strong& o) const noexcept { return v_ <=> o.v_; }
};

// Concrete domains (tags are distinct types => distinct strong types):
struct meter_tag;
struct second_tag;
struct user_id_tag;
struct order_id_tag;

using Meters  = strong<double, meter_tag>;
using Seconds = strong<double, second_tag>;
using UserId  = strong<int, user_id_tag>;
using OrderId = strong<int, order_id_tag>;

// Compile-time proof that the domain rules hold:
// (convertible_to is the property that matters: a strong type must NOT be
// convertible away from its domain — and MSVC errors on a requires body
// that contains a missing operator, so we prove the absence this way.)
static_assert(!std::same_as<Meters, Seconds>);
static_assert(!std::convertible_to<Meters, Seconds>);   // no cross-domain conversion
static_assert(!std::convertible_to<Meters, double>);    // no implicit escape hatch
static_assert(!std::convertible_to<UserId, int>);
// And `Meters{1.0} + Seconds{1.0}` / `UserId{1} == OrderId{1}` are ill-formed
// outright: there is simply no candidate overload (documented in the README).

// ============================================================================
// Parsing with from_chars -> expected.
//
// from_chars is the textbook producer of an expected:
//   noexcept, no allocation, and it reports failure as (pointer, errc) —
//   no exceptions to catch, no std::string round-trip. The three failure
//   modes map cleanly onto one error enum, and the error type becomes part
//   of every function signature from here on (callers CANNOT forget to
//   handle it: there is no non-expected overload).
//
// A single err enum is used for BOTH parse failures and business failures:
// in a monadic pipeline the error type travels with the value, and it is
// far simpler to unify it than to convert it at every hop.
// ============================================================================
enum class err {
    empty,        // input was empty
    trailing,     // something after the number (also: no match at all)
    out_of_range, // overflow/underflow (from_chars' result_out_of_range)
    not_found,    // business lookup failed
};

template<class Int>
    requires std::integral<Int>
std::expected<Int, err> parse_int(std::string_view sv) noexcept {
    if (sv.empty()) return std::unexpected(err::empty);
    Int v{};
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), v, 10);
    if (ec == std::errc::result_out_of_range) return std::unexpected(err::out_of_range);
    if (ptr != sv.data() + sv.size())         return std::unexpected(err::trailing);
    // NOTE (verified against cppreference + MSVC 14.44): from_chars is strict —
    // it does NOT skip leading whitespace (" 12" yields ptr == first char), and
    // it recognizes ONLY the minus sign, never '+' ("+7" matches nothing; even
    // '-' is accepted only for signed types). Both land in the trailing check.
    return v;
}

// ============================================================================
// Monadic combinators — the layer std::expected does not have.
//
// All take/return expected by value (expected is small: value-or-error,
// no heap). Each is written against the public API only (has_value,
// value(), error()) so it would work identically on a hand-rolled
// expected.
// ============================================================================

// map: f: T -> U. The error passes through UNCHANGED.
// Constructed via in_place so the returned expected's overload set never
// confuses a U that looks like a bool or an error type with the constructor
// arguments. The return type is written out (not `auto`): the two returns
// are `std::unexpected<E>` and `std::expected<U, E>`, and `auto` deduction
// needs a single consistent type (MSVC C3487).
template<class T, class E, class F>
std::expected<std::invoke_result_t<F, T>, E> map(std::expected<T, E> e, F f) {
    using U = std::invoke_result_t<F, T>;
    if (!e.has_value()) return std::unexpected(e.error());
    return std::expected<U, E>{std::in_place, std::invoke(std::move(f), std::move(e).value())};
}

// and_then: f: T -> expected<U, E2> — "flatMap": the continuation itself
// may fail, and its result is NOT nested (no expected<expected<...>>).
// Constraint: the continuation's error type must be constructible from the
// incoming one (here: identical — we use one err enum).
template<class T, class E, class F>
std::invoke_result_t<F, T> and_then(std::expected<T, E> e, F f) {
    using R = std::invoke_result_t<F, T>;
    static_assert(std::is_same_v<R, std::expected<typename R::value_type, typename R::error_type>>,
                  "and_then requires the continuation to return an expected");
    if (!e.has_value()) return std::unexpected(e.error());
    return std::invoke(std::move(f), std::move(e).value());
}

// or_else: f: E -> expected<T, E> — recover from the error with another
// expected of the SAME shape (the standard fallback pattern).
template<class T, class E, class F>
    requires std::same_as<std::invoke_result_t<F, E>, std::expected<T, E>>
std::expected<T, E> or_else(std::expected<T, E> e, F f) {
    if (e.has_value()) return std::move(e);
    return std::invoke(std::move(f), e.error());
}

} // namespace exs

// std::hash user specializations must live in the namespace of the PRIMARY
// template (std) — MSVC's C2888 rejects them when they nest inside another
// namespace (they would become exs::std::hash, not a specialization).
namespace std {
template<>
struct hash<exs::UserId> {
    std::size_t operator()(const exs::UserId& u) const noexcept {
        return std::hash<int>{}(u.value());
    }
};
template<>
struct hash<exs::OrderId> {
    std::size_t operator()(const exs::OrderId& o) const noexcept {
        return std::hash<int>{}(o.value());
    }
};
} // namespace std
