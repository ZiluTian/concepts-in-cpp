# 07 — Capstone: `tinydb`, a fixed-shape table wearing every concept

One small in-memory table (`16 rows x 4 columns` of `int`) that exercises
**all** of the course's tools at once, each as a distinct "front door" to
the same storage:

| front door | C++ feature | what it does here |
|---|---|---|
| `set`/`get`/`parse_row` | `std::expected` (C++23) | every fallible op returns `expected<_, tdb::err>` |
| 2D access | `std::mdspan` (C++23, `layout_left`) | zero-copy view over one contiguous buffer |
| `column(c)` | `std::span` + `std::ranges` pipelines | a column is contiguous → filter/transform |
| `rows()` | `std::generator` (C++23) | lazily streams the valid rows |
| `format_table` | `std::format` (C++20) | aligned rendering |
| bulk import | `std::jthread` + SPSC op queue | 1000 writes applied by a worker thread |

## Why column-major? (the mdspan/layout discussion)

Storage is one `int[16*4]` buffer with offset `c * ROWS + r`
(`layout_left`). The consequence drives the design:

- **a column is contiguous** → `column(c)` is a plain
  `std::span<const int, ROWS>` and runs through `std::views::filter` /
  `transform` at memory-bandwidth speed;
- **a row is strided** → a row view is a tiny accessor object
  (`operator[]` computes `c * ROWS + r`), and the 2D front door is an
  `mdspan` — whose whole reason to exist is exactly this: *one buffer, a
  layout policy, and the indices do the rest*.

`mdspan` access on this toolchain is
`view[std::array<std::size_t,2>{r, c}]` (chained `operator[]` is C++26).

## The `expected<void, E>` subtlety

`set`/`parse_row` return `expected<void, err>`, and **success is
`return {};`** — because for `void T`, the *default-constructed* expected
is in the VALUE state. For a non-void `T`, `return {};` would be the
*error* state. That one-line difference (and why the default constructor
depends on `T`) is a favorite interview trap.

## Demo transcript (what the checks assert)

- **S1 — expected access:** `set(0,1,42)` succeeds; `get(0,1)==42`;
  unset row → `not_found`; `(ROWS,0)` / `(0,COLS)` → `out_of_range`.
- **S2 — `parse_row`:** `"10, 20, 30, -40"` fills the row; too few, too
  many, a junk field, and trailing text all → `parse_error`
  (`from_chars` under the hood, exactly `COLS` fields required).
- **S3 — ranges:** `column(0)` (a real span) through
  `views::filter(>40)` → 1 hit; `views::transform(2x)` + manual reduce
  over `column(1)` → `2*(2+60+6)` (unset rows contribute 0).
- **S4 — generator:** `rows()` streams the valid rows `{2,5,9}` in order;
  early exit costs nothing; a hand-rolled generator's body runs **3 of 10**
  times after consuming 3 values (laziness, made measurable).
- **S5 — format:** header + one line per valid row; exact aligned
  substring of row 3 present.
- **S6 — concurrency:** a `jthread` consumes an SPSC op queue and applies
  1000 `set`s; every cell equals the *last* index that mapped to it
  (recomputed independently); all 16 rows touched.

## Build & run (standalone)

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\demo07.exe
```

One-line no-CMake build:

```powershell
cmd /c "call ""C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"" >NUL && cl /nologo /std:c++latest /EHsc /W4 main.cpp /I include /Fe:demo07.exe && demo07.exe"
```

## Key interview takeaways

- **One buffer, many views:** `mdspan` (2D, layout policy) → `span`
  (contiguous column) → `generator` (row streaming) → `format`
  (presentation). Same bytes, zero copies — the "views, not copies"
  principle from project 02 applied to a 2D structure.
- **`expected` scales to a whole API:** when *every* operation returns
  `expected`, the error taxonomy (`out_of_range` / `not_found` /
  `parse_error`) becomes part of the interface, and `void`-returning
  fallible ops get a consistent shape too (`expected<void, E>`).
- **Layout is a design decision with performance consequences:**
  column-major made columns spans and rows strided; the "which access
  pattern is hot?" question *chose* the layout. That is the
  `mdspan` `layout_left`/`layout_right` interview question, answered by
  a program.
- **Lazy streaming composes with everything:** the `generator`'s rows
  are strided views into the same buffer — no intermediate
  `vector<row>` exists, and early exit means the rest of the rows are
  never materialized.
- **The concurrency path is the same SPSC + `jthread` from project 06** —
  a capstone's job is to show the pieces *interacting*: parsed/queued
  `op`s become `expected`-checked `set`s on a different thread, with the
  memory model (release/acquire on the queue indices) doing the
  synchronization.
