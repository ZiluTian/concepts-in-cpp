// test05 — CTest target: std::expected + strong types.
#include "strong/strong.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unordered_map>

using namespace exs;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}
} // namespace

int main() {
    // --- strong types -----------------------------------------------------
    const Meters a{3.0}, b{4.0};
    check((a + b).value() == 7.0, "Meters + Meters");
    check((Meters{2.0} * 3.5).value() == 7.0, "Meters * scalar");
    check((3.5 * Meters{2.0}).value() == 7.0, "scalar * Meters");
    check(Meters{10.0} / Meters{4.0} == 2.5, "same-unit ratio -> double");
    check(Meters{1.0} - Meters{4.0} == Meters{-3.0}, "Meters - Meters");
    check(Seconds{1.0} + Seconds{2.0} == Seconds{3.0}, "Seconds in their own domain");
    check(Meters{1.5} < Meters{2.0}, "ordering within a domain");
    check(UserId{5} == UserId{5}, "UserId equality");
    check(UserId{5} != UserId{6}, "UserId inequality");

    // --- from_chars -> expected --------------------------------------------
    check(parse_int<int>("123").value() == 123, "parse 123");
    check(parse_int<int>("0").value() == 0, "parse 0");
    check(parse_int<int>("-42").value() == -42, "parse -42");
    // from_chars recognizes ONLY the minus sign (never '+'), and only for
    // signed types — so "+7" matches nothing and the '+' is reported as
    // trailing junk (cppreference: "only the minus sign is recognized").
    check(parse_int<int>("+7").error() == err::trailing, "from_chars rejects leading '+'");
    check(parse_int<int>("").error() == err::empty, "empty -> err::empty");
    check(parse_int<int>("12x").error() == err::trailing, "trailing junk");
    check(parse_int<int>("1 2").error() == err::trailing, "inner space is trailing");
    check(parse_int<int>(" 12").error() == err::trailing, "from_chars does not skip leading ws");
    check(parse_int<int>("99999999999999999999").error() == err::out_of_range, "int overflow");
    check(parse_int<long long>("99999999999999").value() == 99999999999999LL, "ll holds more");
    check(parse_int<unsigned>("-1").error() == err::trailing, "unsigned rejects '-' (no wrap)");
    check(parse_int<unsigned>("0").value() == 0u, "unsigned 0");
    check(parse_int<unsigned>("4294967295").value() == UINT32_MAX, "unsigned max");
    check(parse_int<unsigned>("4294967296").error() == err::out_of_range, "unsigned overflow");

    // --- strong IDs as map keys ---------------------------------------------
    std::unordered_map<UserId, std::string> people;
    people[UserId{7}] = "alice";
    people[UserId{11}] = "bob";
    people[UserId{7}] = "alice";
    check(people.size() == 2, "map size (dedup by UserId)");
    check(people.find(UserId{7})->second == "alice", "lookup by UserId");
    check(people.count(UserId{99}) == 0, "absent key");
    check(std::hash<UserId>{}(UserId{7}) == std::hash<UserId>{}(UserId{7}), "hash is a function");
    std::unordered_map<OrderId, int> orders;
    orders[OrderId{7}] = 1;
    check(orders.size() == 1, "OrderId keys its own map independently");

    // --- monadic pipeline ----------------------------------------------------
    auto id_to_user = [](int v) -> std::expected<UserId, err> {
        if (v % 3 != 0) return std::unexpected(err::not_found);
        return UserId{v};
    };
    auto run = [&](std::string_view raw) {
        return and_then(map(parse_int<int>(raw), [](int v) { return v * 10; }), id_to_user);
    };
    check(run("3").has_value() && run("3").value().value() == 30, "pipeline success");
    check(run("4").error() == err::not_found, "pipeline business failure");
    check(run("1x").error() == err::trailing, "parse error survives map");
    check(run("").error() == err::empty, "parse error survives map+and_then");

    auto run_default = [&](std::string_view raw) {
        return or_else(run(raw), [](err) { return std::expected<UserId, err>{UserId{0}}; });
    };
    check(run_default("4").value().value() == 0, "or_else fallback on business error");
    check(run_default("").value().value() == 0, "or_else fallback on parse error");
    check(run_default("3").value().value() == 30, "or_else passes success through");

    // map alone: error type preserved, value transformed
    auto scaled = map(parse_int<int>("5"), [](int v) { return v + 1; });
    check(scaled.value() == 6, "map transforms value");
    auto scaled_err = map(parse_int<int>("junk"), [](int v) { return v + 1; });
    check(scaled_err.error() == err::trailing, "map passes error through unchanged");

    // --- error as a value -----------------------------------------------------
    // A default-constructed expected<T, E> (T not void) is the VALUE state
    // (T value-initialized) — NOT valueless. cppreference / P0323R7.
    std::expected<std::string, err> box;
    check(box.has_value() && box.value().empty(), "default expected is the value state");
    box = std::unexpected(err::empty);
    check(!box.has_value(), "std::unexpected switches to the valueless state");
    box.emplace(std::string("hi"));
    check(box.has_value() && box.value() == "hi", "emplace value");
    box = std::unexpected(err::not_found);
    check(!box.has_value() && box.error() == err::not_found, "assignment switches to error state");

    // expected<void, E>: no value to hold, so default IS the value state.
    std::expected<void, err> done;
    check(done.has_value(), "expected<void> defaults to the value state");
    done = std::unexpected(err::not_found);
    check(!done.has_value(), "expected<void> can hold an error");

    std::expected<std::string, err> box2 = std::unexpected(err::out_of_range);
    const err taken = box2.error();
    check(taken == err::out_of_range, "the error extracts as an ordinary value");
    check(!box2.has_value(), "expected still valueless after extraction");

    // valueless value() throws the named exception — bad_expected_access<E>
    // is templated on the ERROR type E (it carries the error out).
    std::expected<int, err> e4 = std::unexpected(err::not_found);
    bool threw = false;
    try { (void)e4.value(); } catch (const std::bad_expected_access<err>&) { threw = true; }
    check(threw, "valueless value() throws bad_expected_access");

    if (failures == 0) { std::printf("test05: OK (all checks passed)\n"); return EXIT_SUCCESS; }
    std::printf("test05: %d check(s) FAILED\n", failures);
    return EXIT_FAILURE;
}
