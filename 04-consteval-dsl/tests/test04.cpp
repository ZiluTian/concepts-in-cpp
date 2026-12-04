// test04 — CTest target for the consteval DSL.
// The header's static_asserts already prove the compile-time facts; this
// test re-checks them through runtime-visible constants (and the
// runtime-capable parse_span) so CTest has something to run.
#include "cdsl/constdsl.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

using namespace ct;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}
} // namespace

int main() {
    // --- cstring ----------------------------------------------------------
    static constexpr cstring<9> word{"concepts"};
    check(word.size() == 8, "cstring size");
    check(word[3] == 'c', "cstring index");
    check(word.starts_with(cstring<4>{"con"}), "cstring starts_with");
    check(word == cstring<9>{"concepts"}, "cstring equality");
    check(word != cstring<10>{"concepts!"}, "cstring inequality");
    check(word.substr(3, 4) == make_str_span(cstring<5>{"cept"}), "cstring substr");

    // --- type-level AST -----------------------------------------------------
    auto a14 = lit<2>() + lit<3>() * lit<4>();
    auto a20 = -(lit<2>() + lit<3>()) * lit<4>();
    auto a5  = lit<10>() - lit<3>() - lit<2>();
    check(eval<decltype(a14)>() == 14, "AST 2+3*4 == 14");
    check(eval<decltype(a20)>() == -20, "AST -(2+3)*4 == -20");
    check(eval<decltype(a5)>() == 5, "AST 10-3-2 == 5 (left-assoc)");
    check(eval<num<7>>() == 7, "AST leaf");
    check(eval<neg<add<num<2>, num<3>>>>() == -5, "AST neg of add");
    check(decltype(a14)::tag == 1, "AST top node is add");
    check(depth<decltype(a14)>::value == 3, "AST depth of 2+3*4 is 3");
    check(!ast<int>, "plain int is not an AST node");
    check(ast<num<1>>, "num is an AST node");

    // --- parser (compile-time constants + runtime path) --------------------
    constexpr std::array<int, 5> baked = {
        parse("1+2*3").value, parse("(1+2)*3").value, parse("10-3-2").value,
        parse("-1-2").value, parse("8/2/2").value,
    };
    check(baked[0] == 7 && baked[1] == 9 && baked[2] == 5 && baked[3] == -3 && baked[4] == 2,
          "compile-time parse values");
    const std::string_view inputs[] = {"1+2*3", "(1+2)*3", "10-3-2", "-1-2", "8/2/2"};
    for (int i = 0; i < 5; ++i)
        check(parse_span(str_span{inputs[i].data(), inputs[i].size()}) ==
              result<int>(baked[i]), "runtime parse matches compile-time");
    check(!parse_span(str_span{"1/0", 3}).ok, "div by zero rejected");
    check(!parse_span(str_span{"2 +", 3}).ok, "dangling operator rejected");
    check(!parse_span(str_span{"(2+3", 4}).ok, "unbalanced paren rejected");
    check(!parse_span(str_span{"2+3)", 4}).ok, "extra paren rejected");
    check(!parse_span(str_span{"", 0}).ok, "empty input rejected");
    check(!parse_span(str_span{"2 3", 3}).ok, "missing operator rejected");
    check(!parse_span(str_span{"2 + x", 5}).ok, "non-numeric token rejected");
    check(parse_span(str_span{"  42 ", 5}).ok && parse_span(str_span{"  42 ", 5}).value == 42,
          "whitespace tolerated");

    // --- rgb FSM ------------------------------------------------------------
    static constexpr rgb_res g = parse_rgb("#FF8040");
    check(g.ok && g.v.r == 255 && g.v.g == 128 && g.v.b == 64, "rgb #FF8040");
    check(parse_rgb("#ff8040").ok && parse_rgb("#ff8040").v == g.v, "rgb lowercase == uppercase");
    check(parse_rgb("#010203").ok && parse_rgb("#010203").v == rgb_t{1, 2, 3}, "rgb #010203");
    check(!parse_rgb("#GG0000").ok && parse_rgb("#GG0000").bad_pos == 1, "rgb bad digit pos 1");
    check(!parse_rgb("##ff8040").ok && parse_rgb("##ff8040").bad_pos == 1, "rgb bad second char");
    check(!parse_rgb("#ff80").ok && parse_rgb("#ff80").bad_pos == 5, "rgb too short");
    check(!parse_rgb("#ff804").ok && parse_rgb("#ff804").bad_pos == 6, "rgb too short (6)");
    check(!parse_rgb("#ff80401").ok && parse_rgb("#ff80401").bad_pos == 7, "rgb too long");
    check(!parse_rgb("x000000").ok && parse_rgb("x000000").bad_pos == 0, "rgb missing #");

    // --- isqrt policy dispatch ----------------------------------------------
    check(isqrt<policy::newton>(0u) == 0u && isqrt<policy::scan>(0u) == 0u, "isqrt 0");
    check(isqrt<policy::newton>(1u) == 1u && isqrt<policy::scan>(1u) == 1u, "isqrt 1");
    check(isqrt<policy::newton>(2u) == 1u && isqrt<policy::scan>(2u) == 1u, "isqrt 2");
    check(isqrt<policy::newton>(15u) == 3u && isqrt<policy::scan>(15u) == 3u, "isqrt 15");
    check(isqrt<policy::newton>(10000u) == 100u && isqrt<policy::scan>(10000u) == 100u,
          "isqrt 10000");
    check(isqrt<policy::newton>(9999u) == 99u && isqrt<policy::scan>(9999u) == 99u, "isqrt 9999");
    check(isqrt<policy::newton>(2147395600u) == 46340u &&
          isqrt<policy::scan>(2147395600u) == 46340u, "isqrt largest u32 square");

    if (failures == 0) { std::printf("test04: OK (all checks passed)\n"); return EXIT_SUCCESS; }
    std::printf("test04: %d check(s) FAILED\n", failures);
    return EXIT_FAILURE;
}
