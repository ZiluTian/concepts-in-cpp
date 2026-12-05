# Chapter 01 — Concepts, one at a time (`concepts-geometry`)

> 🎯 **The one sentence:** a concept is a *named compile-time contract* on a template
> parameter — and this chapter builds a tiny **geometry animation engine** whose entire
> API is written against those contracts. Read §1.1–§1.8 to learn the vocabulary, §1.9
> to see it hold a real engine together, §1.11 to test yourself.

**How to read this chapter:** each section is bite-sized — a plain-English explanation,
a small snippet taken verbatim from the library, and a **Check:** question with the
answer right after it. Don't scroll past a Check without answering it in your head.
Every snippet below is a **complete program**: it compiles as shown (each fence starts
with the compile line), the chapter's own lines are verbatim from `include/geo/geo.hpp`,
and the includes, imports, wrappers, and `main()` added to make a fence stand alone are
marked as such with their provenance (standard library vs. this chapter's header).

---

## 1.1 The problem concepts solve

Before C++20, "constrain a template" meant writing `std::enable_if_t<...>` inside a
template parameter — and when a user violated the constraint, the compiler answered with
a wall of substitution failures. A **concept** is a named predicate over types: you write
`template<scalar T>` instead of the incantation, and a violated contract now produces
*one readable sentence* saying which concept failed and why.

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include <concepts>    // <- standard library: std::floating_point, std::integral
#include <iostream>    // <- standard library: std::cout
#include <string>      // <- standard library: std::string

// <- chapter-defined, §1.1 — verbatim from include/geo/geo.hpp (namespace geo):
template<class T>
concept scalar = std::floating_point<T> || std::integral<T>;
//      ^ a named, reusable, printable contract

int main() {
    static_assert(scalar<double>);            // <- proven at compile time (§1.8)
    static_assert(!scalar<std::string>);
    std::cout << "scalar<double>: yes\nscalar<std::string>: no\n";
    // expected output:
    // scalar<double>: yes
    // scalar<std::string>: no
}
```

Reading the definition piece by piece:
1. `template<class T>` — an ordinary template parameter list; `T` is the type parameter, exactly as in any template.
2. `concept scalar` — the `concept` keyword turns the expression below into a *named* contract you can reuse and query.
3. `= std::floating_point<T> || std::integral<T>` — the concept's body: a compile-time boolean over `T`. Later, writing `scalar<X>` asks "is this true for `X`?"
4. `std::floating_point` and `std::integral` are themselves standard concepts — the atomic predicates this one is built from.

**Check:** what does `template<scalar T>` buy you over `template<class T>` that the
body never checks? → *Nothing at compile time in the second case — the error appears
deep inside the instantiation, if at all. The concept makes the check happen at the
call site, with a name you can grep.*

## 1.2 Requires-expression concepts: describing types by what they *do*

Not every concept names a type family; many describe a **protocol** — "anything that
offers `.x` and `.y` convertible to `double`". That's a *requires-expression*: a body of
requirements the compiler tests against the type.

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "geo/geo.hpp"   // <- chapter-defined: geo::Vec2 (§1.2), geo::scalar (§1.1)
#include <concepts>      // <- standard library: std::convertible_to
#include <iostream>      // <- standard library: std::cout

using geo::Vec2;         // <- chapter-defined, §1.2 — imported so the lines below stay verbatim

// <- chapter-defined, §1.2 — verbatim from include/geo/geo.hpp (shown here at
//    global scope; the header's own copy is geo::vec2_like):
template<class T>
concept vec2_like = requires(const T& v) {
    { v.x } -> std::convertible_to<double>;
    { v.y } -> std::convertible_to<double>;
};

int main() {
    static_assert(vec2_like<Vec2<double>>);   // <- .x/.y are convertible to double
    static_assert(vec2_like<Vec2<int>>);
    static_assert(!vec2_like<int>);           // <- int has no .x
    std::cout << "Vec2<double>: yes, Vec2<int>: yes, int: no\n";
    // expected output:
    // Vec2<double>: yes, Vec2<int>: yes, int: no
}
```

Decomposing the requires-expression:
1. `requires(const T& v)` — a *requires-parameter list*: it declares `v` (type `const T&`) for the body to use. The body is never executed; it only tests whether the expressions inside are well-formed.
2. `{ v.x }` — a *simple requirement*: the expression `v.x` must be valid for `T`.
3. `-> std::convertible_to<double>` — a *compound requirement*: the **type** of `v.x` must satisfy the concept `convertible_to<double>` (be convertible to `double`).
4. The concept is true only if every line in the braces holds; a single failure makes `vec2_like<T>` false.

`Vec2<double>` and `Vec2<int>` satisfy it; `int` doesn't (no `.x`). Note what this does
*not* require: inheritance, a base class, or even knowing the type's name.

**Check:** can a type you've never heard of satisfy `vec2_like`? → *Yes — any struct with
convertible-to-double `.x`/`.y` members. The concept checks the protocol, not the name.*

## 1.3 Constraining functions: auto-constraints and `requires` clauses

Concepts go on template parameters (`template<scalar T>` — an *auto-constraint*) and on
whole functions (`requires` clauses). In this engine, `rotate` accepts **any** `vec2_like`,
not just `Vec2`, because the rotation matrix only needs two coordinates:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "geo/geo.hpp"   // <- chapter-defined: geo::Vec2 (§1.2), geo::vec2_like (§1.2)
#include <cmath>         // <- standard library: std::cos, std::sin
#include <numbers>       // <- standard library: std::numbers::pi
#include <iostream>      // <- standard library: std::cout

using geo::Vec2;         // <- chapter-defined, §1.2
using geo::vec2_like;    // <- chapter-defined, §1.2

// <- chapter-defined, §1.3 — from include/geo/geo.hpp (geo::rotate), simplified
//    here: the header hoists `dx`/`dy` casts into locals before the same
//    arithmetic. Shown at global scope (the header's own copy is geo::rotate):
template<vec2_like V>
constexpr Vec2<double> rotate(const V& v, double rad) {
    const double c = std::cos(rad), s = std::sin(rad);
    return { v.x * c - v.y * s, v.x * s + v.y * c };
}

int main() {
    // :: targets the global-scope definition above; an unqualified call would be
    // ambiguous, because ADL also finds geo::rotate for a geo::Vec2 argument.
    const auto r = ::rotate(Vec2<double>{1.0, 0.0}, std::numbers::pi / 2);
    std::cout << "rotate((1,0), 90deg) = (" << r.x << ", " << r.y << ")\n";
    // expected output:
    // rotate((1,0), 90deg) = (6.12323e-17, 1)
    // (cos(pi/2) is 6.1e-17, not exactly 0; main.cpp's demo checks with a 1e-9 tolerance)
}
```

Reading `template<vec2_like V>` piece by piece:
1. `template<...>` — the parameter list, as usual.
2. `vec2_like` — sits where `class`/`typename` would go, but it is a *concept*: it constrains the parameter instead of leaving it free.
3. `V` — still a parameter *deduced* from the call arguments; the only change is that the compiler now refuses to deduce a type that fails `vec2_like`.

And `distance` adds an *extra* requirement beyond its auto-constraints — the two points
must be the **same** type, because a distance between mismatched coordinate systems is a
bug, not a feature:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "geo/geo.hpp"   // <- chapter-defined: geo::Vec2 (§1.2), geo::vec2_like (§1.2),
                         //    geo::distance (§1.3 — the definition this fence declares)
#include <iostream>      // <- standard library: std::cout

using geo::Vec2;         // <- chapter-defined, §1.2
using geo::vec2_like;    // <- chapter-defined, §1.2

// <- chapter-defined, §1.3 — verbatim from include/geo/geo.hpp (a declaration:
//    the header's definition is geo::distance, used below):
template<vec2_like A, vec2_like B>
    requires std::same_as<A, B>          // <- the extra clause
constexpr double distance(const A& p, const B& q);

int main() {
    const Vec2<double> a{3.0, 4.0}, b{1.0, 2.0};
    std::cout << geo::distance(a, b) << "  (sqrt(8))\n";   // <- the header's own, defined distance
    // expected output:
    // 2.82843  (sqrt(8))
}
```

**Check:** why does `distance` need the `requires std::same_as<A, B>` clause when
`rotate` doesn't? → *Rotation maps any 2D thing to a `Vec2<double>`; distance compares
two points, and comparing across types would silently mix coordinate systems. The clause
makes that misuse a compile error.*

## 1.4 `std::same_as` and `std::convertible_to`: the two workhorses

Most hand-written concepts are built from these two. `std::convertible_to<From, To>`
asks "can a `From` become a `To`?" (used in §1.2 to accept `int` coordinates).
`std::same_as<A, B>` asks "are these *exactly* the same type?" — the stricter sibling
you use when implicit conversion would be a lie.

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "geo/geo.hpp"   // <- chapter-defined: geo::Vec2 (§1.2)
#include <concepts>      // <- standard library: std::convertible_to, std::same_as
#include <iostream>      // <- standard library: std::cout

using geo::Vec2;         // <- chapter-defined, §1.2

// <- chapter-defined, §1.4 — claims about the two workhorse concepts:
static_assert(std::convertible_to<int, double>);   // true
static_assert(std::same_as<Vec2<double>, Vec2<double>>);  // true
static_assert(!std::same_as<Vec2<double>, Vec2<int>>);    // true: not the same type

int main() {
    std::cout << "all three claims hold\n";
    // expected output:
    // all three claims hold
}
```

**Check:** why is `Vec2<double>` not `same_as` `Vec2<int>` even though `int` converts to
`double`? → *`same_as` compares the types themselves, ignoring conversions. Use
`convertible_to` when conversion is the point; `same_as` when exactness is.*

## 1.5 `if constexpr`: branching that deletes code

A normal `if` compiles *both* branches. `if constexpr` compiles only the taken branch —
the other is discarded and never even instantiated. This is how `quantize` can call
`std::round` (a floating-point-only function) inside a template that also serves `int`:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "geo/geo.hpp"   // <- chapter-defined: geo::scalar (§1.1)
#include <cmath>         // <- standard library: std::round
#include <type_traits>   // <- standard library: std::is_integral_v
#include <iostream>      // <- standard library: std::cout

using geo::scalar;       // <- chapter-defined, §1.1

// <- chapter-defined, §1.5 — from include/geo/geo.hpp (geo::quantize), simplified
//    here: the header spells the `grid` casts as static_cast<double> explicitly.
//    Shown at global scope (the header's own copy is geo::quantize):
template<scalar T>
T quantize(const T& v, T grid) {
    if constexpr (std::is_integral_v<T>) {
        return (v / grid) * grid;            // int path: exact snap
    } else {
        return static_cast<T>(std::round(    // float path: nearest grid point
            static_cast<double>(v) / grid) * grid);
    }
}

int main() {
    std::cout << "quantize(3.7, 1.0) = " << quantize(3.7, 1.0)
              << ",  quantize(7, 2) = " << quantize(7, 2) << "\n";
    // expected output:
    // quantize(3.7, 1.0) = 4,  quantize(7, 2) = 6
}
```

**Check:** what happens to the discarded branch? → *It is not instantiated at all, so
`std::round` is never looked up for `T = int`. Without `if constexpr` you'd need SFINAE
or overloads to avoid that error.*

## 1.6 Partial ordering: which overload wins?

When two constrained functions could both apply, C++ ranks them: **the more-constrained
overload wins**. `std::floating_point` is stricter than our `scalar`, so a `Vec2<double>`
picks the float overload while `Vec2<int>` falls through to the scalar one:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "geo/geo.hpp"   // <- chapter-defined: geo::Vec2 (§1.2), geo::scalar (§1.1)
#include <string>        // <- standard library: std::string
#include <iostream>      // <- standard library: std::cout

using geo::Vec2;         // <- chapter-defined, §1.2
using geo::scalar;       // <- chapter-defined, §1.1

// <- chapter-defined, §1.6 — from include/geo/geo.hpp (geo::damping), simplified
//    here: the header's bodies open with `(void)sizeof(T);` before returning.
//    Shown at global scope (the header's own copies are geo::damping):
template<scalar T>            std::string damping(const Vec2<T>&) { return "scalar-damp"; }
template<std::floating_point T> std::string damping(const Vec2<T>&) { return "float-damp"; }

int main() {
    // :: targets the global-scope definitions above; unqualified calls would be
    // ambiguous (ADL also finds geo::damping for a geo::Vec2 argument).
    ::damping(Vec2<double>{1,1});  // "float-damp"  <- stricter constraint wins
    ::damping(Vec2<int>{1,1});     // "scalar-damp" <- only one viable
    std::cout << ::damping(Vec2<double>{1,1}) << "\n"
              << ::damping(Vec2<int>{1,1}) << "\n";
    // expected output:
    // float-damp
    // scalar-damp
}
```

**Check:** add a third overload for `std::integral` — which does `Vec2<int>` pick now?
→ *The integral one: it's more constrained than `scalar`, so it outranks the scalar
fallback. Same ranking rule as §1.3's `requires` clause, applied across overloads.*

## 1.7 SFINAE vs. concepts: the contrast

For comparison, here is the *old* way — a SFINAE twin of `dot`. It works, but read what
the compiler emits when you pass `std::string`:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "geo/geo.hpp"   // <- chapter-defined: geo::Vec2 (§1.2), geo::scalar (§1.1),
                         //    geo::dot / geo::dot_sfinae (the definitions below declare)
#include <type_traits>   // <- standard library: std::enable_if_t, std::is_arithmetic_v
#include <iostream>      // <- standard library: std::cout

using geo::Vec2;         // <- chapter-defined, §1.2
using geo::scalar;       // <- chapter-defined, §1.1

// <- chapter-defined, §1.7 — the two template heads from include/geo/geo.hpp
//    (there they are definitions — geo::dot_sfinae and geo::dot — which main()
//    below calls; `constexpr` on the return type is elided here):
template<class T, class = std::enable_if_t<std::is_arithmetic_v<T>>>
T dot_sfinae(const Vec2<T>& a, const Vec2<T>& b);   // the opaque way

template<scalar T>
T dot(const Vec2<T>& a, const Vec2<T>& b);          // the readable way

int main() {
    const Vec2<double> a{3.0, 4.0}, b{1.0, 2.0};
    std::cout << geo::dot(a, b) << " = " << geo::dot_sfinae(a, b) << "\n";
    // expected output:
    // 11 = 11
}
```

Reading the SFINAE parameter list `template<class T, class = std::enable_if_t<std::is_arithmetic_v<T>>>`:
1. `class T` — the element type, deduced from the arguments as usual.
2. `class = std::enable_if_t<...>` — a second, *unnamed* type parameter whose default is `enable_if_t<...>`; you never pass it, it exists only as a switch.
3. The switch: for arithmetic `T` the default is a valid type and the declaration stays; otherwise `enable_if_t` has no `::type`, substitution fails, and the compiler silently *removes* this declaration from the overload set instead of reporting an error — that is SFINAE.

SFINAE's error: *"no type named 'type' in 'std::enable_if'"* somewhere inside a
substitution. Concepts' error: *"'T' was not declared... constraint 'scalar<T>' is not
satisfied"*. Same rejection, ten times the clarity.

**Check:** when is SFINAE still legitimate? → *Inside library implementation details
and when targeting pre-C++20. For anything a user writes, a concept is strictly better
to read and to debug.*

## 1.8 `static_assert`: tests that run at compile time

Every claim in this chapter is *proven* by the build itself. The header ends with
compile-time assertions — if any of them were false, the code would not compile:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "geo/geo.hpp"   // <- chapter-defined: geo::scalar (§1.1), geo::vec2_like (§1.2),
                         //    geo::Vec2 (§1.2)
#include <string>        // <- standard library: std::string
#include <iostream>      // <- standard library: std::cout

using geo::scalar;       // <- chapter-defined, §1.1
using geo::vec2_like;    // <- chapter-defined, §1.2
using geo::Vec2;         // <- chapter-defined, §1.2

// <- chapter-defined, §1.8 — the header ends with compile-time assertions:
static_assert(scalar<double>);
static_assert(!scalar<std::string>);
static_assert(vec2_like<Vec2<int>>);
static_assert(!vec2_like<int>);

int main() {
    std::cout << "all four compile-time claims proven\n";
    // expected output:
    // all four compile-time claims proven
}
```

**Check:** why is this better than a runtime unit test? → *It runs on every build, for
every user of the header, at zero runtime cost — and the failure is a compile error at
the definition, not a mystery at 3 a.m. in production.*

## 1.9 The engine: a concept as API design

Now the payoff. The engine's renderer never names a shape type — it is written against
one concept:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "geo/geo.hpp"   // <- chapter-defined: geo::Vec2 (§1.2), geo::Triangle (§1.9),
                         //    geo::Square (§1.9)
#include <span>          // <- standard library: std::span
#include <iostream>      // <- standard library: std::cout

using geo::Vec2;         // <- chapter-defined, §1.2

// <- chapter-defined, §1.9 — verbatim from include/geo/geo.hpp (shown here at
//    global scope; the header's own copy is geo::renderable):
template<class R>
concept renderable = requires(const R& r) {
    { r.vertices() } -> std::same_as<std::span<const Vec2<double>>>;
};

int main() {
    static_assert(renderable<geo::Triangle>);   // <- chapter-defined, §1.9
    static_assert(renderable<geo::Square>);
    static_assert(!renderable<int>);
    std::cout << "Triangle, Square renderable; int is not\n";
    // expected output:
    // Triangle, Square renderable; int is not
}
```

`Triangle`, `Square`, and the moving `Body` all satisfy it. `Scene` integrates bodies
each tick (position += velocity·dt, spin += spin·dt, bounce off the walls) and rasterises
an ASCII frame. Because the *consumer* is constrained by the concept, you can add a new
shape next week **without touching the engine** — open/closed extension enforced by the
type system instead of by inheritance:

```cpp
// ILLUSTRATIVE EXCERPT — the `{ ... }` bodies below are elided on purpose; this
// fence is NOT a compilable program. It shows the shape of the chapter's Body;
// the compilable companion after it proves the same claims with the real header.
// <- chapter-defined, §1.9 — Body from include/geo/geo.hpp:
struct Body {
    std::vector<Vec2<double>> local;   // shape in local coords
    Vec2<double> pos{}, vel{};         // kinematics
    double angle{0.0}, spin{0.0};

    std::span<const Vec2<double>> vertices() const { ... }  // satisfies renderable
    void step(double dt, double w, double h);               // integrate + bounce
};
static_assert(renderable<Body>);   // proven, not hoped
```

Compilable companion — the same claims, against the header's real `Body`
(`vertices()` and `step()` are defined in `include/geo/geo.hpp`, §1.9):

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "geo/geo.hpp"   // <- chapter-defined: geo::Body, geo::Triangle, geo::Square,
                         //    geo::renderable, geo::describe (§1.9)
#include <iostream>      // <- standard library: std::cout

int main() {
    // The illustrative Body shape above is real: this is the compilable version,
    // using the header's own Body (§1.9):
    static_assert(geo::renderable<geo::Body>);     // <- proven, not hoped
    static_assert(geo::renderable<geo::Triangle>);
    static_assert(geo::renderable<geo::Square>);
    std::cout << geo::describe(geo::Body{}) << "\n";    // <- chapter-defined, §1.9
    // expected output:
    // renderable(vertices=0)
}
```

**Check:** what would `Scene::frame()` need to change to render a new shape type?
→ *Nothing. Any type with a `vertices()` returning the right span just works. That's
the difference a concept makes over a `virtual` base: no inheritance, no vtable, same
openness — and the contract is checkable.*

### 1.9.1 Structural concepts: a match is not a proof of behavior

The renderer accepts `Triangle` because `vertices()` has the required type.
An open path could expose exactly the same operation without representing a
closed shape. This is the trade-off discussed in Jonathan Müller's
[C++20 concepts are structural: What, why, and how to change it?](https://www.foonathan.net/2021/07/concepts-structural-nominal/).

1. A **structural** requirement checks the operations a type exposes. Neither
   `Triangle` nor `OpenPath` needs to register with `geo::renderable`.
2. A type with an equivalent operation named `points()` fails this particular
   requirement: the concept asks whether `r.vertices()` is valid. An adapter
   can expose `vertices()` and forward to `points()` without editing the
   original type.
3. Distinguish **satisfying** the compiler's constraints from **modeling** the
   intended contract. The library concept `std::strict_weak_order<R, T, U>`
   checks that `R` is usable as a predicate on the relevant combinations of
   `T` and `U`. The caller must also honor the ordering laws, such as
   irreflexivity: `compare(x, x)` must be false.

```cpp
// From the chapter root: cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "geo/geo.hpp" // geo::renderable, geo::Triangle (§1.9); geo::Vec2 (§1.2)
#include <concepts>    // std::strict_weak_order
#include <span>        // std::span: non-owning window over contiguous elements

struct OpenPath {
    std::span<const geo::Vec2<double>> vertices() const { return {}; }
};
struct PointSource {
    std::span<const geo::Vec2<double>> points() const { return {}; }
};
struct AdaptedPoints {
    PointSource source;
    std::span<const geo::Vec2<double>> vertices() const { return source.points(); }
};
struct LessOrEqual {
    constexpr bool operator()(int a, int b) const { return a <= b; }
};

int main() {
    static_assert(geo::renderable<geo::Triangle>);
    static_assert(geo::renderable<OpenPath>);      // <- signature matches
    static_assert(!geo::renderable<PointSource>);
    static_assert(geo::renderable<AdaptedPoints>);
    static_assert(std::strict_weak_order<LessOrEqual, int, int>);
    static_assert(LessOrEqual{}(2, 2));           // <- breaks the ordering law
}
```

That last assertion is a reason **not** to pass `LessOrEqual` to a sort.
`std::strict_weak_order` is defined in terms of `std::relation`, the concept
for calling a predicate with both types; the compiler checks the same
constraints for both, even though their documented contracts differ.
The upside of structural constraints is that existing types work with new
generic code. A third-party type needn't include the consumer's concept
header or declare an implementation for every library that accepts it.

**Check:** why does `PointSource` fail while `OpenPath` passes? → *The compiler
checks the named call and its result type. It cannot infer an equivalent
method name or conclude that a sequence of vertices forms a closed shape.*

### 1.9.2 Opt in when matching syntax isn't enough

Suppose a separate drawing API fills closed meshes rather than drawing any
path. A **nominal** interface calls for an explicit declaration of intent.
C++ can express that policy inside an ordinary concept: require a marker
**and** the operations the consumer will use.

1. `requires { typename T::closed_mesh_tag; }` checks that `T` has a nested
   type of that name. Which type it aliases is irrelevant; its presence is
   the opt-in.
2. An empty base class offers another marker. A Boolean variable template
   such as `enable_mesh<T>` can recognize public inheritance with
   `std::derived_from<T, ClosedMeshTag>` from `<concepts>`. An explicit
   specialization (`template<>`) can opt in a type you cannot edit.
3. In both policies, keep `geo::renderable<T>`. A marker records a promise;
   the structural check still catches a missing or wrongly typed `vertices()`.

```cpp
// From the chapter root: cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "geo/geo.hpp" // geo::renderable (§1.9); geo::Vec2 (§1.2)
#include <concepts>    // std::derived_from: public, unambiguous base or same type
#include <span>        // std::span: non-owning window over contiguous elements

struct MarkedMesh {
    using closed_mesh_tag = void;
    std::span<const geo::Vec2<double>> vertices() const { return {}; }
};
template<class T>
concept AliasMesh = geo::renderable<T> && requires { typename T::closed_mesh_tag; };

struct ClosedMeshTag {};
struct TaggedMesh : ClosedMeshTag {
    std::span<const geo::Vec2<double>> vertices() const { return {}; }
};
struct IncompleteMesh : ClosedMeshTag {};      // <- opted in, but no vertices()
struct ImportedMesh {
    std::span<const geo::Vec2<double>> vertices() const { return {}; }
};
template<class T>
inline constexpr bool enable_mesh = std::derived_from<T, ClosedMeshTag>;
template<>
inline constexpr bool enable_mesh<ImportedMesh> = true;
template<class T>
concept OptedInMesh = enable_mesh<T> && geo::renderable<T>;

int main() {
    static_assert(AliasMesh<MarkedMesh>);
    static_assert(!AliasMesh<ImportedMesh>);    // <- no nested alias
    static_assert(OptedInMesh<TaggedMesh>);     // <- opted in through the base
    static_assert(OptedInMesh<ImportedMesh>);
    static_assert(!OptedInMesh<IncompleteMesh>);
}
```

The standard library uses similar hooks. Iterator category tags distinguish
promises that an expression check alone cannot prove: a `std::forward_iterator`
must support independent passes, while `std::input_iterator` does not promise
that advancing one iterator leaves a previous position usable. Likewise,
`std::ranges::view` requires `std::ranges::enable_view<T>` in addition to
range and move support. Chapter 02's custom view opts in through
`std::ranges::view_base`. An ordinary `std::vector<T>` is a range, but it
does not opt in as a view.

**Check:** should a consumer accept `IncompleteMesh` because it inherits the
tag? → *No. The tag expresses intent, but without `vertices()` the consumer
cannot do its work.*

### 1.9.3 Opt out when the common case is safe to assume

If nearly every type with a certain operation meets its contract, requiring
each type to register would add noise. Start with structural matching and
provide an opt-out for exceptions. `std::ranges::sized_range<R>` is a range
whose length can be obtained in amortized constant time. The compiler cannot
read a `size()` signature and tell whether it walks the whole range.

1. The example's `PointLog` keeps its entries in `std::forward_list<int>`,
   a singly linked sequence. Its `size()` counts entries using
   `std::ranges::distance(points)`; these iterators cannot be subtracted, so
   counting visits every entry.
2. The standard explicitly allows a specialization of
   `std::ranges::disable_sized_range` for this program-defined type. Setting
   it to `true` prevents the `std::ranges::size` function object from using
   the member `size()` or a free `size()` found via argument-dependent lookup
   (lookup in namespaces associated with the argument type). Because the
   iterator and sentinel also don't support subtraction, there is no other
   constant-time size route here.
3. Direct `log.size()` still works. The opt-out affects the generic range
   contract, not the member itself.

```cpp
#include <forward_list> // std::forward_list: singly linked sequence
#include <ranges>       // range, sized_range, distance, disable_sized_range

struct PointLog {
    std::forward_list<int> points{4, 7, 9};
    auto begin() const { return points.begin(); }
    auto end() const { return points.end(); }
    auto size() const { return std::ranges::distance(points); }
};

template<>
inline constexpr bool std::ranges::disable_sized_range<PointLog> = true;

int main() {
    static_assert(std::ranges::range<PointLog>);
    static_assert(!std::ranges::sized_range<PointLog>);
    return PointLog{}.size() == 3 ? 0 : 1;
}
```

**Check:** why opt out here rather than delete `size()`? → *Callers can still
ask explicitly for the count. Generic code won't mistake that linear count
for the amortized constant-time operation it needs.*

## 1.10 Run it yourself

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure   # the CTest target
.\build\Release\demo01.exe                              # the demo
```

The demo prints each concept's math (length, dot, rotation, quantize, damping), then
steps the engine 10 ticks and prints the ASCII frame — bodies bouncing inside a 40×20
box. If any in-demo check fails, the process exits non-zero.

## 1.11 ❓ Interview

**Q: What is a concept, in one sentence?** — A named compile-time predicate on template
arguments: a contract the compiler checks at the call site, with readable errors.

**Q: Concepts vs. SFINAE?** — Concepts: readable diagnostics, composable named
constraints, checkable at definition. SFINAE: opaque substitution errors, no names.
Concepts win for anything user-facing.

**Q: What is partial ordering of constraints?** — When overloads overlap, the one with
the *stricter* constraint set wins (`floating_point` over `scalar`). It's how you
dispatch on specialization level without tags.

**Q: Why `if constexpr` instead of a plain `if`?** — The discarded branch is not
instantiated, so type-specific calls inside it are legal. A plain `if` compiles both.

**Q: What's the MSVC quirk in this chapter?** — `auto operator<=>(const Vec2&) = default;`
is ambiguous for a struct with two comparable members (C2610/C2666): MSVC offers both
the rewritten and synthesized forms and can't rank them. Hand-write the lexicographic
comparison.

**Q: How does `renderable` give you polymorphism without inheritance?** — A requires-
expression concept tests the *protocol* (`vertices()` returning a span). Any type with
that member satisfies it — duck typing with compile-time checking.

---

## Where the code lives

| File | What it shows |
|---|---|
| `include/geo/geo.hpp` | Every concept above, in order: `scalar`, `vec2_like`, `renderable`, constrained `rotate`/`distance`/`quantize`/`damping`, the SFINAE twin, and the `Body`/`Scene` engine with all `static_assert` proofs. |
| `main.cpp` | `demo01` — runs the concept math, then steps the engine and prints an ASCII frame; always-active `DEMO_CHECK`s (not `assert`) so failures survive Release builds. |
| `tests/test01.cpp` | The CTest target — re-checks the constraint matrix and engine behavior at runtime; `ctest` goes red if anything breaks. |
