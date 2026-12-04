// demo05 — std::expected + strong types.
//
// Demonstrates: expected as an error-naming optional, from_chars parsing,
// strong (newtype) quantities/IDs as unordered_map keys, and the monadic
// combinators (map / and_then / or_else) that flatten a pipeline of
// fallible steps.
#include "strong/strong.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <unordered_map>

using namespace exs;

namespace {
[[noreturn]] void check_failed(const char* c) {
    std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c);
    std::exit(1);
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)

const char* err_name(err e) {
    switch (e) {
        case err::empty:        return "empty";
        case err::trailing:     return "trailing";
        case err::out_of_range: return "out_of_range";
        case err::not_found:    return "not_found";
    }
    return "?";
}

void show(const char* label, std::expected<UserId, err> e) {
    if (e.has_value())
        std::printf("  %-22s -> UserId{%d}\n", label, e.value().value());
    else
        std::printf("  %-22s -> error %s\n", label, err_name(e.error()));
}
} // namespace

int main() {
    // ------------------------------------------------------------------
    // S1 — strong types: the type system says "no" to unit mixing.
    // ------------------------------------------------------------------
    {
        const Meters a{3.0}, b{4.0};
        const Meters c = a + b;
        std::cout << "S1: units: 3m + 4m = " << c.value() << " m; "
                  << "(2m * 3.5) = " << (Meters{2.0} * 3.5).value() << " m; "
                  << "(10m / 4m) = " << (Meters{10.0} / Meters{4.0}) << " (unit cancels)\n";
        DEMO_CHECK(c.value() == 7.0);
        DEMO_CHECK((Meters{2.0} * 3.5).value() == 7.0);
        DEMO_CHECK(Meters{10.0} / Meters{4.0} == 2.5);
        DEMO_CHECK(Meters{1.5} < Meters{2.0});           // <=> works within a domain
        // Meters{1.0} == Seconds{1.0} is ILL-FORMED (no operator for different
        // domains) — that is the proof; you cannot write it in compilable code.
        // The hard part is compile-time:
        //   static_assert(!requires { Meters{1.0} + Seconds{1.0}; });  (in the header)
        std::cout << "  Meters + Seconds: rejected at compile time (no overload exists)\n";
    }

    // ------------------------------------------------------------------
    // S2 — from_chars -> expected: every failure mode is a named value.
    // ------------------------------------------------------------------
    {
        const std::string_view inputs[] = {"123", "", "12x", "99999999999999999999", "-42", " 12"};
        for (std::string_view sv : inputs) {
            auto e = parse_int<int>(sv);
            std::cout << "  parse_int<int>(\"" << sv << "\")";
            if (e.has_value())
                std::cout << " -> " << e.value() << "\n";
            else
                std::cout << " -> " << err_name(e.error()) << "\n";
        }
        DEMO_CHECK(parse_int<int>("123").value() == 123);
        DEMO_CHECK(!parse_int<int>("").has_value() && parse_int<int>("").error() == err::empty);
        DEMO_CHECK(parse_int<int>("12x").error() == err::trailing);
        DEMO_CHECK(parse_int<int>("99999999999999999999").error() == err::out_of_range);
        DEMO_CHECK(parse_int<int>("-42").value() == -42);
        DEMO_CHECK(parse_int<int>(" 12").error() == err::trailing); // from_chars: no ws skip
        // Unsigned rejects '-1' WITHOUT wrapping: no digits match -> trailing.
        DEMO_CHECK(parse_int<unsigned>("-1").error() == err::trailing);
        DEMO_CHECK(parse_int<unsigned>("0").value() == 0u);
    }

    // ------------------------------------------------------------------
    // S3 — strong IDs as unordered_map keys (std::hash specialization).
    // ------------------------------------------------------------------
    {
        std::unordered_map<UserId, std::string> people;
        people[UserId{7}]  = "alice";
        people[UserId{11}] = "bob";
        people[UserId{7}]  = "alice";   // same key: no new entry
        std::cout << "S3: map[UserId{7}] = " << people.find(UserId{7})->second
                  << ", size = " << people.size()
                  << " (hash(UserId{7}) == hash(UserId{7}))\n";
        DEMO_CHECK(people.size() == 2);
        DEMO_CHECK(people.find(UserId{7})->second == "alice");
        DEMO_CHECK(people.count(UserId{11}) == 1);
        DEMO_CHECK(std::hash<UserId>{}(UserId{7}) == std::hash<UserId>{}(UserId{7}));
        // UserId and OrderId are unrelated: an OrderId cannot key this map.
        //   static_assert(!std::same_as<UserId, int>);  (in the header)
    }

    // ------------------------------------------------------------------
    // S4 — the monadic pipeline: parse -> scale -> lookup, flat.
    // ------------------------------------------------------------------
    {
        // Business rule (arbitrary, for the demo): only ids divisible by 3 exist.
        auto id_to_user = [](int v) -> std::expected<UserId, err> {
            if (v % 3 != 0) return std::unexpected(err::not_found);
            return UserId{v};
        };

        // One flat chain: no nested `if (!e)` pyramid, no exceptions.
        // parse (expected<int,err>)
        //   -> map(int -> int)               same err
        //   -> and_then(int -> expected<UserId,err>)
        auto run = [&](std::string_view raw) {
            return and_then(
                map(parse_int<int>(raw), [](int v) { return v * 10; }),
                id_to_user);
        };

        std::cout << "S4: pipeline parse -> *10 -> lookup:\n";
        show("run(\"3\")", run("3"));
        show("run(\"4\")", run("4"));
        show("run(\"1x\")", run("1x"));
        show("run(\"\")", run(""));
        DEMO_CHECK(run("3").has_value() && run("3").value().value() == 30);
        DEMO_CHECK(run("4").error() == err::not_found);     // 40 not div by 3
        DEMO_CHECK(run("1x").error() == err::trailing);     // parse error survives the map
        DEMO_CHECK(run("").error() == err::empty);          // ... and the and_then

        // or_else: recover with a fallback of the SAME expected shape.
        auto run_with_default = [&](std::string_view raw) {
            return or_else(run(raw), [](err) { return std::expected<UserId, err>{UserId{0}}; });
        };
        std::cout << "  with or_else(default UserId{0}): run(\"4\") -> "
                  << run_with_default("4").value().value() << "\n";
        DEMO_CHECK(run_with_default("4").value().value() == 0);
        DEMO_CHECK(run_with_default("3").value().value() == 30);
    }

    // ------------------------------------------------------------------
    // S5 — the error is a value: in-place construction and extraction.
    // ------------------------------------------------------------------
    {
        // SUBTLE POINT (verified against cppreference / P0323R7): a
        // default-constructed expected<T, E> with T NOT void is in the VALUE
        // state — T is value-initialized (here: the empty string). It does
        // NOT start valueless; has_value() is true. (Only expected<void, E>
        // has "no value to hold", and even it defaults to the value state.)
        std::expected<std::string, err> box;
        DEMO_CHECK(box.has_value() && box.value().empty());

        // The valueless (error) state is built with std::unexpected:
        box = std::unexpected(err::not_found);
        DEMO_CHECK(!box.has_value() && box.error() == err::not_found);

        // emplace constructs a value in place, switching back:
        box.emplace(std::string("hi"));
        DEMO_CHECK(box.has_value() && box.value() == "hi");

        // The error is an ordinary VALUE: copy it out, compare it, store it.
        // (C++23 specifies a free std::unexpect for exactly this; this MSVC
        // build predates it, so error() is the same move one layer earlier.)
        std::expected<std::string, err> box2 = std::unexpected(err::out_of_range);
        const err taken = box2.error();
        DEMO_CHECK(taken == err::out_of_range);
        DEMO_CHECK(!box2.has_value());
        std::cout << "S5: default ctor = VALUE state (empty \"\", NOT valueless);\n"
                  << "  std::unexpected switches to the error state;\n"
                  << "  extracted error == " << err_name(taken) << " (the error is a value)\n";
    }

    // ------------------------------------------------------------------
    // S6 — expected vs. optional: the failure side of the type.
    // ------------------------------------------------------------------
    {
        std::expected<double, err> d{std::in_place, 2.5};
        DEMO_CHECK(*d == 2.5);                       // operator*
        DEMO_CHECK(d.value() == 2.5);
        std::cout << "S6: operator*: *d == " << *d << " (optional has no error to name)\n";

        // expected<void, E>: there is no value to hold, so the default
        // constructor IS the value state ("success") — `return {};` works.
        std::expected<void, err> done;
        DEMO_CHECK(done.has_value());
        done = std::unexpected(err::not_found);
        DEMO_CHECK(!done.has_value());
        std::cout << "  expected<void, err> defaults to the VALUE state (success)\n";

        // A valueless expected: value() throws bad_expected_access (catchable,
        // unlike a precondition crash) — and the TYPE says which error type
        // this failure could be, which optional<int> cannot express. Built
        // with std::unexpected (default construction would be the value state).
        // NOTE: bad_expected_access<E> is templated on the ERROR type E (it
        // carries the error out), so the catch is <err>, not <int>.
        std::expected<int, err> e4 = std::unexpected(err::not_found);
        bool threw = false;
        try {
            (void)e4.value();
        } catch (const std::bad_expected_access<err>&) {
            threw = true;
        }
        DEMO_CHECK(threw);
        std::cout << "  valueless expected.value() threw std::bad_expected_access (caught)\n";
    }

    std::cout << "demo05: all in-demo checks passed\n";
    return 0;
}
