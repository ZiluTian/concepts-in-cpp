# Chapter 08 — Resource management, measured (`resource-management`)

> 🎯 **The one sentence:** a resource is acquired in a constructor and released in a
> destructor — the object's lifetime *is* the resource's lifetime — and this chapter
> builds RAII guards for heap buffers, Windows file handles, and locks, then **measures**
> with live counters that nothing leaks. Read §8.1–§8.9 to learn the discipline, §8.10 to
> run it, §8.11 to test yourself.

**How to read this chapter:** each section is bite-sized — a plain-English explanation,
a small snippet taken verbatim from the code, and a **Check:** question with the answer
right after it. Don't scroll past a Check without answering it in your head.

---

## 8.1 RAII: acquire in the ctor, release in the dtor

The perennial interview question — *"how does your code avoid leaking memory or
handles?"* — has one answer: **never release manually**. Give every resource an owner
whose constructor acquires it and whose destructor releases it. C++ guarantees the
destructor runs on *every* way out of a scope — return, `break`, and `throw` alike — so
the release can't be forgotten. `heap_buffer` is the pattern hand-rolled over
`new[]`/`delete[]` so you can see the mechanism:

```cpp
template<class T>
class heap_buffer {
    T* p_ = nullptr;
    std::size_t n_ = 0;
    static inline std::atomic<long> live_blocks{0};

public:
    explicit heap_buffer(std::size_t n) : p_(new T[n]()), n_(n) { ++live_blocks; } // <- acquire in the ctor
```

The other half is `~heap_buffer() { release(); }`, where the private `release()` does
the `delete[]`. The object's lifetime and the buffer's lifetime are now the same thing.

**Check:** why bind release to the destructor instead of a manual `close()`/`free()`
call at the end of the function? → *Because a manual call is skipped by every early
exit — `return`, `break`, or `throw`. The destructor is the one place the language
guarantees execution on all of them.*

## 8.2 The rule of five: copying is banned, moving is allowed

If two `heap_buffer`s could copy each other's pointer, both destructors would `delete[]`
the same block — a double-free, exactly like a double-close of a file handle. So the
copy pair is **deleted**, and ownership can only be *transferred* with `std::move`:

```cpp
heap_buffer(const heap_buffer&) = delete;              // <- no copying: one owner only
heap_buffer& operator=(const heap_buffer&) = delete;

heap_buffer(heap_buffer&& o) noexcept : p_(o.p_), n_(o.n_) {
    o.p_ = nullptr;                                    // <- source parked empty, safe to destroy
    o.n_ = 0;
}
```

That's the rule of five (dtor + copy pair + move pair) told as one ownership story:
here you *do* write all five — and the moved-from object is left in a valid, empty
state so its destructor is a no-op. (A class that merely *owns* `unique_ptr`s or
`std::string`s needs none of them — that's the rule of zero.)

**Check:** why does the move ctor set `o.p_ = nullptr` instead of leaving the source
alone? → *So the source's destructor sees an empty pointer and skips `delete[]`. Two
owners of one pointer means a double-free; parking the source on empty keeps exactly
one owner.*

## 8.3 Live counters: "no leak" as a measurement, not a belief

A guard that *might* leak is just as bad as no guard. So every resource in this chapter
is instrumented: a `static inline std::atomic<long>` counter shared by **all** instances
of the type goes up in the ctor and down in the release path. "No leak" then becomes a
fact you can check — `live_block_count() == 0` after the scope ends:

```cpp
void release() noexcept {
    if (p_) { delete[] p_; --live_blocks; }   // <- only decrement if we still own it
    p_ = nullptr;
    n_ = 0;
}
```

`file_handle` counts live `HANDLE`s the same way (`live_handle_count()`), and the
`shared_ptr` fixtures in §8.8 count live objects — the leak is *watched happen*, then
*watched get fixed*.

**Check:** why is the counter `static` (one per type) rather than a per-object member? →
*Leaks are about the total number of outstanding resources. A per-instance counter can
only ever be 1; a type-wide counter lets the demo assert "back to 0 after the scope",
which is the actual no-leak claim.*

## 8.4 Exception safety: a throw can't skip the destructor

This is the actual point of RAII. Without it, `new` + manual `delete` leaks on *every*
`throw` in between. With it, the demo's `risky` lambda acquires a buffer and then throws
mid-scope — and the counter still comes back to 0:

```cpp
auto risky = [](int n) -> long long {
    heap_buffer<int> buf(n);                     // resource acquired
    for (int i = 0; i < n; ++i) buf[i] = i * i;
    if (n % 2) throw std::runtime_error("odd counts not supported"); // <- throw AFTER acquiring
    return buf[n - 1];
};
```

When the exception unwinds the scope, `buf`'s destructor runs anyway, so the block is
freed and `live_block_count()` is back to 0 before the `catch`. Destructors of multiple
resources run in **reverse order of construction** (LIFO) — the same guarantee §8.9
relies on for locks.

**Check:** what would go wrong if `file_handle`'s ctor failed *after* it had already
incremented the live counter? → *A failed ctor that acquired nothing must not be counted:
the counter would lie, and "back to 0" would never hold. The code increments only after
`CreateFileW` succeeds — acquire-then-count, never count-then-fail.*

## 8.5 `file_handle`: the Windows "file descriptor"

POSIX code guards an `int fd` (sentinel `-1`); on Windows the resource is a `HANDLE`
(sentinel `INVALID_HANDLE_VALUE`). Same discipline, different resource type. The ctor
calls `CreateFileW`, and on failure it **throws** — the Win32 `GetLastError()` becomes a
real `std::error_code`, so a magic sentinel can't flow through the call chain:

```cpp
explicit file_handle(const wchar_t* path,
                     DWORD access = GENERIC_READ,
                     DWORD share = FILE_SHARE_READ) {
    h_ = CreateFileW(path, access, share, nullptr,
                     OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h_ == INVALID_HANDLE_VALUE)                       // <- the sentinel marks failure
        throw std::system_error(
            std::error_code{static_cast<int>(::GetLastError()), std::system_category()},
            "CreateFileW failed");
    ++live_handles;                                       // counted only on success
}
```

The header even sketches the POSIX twin (`fd_guard` over `open`/`close`) in a comment —
same five functions, different resource.

**Check:** why throw `std::system_error` instead of returning `INVALID_HANDLE_VALUE`
for the caller to check? → *Because a caller can forget to check a sentinel, and a
forgotten check is a silent bug. An exception can't be ignored — it propagates to a
handler or terminates.*

## 8.6 Idempotent close: the sentinel is the guard's memory

`CloseHandle` on an already-closed handle is undefined behavior, so the guard must
remember whether it still owns the handle. The sentinel *is* that memory: `close()`
acts only when the handle isn't already the sentinel, and restores it afterward — which
makes calling `close()` twice (explicitly, then again from the destructor) safe:

```cpp
void close() noexcept {
    if (h_ != INVALID_HANDLE_VALUE) {    // <- the sentinel is the guard's memory
        ::CloseHandle(h_);
        --live_handles;
        h_ = INVALID_HANDLE_VALUE;
    }
}
```

The demo calls `moved.close(); moved.close();` on purpose — the second call is a no-op,
and the live-handle count proves the handle was closed exactly once.

**Check:** why is move-assignment allowed to call `close()` on itself before taking the
other guard's handle? → *Move-assign may be invoked on an object that already owns
something; releasing the old resource first is the only way to avoid leaking it.
Self-assignment is checked with `if (this != &o)`.*

## 8.7 `unique_ptr` with custom deleters: the deleter is part of the type

Not every resource is released by `delete`. `free`, `fclose`, `CloseHandle`… each needs
its own release call, and `std::unique_ptr` generalizes: **any** callable with the
matching signature can be the deleter. Here's a *stateful* one — it counts frees:

```cpp
struct counting_free {
    std::atomic<long>* f;
    void operator()(int* p) const { if (p) { ++(*f); std::free(p); } }
};
```

Pair it with a `malloc`'d pointer and the deleter runs exactly once, at scope exit:

```cpp
std::unique_ptr<int, counting_free> p(raw, counting_free{&frees});
//                 ^ the deleter type is part of the pointer's type
```

The C-stdio version is the same trick with a function pointer:
`std::unique_ptr<FILE, decltype(&std::fclose)> fp(std::fopen(fpath, "w"), &std::fclose);`
Note these are *different types* from plain `unique_ptr<int>` — that's the interview
point: "the deleter is part of the type", which is why stateful deleters (and a counter
inside one!) work at all.

**Check:** why can't `unique_ptr<int, counting_free>` and `unique_ptr<FILE, decltype(&fclose)>`
be the same type? → *The deleter is a template parameter and a member of the object, so
it changes the type itself. Two different deleters ⇒ two unrelated pointer types, even
if both point at raw memory.*

## 8.8 `shared_ptr` cycles: the leak the type system can't see

`shared_ptr` refcounting frees an object when the last strong reference drops — unless
two objects hold strong references to *each other*. The fixtures wire up exactly that:

```cpp
struct parent_cyclic {
    static inline std::atomic<long> live{0};
    parent_cyclic() { ++live; }
    ~parent_cyclic();
    std::shared_ptr<child_cyclic> child;   // strong ref
};
struct child_cyclic {
    static inline std::atomic<long> live{0};
    child_cyclic() { ++live; }
    ~child_cyclic();
    std::shared_ptr<parent_cyclic> parent; // strong ref back — a cycle
};
```

After the last external `shared_ptr` dies, each object's only remaining reference is the
*other's* — neither count ever reaches 0, neither destructor runs, and the live counters
stay pinned at `(1, 1)` for the process lifetime. The fix is the classic one: the back
edge observes instead of owning — `std::weak_ptr<parent_acyclic> parent;` — and the
acyclic pair's counters drop to `(0, 0)`.

**Check:** why doesn't the cycle show up as an error from the compiler or a warning at
runtime? → *Every refcount is internally consistent; the graph just never reaches zero.
The type system tracks reference counts, not cycles — you find them by measuring (live
counters) or by making one edge weak.*

## 8.9 Locks are resources too

A mutex is "acquire in ctor, release in dtor" all the way down: `std::lock_guard` locks
on construction and unlocks on destruction, so the unlock happens on early return
*and* across exceptions. This chapter also hand-rolls a scoped flag to prove the idea
generalizes to any enter/exit pair:

```cpp
struct enter_cs {                               // a scoped flag
    explicit enter_cs(std::atomic<long>& d) : d_(d) { ++d_; }
    ~enter_cs() { --d_; }
    std::atomic<long>& d_;
};
auto work = [&]() {
    std::lock_guard<std::mutex> lock(m);        // resource #1: the mutex
    enter_cs in(inside);                        // resource #2: the flag
    DEMO_CHECK(inside.load() == 1);
    // (function ends here: both release, reverse order of acquisition)
};
```

When `work()` returns — or throws, as the demo's second case does with
`std::unique_lock` — both resources release in reverse order of acquisition, so the
counter is back to 0 either way. (`unique_lock` is the movable, manually unlockable
variant; the discipline is identical.)

**Check:** if a function acquires a `lock_guard` and then a second lock, which is
unlocked first? → *The second one. Destruction is reverse order of construction, so
locks unwind in the exact opposite order they were taken — which is also why you acquire
in a consistent order to avoid deadlock.*

## 8.10 Run it yourself

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure   # the CTest target
.\build\Release\demo08.exe                              # the demo
```

The demo prints one line per scenario — S1 buffer moves (live blocks back to 0),
S2 throw mid-scope (counter back to 0), S3 open/read/move/idempotent-close, S4 custom
deleters (1 alloc / 1 free counted), S5 the cycle leak `(1,1)` vs the weak fix `(0,0)`,
S6 locks released on return and on exception — then `demo08: all in-demo checks passed`
and exits 0. If any in-demo check fails, `DEMO_CHECK` prints the failing condition and
exits 1 (it's a real check, not `assert`, so it survives Release builds). `ctest` prints
`test08: OK (all checks passed)` when the same behavior holds under the test harness.

## 8.11 ❓ Interview

**Q: What is RAII, in one sentence?** — Acquire the resource in a constructor, release
it in the destructor, so the object's lifetime *is* the resource's lifetime and the
release runs on every exit path, including exceptions (§8.1, §8.4).

**Q: Rule of five vs. rule of zero — when do you write which?** — You write the five
(destructor, copy pair, move pair) when the class directly owns a raw resource, like
`heap_buffer` — and there you *delete* the copy pair and define the move pair (§8.2).
If the class only owns RAII members (`unique_ptr`, `string`…), write none of them (§8.7).

**Q: Why delete the copy constructor of a guard instead of copying the pointer?** —
Two owners of one handle means a double-close/double-free — UB. Ownership can be
*transferred* (`std::move`) but never *duplicated*; the moved-from object is parked on
the sentinel so it's safe to destroy (§8.2, §8.6).

**Q: What does a custom deleter buy you, and why is "the deleter is part of the type"
the precise mechanism?** — It makes any C release function (`free`, `fclose`,
`CloseHandle`) RAII-able. The deleter is a template parameter stored in the object, so
`unique_ptr<int, counting_free>` and `unique_ptr<FILE, decltype(&fclose)>` are distinct
types — and a stateful deleter can carry a counter (§8.7).

**Q: What is a `shared_ptr` reference cycle and how do you fix it?** — Two objects
holding strong refs to each other keep each other's refcount above zero forever, so
neither is ever destroyed. Break the cycle by making the back edge a `weak_ptr` —
"observe, don't own" (§8.8).

**Q: What happens to a `lock_guard` if the critical section throws?** — The destructor
still runs during stack unwinding, so the mutex is unlocked and the scope's flag
releases — in reverse order of acquisition. That's why you never hand-unlock (§8.9).

---

## Where the code lives

| File | What it shows |
|---|---|
| `include/raii/raii.hpp` | The whole toolkit: `heap_buffer<T>` (rule of five + live-block counter), `file_handle` (move-only `HANDLE` guard, throwing ctor, idempotent close), the `parent/child` cyclic-vs-acyclic `shared_ptr` fixtures, and the POSIX `fd_guard` sketch in comments. |
| `main.cpp` | `demo08` — scenarios S1–S6: moves, throw-after-acquire, file open/read/move, custom deleters, the cycle leak vs. the weak fix, locks as resources; always-active `DEMO_CHECK`s (not `assert`) so failures survive Release builds. |
| `tests/test08.cpp` | The CTest target — re-checks every claim at runtime with a plain `check()` counter; prints `test08: OK` or lists failures and exits non-zero. |
| `CMakeLists.txt` | Builds `demo08` + `test08` with `/std:c++latest /W4 /EHsc` under MSVC and registers `test08` with CTest. |
