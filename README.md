# concepts-in-cpp

**A study book of modern C++ — eleven self-contained chapters, each one an
interview-prep deep dive into a C++20/23/26 feature cluster, built, tested, and
run on MSVC 14.44 with `/std:c++latest` and `/W4`.**

Every chapter is a small, dependency-free project that teaches one idea
*deeply*, then proves it two ways:

- **at compile time** with `static_assert` (the compiler itself is the test),
- **at run time** with an always-active `DEMO_CHECK` inside the demo and a
  CTest target (`testNN`) that exits non-zero on any failure.

Nothing here is theoretical: every chapter compiles warning-free at `/W4`,
passes CTest, and its demo prints a guided tour ending in
`demoNN: all in-demo checks passed`.

---

## How to read this book

Start with the **primer** — [00-primer](00-primer/) is the plain-English foundation
every chapter leans on (with an [interview dictionary](00-primer/dictionary.md) of
every key standard name). Then each chapter README is a **bite-sized lesson**, not a
reference sheet:

0. **Read the primer** ([00-primer](00-primer/README.md)) first if any of these feel
   fuzzy — value categories, reference binding/deduction, the rule of five, move
   semantics, the object model, containers, atomics, RAII. Every term is defined and
   every card ends with the follow-up questions an interviewer would ask next.
1. **Read the chapter README** — it opens with a one-sentence thesis, then walks
   through numbered sections (`§N.1`, `§N.2`, …). Each section explains *one* concept
   in plain English, shows a small code snippet, and ends with a **Check:** question
   and its inline answer. Answer each Check in your head before moving on.
2. **Do the small task** at the end of the lesson body — one tiny change to the
   chapter's code, with the command that verifies it.
3. **Build and run the demo.** `demoNN.exe` is a scripted tour (sections S1,
   S2, …) that prints what it is proving as it goes.
4. **Then read the header** (`include/<ns>/*.hpp`) — now that you know *why* each
   piece exists, the source reads as a recap, with heavy comments on the traps.
5. **Close with the ❓ Interview section** and skim `tests/testNN.cpp` for the
   rigorous version of the same claims.

Each chapter is standalone — you can build it from its directory without building the rest.
The same lessons are rendered on the [book site](https://ZiluTian.github.io/concepts-in-cpp/).

---

## The study path

Read in numeric order. Chapter 07 is the **capstone** (it wears every earlier
concept at once); chapter 08 is a **foundational** deep dive you can also read
early — RAII is the discipline underneath all of C++.

| # | Chapter | Theme | Headline C++ features |
|---|---------|-------|------------------------|
| 00 | [primer](00-primer/) | **Primer:** the ideas in plain English | value categories, deduction & references, rule of five, move/forwarding, templates, object model, containers, smart pointers, concepts, ranges, coroutines, expected, atomics, RAII — plus a [dictionary](00-primer/dictionary.md) of every key name |
| 01 | [concepts-geometry](01-concepts-geometry/) | Concepts-driven geometry | C++20 `concept`, constrained templates, `requires`, overload ranking |
| 02 | [ranges-stream](02-ranges-stream/) | Ranges data-stream engine | lazy views, the view protocol, a **custom** view + `range_adaptor_closure`, `views::chunk`/`join`, `ranges::to` |
| 03 | [coroutines-scheduler](03-coroutines-scheduler/) | Coroutines: a task scheduler | hand-rolled `task<T>`, symmetric transfer, `yield`/`sleep` awaitables, `gather_group`, C++23 `std::generator` |
| 04 | [consteval-dsl](04-consteval-dsl/) | `consteval` DSL | immediate functions, compile-time strings/AST, consteval recursive-descent parser, `isqrt` policies |
| 05 | [expected-strong-types](05-expected-strong-types/) | `std::expected` + strong types | C++23 `expected`, `from_chars`, newtype quantities/IDs, monadic `map`/`and_then`/`or_else` |
| 06 | [concurrency-lockfree](06-concurrency-lockfree/) | Lock-free SPSC + `jthread` pool | atomics & memory orders (acquire/release), a lock-free ring buffer, `stop_source`/`stop_token`/`stop_callback` |
| 07 | [capstone-tinydb](07-capstone-tinydb/) | **Capstone:** `tinydb` | one fixed-shape table exposed through `mdspan`, spans, `generator`, `expected`, and a lock-free import queue — all of the above at once |
| 08 | [resource-management](08-resource-management/) | RAII & resource management | move-only guards, live counters, exception safety, custom deleters, `unique_ptr`/`shared_ptr`/`weak_ptr`, locks as resources |
| 09 | [core-cpp](09-core-cpp/) | Core C++: language, object model & STL | ctor/dtor order, copy elision & NRVO, `noexcept` moves, UB & `bit_cast`, casts & keywords, layout/alignment/padding, ODR & linking, lambdas & `std::function`, float traps, STL internals, exception safety |
| 10 | [security-cwe](10-security-cwe/) | Security through the CWE Top 25 lens | overflow-safe bounds checks, ownership vs dangling pointers, division-checked size math, `from_chars` validation, injection shapes (command/path/SQL/XSS), closed-registry deserialization, TOCTOU, authorization gates, fail-closed secrets |
| 11 | [value-categories](11-value-categories/) | Value categories: the smallest honest probe | forwarding-reference deduction, `decltype((x))` at the call site, `dispatch(T&)`/`dispatch(T&&)` overloads, `std::forward`, `consteval` and the constant-expression boundary |

**Suggested path:** `00 (primer) → 01 → 02 → 03 → 04 → 05 → 06 → 07 (capstone) → 08 → 09 → 10 → 11`.
Chapter 09 is the catch-all of language, object-model and STL details
(construction order, deduction, layout, ODR, STL internals) — read it after the
feature chapters, or dip into it whenever one of its sections is the gap you
need to close.
Chapter 10 reads best near the end: the CWE Top 25 tour leans on the ownership and
object-model discipline of 08/09, and its attacks are simulated (inert payloads,
in-process mocks — nothing executes).
Chapter 11 closes the loop on the primer's first card — value categories — with
the smallest honest reader you can write; read it after 09 (its deduction
material) or straight after the primer if reference binding is the gap.
Short on time? `08` (RAII) and `05` (`expected`) are the two highest-yield
interview chapters; `06` (memory orders) is the one people most often get
wrong.

---

## Build & run the whole book

From the repository root on Windows, with the Visual Studio 2022 C++ workload and
CMake 3.21 or newer (the first version with the Visual Studio 2022 generator):

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Then run any chapter's demo, e.g.:

```powershell
.\build\07-capstone-tinydb\Release\demo07.exe
```

## Build a single chapter

Each chapter is independent:

```powershell
cd 03-coroutines-scheduler
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\demo03.exe
```

---

## Conventions used throughout

- **Layout** (identical in every chapter):
  `CMakeLists.txt`, `include/<ns>/<lib>.hpp`, `main.cpp` (the demo),
  `tests/testNN.cpp` (CTest), `README.md`.
- **No external dependencies** — standard library only.
- **`DEMO_CHECK(cond)`** — an always-on assertion inside each demo; the first
  failure prints the expression and exits non-zero.
- **`static_assert` as proof** — protocol/concept claims are checked by the
  compiler, not guessed.
- **`/W4` clean** — every translation unit compiles with no warnings on
  MSVC 14.44 (`/std:c++latest /W4 /EHsc /permissive-`).
- **Verified, not assumed** — every arithmetic/byte-count expectation was
  hand-checked, and each demo was actually executed on this machine.

## Toolchain notes

- Built and verified with **MSVC 14.44** (Visual Studio 2022). The
  `/std:c++latest` flag enables the latest features that this compiler implements,
  including preview features; it does not imply complete C++26 support.
- The code is standard C++20/23/26; the MSVC-specific notes are *additions*,
  not requirements. On other toolchains some of those workarounds become
  unnecessary.
