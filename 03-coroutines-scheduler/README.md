# 03 — Coroutines: a single-threaded task scheduler

A from-scratch **cooperative concurrency** engine: a lazy, move-only
`task<T>` (the hand-rolled version of what `std::expected`-era C++23/26
call a *sender* or what C++26's `std::coroutine`-based `std::execution`
relies on), a ready-queue event loop with a **virtual clock**, `yield()` /
`sleep()` awaitables, a structured-concurrency `gather_group`, and — as the
counterpoint — C++23's **pull-based** `std::generator`.

Everything is deterministic: FIFO ready queue + scheduler-advanced time, so
the demo asserts *exact transcripts* of what runs when.

## Concepts illustrated

| # | Feature | Where |
|---|---------|-------|
| 1 | the coroutine protocol: `promise_type`, `get_return_object`, `initial_suspend`, `final_suspend` | `include/coro/coro.hpp` |
| 2 | **lazy** tasks (`initial_suspend → suspend_always`) vs eager (`suspend_never`) | `task<T>::promise_type` |
| 3 | move-only, single-consumer `task<T>` (+ `void` full specialization) | `task<T>`, `task<void>` |
| 4 | custom `awaiter` for `co_await task` (continuation registration) | `task::awaiter` |
| 5 | **asynchronous** `final_suspend` (enqueue the continuation, never resume inline) | `final_awaitor` |
| 6 | the event loop: ready queue + virtual-clock timers, one thread | `scheduler::run_until_complete` |
| 7 | `yield()` / `sleep()` as tiny wrapper coroutines | `coro::yield`, `coro::sleep` |
| 8 | structured concurrency: `gather_group` + exception counting | `gather_group`, `child_wrapper` |
| 9 | `std::move_only_function` (C++23) — the only way to store a callable that returns a move-only `task` | `gather_group::spawn` + `static_assert` |
| 10 | exception propagation through `co_await` (`exception_ptr` in the promise) | `task::awaiter::await_resume` |
| 11 | **push vs. pull**: `task` (push, needs a scheduler) vs `std::generator` (pull, needs none) | `main.cpp` S5–S6 |
| 12 | `std::noop_coroutine` as the "stay suspended at final" token | `final_awaitor::await_suspend` |

## The deep cut: who destroys a coroutine's state?

The whole design hinges on one invariant, and one easy-to-break rule:

> **A started, not-done task is always in exactly one queue (ready or timers),
> and its frame is destroyed by exactly one owner, at a moment when no
> `resume()` of that task is on the stack.**

- `co_await t` **moves the handle out** of `t` into the awaiter
  (`operator co_await() &&`); the awaited frame is destroyed by the awaiter
  in `await_resume` — after the value/exception have been extracted.
- A *spawned* (fire-and-forget) task is owned by the scheduler's
  `std::deque<task<void>>` (stable addresses); its `final_suspend` calls a
  scheduler-set `on_done`, which registers it for destruction **after the
  pump iteration's `resume()` has returned** — never inline.
- `final_suspend` therefore never resumes the continuation itself; it
  *enqueues* it and returns `std::noop_coroutine()` ("suspension forever").
  This keeps the resume stack shallow and is the standard "asynchronous
  completion" pattern.

### The trap this project caught (and why the `static_assert`s exist)

`std::coroutine_handle` is **trivially copyable** — `std::move(handle)` is a
*copy*; the source is not nulled. If `operator co_await()` "moves" the handle
into the awaiter with a plain `std::move`, the (usually temporary) `task`
object still points at the frame, and its destructor destroys a frame the
awaiter already freed: a **silent double-destroy** that only crashes when the
allocator happens to reuse the block (it usually does). The fix:

```cpp
awaiter operator co_await() && {
    return awaiter{std::exchange(h_, {})};   // null the source explicitly
}
```

This is the exact bug the in-demo checks exist to catch — a fresh
`co_await coro::yield()` crashed this project until the `exchange` was in.

## Design decisions worth knowing

1. **Lazy by default.** `initial_suspend() → suspend_always` means the body
   runs only when the scheduler resumes it. (`suspend_never` would run the
   body at creation, on the *creator's* stack — wrong for a scheduler that
   must control when work runs; it also breaks "spawn a batch, then run".)
2. **Virtual clock.** `sleep(d)` registers a deadline in a `std::map`; when
   the ready queue drains, the pump jumps `now` to the earliest deadline.
   No real waiting, fully deterministic — the demo checks exact ordering and
   the exact virtual time (`now == 10ms` after the S2 scenario).
3. **One continuation per task** (like a move-only future). `co_await`-ing
   the same task twice is ill-defined; the promise stores a single
   `coroutine_handle<> continuation`.
4. **`std::move_only_function<task<void>()>`** (C++23) in `gather_group`:
   `std::function` requires a *CopyConstructible* callable and a copyable
   return type in the standard — a task-returning lambda is neither. The
   header's `static_assert` proves `std::move_only_function` accepts a
   move-only callable (note: MSVC's `std::function` *deviates* and also
   accepts move-only callables — verified by probe; don't rely on it).
5. **`std::generator` is the pull-based twin.** No scheduler, no queue: the
   consumer's `++it` *is* the resumption. S6 proves laziness: constructing a
   generator runs no body; `begin()` runs up to the first `co_yield`;
   destroying it cleans the frame.

## MSVC 14.44 / `/std:c++latest` (C++26) quirks documented here

- In C++26, **`return` inside a coroutine is no longer a `co_return`** — the
  body uses `co_return;` explicitly (and MSVC warns C4715 "not all control
  paths return a value" for *void* coroutine lambdas that end with
  `co_await` and no visible `co_return;` — add the explicit `co_return;`).
- **Two-phase lookup**: `task<T>` is a template, so non-dependent names
  (`scheduler::current()`) inside it bind at the point of definition, where
  `scheduler` is still incomplete. The workaround is `coro::detail::`
  *function templates* (`start_fresh`, `resume_later`) — a template call is
  *dependent*, so lookup is deferred to instantiation (after `scheduler` is
  complete).
- `coroutine_handle` has `from_promise(*this)` but **no standard
  `from_this()`** — self-identification in `get_return_object` goes through
  `from_promise`.
- `std::noop_coroutine` is a *function*: it must be **called**
  (`return std::noop_coroutine();`), and the returned handle is resumed as a
  no-op by the runtime.

## Build & run (standalone)

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\demo03.exe
```

One-line no-CMake build:

```powershell
cmd /c "call ""C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"" >NUL && cl /nologo /std:c++latest /EHsc /W4 main.cpp /I include /Fe:demo03.exe && demo03.exe"
```

## Demo transcript (what the checks assert)

- **S1 — FIFO interleaving:** `A` and `B` each `yield()` once →
  `A-1 B-1 A-2 B-2` (spawn order is preserved through the ready queue).
- **S2 — virtual clock:** `T1` sleeps 10, `T2` sleeps 5 then yields, `T0`
  yields → `T0-now T0-later T2@5 T2@5y T1@10`, and `now == 10ms` (ready work
  always drains before the clock jumps; deadlines fire in order).
- **S3 — gather:** 3 children, one throws → results `[1, 2]`, `failures == 1`
  (exceptions are caught *in the child wrapper*, counted, and the group still
  completes).
- **S4 — value + exception:** `co_await make_value(7) == 7`; `co_await boom()`
  rethrows `std::runtime_error("boom")` at the await point.
- **S5 — generator:** pull-based Fibonacci `0 1 1 2 3 5`.
- **S6 — generator laziness:** body runs 0 times on construction, 1 on
  `begin()`, 2 after one increment; destruction stops it cleanly.

## Key interview takeaways

- **Name the protocol.** `promise_type` / `get_return_object` /
  `initial_suspend` / `co_yield` / `co_await` / `final_suspend` /
  `return_value` / `unhandled_exception` — and *why lazy*
  (`suspend_always` initial) for a scheduler.
- **Ownership is the hard part.** Every frame has exactly one destroyer at
  exactly one time: the awaiter (for `co_await`ed tasks) or the scheduler
  (for spawned ones). "Who frees the coroutine state, and when?" is the
  classic follow-up — and the `std::coroutine_handle` is trivially-copyable
  gotcha is the classic *bug*.
- **Push vs. pull.** `task` = push (a scheduler drives resumption;
  single-consumer; exceptions travel in an `exception_ptr`).
  `std::generator` = pull (the consumer drives resumption; values travel
  through the iterator; the frame dies when the iterator/owner does).
- **Structured concurrency** in one sentence: `co_await g` starts all
  children, the group counts completions, and enqueues the parent exactly
  when the last child finishes; failures are isolated per child.
- **Determinism as a feature:** a virtual clock lets you `static_assert`-style
  test a whole event loop in milliseconds, with exact transcript checks.
