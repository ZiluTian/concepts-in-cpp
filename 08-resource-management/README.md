# Chapter 08 — Resource management, measured (`resource-management`)

> 🎯 **The one sentence:** a resource is acquired in a constructor and released in a
> destructor — the object's lifetime *is* the resource's lifetime — and this chapter
> builds RAII guards for heap buffers, Windows file handles, and locks, then **measures**
> with live counters that nothing leaks. Read §8.1–§8.9 to learn the discipline, §8.10 to
> run it, §8.11 to test yourself.

**How to read this chapter:** each section is bite-sized — a plain-English explanation,
a small snippet taken verbatim from the code, and a **Check:** question with the answer
right after it. Don't scroll past a Check without answering it in your head.
Every ```cpp fence below is a complete program that compiles and runs standalone: the
chapter's own lines appear verbatim inside it, and `// <-` comments give every other
name's provenance (standard library header, this chapter's header with its section, or
demo08's main.cpp).

---

## 8.1 RAII: acquire in the ctor, release in the dtor

The perennial interview question — *"how does your code avoid leaking memory or
handles?"* — has one answer: **never release manually**. Give every resource an owner
whose constructor acquires it and whose destructor releases it. C++ guarantees the
destructor runs on *every* way out of a scope — return, `break`, and `throw` alike — so
the release can't be forgotten. `heap_buffer` is the pattern hand-rolled over
`new[]`/`delete[]` so you can see the mechanism:

```cpp
// Complete program — everything shown is verbatim from
// include/raii/raii.hpp (namespace rm, §8.1); the members after the ctor
// (~heap_buffer, release, live_block_count) complete the class and are
// verbatim from the same header — they are the "other half" §8.1 promises.
#include <atomic>     // <- standard library: std::atomic
#include <cstddef>    // <- standard library: std::size_t
#include <print>      // <- standard library: std::print

namespace rm {        // <- chapter namespace (§8.1)

template<class T>
class heap_buffer {
    T* p_ = nullptr;
    std::size_t n_ = 0;
    static inline std::atomic<long> live_blocks{0};

public:
    explicit heap_buffer(std::size_t n) : p_(new T[n]()), n_(n) { ++live_blocks; } // <- acquire in the ctor

    ~heap_buffer() { release(); }                                          // <- raii.hpp: the other half
    T& operator[](std::size_t i) { return p_[i]; }                         // <- raii.hpp (verbatim)
    static long live_block_count() noexcept { return live_blocks.load(); } // <- raii.hpp (verbatim)

private:
    void release() noexcept {                                              // <- raii.hpp §8.3 (verbatim)
        if (p_) { delete[] p_; --live_blocks; }
        p_ = nullptr;
        n_ = 0;
    }
};

} // namespace rm

int main() {
    {
        rm::heap_buffer<int> a(4);                    // ctor: new[4] + counter up
        std::print("inside scope: live_blocks = {}\n",
                   rm::heap_buffer<int>::live_block_count());   // prints: inside scope: live_blocks = 1
    }                                                 // dtor ran on scope exit: delete[] + counter down
    std::print("after scope:  live_blocks = {}\n",
               rm::heap_buffer<int>::live_block_count());       // prints: after scope:  live_blocks = 0
}
```

The skeleton, line by line:

1. `template<class T>` declares `heap_buffer` a **class template**: `T` is a placeholder
   type, and every use — `heap_buffer<int>` — substitutes it. One blueprint,
   instantiated per element type.
2. `T* p_` and `std::size_t n_` are the two members that *are* the ownership: a raw
   pointer to the acquired block and its length; `= nullptr` / `= 0` are default member
   initializers, so a freshly constructed member starts empty.
3. `static inline std::atomic<long> live_blocks{0};` is a **static member** — one shared
   by all instances of the class, not one per object. `inline` (C++17) lets the
   definition live in the header and be shared across translation units, and
   `std::atomic<long>` makes the counter's updates indivisible across threads.

And the constructor line:

1. `explicit` blocks implicit conversion: `heap_buffer<int> b = 1000;` is a compile
   error — the acquisition must be written as a construction.
2. `: p_(new T[n]()), n_(n)` is the **member initializer list**: `p_` is initialized
   from `new T[n]()` and `n_` from `n`, before the body runs.
3. The trailing `()` in `new T[n]()` **value-initializes** the elements: for `int`, all
   `n` slots start at zero.
4. The body `{ ++live_blocks; }` only counts the acquisition — releasing is the
   destructor's job, next paragraph.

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
// Complete program — the copy/move block is verbatim from
// include/raii/raii.hpp (namespace rm, §8.2); p_/n_/live_blocks and the ctor
// are verbatim from §8.1. The class shell around them is scaffolding.
#include <atomic>     // <- standard library: std::atomic
#include <cstddef>    // <- standard library: std::size_t
#include <print>      // <- standard library: std::print
#include <utility>    // <- standard library: std::move

namespace rm {        // <- chapter namespace

template<class T>
class heap_buffer {   // <- chapter-defined, §8.1 — skeleton: §8.1 members + the §8.2 block
    T* p_ = nullptr;
    std::size_t n_ = 0;
    static inline std::atomic<long> live_blocks{0};

public:
    explicit heap_buffer(std::size_t n) : p_(new T[n]()), n_(n) { ++live_blocks; } // <- §8.1 (verbatim)

heap_buffer(const heap_buffer&) = delete;              // <- no copying: one owner only
heap_buffer& operator=(const heap_buffer&) = delete;

heap_buffer(heap_buffer&& o) noexcept : p_(o.p_), n_(o.n_) {
    o.p_ = nullptr;                                    // <- source parked empty, safe to destroy
    o.n_ = 0;
}

    ~heap_buffer() { release(); }                      // <- raii.hpp (verbatim)
    T* data() noexcept { return p_; }                  // <- raii.hpp (verbatim)
    std::size_t size() const noexcept { return n_; }   // <- raii.hpp (verbatim)
    static long live_block_count() noexcept { return live_blocks.load(); } // <- raii.hpp (verbatim)

private:
    void release() noexcept {                          // <- raii.hpp §8.3 (verbatim)
        if (p_) { delete[] p_; --live_blocks; }
        p_ = nullptr;
        n_ = 0;
    }
};

} // namespace rm

int main() {
    rm::heap_buffer<int> a(4);
    rm::heap_buffer<int> b(std::move(a));       // ownership transferred: a's block moves to b
    std::print("a.data() == nullptr: {}\n", a.data() == nullptr);   // prints: a.data() == nullptr: true
    std::print("b.size(): {}\n", b.size());                       // prints: b.size(): 4
    std::print("live_blocks (move allocated nothing): {}\n",       // prints: live_blocks (move allocated nothing): 1
               rm::heap_buffer<int>::live_block_count());
}
```

Reading the declarations part by part:

1. `= delete` after a signature marks the function **deleted**: the name still exists,
   but any call to it is a compile error. That is how "copying is banned" becomes a
   type-system fact, not a convention.
2. `heap_buffer(heap_buffer&& o)` is the **move constructor**. The parameter
   `heap_buffer&& o` is an **rvalue reference**: it binds to objects whose ownership is
   being handed over — what `std::move(a)` produces — and never to plain lvalues.
   (`std::move` itself moves nothing; it only casts `a` to an rvalue reference so this
   `&&` parameter can bind.)
3. `noexcept` promises the move never throws — the guarantee containers rely on when
   they move elements around.
4. `: p_(o.p_), n_(o.n_)` copies the raw members out of `o` *before* the body runs; the
   body then parks `o` on `nullptr` / `0`, so `o`'s destructor sees an empty owner and
   skips `delete[]`.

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
// Complete program — release() is verbatim from include/raii/raii.hpp
// (namespace rm, §8.3); p_/n_/live_blocks and the ctor are verbatim from
// §8.1. The class shell is scaffolding — and release() is PUBLIC here so the
// demo can call it explicitly (private in the real header, where only the
// destructor and move-assign call it).
#include <atomic>     // <- standard library: std::atomic
#include <cstddef>    // <- standard library: std::size_t
#include <print>      // <- standard library: std::print

namespace rm {        // <- chapter namespace

template<class T>
class heap_buffer {
    T* p_ = nullptr;
    std::size_t n_ = 0;
    static inline std::atomic<long> live_blocks{0};

public:
    explicit heap_buffer(std::size_t n) : p_(new T[n]()), n_(n) { ++live_blocks; } // <- §8.1 (verbatim)

void release() noexcept {                              // <- public in this skeleton; private in raii.hpp
    if (p_) { delete[] p_; --live_blocks; }   // <- only decrement if we still own it
    p_ = nullptr;
    n_ = 0;
}

    ~heap_buffer() { release(); }                      // <- raii.hpp (verbatim)
    static long live_block_count() noexcept { return live_blocks.load(); } // <- raii.hpp (verbatim)
};

} // namespace rm

int main() {
    std::print("fresh:            live_blocks = {}\n",
               rm::heap_buffer<int>::live_block_count());        // prints: fresh:            live_blocks = 0
    {
        rm::heap_buffer<int> buf(8);                    // ctor: new[8] + counter up
        std::print("after ctor:       live_blocks = {}\n",
                   rm::heap_buffer<int>::live_block_count());    // prints: after ctor:       live_blocks = 1
        buf.release();                                  // explicit release (public in this skeleton)
        std::print("after release():  live_blocks = {}\n",
                   rm::heap_buffer<int>::live_block_count());    // prints: after release():  live_blocks = 0
    }                                                    // dtor: release() again — p_ is already nullptr, no-op
    std::print("after scope:      live_blocks = {}\n",
               rm::heap_buffer<int>::live_block_count());        // prints: after scope:      live_blocks = 0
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
// Complete program — the risky lambda is verbatim from main.cpp (demo08 S2);
// heap_buffer is the §8.1/§8.3 skeleton (members verbatim from
// include/raii/raii.hpp) extended with operator[] so buf[i] works.
#include <atomic>      // <- standard library: std::atomic
#include <cstddef>     // <- standard library: std::size_t
#include <print>       // <- standard library: std::print
#include <stdexcept>   // <- standard library: std::runtime_error

namespace rm {        // <- chapter namespace

template<class T>
class heap_buffer {   // <- chapter-defined, §8.1 — skeleton: ctor + operator[] + release path
    T* p_ = nullptr;
    std::size_t n_ = 0;
    static inline std::atomic<long> live_blocks{0};

public:
    explicit heap_buffer(std::size_t n) : p_(new T[n]()), n_(n) { ++live_blocks; } // <- §8.1 (verbatim)
    T& operator[](std::size_t i) { return p_[i]; }                         // <- raii.hpp (verbatim)

    ~heap_buffer() { release(); }                                          // <- raii.hpp (verbatim)
    static long live_block_count() noexcept { return live_blocks.load(); } // <- raii.hpp (verbatim)

private:
    void release() noexcept {                                              // <- raii.hpp §8.3 (verbatim)
        if (p_) { delete[] p_; --live_blocks; }
        p_ = nullptr;
        n_ = 0;
    }
};

} // namespace rm

using namespace rm;   // <- so the verbatim lambda line below can say heap_buffer<int>

int main() {
auto risky = [](int n) -> long long {
    heap_buffer<int> buf(n);                     // resource acquired
    for (int i = 0; i < n; ++i) buf[i] = i * i;
    if (n % 2) throw std::runtime_error("odd counts not supported"); // <- throw AFTER acquiring
    return buf[n - 1];
};

    bool thrown = false;                                          // <- main.cpp S2
    try { risky(101); } catch (const std::runtime_error&) { thrown = true; }
    std::print("risky(101) threw: {}\n", thrown);                 // prints: risky(101) threw: true
    std::print("live_blocks after the throw: {}\n",               // prints: live_blocks after the throw: 0
               rm::heap_buffer<int>::live_block_count());          // dtor ran despite the throw
    std::print("risky(100) returned: {}\n", risky(100));          // prints: risky(100) returned: 9801
    std::print("live_blocks at the end: {}\n",                    // prints: live_blocks at the end: 0
               rm::heap_buffer<int>::live_block_count());
}
```

The lambda, read part by part:

1. `auto risky = …` stores the lambda in a variable: a lambda is an unnamed
   **function object** — the compiler generates a class whose `operator()` holds the
   body.
2. `[]` is the **capture list**, empty here: the body needs nothing from the enclosing
   scope except its parameter.
3. `(int n)` is the parameter list, and `-> long long` the **trailing return type** —
   the return type spelled out after the parameters instead of being deduced from the
   `return` statements.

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
// Complete program — the ctor is verbatim from include/raii/raii.hpp
// (namespace rm, §8.5). h_/live_handles, close(), is_open() and the dtor
// complete the class and are verbatim from the same header. The Win32
// prelude (WIN32_LEAN_AND_MEAN / NOMINMAX / windows.h) is verbatim from the
// top of raii.hpp.
#define WIN32_LEAN_AND_MEAN   // <- raii.hpp (verbatim): keep windows.h lean
#define NOMINMAX
#include <windows.h>          // <- Win32 SDK: HANDLE, CreateFileW, CloseHandle, ...
#include <atomic>             // <- standard library: std::atomic
#include <print>              // <- standard library: std::print
#include <system_error>       // <- standard library: std::system_error, std::error_code

namespace rm {        // <- chapter namespace

class file_handle {   // <- chapter-defined, §8.5 — skeleton: ctor + the release path around it
    HANDLE h_ = INVALID_HANDLE_VALUE;                 // <- chapter-defined member, §8.5 (verbatim)
    static inline std::atomic<long> live_handles{0};  // <- chapter-defined member, §8.5 (verbatim)

public:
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

    ~file_handle() { close(); }                               // <- raii.hpp (verbatim)
    void close() noexcept {                                   // <- raii.hpp §8.6 (verbatim)
        if (h_ != INVALID_HANDLE_VALUE) {
            ::CloseHandle(h_);
            --live_handles;
            h_ = INVALID_HANDLE_VALUE;
        }
    }
    bool is_open() const noexcept { return h_ != INVALID_HANDLE_VALUE; } // <- raii.hpp (verbatim)
    static long live_handle_count() noexcept { return live_handles.load(); } // <- raii.hpp (verbatim)
};

} // namespace rm

int main() {
    bool threw = false;                                       // <- main.cpp S3's failure check
    try { rm::file_handle(L"rm08_fence_no_such_xyz.txt"); }   // <- a file that does not exist
    catch (const std::system_error&) { threw = true; }
    std::print("open failure threw std::system_error: {}\n", threw);          // prints: open failure threw std::system_error: true
    std::print("live_handles after the failure: {}\n",                        // prints: live_handles after the failure: 0
               rm::file_handle::live_handle_count());          // acquire-then-count: a failed open is never counted
}
```

The failure path is dense with Win32 syntax; one pass through it:

1. `::GetLastError()` reads the calling thread's last Win32 error code; the `::` prefix
   names the *global* function unambiguously — no member, no namespace to search.
2. `std::error_code{code, category}` builds an error code from a numeric code plus a
   **category**; `std::system_category()` says "these numbers are OS error numbers", so
   the value is interpretable instead of magic.
3. `std::system_error(code, message)` bundles that error_code with a human-readable
   message into one catchable exception — which is why the caller catches
   `std::system_error`, not a sentinel.
4. The trailing `= GENERIC_READ` / `= FILE_SHARE_READ` are **default arguments**:
   callers may omit them, so `file_handle fh(path)` opens read-only. (And
   `const wchar_t* path` is a wide-character string — the demo passes an `L"…"`
   literal.)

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
// Complete program — close() is verbatim from include/raii/raii.hpp
// (namespace rm, §8.6); the ctor, h_/live_handles, is_open() and the dtor
// are verbatim from §8.5. The Win32 prelude is verbatim from the top of
// raii.hpp. main creates a temporary file to open (scaffolding).
#define WIN32_LEAN_AND_MEAN   // <- raii.hpp (verbatim): keep windows.h lean
#define NOMINMAX
#include <windows.h>          // <- Win32 SDK: HANDLE, CreateFileW, CloseHandle, DeleteFileW
#include <atomic>             // <- standard library: std::atomic
#include <fstream>            // <- standard library: std::ofstream (make the temp file)
#include <print>              // <- standard library: std::print
#include <system_error>       // <- standard library: std::system_error, std::error_code

namespace rm {        // <- chapter namespace

class file_handle {   // <- chapter-defined, §8.5 — skeleton: ctor + close() + the guards around it
    HANDLE h_ = INVALID_HANDLE_VALUE;                 // <- chapter-defined member, §8.5 (verbatim)
    static inline std::atomic<long> live_handles{0};  // <- chapter-defined member, §8.5 (verbatim)

public:
    explicit file_handle(const wchar_t* path,
                         DWORD access = GENERIC_READ,
                         DWORD share = FILE_SHARE_READ) {
        h_ = CreateFileW(path, access, share, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h_ == INVALID_HANDLE_VALUE)
            throw std::system_error(
                std::error_code{static_cast<int>(::GetLastError()), std::system_category()},
                "CreateFileW failed");
        ++live_handles;
    }

void close() noexcept {                               // <- the fence: idempotent close (§8.6)
    if (h_ != INVALID_HANDLE_VALUE) {    // <- the sentinel is the guard's memory
        ::CloseHandle(h_);
        --live_handles;
        h_ = INVALID_HANDLE_VALUE;
    }
}

    ~file_handle() { close(); }                               // <- raii.hpp (verbatim)
    bool is_open() const noexcept { return h_ != INVALID_HANDLE_VALUE; } // <- raii.hpp (verbatim)
    static long live_handle_count() noexcept { return live_handles.load(); } // <- raii.hpp (verbatim)
};

} // namespace rm

int main() {
    const wchar_t* path = L"rm08_fence_close_tmp.txt";
    {   // <- scaffolding: make the file to open (main.cpp S3 does the same with ofstream)
        std::ofstream out(path, std::ios::binary);
        out << "close-demo";
    }
    rm::file_handle fh(path);                           // <- CreateFileW in the ctor (main.cpp S3)
    std::print("is_open after ctor: {}\n", fh.is_open());               // prints: is_open after ctor: true
    fh.close();
    fh.close();                                          // <- main.cpp S3: the second close is a no-op
    std::print("is_open after two closes: {}\n", fh.is_open());         // prints: is_open after two closes: false
    std::print("live_handles after two closes: {}\n",                   // prints: live_handles after two closes: 0
               rm::file_handle::live_handle_count());    // closed exactly once, counted exactly once
    ::DeleteFileW(path);                                 // tidy up (main.cpp S3)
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
// Complete program — counting_free is verbatim from main.cpp (demo08 S4);
// the direct call in main is scaffolding that exercises the call operator
// without unique_ptr (that pairing is §8.7's next fence).
#include <atomic>     // <- standard library: std::atomic
#include <cstdlib>    // <- standard library: std::malloc, std::free
#include <print>      // <- standard library: std::print

struct counting_free {   // <- main.cpp S4 (demo08), verbatim
    std::atomic<long>* f;
    void operator()(int* p) const { if (p) { ++(*f); std::free(p); } }
};

int main() {
    std::atomic<long> frees{0};                                       // <- main.cpp S4: the counter
    int* raw = static_cast<int*>(std::malloc(sizeof(int)));          // <- main.cpp S4: a C allocation
    if (raw == nullptr) return 1;
    counting_free{&frees}(raw);                   // invoke the call operator directly: counts + frees
    std::print("frees after one call: {}\n", frees.load());           // prints: frees after one call: 1
    counting_free{&frees}(nullptr);                // the if (p) guard: no free, no count
    std::print("frees after a null call: {}\n", frees.load());        // prints: frees after a null call: 1
}
```

`void operator()(int* p) const` is the piece that makes the struct a deleter:

1. `operator()` declares a member named with the **call operator**: an object of this
   type becomes callable — writing `obj(p)` invokes exactly this function.
2. The parameter `p` is the pointer being released; the body bumps the counter through
   `f` and then calls `std::free(p)`.
3. The trailing `const` marks the call non-mutating of the deleter object itself — the
   counter changes because it lives *behind the pointer* `f`, not inside the deleter.

Pair it with a `malloc`'d pointer and the deleter runs exactly once, at scope exit:

```cpp
// Complete program — counting_free is verbatim from main.cpp (demo08 S4);
// the unique_ptr declaration and its caret line are this section's own, the
// malloc/counter setup is verbatim from main.cpp S4.
#include <atomic>     // <- standard library: std::atomic
#include <cstdlib>    // <- standard library: std::malloc, std::free
#include <memory>     // <- standard library: std::unique_ptr
#include <print>      // <- standard library: std::print

struct counting_free {   // <- main.cpp S4 (demo08), verbatim
    std::atomic<long>* f;
    void operator()(int* p) const { if (p) { ++(*f); std::free(p); } }
};

int main() {
    std::atomic<long> frees{0};                                       // <- main.cpp S4 (verbatim)
    int* raw = static_cast<int*>(std::malloc(64 * sizeof(int)));      // <- main.cpp S4 (verbatim)
    if (raw == nullptr) return 1;
    {
std::unique_ptr<int, counting_free> p(raw, counting_free{&frees});
//                 ^ the deleter type is part of the pointer's type
        std::print("frees inside the scope: {}\n", frees.load());     // prints: frees inside the scope: 0
    }                                                                  // <- scope exit: the deleter runs, exactly once
    std::print("frees after the scope: {}\n", frees.load());          // prints: frees after the scope: 1
}
```

Reading the declaration, template argument by template argument:

1. `std::unique_ptr<T, D>` takes two template arguments: `T` = the **pointee type**
   (`int`) and `D` = the **deleter type** (`counting_free`) — both are part of the
   pointer's type, which is what the snippet's caret marks.
2. The constructor takes two arguments: `raw`, the pointer to take ownership of, and
   `counting_free{&frees}`, a deleter object aggregate-initialized with the address of
   the counter.
3. From this moment `p` owns the memory: at scope exit — or across a throw — `p` calls
   its stored deleter with the pointer, exactly once.

The C-stdio version is the same trick with a function pointer:
`std::unique_ptr<FILE, decltype(&std::fclose)> fp(std::fopen(fpath, "w"), &std::fclose);`
Note these are *different types* from plain `unique_ptr<int>` — that's the interview
point: "the deleter is part of the type", which is why stateful deleters (and a counter
inside one!) work at all.

`decltype(&std::fclose)` deserves its own pass:

1. `decltype(expr)` yields the **type of the expression** `expr`; here the expression is
   `&std::fclose`, the address of the C function `fclose`.
2. So the second template argument is a **pointer-to-function type** — the type of
   `&std::fclose` itself — and the constructor's second argument `&std::fclose` is the
   pointer *value* passed as the deleter.
3. At scope exit the stored pointer calls `fclose(file)`: the same "deleter is part of
   the type" story, with a function pointer instead of a stateful struct.

**Check:** why can't `unique_ptr<int, counting_free>` and `unique_ptr<FILE, decltype(&fclose)>`
be the same type? → *The deleter is a template parameter and a member of the object, so
it changes the type itself. Two different deleters ⇒ two unrelated pointer types, even
if both point at raw memory.*

## 8.8 `shared_ptr` cycles: the leak the type system can't see

`shared_ptr` refcounting frees an object when the last strong reference drops — unless
two objects hold strong references to *each other*. The fixtures wire up exactly that:

```cpp
// Complete program — the two cyclic fixtures are verbatim from
// include/raii/raii.hpp (namespace rm, §8.8), as are the out-of-line
// destructor definitions and the acyclic fixtures that show the fix. The
// bodies of main follow main.cpp S5 (verbatim structure).
#include <atomic>     // <- standard library: std::atomic
#include <memory>     // <- standard library: std::shared_ptr, std::make_shared
#include <print>      // <- standard library: std::print

namespace rm {        // <- chapter namespace

struct parent_cyclic;
struct child_cyclic;
struct parent_acyclic;
struct child_acyclic;

struct parent_cyclic {   // <- chapter-defined, §8.8 (verbatim)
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

struct parent_acyclic {   // <- chapter-defined, §8.8 (verbatim): the fix, weak back edge
    static inline std::atomic<long> live{0};
    parent_acyclic() { ++live; }
    ~parent_acyclic();
    std::shared_ptr<child_acyclic> child;
};
struct child_acyclic {
    static inline std::atomic<long> live{0};
    child_acyclic() { ++live; }
    ~child_acyclic();
    std::weak_ptr<parent_acyclic> parent;   // the fix: observe, don't own
};

inline parent_cyclic::~parent_cyclic() { --live; }   // <- raii.hpp (verbatim): out-of-line, see §8.8 prose
inline child_cyclic::~child_cyclic() { --live; }
inline parent_acyclic::~parent_acyclic() { --live; }
inline child_acyclic::~child_acyclic() { --live; }

} // namespace rm

using namespace rm;   // <- so the fixture names below stay unqualified, as in main.cpp

int main() {
    {
        auto p = std::make_shared<parent_cyclic>();          // <- main.cpp S5 (verbatim)
        p->child = std::make_shared<child_cyclic>();
        p->child->parent = p;                       // parent<->child, both strong
    }
    std::print("cyclic  after the scope: parent live = {}, child live = {}\n",   // prints: cyclic  after the scope: parent live = 1, child live = 1
               parent_cyclic::live.load(), child_cyclic::live.load());           // (the leak: neither count reaches 0)
    {
        auto p = std::make_shared<parent_acyclic>();         // <- main.cpp S5 (verbatim)
        p->child = std::make_shared<child_acyclic>();
        p->child->parent = p;                       // weak back-reference
    }
    std::print("acyclic after the scope: parent live = {}, child live = {}\n",   // prints: acyclic after the scope: parent live = 0, child live = 0
               parent_acyclic::live.load(), child_acyclic::live.load());         // (the fix: both destructors ran)
}
```

One line in the fixtures needs a note: `~parent_cyclic();` *declares* the destructor
but gives no body. The definition is written later in the header, out-of-line —
`inline parent_cyclic::~parent_cyclic() { --live; }` — because a `std::shared_ptr`
member's destructor needs the sibling type to be complete, and an in-class body would
be instantiated before `child_cyclic` is declared.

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
// Complete program — enter_cs and the work lambda are verbatim from
// main.cpp (demo08 S6); DEMO_CHECK and check_failed are verbatim from
// main.cpp's check helper. std::mutex m and std::atomic<long> inside are
// verbatim from main.cpp S6.
#include <atomic>     // <- standard library: std::atomic
#include <cstdio>     // <- standard library: std::fprintf, stderr (check_failed)
#include <cstdlib>    // <- standard library: std::exit (check_failed)
#include <mutex>      // <- standard library: std::mutex, std::lock_guard
#include <print>      // <- standard library: std::print

[[noreturn]] void check_failed(const char* c) {   // <- main.cpp (verbatim)
    std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c);
    std::exit(1);
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)  // <- main.cpp (verbatim)

struct enter_cs {                               // a scoped flag   <- main.cpp S6 (verbatim)
    explicit enter_cs(std::atomic<long>& d) : d_(d) { ++d_; }
    ~enter_cs() { --d_; }
    std::atomic<long>& d_;
};

int main() {
    std::mutex m;                        // <- main.cpp S6 (verbatim)
    std::atomic<long> inside{0};         // <- main.cpp S6 (verbatim)

auto work = [&]() {
    std::lock_guard<std::mutex> lock(m);        // resource #1: the mutex
    enter_cs in(inside);                        // resource #2: the flag
    DEMO_CHECK(inside.load() == 1);
    // (function ends here: both release, reverse order of acquisition)
};

    work();
    std::print("inside released after work(): {}\n", inside.load() == 0);   // prints: inside released after work(): true
}
```

Three small pieces in that snippet:

1. `auto work = [&]() { … };` — `[&]` is the **capture list**: every outer variable the
   body names (`m`, `inside`) is captured *by reference*, so the lambda operates on the
   originals; `auto work` stores the function object in a variable.
2. `std::atomic<long>& d_;` declares `d_` a **reference member**: it names the counter
   passed in rather than being an object of its own, and `: d_(d)` binds it for the
   guard's whole life — `++d_` / `--d_` act on that original.
3. `std::lock_guard<std::mutex> lock(m);` — the template parameter is the **mutex
   type** the guard wraps (`std::mutex` here); constructing `lock` locks it immediately.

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
