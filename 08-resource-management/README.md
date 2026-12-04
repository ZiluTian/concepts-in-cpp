# 08 — Resource Management: RAII, buffers, and file handles

The one rule that answers the perennial C++ interview question
*“how does your code avoid leaking memory / handles / locks?”*:

> **A resource is acquired in a constructor and released in a destructor,
> and the object's lifetime IS the resource's lifetime.**
> That discipline is called **RAII** (Resource Acquisition Is
> Initialization), and it is what makes C++ exception-safe.

Every other topic in this chapter is a consequence of that rule:

| resource | C / POSIX spelling | RAII form in this chapter |
|---|---|---|
| heap buffer | `new[]` / `delete[]` | `heap_buffer<T>` (move-only, live counter) |
| file, POSIX | `int fd = open(); … close(fd);` | `fd_guard` (the `#ifdef` sketch in the header) |
| file, Windows (here) | `HANDLE CreateFileW(); … CloseHandle();` | `file_handle` (move-only, idempotent close) |
| C stream | `FILE* fopen(); … fclose();` | `unique_ptr<FILE, decltype(&fclose)>` |
| C buffer | `malloc(); … free();` | `unique_ptr<T, counting_free>` (stateful deleter) |
| mutex | `pthread_mutex_lock/unlock` | `lock_guard` / `unique_lock` |
| "enter/exit" flag | manual enter + exit | custom `enter_cs` (ctor = enter, dtor = exit) |

## The mechanics, made measurable

Two properties make RAII an *interview-grade* answer instead of a slogan:

1. **Move-only ownership.** A guard for a handle/fd/pointer deletes its copy
   ctor/assignment: copying the guard would double-close (a double-close is
   to a handle what a double-free is to memory). Ownership can be
   *transferred* (`std::move`) but never *duplicated* — the same rule
   `std::unique_ptr` encodes.
2. **Measurable release.** The demo and test instrument every resource with
   a `static inline std::atomic<long>` live counter: “no leak” is checked
   with `live_block_count() == 0` after the scope ends, not asserted.

## Exception safety — the actual point

Without RAII, `new`/`open`/`lock` + manual `delete`/`close`/`unlock` is a
leak on every `throw` between acquisition and release:

```cpp
auto* buf = new int[n];
do_work_that_may_throw();   // throw here => the delete never runs
delete[] buf;
```

RAII makes the release **unreachable-by-accident**: the destructor runs on
*every* way out of the scope — return, break, `throw` — in reverse order of
construction (LIFO). S2/S6 demonstrate it; the live counters are the proof.

## The Windows "file descriptor"

POSIX: an fd is an `int` (sentinel `-1`); Windows: a `HANDLE` (sentinel
`INVALID_HANDLE_VALUE`). `file_handle` shows the guard pattern for the
Windows type:

- ctor: `CreateFileW`; on failure **throw `std::system_error`** (the
  Win32 `GetLastError()` becomes the `error_code`) — no magic `-1` flowing
  through the call chain;
- move ctor/assign: transfer the `HANDLE`, park the source on the sentinel
  (a moved-from guard is safe to destroy);
- `close()` is **idempotent**: `CloseHandle` on an already-closed handle is
  undefined behavior, so the guard must remember whether it still owns the
  handle (the sentinel is the memory of that).

## `unique_ptr` custom deleters — the deleter is part of the TYPE

`unique_ptr<FILE, decltype(&fclose)>` and `unique_ptr<int, counting_free>`
show the general form: any callable with a matching signature can be the
deleter, and stateful deleters (a counter!) work because the deleter is a
member of the pointer object. The two `unique_ptr` specializations above are
*different types* — that is the “the deleter is part of the type”
interview point.

## The `shared_ptr` reference cycle

S5 builds `parent ⇄ child` with strong pointers both ways: after the last
external `shared_ptr` drops, each object still holds a strong reference to
the other, so neither refcount reaches zero and neither destructor runs —
a leak the compiler cannot see. The fix is the classic one: one side holds
a `weak_ptr` (“observe, don't own”). Both pairs are instrumented with live
counters so the leak (stays at 1,1) and the fix (drops to 0,0) are
measured.

## Demo transcript (what the checks assert)

- **S1 — heap buffer:** 1000 ints, `live_block_count()` 0 → 1; move leaves
  the source empty and allocates nothing; move-assignment releases the old
  block; scope exit → 0.
- **S2 — exception safety:** `risky(101)` throws after allocating; the
  counter is back to 0 (dtor ran); `risky(99) == 9801` happy path.
- **S3 — file handle:** write a temp file with `ofstream` (RAII itself),
  open with `file_handle` (live 0 → 1), read back exactly 16 bytes,
  move the handle, double-`close()` (idempotent), live back to 0; opening a
  missing file throws `std::system_error`.
- **S4 — custom deleters:** `malloc` + `counting_free` → exactly 1 free at
  scope exit; `FILE*` closed by its `fclose`-deleter, contents verified.
- **S5 — cycles:** strong cycle stays alive (1,1 — the leak, on purpose);
  weak back-reference releases (0,0).
- **S6 — locks as resources:** `lock_guard` + a custom scoped flag; both
  release on early return *and* across a `throw` (reverse order of
  acquisition).

## Build & run (standalone)

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\demo08.exe
```

One-line no-CMake build:

```powershell
cmd /c "call ""C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"" >NUL && cl /nologo /std:c++latest /EHsc /W4 main.cpp /I include /Fe:demo08.exe && demo08.exe"
```

## Key interview takeaways

- **The rule of zero / rule of five:** RAII wrappers let you *not* write
  ctors/dtors at all (rule of zero) by owning resources that manage
  themselves — or, when you do (this chapter), all five (destructor, move
  ctor/assign, and the deleted copy pair) come as one coherent ownership
  story.
- **“Who owns it?” is the first ownership question** for every pointer/handle
  you see: `unique_ptr`-like (sole owner, move-only), `shared_ptr`-like
  (shared, watch for cycles), or non-owning (`span`, `weak_ptr`, raw ref).
- **Sentinels are the guard's memory:** `-1` fd / `INVALID_HANDLE_VALUE`
  are what make idempotent close and safe move-from possible.
- **Failure is an exception, not a magic value:** `file_handle`'s ctor
  throws `system_error` carrying the OS error code — the caller can't
  forget to check.
- **Custom deleters make RAII universal:** any C API (`free`, `fclose`,
  `CloseHandle`, `cudaFree`, …) becomes RAII-able by wrapping its release
  function; the deleter being *part of the type* is the precise mechanism.
- **A `shared_ptr` cycle is a leak the type system won't catch** — the
  `weak_ptr` on the back edge (“observe, don't own”) is the standard fix,
  and the live counters in S5 make both worlds visible.
