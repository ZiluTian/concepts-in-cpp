# 01 — Concepts-driven geometry (`geo`)

A small 2D/3D vector + shapes library used to teach **C++20 concepts** on a
concrete domain. Every construct maps to a real interview question.

## Concepts illustrated

| # | Feature | Where |
|---|---------|-------|
| 1 | atomic vs. composite concepts (`scalar`) | `geo.hpp` §1 |
| 2 | requires-expression concepts (`vec2_like`, `shape`) | `geo.hpp` §1 |
| 3 | constrained functions (auto-constraints, `requires` clauses) | `geo.hpp` §3 |
| 4 | `std::same_as` / `std::convertible_to` | `geo.hpp` §1, §3 |
| 5 | three-way comparison `operator<=>` + MSVC defaulting quirk | `Vec2`/`Vec3` |
| 6 | `if constexpr` vs. concept dispatch | `round_component`, `is_origin` |
| 7 | partial ordering of constraints | `process` overloads |
| 8 | SFINAE vs. concepts (error-message contrast) | `dot_sfinae` |
| 9 | `static_assert` as compile-time proof | bottom of `geo.hpp` |

## Build & run (standalone)

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\demo01.exe
```

One-line no-CMake build:

```powershell
cmd /c "call ""C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"" >NUL && cl /nologo /std:c++latest /EHsc /W4 main.cpp /I include /Fe:demo01.exe && demo01.exe"
```

## The MSVC `operator<=>` quirk (interview talking point)

`auto operator<=>(const Vec2&) = default;` fails on MSVC with C2610/C2666 for a
struct that has two comparable members. The compiler offers both the *rewritten*
(`0 < (a<=>b)`) and *synthesized* (`(b<=>a) < 0`) comparison forms and cannot rank
them, so the call is ambiguous. Hand-writing the lexicographic spaceship
(`if (auto c = x <=> o.x; c != 0) return c; return y <=> o.y;`) removes the
ambiguity. This is a real, reproducible limitation — knowing *why* and *how* to
work around it is exactly what separates a strong candidate.
