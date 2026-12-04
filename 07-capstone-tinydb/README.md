# Chapter 07 — Capstone: `tinydb`, one fixed-shape table wearing every concept

> 🎯 **The one sentence:** a capstone is where the tools you already have — ranges
> (ch02), coroutines (ch03), `expected` (ch05), lock-free queues and `jthread`
> (ch06) — all aim at *one* fixed-shape table (16 rows × 4 columns of `int`), and a
> single storage-layout decision makes them all zero-copy views onto the same 64
> ints. Read §7.1–§7.3 for the storage story, §7.4–§7.9 for each front door, §7.10
> to run it, §7.11 for the interview drill.

**How to read this chapter:** each section is bite-sized — a plain-English explanation,
a small snippet taken verbatim from the library, and a **Check:** question with the
answer right after it. Don't scroll past a Check without answering it in your head.
Every ```cpp fence below is a complete program that compiles and runs standalone: the
chapter's own lines appear verbatim inside it, and `// <-` comments give every other
name's provenance (standard library header, or this chapter's header with its section).

---

## 7.1 The stage: one fixed-shape table

Chapter 01 taught that a contract you can name beats a contract you hope for.
`tinydb`'s contracts are its *shape* and its *errors*: `ROWS`/`COLS` make the schema
part of every type, and the `err` enum names every way an operation can fail. The
table itself is two members — a flat `std::array<int, ROWS * COLS> buf_` (one
contiguous buffer) and `std::array<bool, ROWS> valid_` (which rows have ever been
set). Every front door below is a view onto those two arrays.

```cpp
// Complete program — everything from the schema on is verbatim from
// include/tinydb/tinydb.hpp (namespace tdb): the chapter's own header.
#include <cstddef>   // <- standard library: std::size_t
#include <print>     // <- standard library: std::print

inline constexpr std::size_t ROWS = 16;   // <- the "schema": fixed at compile time
inline constexpr std::size_t COLS = 4;

enum class err {
    out_of_range,  // row/col index past the table
    not_found,     // row not set
    parse_error,   // malformed record
};

int main() {
    std::print("ROWS = {}, COLS = {}\n", ROWS, COLS);   // prints: ROWS = 16, COLS = 4
}
```

Reading the schema declaration, keyword by keyword:

1. `constexpr std::size_t ROWS = 16;` is a **constant**: its value is fixed at compile
   time, so it is usable wherever a constant expression is required — array sizes, and
   template arguments like §7.3's `extents_t`.
2. `inline` (C++17) makes the variable's *definition* legal in more than one translation
   unit: this header is included from several `.cpp` files, and without `inline` the
   linker would see the same definition twice.
3. Together: `ROWS`/`COLS` are compile-time constants defined once per program — every
   type below can bake them into its own type.

**Check:** why are `ROWS`/`COLS` `inline constexpr` globals instead of constructor
arguments? → *Because the shape must be part of the **type**: §7.3's
`std::extents<std::size_t, ROWS, COLS>` bakes 16×4 into every view, so strides and
bounds are known at compile time. A runtime-shaped table would need dynamic extents
and lose the zero-cost views.*

## 7.2 The layout decision: column-major

The buffer is flat, but *which* flat? Cells live at offset `c * ROWS + r` —
column-major. That one choice ripples through the whole API: a whole column is
`ROWS` consecutive ints (which becomes a real `span` in §7.6), while a row's cells
are `ROWS` apart, so a row gets a tiny hand-rolled accessor instead. This is the
"which access pattern is hot?" question answered by a program: columns are analyzed
in bulk, rows are rendered one at a time.

```cpp
// Complete program — row_view and row() are verbatim from
// include/tinydb/tinydb.hpp (namespace tdb, §7.2); ROWS/COLS/buf_ are
// verbatim from §7.1. The class shell is scaffolding.
// Compile with: cl /std:c++latest /W4 /EHsc /I <this-folder>/include <this-file>.cpp
#include <array>      // <- standard library: std::array
#include <cstddef>    // <- standard library: std::size_t
#include <print>      // <- standard library: std::print

inline constexpr std::size_t ROWS = 16;   // <- chapter-defined, §7.1 (verbatim)
inline constexpr std::size_t COLS = 4;    // <- chapter-defined, §7.1 (verbatim)

class table {   // <- chapter-defined, §7.1 — skeleton: buf_ public here, private in the real header
    std::array<int, ROWS * COLS> buf_{};   // <- chapter-defined member, §7.1 (verbatim)
public:
struct row_view {
    const int* data;                  // the column-major buffer
    std::size_t r;

    int operator[](std::size_t c) const { return data[c * ROWS + r]; }  // <- stride = ROWS: the layout in one line
    std::size_t size() const { return COLS; }
};
row_view row(std::size_t r) const { return row_view{buf_.data(), r}; }
};   // <- close the skeleton

int main() {
    table t;
    const auto rv = t.row(2);   // <- a view over row 2 (buf_ starts zeroed)
    std::print("rv.size() = {}\n", rv.size());   // prints: rv.size() = 4
}
```

The accessor, read part by part:

1. `int operator[](std::size_t c) const` is a member function *named with an operator*:
   it is what the compiler calls when you write `rv[c]` — `rv[c]` means
   `rv.operator[](c)`.
2. The parameter `c` is the column index; the body computes `data[c * ROWS + r]`, the
   strided read that *is* this section's layout, and hands the cell back as an `int`.
3. The trailing `const` marks it a read-only accessor — the view never writes through
   it.
4. The last line, `row_view{buf_.data(), r}`, is **aggregate initialization**: the two
   members `data` and `r` are filled in declaration order, and `row(r)` is the factory
   that builds one.

**Check:** why can't `row(r)` return a `std::span<const int>` the way `column(c)`
will? → *A span is a pointer + length over **contiguous** memory. In column-major
storage a row's cells are `ROWS` ints apart — there is nothing contiguous to point
at, so the row gets an accessor whose `operator[]` does the stride arithmetic.*

## 7.3 `std::mdspan`: the 2D front door (and its indexing quirk)

`mdspan` is the one tool *new* in this chapter — C++23's multidimensional span: one
buffer, a layout policy (`layout_left` = column-major, §7.2), extents, and the
indices do the rest. Note the element type in the aliases: `int`, **not** `int*` —
mdspan stores the data pointer itself, and the element is "what one index addresses"
(the header's NOTE says exactly that). `cview()`/`mview()` build read-only and
writable views over `buf_` on the fly — zero copies, zero storage.

```cpp
// Complete program — the aliases and cview()/mview() are verbatim from
// include/tinydb/tinydb.hpp (namespace tdb, §7.3); ROWS/COLS/buf_ are
// verbatim from §7.1. The class shell is scaffolding — everything is public
// here so the demo can exercise it (private members in the real header).
// Compile with: cl /std:c++latest /W4 /EHsc /I <this-folder>/include <this-file>.cpp
#include <array>      // <- standard library: std::array
#include <cstddef>    // <- standard library: std::size_t
#include <mdspan>     // <- standard library: std::mdspan, std::extents, std::layout_left
#include <print>      // <- standard library: std::print

inline constexpr std::size_t ROWS = 16;   // <- chapter-defined, §7.1 (verbatim)
inline constexpr std::size_t COLS = 4;    // <- chapter-defined, §7.1 (verbatim)

class table {   // <- chapter-defined, §7.1 — skeleton
public:
    std::array<int, ROWS * COLS> buf_{};   // <- chapter-defined member, §7.1 (verbatim)

using extents_t  = std::extents<std::size_t, ROWS, COLS>;   // <- the shape, as a type
// NOTE: the element type is `int` (NOT `int*`) — mdspan stores the data
// pointer itself; element = "what one index addresses".
using md_const_t = std::mdspan<const int, extents_t, std::layout_left>;
using md_mut_t   = std::mdspan<int,       extents_t, std::layout_left>;

md_const_t cview() const { return md_const_t{buf_.data(), extents_t{}}; }
md_mut_t   mview()       { return md_mut_t{buf_.data(), extents_t{}}; }
};   // <- close the skeleton

int main() {
    table t;
    t.buf_[0] = 42;   // <- cell (r=0, c=0): column-major offset 0
    std::print("cview()[{{0,0}}] = {}\n", t.cview()[std::array<std::size_t, 2>{0, 0}]);   // prints: cview()[{0,0}] = 42
}
```

Reading the aliases, template argument by template argument:

1. `std::extents<IndexType, Extents...>` describes a multidimensional **shape**: its
   first template argument is the *index type* — here `std::size_t`, the integer type
   used for indexing — and each following argument is one *extent*, the size of one
   dimension.
2. So `std::extents<std::size_t, ROWS, COLS>` reads "2 dimensions, 16 rows × 4 columns,
   indexed by `std::size_t`" — the schema as a type, baked in at compile time.
3. `std::mdspan<Element, Extents, Layout>` is the view over the raw storage: the element
   type (`const int` / `int`) says what one index addresses, `extents_t` supplies the
   shape, and `std::layout_left` is the *layout policy* — column-major (§7.2).
4. The constructors show the remaining input: `md_const_t{buf_.data(), extents_t{}}`
   passes the data pointer plus a default-constructed `extents_t{}` — for static
   extents, that default *is* the fixed 16×4 shape.

Now the quirk. You would *love* to write `view[r][c]`, but chained `operator[]` on
`mdspan` is C++26 and not available on this toolchain (MSVC `/std:c++latest` today) —
so the header isolates the pre-C++26 spelling in one helper: `at(r, c)` hands back a
`std::array<std::size_t, 2>{r, c}`, and every 2D access in the file goes through it.

```cpp
// Complete program — at() is verbatim from include/tinydb/tinydb.hpp
// (namespace tdb, §7.3): a static member of the chapter's table class.
#include <array>      // <- standard library: std::array
#include <cstddef>    // <- standard library: std::size_t
#include <print>      // <- standard library: std::print

struct table {   // <- chapter-defined, §7.1 — skeleton: only what at() needs
// The 2D index spelling that works before C++26.
static constexpr std::array<std::size_t, 2> at(std::size_t r, std::size_t c) {
    return {r, c};
}
};   // <- close the skeleton

int main() {
    const auto idx = table::at(3, 1);
    std::print("at(3, 1) = [{}, {}]\n", idx[0], idx[1]);   // prints: at(3, 1) = [3, 1]
}
```

**Check:** what would change on a C++26 toolchain? → *Only the spelling: `at()`
disappears and `mview()[at(r, c)]` becomes `mview()[r][c]`. Semantics — layout,
strides, zero-copy — are identical, which is exactly why the header isolates the
spelling in one helper.*

## 7.4 `expected` on every fallible operation

Chapter 05 taught `std::expected<T, E>` — the `optional` that names *why* it is
empty. The capstone scales it to a whole API: `set`, `get`, and `parse_row` (§7.5)
all return `expected<_, err>`, so §7.1's error taxonomy travels in every signature.
Every failure path below returns `std::unexpected(err::…)`, the error-state wrapper
Chapter 5 §5.2 introduced: it carries the named `err` into the expected's error state.
It is also unignorable: per `main.cpp`'s comment, MSVC marks `expected`
`[[nodiscard]]`, so even the demo's "cannot fail" setup calls must consume the
result — hence its `set_expect_ok` helper.

```cpp
// Complete program — set() is verbatim from include/tinydb/tinydb.hpp
// (namespace tdb, §7.4). Everything it touches — ROWS/COLS/err (§7.1),
// buf_/valid_ (§7.1), the mdspan aliases + cview/mview/at (§7.3) — is
// verbatim from the same header; the class shell is scaffolding.
// Compile with: cl /std:c++latest /W4 /EHsc /I <this-folder>/include <this-file>.cpp
#include <array>       // <- standard library: std::array
#include <cstddef>     // <- standard library: std::size_t
#include <expected>    // <- standard library: std::expected, std::unexpected
#include <mdspan>      // <- standard library: std::mdspan, std::extents, std::layout_left
#include <print>       // <- standard library: std::print

inline constexpr std::size_t ROWS = 16;   // <- chapter-defined, §7.1 (verbatim)
inline constexpr std::size_t COLS = 4;    // <- chapter-defined, §7.1 (verbatim)

enum class err {
    out_of_range,  // row/col index past the table
    not_found,     // row not set
    parse_error,   // malformed record
};                                      // <- chapter-defined, §7.1 (verbatim)

class table {   // <- chapter-defined, §7.1 — skeleton: only what set() touches
    std::array<int, ROWS * COLS> buf_{};   // <- chapter-defined member, §7.1 (verbatim)
    std::array<bool, ROWS> valid_{};       // <- chapter-defined member, §7.1 (verbatim)

    using extents_t  = std::extents<std::size_t, ROWS, COLS>;
    using md_const_t = std::mdspan<const int, extents_t, std::layout_left>;
    using md_mut_t   = std::mdspan<int,       extents_t, std::layout_left>;

    md_const_t cview() const { return md_const_t{buf_.data(), extents_t{}}; }
    md_mut_t   mview()       { return md_mut_t{buf_.data(), extents_t{}}; }

    static constexpr std::array<std::size_t, 2> at(std::size_t r, std::size_t c) {
        return {r, c};
    }

public:
std::expected<void, err> set(std::size_t r, std::size_t c, int v) {
    if (r >= ROWS || c >= COLS) return std::unexpected(err::out_of_range);
    mview()[at(r, c)] = v;         // <- the mdspan write from §7.3
    valid_[r] = true;
    return {};                        // void T: default == VALUE state
}
};   // <- close the skeleton

int main() {
    table t;
    std::print("set(2, 1, 42) ok = {}\n", t.set(2, 1, 42).has_value());   // prints: true
    std::print("set(ROWS, 0, 1) flagged out_of_range = {}\n",
               !t.set(ROWS, 0, 1).has_value());                           // prints: true
}
```

The subtlety is that last line. `set` returns `expected<void, err>`: for a `void`
value type there is nothing to carry, so the default-constructed expected *is* the
value state — `return {};` means **success**. `get` returns `expected<int, err>`,
where the value must travel *inside* the expected, so it returns the mdspan read
itself — and it can name two distinct failures: `out_of_range` (bad index) versus
`not_found` (row never set).

**Check:** why can `set` return a bare `{}` for success while `get` must
`return cview()[at(r, c)];`? → *`set`'s return type is `expected<void, err>` — for
`void` T the default-constructed expected is in the VALUE state, so `{}` **is**
success (the code's own comment: "void T: default == VALUE state"). `get` carries an
`int`, so it must return the value itself. Same `return` shape, opposite jobs.*

## 7.5 `parse_row`: `from_chars` meets a fixed schema

Chapter 05 also made `std::from_chars` the noexcept, allocation-free error producer;
`parse_row` puts it to work on a record like `"10, 20, 30, -40"`. Because the schema
is fixed (§7.1), the record must contain **exactly** `COLS` comma-separated
integers: too few leaves cells silently unset, too many would overwrite — both are
corruption, and both are `parse_error`. Junk fields and trailing text fail the same
way; nothing throws, nothing allocates.

```cpp
// Complete program — the excerpt is the from_chars core of parse_row from
// include/tinydb/tinydb.hpp (namespace tdb, §7.5), verbatim; the function
// shell, the two locals, and the trailing return are scaffolding so the
// fence compiles standalone (the real parse_row loops over the fields).
#include <charconv>     // <- standard library: std::from_chars, std::errc
#include <cstddef>      // <- standard library: std::size_t
#include <expected>     // <- standard library: std::expected, std::unexpected
#include <print>        // <- standard library: std::print
#include <string_view>  // <- standard library: std::string_view

inline constexpr std::size_t COLS = 4;    // <- chapter-defined, §7.1 (verbatim)

enum class err {
    out_of_range,  // row/col index past the table
    not_found,     // row not set
    parse_error,   // malformed record
};                                      // <- chapter-defined, §7.1 (verbatim)

std::expected<void, err> parse_row_core(std::string_view record) {
    std::size_t col = 0;   // <- scaffolding: field counter (the real parse_row declares it before its loop)
    int v = 0;             // <- scaffolding: the field being parsed (declared inside the real loop)
const auto [ptr, ec] = std::from_chars(record.data(),
                                       record.data() + record.size(), v, 10);
if (ec != std::errc{} || ptr == record.data())   // no progress / overflow
    return std::unexpected(err::parse_error);
record = std::string_view(ptr,
    static_cast<std::size_t>(record.data() + record.size() - ptr));
if (col == COLS) return std::unexpected(err::parse_error);  // too many
    return {};   // <- scaffolding: the real parse_row keeps looping; this ends the excerpt in success
}

int main() {
    std::print("junk record  -> parse_error: {}\n", !parse_row_core("x").has_value());   // prints: true
    std::print("clean record -> success:     {}\n",  parse_row_core("10").has_value());   // prints: true
}
```

Two names on that first line deserve a pass:

1. `auto [ptr, ec]` is a **structured binding** — the same spelling Chapter 5 §5.4
   used: it pulls the two members out of the `std::from_chars_result` that `from_chars`
   returns, naming `ptr` *where parsing stopped* and `ec` *why it stopped*.
2. `ec` is a `std::errc`, an error-code enum; `std::errc{}` is its default value —
   "no error" — so `ec != std::errc{}` means the parse failed, and
   `ptr == record.data()` narrows that to "it failed on the very first character".

**Check:** why does `parse_row` demand *exactly* `COLS` fields instead of "at least
`COLS`"? → *Because the table's schema is fixed (§7.1): fewer fields leaves cells
unset, more would overwrite — both are data corruption, so both are `parse_error`.
The demo and the test check all four failure shapes: too few, too many, a junk
field, and trailing text.*

## 7.6 `span` + ranges: the column front door

Here the layout decision pays off. Because a column is `ROWS` consecutive ints,
`column(c)` returns a real `std::span<const int, ROWS>` — a pointer plus a
compile-time size over memory that already exists, zero copies. That makes every
column a first-class range, so chapter 02's `views::filter` / `views::transform`
pipelines run on it directly: the demo filters `column(0)` for values > 40 (exactly
one hit — the 50) and sums `2 * column(1)` to 136 (unset rows contribute 0). One
toolchain note, straight from `main.cpp`: `std::ranges::reduce` is not in this MSVC
yet, so the demo hand-rolls its sum.

```cpp
// Complete program — column() is verbatim from include/tinydb/tinydb.hpp
// (namespace tdb, §7.6); ROWS/COLS/buf_ are verbatim from §7.1. The class
// shell is scaffolding (buf_ public here, private in the real header).
// Compile with: cl /std:c++latest /W4 /EHsc /I <this-folder>/include <this-file>.cpp
#include <array>      // <- standard library: std::array
#include <cstddef>    // <- standard library: std::size_t
#include <print>      // <- standard library: std::print
#include <span>       // <- standard library: std::span

inline constexpr std::size_t ROWS = 16;   // <- chapter-defined, §7.1 (verbatim)
inline constexpr std::size_t COLS = 4;    // <- chapter-defined, §7.1 (verbatim)

class table {   // <- chapter-defined, §7.1 — skeleton
public:
    std::array<int, ROWS * COLS> buf_{};   // <- chapter-defined member, §7.1 (verbatim)

// ============================================================================
// ranges front door: one CONTIGUOUS span per column (column-major!)
// ============================================================================
std::span<const int, ROWS> column(std::size_t c) const {
    return std::span<const int, ROWS>(buf_.data() + c * ROWS, ROWS);
}
};   // <- close the skeleton

int main() {
    table t;
    std::print("column(0).size() = {}\n", t.column(0).size());   // prints: column(0).size() = 16
}
```

**Check:** why does the span carry a *static* extent (`ROWS`) rather than the more
familiar dynamic `std::span<const int>`? → *The shape is fixed at compile time
(§7.1), so the size can live in the type: no runtime length member, no size
mismatch possible — and the view still converts to every range concept the pipelines
need. A dynamic extent would carry information the program already has.*

## 7.7 `std::generator`: lazy row iteration

Chapter 03 built a *push*-based `task<T>` scheduler; `std::generator` is its
*pull*-based sibling — a coroutine that suspends at each `co_yield` and resumes when
the iterator advances. `rows()` streams only the *valid* rows, in order, one
`row_view` at a time: no `vector<row>` is ever built, and an early `break` means the
remaining rows are never even computed. The demo makes laziness measurable (S4): a
hand-rolled generator's body runs **3 of 10** times after consuming 3 values. One
lifetime rule from the header: the coroutine frame captures `this` — consume the
generator while the table is alive.

```cpp
// Complete program — rows() is verbatim from include/tinydb/tinydb.hpp
// (namespace tdb, §7.7); row_view/row are verbatim from §7.2; ROWS/COLS/
// valid_/buf_ are verbatim from §7.1. The class shell is scaffolding
// (valid_/buf_ public here so the demo can mark rows valid; private in the
// real header, where set() does it).
// Compile with: cl /std:c++latest /W4 /EHsc /I <this-folder>/include <this-file>.cpp
#include <array>      // <- standard library: std::array
#include <cstddef>    // <- standard library: std::size_t
#include <generator>  // <- standard library: std::generator
#include <print>      // <- standard library: std::print

inline constexpr std::size_t ROWS = 16;   // <- chapter-defined, §7.1 (verbatim)
inline constexpr std::size_t COLS = 4;    // <- chapter-defined, §7.1 (verbatim)

class table {   // <- chapter-defined, §7.1 — skeleton
public:
    std::array<int, ROWS * COLS> buf_{};   // <- chapter-defined member, §7.1 (verbatim)
    std::array<bool, ROWS> valid_{};       // <- chapter-defined member, §7.1 (verbatim)

    struct row_view {
        const int* data;                  // the column-major buffer
        std::size_t r;

        int operator[](std::size_t c) const { return data[c * ROWS + r]; }
        std::size_t size() const { return COLS; }
    };
    row_view row(std::size_t r) const { return row_view{buf_.data(), r}; }

std::generator<row_view> rows() const {
    for (std::size_t r = 0; r < ROWS; ++r)
        if (valid_[r])
            co_yield row(r);   // <- suspend here; the next ++it resumes the body
}
};   // <- close the skeleton

int main() {
    table t;
    t.valid_[2] = true;   // <- mark rows valid (skeleton: public; the real header does this in set())
    t.valid_[9] = true;
    std::size_t seen = 0;
    for (auto rv : t.rows()) {
        std::print("row {} -> size {}\n", rv.r, rv.size());
        ++seen;
    }
    std::print("rows streamed = {}\n", seen);
}
```

**Check:** what happens to the rows after the one you broke on? → *Nothing — the
coroutine stays suspended at its last `co_yield`, and the loop body never runs
again. That is the difference from returning a `std::vector`, which would have to
materialize every valid row first.*

## 7.8 The payoff: front doors composing

`format_table` is where the front doors meet. It iterates `t.rows()` (the generator
from §7.7), indexes each `row_view` with the strided `operator[]` from §7.2, and
renders with `std::format`'s `{:>8}` right-alignment. No intermediate row container
exists anywhere — the same 64 ints flow generator → `row_view` → `std::format` and
come out as text. That is chapter 02's "views, not copies" principle applied to a
2D structure.

```cpp
// Complete program — the loop is verbatim from format_table in
// include/tinydb/tinydb.hpp (namespace tdb, §7.8); the wrapper function is
// scaffolding (format_table's own shell). table/rows()/row_view/COLS all
// come from the chapter header below.
// Compile with: cl /std:c++latest /W4 /EHsc /I <this-folder>/include <this-file>.cpp
#include <tinydb/tinydb.hpp>   // <- chapter-defined header: table (§7.1), rows() (§7.7), row_view (§7.2), COLS (§7.1)
#include <format>              // <- standard library: std::format
#include <print>               // <- standard library: std::print
#include <string>              // <- standard library: std::string

using namespace tdb;           // <- chapter namespace

std::string render_rows(const table& t) {   // <- scaffolding: format_table's shell
    std::string out;
    for (auto rv : t.rows()) {                                  // <- the generator, §7.7
        out += std::format("{:<4}", std::to_string(rv.r));
        for (std::size_t c = 0; c < COLS; ++c)
            out += std::format("{:>8}", std::to_string(rv[c]));  // <- strided row access, §7.2
        out += '\n';
    }
    return out;   // <- scaffolding: format_table returns the accumulated text
}

int main() {
    table t;
    if (!t.set(0, 0, 1).has_value()) return 1;   // <- set() from §7.4; expected is [[nodiscard]]: consume it
    if (!t.set(0, 1, 2).has_value()) return 1;
    std::print("{}", render_rows(t));
    // prints one line: 0          1       2       0       0
    // (row r=0 left-aligned in 4, cells 1, 2, 0, 0 right-aligned in 8)
}
```

The format strings deserve one pass each:

1. `std::format("{:>8}", x)` substitutes `x` into the text; whatever sits between `{`
   and `}` is a **format-spec** describing how that one argument is rendered.
2. Inside the spec, `>` means *right-align* (its partner `<` is left-align) and `8` is
   the *field width*: the value is padded with spaces to 8 characters.
3. So `{:>8}` lays every cell out right-aligned in an 8-column grid, while the
   row-number column's `{:<4}` left-aligns in width 4 — the table's whole alignment
   story in two specs.

**Check:** why can `format_table` stream rows straight from the generator instead of
collecting them into a `std::vector` first? → *Because `rows()` and `row_view` are
both views: the coroutine suspends between yields, so at most one row is in flight
at a time — only the output string grows, never a row container.*

## 7.9 Bulk import: the SPSC queue + `jthread`

The last front door is chapter 06's: a lock-free single-producer/single-consumer
ring buffer plus a `std::jthread` worker. The queue needs no compare-and-swap
because ownership is strict — the producer only writes `tail_`, the consumer only
writes `head_`, and each *loads the other's* index with `acquire` while publishing
its own with `release`: the memory model **is** the synchronization. A
`static_assert` at the top of the class enforces the power-of-two size the mask
`t & (N - 1)` requires. The main thread pushes 1000 `op`s (yielding while the ring
is full); the worker pops each one and applies it through the `expected`-checked
`set` from §7.4 — the capstone's pieces interacting across a thread boundary. When
the queue drains *and* `all_pushed` is observed (an acquire/release pair), the
worker breaks; `join()` returns before the demo verifies every cell holds the *last*
index that mapped to it (S6).

The snippet's `N` needs an introduction first:

1. `op_queue` is a class template — `template<std::size_t N> class op_queue` — so `N`
   is the ring's **capacity**, fixed by the user at the instantiation site
   (`op_queue<128>` in the demo and tests).
2. The class's `static_assert` forces `N` to be a power of two, which makes `N - 1` a
   **bit mask** of all the low bits (for 128: `0b01111111`).
3. `t & (N - 1)` keeps exactly those low bits — a cheap way to wrap any counter into
   `0 .. N-1`, i.e. modulo `N` without the division — which is why the slot write reads
   `buf_[t & (N - 1)] = o;`.

```cpp
// Complete program — try_push() is verbatim from include/tinydb/tinydb.hpp
// (namespace tdb, §7.9). op and the op_queue members are verbatim from the
// same section; the class shell is scaffolding.
#include <array>      // <- standard library: std::array
#include <atomic>     // <- standard library: std::atomic
#include <cstddef>    // <- standard library: std::size_t
#include <optional>   // <- standard library: std::optional
#include <print>      // <- standard library: std::print

struct op {   // <- chapter-defined, §7.9 (verbatim)
    std::size_t r = 0, c = 0;
    int v = 0;
};

template<std::size_t N>
class op_queue {   // <- chapter-defined, §7.9 — skeleton: only what try_push() touches
    static_assert(N >= 2 && (N & (N - 1)) == 0, "power of two");
    std::array<std::optional<op>, N> buf_;
    std::atomic<std::size_t> head_{0};
    std::atomic<std::size_t> tail_{0};

public:
bool try_push(op o) noexcept {
    const std::size_t h = head_.load(std::memory_order_acquire);  // <- the consumer's index
    const std::size_t t = tail_.load(std::memory_order_relaxed);  // <- your own: relaxed suffices
    if (t + 1 == h) return false;
    buf_[t & (N - 1)] = o;
    tail_.store(t + 1, std::memory_order_release);                // <- publish
    return true;
}
};   // <- close the skeleton

int main() {
    op_queue<4> ring;   // <- N = 4: the power-of-two capacity the static_assert demands
    std::print("try_push into an empty ring = {}\n", ring.try_push(op{1, 2, 3}));   // prints: true
}
```

`bool try_push(op o) noexcept` — the trailing `noexcept` is a **function qualifier**,
in three steps:

1. It promises this function never throws; if it did anyway, the program calls
   `std::terminate` instead of unwinding the stack.
2. `try_push` can promise it because every line only touches pre-allocated state — the
   ring array and two atomics — with no allocation and no throw path.
3. Failure is reported the `noexcept` way: by return value — `false` when the ring is
   full — never by exception.

```cpp
// Complete program — the worker loop is verbatim from demo07's main.cpp
// (scenario S6); table, op, op_queue and set() come from the chapter header
// include/tinydb/tinydb.hpp (namespace tdb). Compile with:
//   cl /std:c++latest /W4 /EHsc /I <this-folder>/include <this-file>.cpp
#include <tinydb/tinydb.hpp>   // <- chapter-defined header: table (§7.1), op/op_queue (§7.9), set (§7.4)
#include <atomic>              // <- standard library: std::atomic
#include <print>               // <- standard library: std::print
#include <thread>              // <- standard library: std::jthread, std::this_thread::yield

using namespace tdb;           // <- chapter namespace

int main() {
    table store;                          // <- the table being imported into (main.cpp S6)
    op_queue<128> q;                      // <- chapter-defined, §7.9: ring capacity N = 128
    std::atomic<bool> all_pushed{false};  // <- main.cpp S6: "producer done" flag
    int bad_sets = 0;                     // <- main.cpp S6: count of failed set() calls

    std::jthread writer = std::jthread([&] {
        op o;
        for (;;) {
            if (q.try_pop(o)) {
                if (!store.set(o.r, o.c, o.v).has_value()) ++bad_sets;
            } else if (all_pushed.load(std::memory_order_acquire)) {
                break;                          // queue drained, all in
            } else {
                std::this_thread::yield();
            }
        }
    });

    for (std::size_t r = 0; r < ROWS; ++r)     // <- push every cell once (the demo pushes 1000 ops)
        for (std::size_t c = 0; c < COLS; ++c)
            while (!q.try_push(op{r, c, static_cast<int>(r * COLS + c)}))
                std::this_thread::yield();
    all_pushed.store(true, std::memory_order_release);
    writer.join();
    std::print("bad_sets = {}\n", bad_sets);   // prints: bad_sets = 0
}
```

The jthread line packs two pieces of syntax:

1. `std::jthread([&] { … })` constructs a thread whose entry function is the lambda
   that follows; `std::jthread` runs it on a new thread and joins it in its own
   destructor (Chapter 6 §6.7).
2. `[&]` is the **capture list**: every outer-scope variable the body names — `q`,
   `store`, `all_pushed` — is captured *by reference*, so the lambda operates on the
   originals, not copies.
3. By-reference capture is safe here only because the enclosing scope `join()`s the
   worker before it ends — the referenced objects outlive every access the thread
   makes.

**Check:** why `memory_order_acquire` on the *other* thread's index but `relaxed`
on your own? → *Your own index is only ever written by you — no cross-thread
visibility needed, so `relaxed` suffices. The other side's index must be
acquire-loaded to pair with their release-store and see the payload they wrote
before publishing (ch06's message-passing pattern).*

## 7.10 Run it yourself

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure   # the CTest target
.\build\Release\demo07.exe                              # the demo
```

The CMake target already passes `/std:c++latest /W4` on MSVC — `mdspan`,
`expected`, and `generator` all need it. Expect `test07: OK (all checks passed)`
from ctest, and from the demo six scenario lines (S1–S6: expected access, parsing,
ranges, generator laziness measured at 3-of-10, the formatted table, and the 1000-op
`jthread` import), ending with `demo07: all in-demo checks passed` and exit code 0 —
any failed `DEMO_CHECK` prints to stderr and exits 1 instead.

## 7.11 ❓ Interview

**Q: Why is this table column-major, and what does that buy you?** — A: The hot
access pattern chose the layout: columns are analyzed in bulk, so column-major makes
each column `ROWS` consecutive ints — a real `std::span` (§7.6) — while rows pay a
strided `operator[]` (§7.2). `mdspan`'s `layout_left` is the same choice spelled in
the type (§7.3).

**Q: What does `return {};` mean in a function returning `std::expected<void, err>`?**
— A: Success. For a `void` value type the default-constructed expected *is* the
value state — there is no value to carry, so "constructed" means "succeeded". The
non-void sibling `expected<int, err>` carries its value inside the expected, which
is why `get` returns the read itself (§7.4).

**Q: Why can't you write `view[r][c]` on this `mdspan`?** — A: Chained `operator[]`
is C++26; on this toolchain you index with a single subscript —
`view[std::array<std::size_t, 2>{r, c}]` — which is exactly what the header's
`at(r, c)` helper packages up (§7.3).

**Q: What makes the SPSC queue lock-free without a compare-and-swap?** — A: Strict
ownership: the producer only writes `tail_`, the consumer only writes `head_`, so
each index has exactly one writer. Acquire-load the other's index, release-store
your own — the memory model *is* the synchronization (§7.9, as proven in ch06).

**Q: Why does `rows()` return a `generator` instead of a `vector<row_view>`?** — A:
Laziness: the coroutine suspends at each `co_yield`, so nothing is materialized and
an early `break` costs nothing — the demo measures 3-of-10 body executions. A vector
would force every valid row to exist up front (§7.7).

**Q: Why `std::jthread` rather than `std::thread`?** — A: Its destructor requests
stop and joins, so you cannot leak a running thread or hit `std::terminate` from a
forgotten detach. Here the worker also exits by protocol: the `all_pushed` drain
flag plus an explicit `join()` before verification (§7.9).

---

## Where the code lives

| File | What it shows |
|---|---|
| `include/tinydb/tinydb.hpp` | The whole table: the column-major buffer and `row_view`, the `mdspan` aliases + `at()` indexing quirk, `expected`-based `set`/`get`/`parse_row`, the `column()` span, the `rows()` generator, `format_table`, and the SPSC `op_queue` with its power-of-two `static_assert`. |
| `main.cpp` | `demo07` — scenarios S1–S6: expected access, parsing, ranges pipelines, generator laziness made measurable, the formatted table, and the 1000-op `jthread` bulk import; always-active `DEMO_CHECK`s (not `assert`) so failures survive Release builds. |
| `tests/test07.cpp` | The CTest target — re-checks the same matrix at runtime (its concurrency scenario uses 500 ops); `ctest` goes red if anything breaks. |
| `CMakeLists.txt` | The build: `/std:c++latest /W4 /permissive-` on MSVC (required by `mdspan`/`expected`/`generator`), `demo07` + `test07` targets. |
