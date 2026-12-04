# 05 — `std::expected` (C++23) + strong types

Error-as-value done the C++23 way: **`std::expected<T, E>`** — the
`optional` that *names why* it is empty — fed by **`std::from_chars`**
(noexcept, allocation-free parsing), wrapped in **strong (newtype)
quantities and IDs**, and chained with the **monadic combinators**
(`map` / `and_then` / `or_else`) that the standard intentionally does not
ship.

## Concepts illustrated

| # | Feature | Where |
|---|---------|-------|
| 1 | `std::expected<T, E>`: value-or-error, `has_value()/value()/error()`, the error type is *in the type* | `include/strong/strong.hpp` |
| 2 | the valueless state is legal; `value()` on it throws `std::bad_expected_access` (catchable, named) | `main.cpp` S5–S6, `tests/test05.cpp` |
| 3 | `std::from_chars` as the error producer: `(pointer, errc)` → three named `err` cases | `exs::parse_int` |
| 4 | in-place value management: `emplace`, state switch via `= std::unexpected(...)`, the error extracted as a plain value (`error()` — C++23's `std::unexpect` does it in one step but is absent from this MSVC) | S5 |
| 5 | strong types (newtypes): `Meters` is not a `double`, `UserId` is not an `int`; no implicit conversion *out* | `exs::strong<T, Id>` |
| 6 | "no matching overload" is the type system saying no: `Meters + Seconds` fails to **compile** | header `static_assert`s |
| 7 | `std::hash` user specializations → strong IDs as `unordered_map` keys | S3 |
| 8 | **`map`** (f: T→U, error unchanged) | `exs::map` |
| 9 | **`and_then`** (f: T→expected<U,E> — "flatMap", result not nested) | `exs::and_then` |
| 10 | **`or_else`** (f: E→expected<T,E> — typed fallback) | `exs::or_else` |
| 11 | one error enum across parse *and* business failures — the pipeline's error type travels with the value | `exs::err` + S4 |

## The deep cut: why the error type is in the type

`std::optional<int>` answers "was there a value?". `std::expected<int, err>`
answers "was there a value, and *what specifically went wrong* if not?" —
and it makes the answer **unignorable**: every function in the pipeline has
an `expected` in its signature, so a caller that never checks
`has_value()` still compiles and still gets the error when it happens.

The second half of the lesson is the **newtype**: `UserId{7}` and
`OrderId{7}` are unrelated types. `unordered_map<UserId, string>` will not
accept an `OrderId` key; `Meters + Seconds` has no candidate overload. The
domain rule is enforced by overload resolution failing — the strongest form
of validation there is, because it happens at compile time.

## The pipeline (S4)

```cpp
auto run = [&](std::string_view raw) {
    return and_then(                      // int -> expected<UserId, err>
        map(parse_int<int>(raw),          // expected<int, err> -> expected<int, err>
            [](int v) { return v * 10; }),
        id_to_user);                      // business lookup
};
// "3"  -> UserId{30}     (3*10, divisible by 3)
// "4"  -> err::not_found (40 not div by 3)  — flat, no nested if (!e)
// "1x" -> err::trailing  (parse error survives both hops)
// ""   -> err::empty
```

`or_else(run(raw), [](err){ return expected<UserId, err>{UserId{0}}; })`
attaches a typed fallback without a second if-block.

## Build & run (standalone)

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\demo05.exe
```

One-line no-CMake build:

```powershell
cmd /c "call ""C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"" >NUL && cl /nologo /std:c++latest /EHsc /W4 main.cpp /I include /Fe:demo05.exe && demo05.exe"
```

## Demo transcript (what the checks assert)

- **S1 — units:** `3m + 4m = 7m`, `2m * 3.5 = 7m`, `10m / 4m = 2.5`
  (unit cancels → plain `double`); `Meters + Seconds` is a compile error.
- **S2 — parsing:** `"123"→123`, `""→empty`, `"12x"→trailing`,
  `"99999999999999999999"→out_of_range`, `"-42"→-42`, `" 12"→trailing`
  (from_chars does not skip leading whitespace), `"-1"` into `unsigned`
  → `trailing` (rejected, **not wrapped**).
- **S3 — map keys:** `unordered_map<UserId, string>` dedups by `UserId`;
  `std::hash<UserId>` specialization; `OrderId` keys a different map.
- **S4 — pipeline:** `run("3")→UserId{30}`; `run("4")→not_found`;
  `run("1x")→trailing`; `run("")→empty`; `or_else` defaults all failures
  to `UserId{0}`.
- **S5 — error as value:** default `expected` is valueless; `emplace`
  the value, then switch to the error state with
  `= std::unexpected(err)`; the error is a plain value you can extract
  with `error()` (C++23's `std::unexpect` would be the one-step form,
  but this MSVC predates it).
- **S6 — expected vs optional:** `*d`/`value()` accessors; valueless
  `value()` throws `std::bad_expected_access<int>` (caught and verified).

## Key interview takeaways

- **`expected` vs `optional` vs exceptions in one sentence each:**
  `optional` = "maybe a value"; `expected` = "a value, or a *named* reason
  it isn't"; exceptions = "failure is so exceptional it should unwind the
  stack". Flow-control errors (parse failed, key absent) are `expected`;
  truly exceptional states are exceptions.
- **`from_chars` is the idiomatic parser:** `noexcept`, no allocation,
  returns where it stopped + why it stopped; unsigned overflow *rejects*
  (the `errc`) instead of wrapping, and a `-` on an unsigned type simply
  matches nothing.
- **Strong types cost one `value()` call** and buy compile-time domain
  rules. The interview follow-up — "why not just implicit conversion
  operators?" — answer: every implicit conversion is a place the domain
  rule silently leaks (the `double` you got back was never checked again).
- **Monadic combinators are just three small free functions** because
  `std::expected` has no `and_then` member: know the shapes (`T→U`,
  `T→expected<U,E>`, `E→expected<T,E>`) and you can derive them for any
  alternative type (this is also how the `expected` proposal discussed
  them before landing minimal).
- **The error type is API surface.** Once `expected<T, err>` is returned,
  every consumer sees the failure categories in the signature — that is
  the "errors in the type system" pitch.
