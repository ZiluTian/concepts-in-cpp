// demo04 — a consteval DSL: a compiler that runs at compile time.
//
// Demonstrates: consteval vs constexpr, a compile-time string (cstring),
// a type-level expression AST (the expression IS its type), a consteval
// recursive-descent parser, a consteval FSM (#RRGGBB), and consteval
// policy dispatch (integer sqrt). Every "computed" value shown below was
// produced by the compiler, not by the CPU.
#include "cdsl/constdsl.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

using namespace ct;

namespace {
[[noreturn]] void check_failed(const char* c) {
    std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c);
    std::exit(1);
}
// The check is a FUNCTION CALL, not `if (!(cond))`: several conditions in
// this demo are constant expressions (the values were computed at compile
// time), and an `if` on a constant condition triggers C4127 at /W4.
bool demo_check(bool ok, const char* c) {
    if (!ok) check_failed(c);
    return ok;
}
#define DEMO_CHECK(cond) static_cast<void>(demo_check(static_cast<bool>(cond), #cond))
} // namespace

int main() {
    // ------------------------------------------------------------------
    // S1 — cstring: a string that only exists at compile time.
    // (consteval ctor => it can live only in constant storage.)
    // ------------------------------------------------------------------
    static constexpr cstring<9> word{"concepts"};
    std::cout << "S1: cstring \"";
    for (char ch : word) std::cout << ch;
    std::cout << "\"  size=" << word.size()
              << "  starts_with(\"con\")=" << (word.starts_with(cstring<4>{"con"}) ? "y" : "n")
              << "  substr(3,4)=\"" << word.substr(3, 4).data() << "\"\n";
    DEMO_CHECK(word.size() == 8);
    DEMO_CHECK(word[3] == 'c');
    DEMO_CHECK(word.starts_with(cstring<4>{"con"}));
    DEMO_CHECK(word == cstring<9>{"concepts"});
    DEMO_CHECK(word.substr(3, 4) == make_str_span(cstring<5>{"cept"}));

    // ------------------------------------------------------------------
    // S2 — the type-level AST: the expression's value is in its TYPE.
    //   lit<2>() + lit<3>() * lit<4>()  has the type
    //   add<num<2>, mul<num<3>, num<4>>>
    // ------------------------------------------------------------------
    auto a14 = lit<2>() + lit<3>() * lit<4>();      // 2 + (3*4)  == 14
    auto a20 = -(lit<2>() + lit<3>()) * lit<4>();   // -(2+3) * 4 == -20
    auto a5  = lit<10>() - lit<3>() - lit<2>();     // (10-3)-2   == 5
    int v14 = eval<decltype(a14)>();
    int v20 = eval<decltype(a20)>();
    int v5  = eval<decltype(a5)>();
    std::cout << "S2: AST: 2+3*4 == " << v14
              << " (top tag=" << decltype(a14)::tag << ", depth=" << depth<decltype(a14)>::value << ")"
              << "; -(2+3)*4 == " << v20
              << "; 10-3-2 == " << v5 << " (left-associative)\n";
    DEMO_CHECK(v14 == 14);
    DEMO_CHECK(v20 == -20);
    DEMO_CHECK(v5 == 5);
    DEMO_CHECK(eval<num<7>>() == 7);
    DEMO_CHECK(depth<decltype(a14)>::value == 3);
    DEMO_CHECK(!ast<int>);                          // plain int is not a DSL node
    DEMO_CHECK(ast<num<1>> && ast<decltype(a14)>);

    // ------------------------------------------------------------------
    // S3 — the consteval parser: the values below were computed by the
    // COMPILER. The same parse_span() also runs at runtime on the same
    // strings (one implementation, both worlds).
    // ------------------------------------------------------------------
    constexpr std::array<int, 5> baked = {
        parse("1+2*3").value,     // 1 + (2*3)   == 7
        parse("(1+2)*3").value,   // 9
        parse("10-3-2").value,    // (10-3)-2    == 5
        parse("-1-2").value,      // -1 then -2  == -3
        parse("8/2/2").value,     // (8/2)/2     == 2
    };
    const char* runtime_inputs[] = {"1+2*3", "(1+2)*3", "10-3-2", "-1-2", "8/2/2"};
    bool all_match = true;
    for (int i = 0; i < 5; ++i) {
        auto r = parse_span(str_span{runtime_inputs[i], std::strlen(runtime_inputs[i])});
        all_match = all_match && (r.ok && r.value == baked[i]);
        std::cout << "  rt " << runtime_inputs[i] << " -> " << (r.ok ? std::to_string(r.value) : std::string("<error>"))
                  << "   (compile-time: " << baked[i] << ")\n";
    }
    std::cout << "S3: parser: compile-time values == runtime values: " << (all_match ? "yes" : "NO") << "\n";
    DEMO_CHECK(all_match);
    DEMO_CHECK(!parse_span(str_span{"1/0", 3}).ok);        // div by zero (runtime)
    DEMO_CHECK(!parse_span(str_span{"2 +", 3}).ok);        // dangling op
    DEMO_CHECK(!parse_span(str_span{"(2+3", 4}).ok);       // unbalanced paren

    // ------------------------------------------------------------------
    // S4 — the consteval FSM: validate + decode "#RRGGBB", with the
    // failing position reported at compile time.
    // ------------------------------------------------------------------
    static constexpr rgb_res good = parse_rgb("#FF8040");
    static constexpr rgb_res low  = parse_rgb("#010203");
    std::cout << "S4: rgb(\"#FF8040\") = "
              << +good.v.r << ", " << +good.v.g << ", " << +good.v.b
              << "; rgb(\"#010203\") = "
              << +low.v.r << ", " << +low.v.g << ", " << +low.v.b << "\n";
    DEMO_CHECK(good.ok && good.v.r == 255 && good.v.g == 128 && good.v.b == 64);
    DEMO_CHECK(low.ok && low.v.r == 1 && low.v.g == 2 && low.v.b == 3);
    std::cout << "  \"#GG0040\"-class errors: \"#GG0000\" bad_pos="
              << parse_rgb("#GG0000").bad_pos
              << ", \"##ff8040\" bad_pos=" << parse_rgb("##ff8040").bad_pos
              << ", \"#ff80\" bad_pos=" << parse_rgb("#ff80").bad_pos
              << ", \"#ff80401\" bad_pos=" << parse_rgb("#ff80401").bad_pos
              << ", \"x000000\" bad_pos=" << parse_rgb("x000000").bad_pos << "\n";
    DEMO_CHECK(!parse_rgb("#GG0000").ok && parse_rgb("#GG0000").bad_pos == 1);
    DEMO_CHECK(!parse_rgb("##ff8040").ok && parse_rgb("##ff8040").bad_pos == 1);
    DEMO_CHECK(!parse_rgb("#ff80").ok && parse_rgb("#ff80").bad_pos == 5);
    DEMO_CHECK(!parse_rgb("#ff80401").ok && parse_rgb("#ff80401").bad_pos == 7);
    DEMO_CHECK(!parse_rgb("x000000").ok && parse_rgb("x000000").bad_pos == 0);

    // ------------------------------------------------------------------
    // S5 — consteval policy dispatch: two algorithms, one chosen at
    // compile time (the policy is a template, not a runtime branch).
    // ------------------------------------------------------------------
    static constexpr std::uint32_t n100 = isqrt<policy::newton>(10000u);
    static constexpr std::uint32_t s100 = isqrt<policy::scan>(10000u);
    static constexpr std::uint32_t nmax = isqrt<policy::newton>(2147395600u);
    std::cout << "S5: isqrt: newton(10000)=" << n100 << ", scan(10000)=" << s100
              << " agree=" << (n100 == s100 ? "y" : "n")
              << "; newton(2147395600)=" << nmax << " (46340^2 fits u32, 46341^2 does not)\n";
    DEMO_CHECK(n100 == 100 && s100 == 100);
    DEMO_CHECK(isqrt<policy::newton>(9999u) == 99u && isqrt<policy::scan>(9999u) == 99u);
    DEMO_CHECK(isqrt<policy::newton>(15u) == 3u && isqrt<policy::scan>(15u) == 3u);
    DEMO_CHECK(nmax == 46340u && isqrt<policy::scan>(2147395600u) == 46340u);

    // ------------------------------------------------------------------
    // S6 — the same parser at runtime scale: 100k parses of the same
    // expression, values all equal to the compile-time constant.
    // ------------------------------------------------------------------
    {
        const char* in = "2 + 3 * 4";
        constexpr std::size_t in_len = 9;   // len("2 + 3 * 4")
        auto t0 = std::chrono::steady_clock::now();
        int bad = 0;
        for (int i = 0; i < 100000; ++i) {
            auto r = parse_span(str_span{in, in_len});
            if (!(r.ok && r.value == 14)) ++bad;
        }
        auto t1 = std::chrono::steady_clock::now();
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
        std::cout << "S6: 100000 runtime parses of \"2 + 3 * 4\": "
                  << bad << " mismatches, " << ms << "ms (compile-time answer: 14)\n";
        DEMO_CHECK(bad == 0);
    }

    std::cout << "demo04: all in-demo checks passed\n";
    return 0;
}
