# Chapter 03 — Coroutines: a single-threaded scheduler (`coroutines-scheduler`)

> 🎯 **The one sentence:** a coroutine is a *function the compiler rewrites into a
> resumable state machine* — and this chapter builds a **single-threaded task
> scheduler** where a hand-rolled `task<T>`, three-function awaitables, and a
> **virtual clock** drive every coroutine frame deterministically, with
> `std::generator` as the pull-based mirror. Read §3.1–§3.4 to learn the protocol,
> §3.5–§3.6 for `task<T>`'s internals, §3.7–§3.10 for the scheduler, gather, and the
> generator, §3.12 to test yourself.

**How to read this chapter:** each section is bite-sized — a plain-English explanation,
a small snippet taken verbatim from the library, and a **Check:** question with the
answer right after it. Don't scroll past a Check without answering it in your head.
Every snippet below is either a **complete program** (it compiles as shown — each
fence starts with the compile line — and the expected output is in a comment) or an
**illustrative excerpt** of real `include/coro/coro.hpp` code, followed by a
compilable companion that proves the section's claim. Chapter-defined names are
marked with their provenance (this chapter's header vs. `main.cpp` vs. the standard
library).

---

## 3.1 What a coroutine is: a function that can pause

A normal function runs start-to-finish on someone's stack. A **coroutine** does the
opposite: `co_await` *suspends* it mid-function, and something else can *resume* it
later. The locals and the suspension point live in a compiler-built **frame** (heap
state), and `std::coroutine_handle` is a typed pointer to that frame. You never manage
the frame yourself — the compiler calls hooks on a nested `promise_type` you provide.

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "coro/coro.hpp"   // <- chapter-defined: coro::task, coro::yield (§3.3),
                           //    coro::scheduler (§3.8), coro::gather_group (§3.9)
#include <iostream>        // <- standard library: std::cout
#include <string>          // <- standard library: std::string

// <- chapter-defined, main.cpp — the demo's logging helper (verbatim, minus the
//    LOG bookkeeping this fence doesn't need):
void say(const std::string& s) { std::cout << "  " << s << "\n"; }

// ---- scenario 1: FIFO interleaving through yield() -------------------------
coro::task<void> A() { say("A-1"); co_await coro::yield(); say("A-2"); }  // <- suspend/resume in one line
coro::task<void> B() { say("B-1"); co_await coro::yield(); say("B-2"); }

coro::task<void> root(coro::scheduler& s) {   // <- addition: drive A and B through the scheduler
    coro::gather_group g(&s);
    g.spawn([] { return A(); });
    g.spawn([] { return B(); });
    co_await g;
    co_return;
}

int main() {
    coro::scheduler sched;
    sched.spawn(root(sched));
    sched.run_until_complete();
    // expected output:
    //   A-1
    //   B-1
    //   A-2
    //   B-2
}
```

A and B each yield once, and because the scheduler is FIFO the demo's transcript is
exactly `A-1 B-1 A-2 B-2`: each `say` after a `co_await` runs only when the scheduler
resumes that frame.

**Check:** what is stored in a coroutine's frame, and who owns it? → *The locals,
parameters, and the exact suspension point — a heap allocation the compiler builds.
Ownership is the hard part of this whole chapter: §3.5–§3.6 give the frame exactly one
destroyer.*

## 3.2 The coroutine protocol: `promise_type` hooks, and why tasks are lazy

The compiler never calls your coroutine directly — it calls hooks on its
`promise_type`. `get_return_object` builds the `task<T>` (the handle wrapper the caller
holds), `initial_suspend` decides whether the body runs at creation, `final_suspend`
runs when it completes, and `return_value` / `unhandled_exception` carry the result out.
Here `initial_suspend` returns `std::suspend_always`, so the task is **lazy**: calling
`A()` returns an inert handle and runs *nothing*.

```cpp
// ILLUSTRATIVE EXCERPT — not a standalone program: these are verbatim members of
// coro::task<T>::promise_type in include/coro/coro.hpp (the `<-` comments are
// annotations). The compilable companion after this fence proves the lazy-start
// claim with the real coro::task.
        // --- the coroutine protocol (what an interview expects you to name) ---
        task<T> get_return_object() {
            // MSVC quirk: coroutine_handle has no standard from_this();
            // from_promise(*this) is the portable way to self-identify.
            return task<T>{std::coroutine_handle<promise_type>::from_promise(*this)};
        }

        // LAZY: do not start on the creator's stack.
        std::suspend_always initial_suspend() noexcept { return {}; }  // <- lazy start
```

Compilable companion — the lazy-start claim, against the header's real `task`
(`initial_suspend` returning `suspend_always` is what makes the body inert until
the scheduler resumes it):

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "coro/coro.hpp"   // <- chapter-defined: coro::task (§3.2), coro::scheduler (§3.8)
#include <iostream>        // <- standard library: std::cout

coro::task<void> worker() {           // <- addition: a task whose body is observable
    std::cout << "body ran\n";
    co_return;                        // C++26: co_return, not return (§3.2's note)
}

int main() {
    auto t = worker();   // fresh LAZY task: nothing has run yet (main.cpp's own wording, S4 setup)
    std::cout << "created; body has NOT run\n";
    coro::scheduler s;
    s.spawn(std::move(t));
    s.run_until_complete();
    // expected output:
    // created; body has NOT run
    // body ran
}
```

(One toolchain note: under `/std:c++latest` — C++26 — coroutine bodies must say
`co_return` explicitly; a bare `return` is no longer treated as one.)

`co_return` is the coroutine's exit statement — read it in order:

1. `co_return v` hands `v` to the promise's `return_value(v)` — the hook named above, which
   stores the result in the frame's `value` member.
2. `task<void>` has no value to store, so its bodies exit with the valueless `co_return;`,
   routed to `return_void()` instead.
3. Either way, after the hand-off the frame suspends at `final_suspend` (§3.4), where
   `final_awaitor` does the bookkeeping — completion is not an ordinary function return.

And the `task<void>` itself — the shape every scenario in this chapter uses — is the
header's *full specialization* of `task<T>` at `T = void`, spelled
`template<> class task<void>`. The empty `template<>` says "no template arguments remain:
this is exactly `void`"; the specialization mirrors `task<T>` but drops value storage —
`return_void()` replaces `return_value(T)`, and its `await_resume` delivers nothing (§3.6).

**Check:** what changes if `initial_suspend` returned `suspend_never` (eager)? → *The
body would run immediately, on the **creator's** stack — wrong for a scheduler that must
decide *when* work runs, and it breaks the "spawn a batch, then run" pattern.*

## 3.3 Awaitables: `await_ready` / `await_suspend` / `await_resume`

`co_await x` asks `x` for an **awaiter** — an object with exactly three functions.
`await_ready`: "can we skip suspending?" (true → run straight through).
`await_suspend(waiter)`: "park the waiter" — register it, enqueue it, or set a timer;
this is where every scheduling decision lives. `await_resume`: "what did you produce?" —
a value, or a rethrown exception. `yield()` is the smallest possible awaiter: it always
suspends, and parking means "put me at the back of the ready queue".

```cpp
// ILLUSTRATIVE EXCERPT — not a standalone program: verbatim from
// include/coro/coro.hpp, where this is coro::yield (namespace coro); the `<-`
// comments are annotations. The compilable companion after this fence runs the
// real coro::yield() on the scheduler.
inline task<void> yield() {
    struct awaitor {
        bool await_ready() const noexcept { return false; }             // <- always suspend
        void await_suspend(std::coroutine_handle<> h) noexcept {
            scheduler::current().enqueue(h);                            // <- park at the back
        }
        void await_resume() noexcept {}                                 // <- no value to deliver
    };
    co_await awaitor{};
}
```

Compilable companion — `coro::yield()` driving a task through the scheduler:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "coro/coro.hpp"   // <- chapter-defined: coro::yield (§3.3), coro::task, coro::scheduler (§3.8)
#include <iostream>        // <- standard library: std::cout
#include <string>          // <- standard library: std::string

// <- chapter-defined, main.cpp — the demo's logging helper (verbatim, minus the
//    LOG bookkeeping this fence doesn't need):
void say(const std::string& s) { std::cout << "  " << s << "\n"; }

coro::task<void> demo() {
    say("before yield");
    co_await coro::yield();      // <- the awaitable defined in the excerpt above
    say("after yield");
    co_return;
}

int main() {
    coro::scheduler s;
    s.spawn(demo());
    s.run_until_complete();
    // expected output:
    //   before yield
    //   after yield
}
```

Reading the trio's signatures, one by one:

1. `bool await_ready() const noexcept` — takes nothing; returns whether suspension can be
   skipped. `const` because it only reads the awaiter's state.
2. `void await_suspend(std::coroutine_handle<> h)` — `h` is a handle to the coroutine being
   *suspended*: the waiter that is about to park. The empty `<>` marks an **untyped** handle
   — the runtime only needs `resume()`/`destroy()`, no access to a promise. (Contrast §3.6:
   `task` holds the *typed* `coroutine_handle<promise_type>`, whose `.promise()` reaches
   the frame's promise.)
3. `void await_resume()` — runs after resumption; whatever it returns becomes the value of
   the whole `co_await` expression. `void` here: `yield` has nothing to deliver.

**Check:** what happens when `await_ready()` returns `true`? → *Suspension is skipped
entirely: `await_suspend` never runs and `await_resume` is called immediately. That's
the "already done" fast path — `task`'s own awaiter uses it for finished tasks (§3.6).*

## 3.4 Symmetric transfer: `await_suspend` may return a handle

`await_suspend` is allowed to return `std::coroutine_handle<>` — that's the
**symmetric transfer** protocol: return a real handle and the runtime tail-calls
`resume()` on it instead of unwinding to the resumer, keeping the resume stack flat.
This scheduler deliberately does *not* take the tail call: `final_suspend` marks the
task done, **enqueues** the continuation, and returns `std::noop_coroutine()` ("stay
suspended forever"). That's the asynchronous-completion pattern: the pump resumes the
waiter on a later iteration, and finished frames get destroyed at a safe moment (§3.8).

```cpp
// ILLUSTRATIVE EXCERPT — not a standalone program: verbatim member of
// final_awaitor inside coro::task<T>::promise_type in include/coro/coro.hpp
// (the `<-` comment is an annotation). The compilable companion after this
// fence runs the real asynchronous hand-off: a finishing task's continuation
// is enqueued and resumed by the pump on a later iteration.
            std::coroutine_handle<> await_suspend(std::coroutine_handle<promise_type> h) noexcept {
                auto& p = h.promise();
                p.done_ = true;
                if (p.continuation) {
                    // Asynchronous hand-off: let the pump resume the waiter.
                    // (Resuming inline here would run the waiter's destructor
                    //  of our temp task *inside* our resume() — deep and fragile.)
                    detail::resume_later(p.continuation);               // <- enqueue, don't resume inline
                }
                // <- symmetric transfer: await_suspend returns a handle; noop = "suspended forever"
                return std::noop_coroutine(); // stay suspended; we are done
            }
```

Compilable companion — the hand-off end to end: `root` awaits `produce`; when
`produce` finishes, `final_awaitor` enqueues the continuation instead of
resuming inline, and the pump later resumes `root`, which extracts the value:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "coro/coro.hpp"   // <- chapter-defined: coro::task (§3.2), coro::yield (§3.3),
                           //    coro::scheduler (§3.8)
#include <iostream>        // <- standard library: std::cout

coro::task<int> produce() {          // <- addition: a task with a continuation and a value
    co_await coro::yield();
    co_return 42;
}

coro::task<void> root() {
    int v = co_await produce();      // <- registers root as produce's continuation
    std::cout << "value = " << v << "\n";
    co_return;
}

int main() {
    coro::scheduler s;
    s.spawn(root());
    s.run_until_complete();
    // expected output:
    // value = 42
}
```

How the pieces connect: the snippet's `await_suspend` is never called by a `co_await` —
it is `final_awaitor::await_suspend`, and `final_awaitor` is what `final_suspend()` returns.

1. `final_suspend() noexcept { return {}; }` returns an awaiter — the same trio as §3.3.
2. When the body finishes, the compiler automatically `co_await`s that returned awaiter, so
   `final_awaitor::await_suspend(h)` runs at completion, with `h` the handle of the
   *finishing* coroutine.
3. Its return value then follows the symmetric-transfer rule above: `std::noop_coroutine()`
   says "don't tail-call anything — the frame stays parked until its owner destroys it."

**Check:** why not just resume the continuation inline, right here? → *An inline resume
nests `resume()` calls (the stack grows with await depth) and runs the waiter's cleanup
*inside* the awaited frame's own `resume()` — exactly when destruction is most fragile.
Enqueuing keeps every stack shallow.*

## 3.5 `task<T>`: a move-only, single-consumer handle

`task<T>` is the handle wrapper the caller holds: copies are deleted, moves transfer the
handle and null the source. A task has exactly **one** continuation — like a move-only
future, `co_await`ing the same task twice is ill-defined. The header ends with
`static_assert(!std::is_copy_constructible_v<coro::task<int>>)` to prove it, and
`~task()` destroys whatever frame is still alive (including one never started).

```cpp
// ILLUSTRATIVE EXCERPT — not a standalone program: verbatim members of
// coro::task<T> in include/coro/coro.hpp (the `<-` comment is an annotation).
// The compilable companion after this fence proves move-only semantics and
// the exchange hand-off with the real coro::task<int>.
    task(const task&) = delete;
    task& operator=(const task&) = delete;                              // <- no copies: one frame, one owner

    task(task&& o) noexcept : h_(std::exchange(o.h_, {})) {}            // <- exchange, not std::move (see §3.6)
    task& operator=(task&& o) noexcept {
        if (this != &o) {
            if (h_) h_.destroy();
            h_ = std::exchange(o.h_, {});
        }
        return *this;
    }
```

Compilable companion — the header's own move-only proofs plus a live move:
`a` is moved into `b` (exchange nulls `a`'s handle), and only `b`'s frame is
awaited and destroyed:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "coro/coro.hpp"   // <- chapter-defined: coro::task (§3.5), coro::yield (§3.3),
                           //    coro::scheduler (§3.8)
#include <type_traits>     // <- standard library: std::is_copy_constructible_v, std::is_move_constructible_v
#include <utility>         // <- standard library: std::exchange, std::move
#include <iostream>        // <- standard library: std::cout

// The header's own end-of-file proofs, re-checked here (coro.hpp, verbatim):
static_assert(!std::is_copy_constructible_v<coro::task<int>>);
static_assert(std::is_move_constructible_v<coro::task<int>>);

coro::task<int> make_value(int x) { co_await coro::yield(); co_return x; }  // <- main.cpp, verbatim

coro::task<void> root() {
    auto a = make_value(7);
    auto b = std::move(a);        // <- move ctor: exchange transfers the handle, nulls a
    // a is now inert: its destructor has nothing to destroy.
    int v = co_await std::move(b);
    std::cout << "value = " << v << "\n";
    co_return;
}

int main() {
    coro::scheduler s;
    s.spawn(root());
    s.run_until_complete();
    // expected output:
    // value = 7
}
```

Reading `std::exchange(o.h_, {})`:

1. `std::exchange(a, b)` is one expression that both *returns* a's old value and stores `b`
   into `a` — here the old handle out, the null handle `{}` in.
2. So after the call `o.h_` is empty: the source task's destructor has nothing to destroy,
   and the new task holds the frame's only handle.
3. The member initializer `: h_(...)` then hands that returned handle to the new object's
   `h_`.

**Check:** why delete copy instead of reference-counting the frame? → *Two owners would
both believe they must destroy the frame, and the coroutine model has no shared
ownership. Move-only makes "exactly one destroyer" a type-system guarantee.*

## 3.6 `co_await task<T>`: the awaiter extracts the result — and owns the frame

`co_await` on a task goes through a small awaiter. `await_ready` is true only when the
task is done; `await_suspend` registers the waiter as the task's continuation and
*starts* the task if it's fresh; then `await_resume` moves out the value, **destroys the
frame**, and rethrows any `exception_ptr` the promise caught — so an exception thrown
inside a task rethrows at your `co_await` point, like a function call. Note the
`&&`-qualified `operator co_await`: it takes the handle *out* with `std::exchange`,
because `std::coroutine_handle` is trivially copyable — a plain `std::move` would copy
it, and the temporary task's destructor would double-destroy the frame.

```cpp
// ILLUSTRATIVE EXCERPT — not a standalone program: verbatim member of the
// awaiter struct inside coro::task<T> in include/coro/coro.hpp (the `<-`
// comments are annotations). The compilable companion after the next fence
// runs the real await_resume: value extraction, frame destruction, and
// exception rethrow.
        T await_resume() {
            auto& p = h.promise();
            T out = p.value ? std::move(*p.value) : T{};
            auto ex = p.exception;
            // <- the frame is destroyed HERE, after value/exception extraction
            h.destroy(); // the awaited state is now ours
            h = {};
            if (ex) std::rethrow_exception(ex);                         // <- exceptions cross co_await
            return out;
        }
```

```cpp
// ILLUSTRATIVE EXCERPT — not a standalone program: verbatim member of
// coro::task<T> in include/coro/coro.hpp (the `<-` comment is an annotation).
// The compilable companion after this fence runs the real co_await path.
    awaiter operator co_await() && {                                    // <- only rvalues (temporaries) may be awaited
        // CRITICAL: std::coroutine_handle is trivially copyable — std::move on
        // it does NOT null the source. Explicitly take the handle out with
        // exchange so the task object becomes inert; otherwise its destructor
        // would destroy a frame the awaiter already freed (double destroy).
        return awaiter{std::exchange(h_, {})};                          // <- null the source explicitly
    }
```

Compilable companion — the whole `co_await task` path with the header's real
`task`: a value extracted from one task, an exception rethrown from another at
the `co_await` point (main.cpp's S4 pattern):

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "coro/coro.hpp"   // <- chapter-defined: coro::task (§3.6), coro::yield (§3.3),
                           //    coro::scheduler (§3.8)
#include <iostream>        // <- standard library: std::cout
#include <stdexcept>       // <- standard library: std::runtime_error

coro::task<int> make_value(int x) { co_await coro::yield(); co_return x; }  // <- main.cpp, verbatim
coro::task<void> boom()         { throw std::runtime_error("boom"); }       // <- main.cpp, verbatim

coro::task<void> root() {
    int v = co_await make_value(7);           // <- await_resume extracts 7, destroys the frame
    std::cout << "value = " << v << "\n";
    bool caught = false;
    try {
        co_await boom();                      // <- await_resume rethrows the caught exception
    } catch (std::runtime_error const& e) {
        caught = true;
        std::cout << "caught: " << e.what() << "\n";
    }
    std::cout << "rethrown: " << (caught ? "yes" : "no") << "\n";
    co_return;
}

int main() {
    coro::scheduler s;
    s.spawn(root());
    s.run_until_complete();
    // expected output:
    // value = 7
    // caught: boom
    // rethrown: yes
}
```

Reading `awaiter operator co_await() &&`, part by part:

1. When the compiler sees `co_await expr`, it looks for an `operator co_await` callable on
   the operand's type (here, a member of `task`); whatever it returns must be an awaiter —
   the trio of §3.3.
2. The trailing `&&` is a **ref qualifier**: the member only exists when `*this` is an
   rvalue. Awaiting a named (lvalue) task is a compile error — that is "single-consumer"
   (§3.5) enforced by the type system.
3. The body wraps the moved-out handle in an awaiter — `awaiter{std::exchange(h_, {})}`
   (§3.5) — so the temporary task object is left inert and its destructor is a no-op.

**Check:** what exactly breaks if `operator co_await()` used `std::move(h_)` instead of
`std::exchange(h_, {})`? → *`std::move` on a trivially-copyable handle just copies it;
the source task still holds the handle, and its destructor destroys a frame the awaiter
already freed — a silent double-destroy that only crashes when the allocator happens to
reuse the block.*

## 3.7 `yield()` and `sleep()`: awaitables that hand work back to the clock

`yield()` (§3.3) re-enqueues the waiter at the back of the ready queue — "give the next
task a turn". `sleep()` is its time-aware twin: instead of really waiting, it registers
a deadline on the scheduler's **virtual clock** (`now + d` in a timer map). No thread
sleeps, so a whole event loop's timing is testable in milliseconds — and fully
deterministic: the demo asserts exact transcripts and exact virtual time.

```cpp
// ILLUSTRATIVE EXCERPT — not a standalone program: verbatim from
// include/coro/coro.hpp, where this is coro::sleep (namespace coro). The
// compilable companion after this fence runs the real coro::sleep() on the
// virtual clock.
inline task<void> sleep(std::chrono::steady_clock::duration d) {
    struct awaitor {
        std::chrono::steady_clock::duration d;
        bool await_ready() const noexcept { return false; }
        void await_suspend(std::coroutine_handle<> h) noexcept {
            auto& s = scheduler::current();
            s.schedule(h, s.now() + d);                                 // <- deadline in the timer map, not a real wait
        }
        void await_resume() noexcept {}
    };
    co_await awaitor{d};
}
```

Compilable companion — `coro::sleep()` parks on a deadline; no real time
passes, and the scheduler's virtual clock lands exactly on it:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "coro/coro.hpp"   // <- chapter-defined: coro::sleep (§3.7), coro::task,
                           //    coro::scheduler (§3.8)
#include <chrono>          // <- standard library: std::chrono::milliseconds
#include <iostream>        // <- standard library: std::cout

coro::task<void> worker(coro::scheduler& s) {   // <- addition: drive sleep() on the virtual clock
    co_await coro::sleep(std::chrono::milliseconds(5));
    std::cout << "slept; virtual now = "
              << std::chrono::duration_cast<std::chrono::milliseconds>(
                     s.now().time_since_epoch()).count()
              << "ms\n";
    co_return;
}

int main() {
    coro::scheduler s;
    s.spawn(worker(s));
    s.run_until_complete();
    // expected output:
    // slept; virtual now = 5ms
}
```

**Check:** one sentence each — what does `yield()` park on, and what does `sleep()`
park on? → *`yield()` parks on the ready queue (fair interleaving, no time); `sleep()`
parks on a deadline in the timers map, and deadlines fire in order — but only after the
ready queue drains (§3.8).*

## 3.8 The scheduler: a ready queue plus a virtual clock

The scheduler is one thread and two data structures: a FIFO `ready_` deque of handles
and a `timers_` map of deadlines. The pump (`run_until_complete`) resumes the front of
the ready queue; when the ready queue empties but timers remain, it jumps the virtual
clock `now_` to the earliest deadline and moves that handle into the ready queue. Ready
work always beats the clock — which is why scenario S2's transcript is exactly
`T0-now T0-later T2@5 T2@5y T1@10`, ending with `now == 10ms`.

```cpp
// ILLUSTRATIVE EXCERPT — not a standalone program: verbatim loop from
// scheduler::run_until_complete() in include/coro/coro.hpp (the `<-` comment
// is an annotation). The compilable companion after this fence runs the real
// pump: ready work always beats the virtual clock.
        while (!ready_.empty() || !timers_.empty()) {
            if (ready_.empty()) {
                // Drained: jump the virtual clock to the next deadline.
                auto it = timers_.begin();
                now_ = it->first;                                       // <- the clock only jumps when NO work is ready
                ready_.push_back(it->second);
                timers_.erase(it);
                continue;
            }
            auto h = ready_.front();
            ready_.pop_front();
            h.resume();                                                 // <- FIFO: oldest ready task resumes first
```

Compilable companion — the pump's ordering rule, proven with main.cpp's own
scenario 2: T0/T2's ready work runs before the clock jumps to T1's 10 ms
deadline, and the virtual clock ends at exactly 10 ms:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "coro/coro.hpp"   // <- chapter-defined: coro::scheduler (§3.8), coro::yield (§3.3),
                           //    coro::sleep (§3.7), coro::gather_group (§3.9), coro::task
#include <chrono>          // <- standard library: std::chrono::milliseconds
#include <iostream>        // <- standard library: std::cout
#include <string>          // <- standard library: std::string

// <- chapter-defined, main.cpp — the demo's logging helper (verbatim, minus the
//    LOG bookkeeping this fence doesn't need):
void say(const std::string& s) { std::cout << "  " << s << "\n"; }

// <- chapter-defined, main.cpp — scenario 2's three tasks (verbatim):
coro::task<void> T1() { co_await coro::sleep(std::chrono::milliseconds(10)); say("T1@10"); }
coro::task<void> T2() { co_await coro::sleep(std::chrono::milliseconds(5));  say("T2@5");  co_await coro::yield(); say("T2@5y"); }
coro::task<void> T0() { say("T0-now"); co_await coro::yield(); say("T0-later"); }

coro::task<void> root(coro::scheduler& s) {   // <- addition: spawn order as in main.cpp's S2
    coro::gather_group g(&s);
    g.spawn([] { return T1(); });
    g.spawn([] { return T2(); });
    g.spawn([] { return T0(); });
    co_await g;
    co_return;
}

int main() {
    coro::scheduler s;
    s.spawn(root(s));
    s.run_until_complete();
    std::cout << "now = "
              << std::chrono::duration_cast<std::chrono::milliseconds>(
                     s.now().time_since_epoch()).count()
              << "ms virtual\n";
    // expected output:
    //   T0-now
    //   T0-later
    //   T2@5
    //   T2@5y
    //   T1@10
    // now = 10ms virtual
}
```

**Check:** what would change if the loop advanced the clock *before* draining the ready
queue? → *A 1 ms timer could preempt work that was already runnable "now" — time would
overtake priority. The demo's exact-transcript checks (S1, S2) would fail.*

## 3.9 `gather_group`: structured concurrency in one `co_await`

`gather_group` is this chapter's structured-concurrency tool: `spawn(child)` stores a
child factory, and `co_await g` suspends the parent until *all* children finish. The
group's `await_suspend` spawns every child wrapped in `child_wrapper` — which catches
exceptions and counts them in `failures_` — and each completion decrements `remaining_`;
the last one enqueues the parent. Scenario S3 shows it: three children, one throws, and
the demo checks results `[1, 2]` with `failures == 1`. The factories are stored as
`std::move_only_function<task<void>()>` (C++23), because `std::function` demands a
copyable callable with a copyable return type — a task-returning lambda is neither.

```cpp
// ILLUSTRATIVE EXCERPT — not a standalone program: verbatim members of
// coro::gather_group in include/coro/coro.hpp (the `<-` comment is an
// annotation). The compilable companion after this fence runs the real group:
// three children, one throwing, counted failure.
    explicit gather_group(scheduler* s) : sched_(s) {}

    void spawn(std::move_only_function<task<void>()> f) {               // <- C++23: std::function can't store this
        children_.push_back(std::move(f));
        ++remaining_;
    }
```

Compilable companion — the group end to end, with main.cpp's own S3 pieces:
`compute(1)` and `compute(2)` succeed, `boom()` throws and is counted by
`child_wrapper`, and `co_await g` resumes the parent only after all three:

```cpp
// Compile & run (from the chapter root, MSVC):
//   cl /std:c++latest /W4 /EHsc /I include fence.cpp
#include "coro/coro.hpp"   // <- chapter-defined: coro::gather_group (§3.9), coro::task,
                           //    coro::yield (§3.3), coro::scheduler (§3.8)
#include <iostream>        // <- standard library: std::cout
#include <vector>          // <- standard library: std::vector
#include <cstddef>         // <- standard library: std::size_t
#include <stdexcept>       // <- standard library: std::runtime_error

coro::task<int> compute(int v) { co_await coro::yield(); co_return v; }  // <- main.cpp, verbatim (C++26: co_return)
coro::task<void> boom()         { throw std::runtime_error("boom"); }    // <- main.cpp, verbatim

coro::task<void> gather_demo(coro::scheduler& s, std::vector<int>& out, std::size_t& failures) {
    coro::gather_group g(&s);
    g.spawn([&]() -> coro::task<void> { int v = co_await compute(1); out.push_back(v); co_return; });
    g.spawn([&]() -> coro::task<void> { int v = co_await compute(2); out.push_back(v); co_return; });
    g.spawn([&]() -> coro::task<void> { co_await boom(); co_return; });   // throws -> counted
    co_await g;                                                          // wait for ALL three
    failures = g.failures();                                             // report back
    co_return;                                                           // <- addition: explicit C++26 exit
}

int main() {
    coro::scheduler s;
    std::vector<int> out;
    std::size_t failures = 0;
    auto r = gather_demo(s, out, failures);   // fresh LAZY task: nothing has run yet
    s.spawn(std::move(r));
    s.run_until_complete();
    std::cout << "results: ";
    for (int v : out) std::cout << v << " ";
    std::cout << "failures: " << failures << "\n";
    // expected output:
    // results: 1 2 failures: 1
}
```

Reading `std::move_only_function<task<void>()>`:

1. The template argument is a *function type* — `task<void>()` reads "takes nothing,
   returns `task<void>`" — not a call. It is the signature every stored callable must match.
2. `std::move_only_function` (C++23) stores any callable with that signature and, unlike
   `std::function`, may itself be moved — exactly what a factory producing move-only tasks
   requires.
3. `spawn(f)` therefore stores the factory itself; calling `f()` later produces a fresh
   task — that is how the group starts each child.

**Check:** why `std::move_only_function` and not `std::function`? → *`std::function`
requires a CopyConstructible callable and a copyable return type; `task` is move-only.
The header's `static_assert` proves `std::move_only_function` accepts a move-only
callable. (Aside: MSVC's `std::function` deviates and accepts them anyway — don't rely
on it.)*

## 3.10 `std::generator`: the pull-based counterpoint

`std::generator` (C++23) is the twin on the other side of the push/pull spectrum: no
scheduler, no queue — the consumer's `++it` *is* the resumption, and `co_yield` hands a
value back through the iterator. The frame dies when the iterator/owner is destroyed, so
there is nothing to leak and nothing to schedule. The demo proves the laziness (S6):
constructing a generator runs its body **zero** times, `begin()` runs it up to the first
`co_yield`, and each `++it` runs it one more step.

```cpp
// Compile & run (from the chapter root, MSVC — no chapter header needed here):
//   cl /std:c++latest /W4 /EHsc fence.cpp
#include <generator>      // <- standard library (C++23): std::generator
#include <vector>         // <- standard library: std::vector
#include <iostream>       // <- standard library: std::cout

// ---- scenario 5: std::generator — the PULL-based lazy twin ------------------
// <- chapter-defined, main.cpp — verbatim:
std::generator<int> fib() {
    int a = 0, b = 1;
    for (;;) { co_yield a; int next = a + b; a = b; b = next; }         // <- co_yield suspends, handing a value to the iterator
}

int main() {
    std::vector<int> vals;                          // <- addition: main.cpp's S5 pull loop:
    auto gen = fib();
    auto it = gen.begin();
    for (int i = 0; i < 6; ++i) { vals.push_back(*it); ++it; }
    std::cout << "fib: ";
    for (int v : vals) std::cout << v << " ";
    std::cout << "\n";
    // expected output:
    // fib: 0 1 1 2 3 5
}
```

Reading `co_yield a`:

1. `co_yield a` means "hand `a` to the consumer as the current value, then suspend here."
2. The handed value is what `*it` reads at the current position; the next `++it` resumes
   the body right after the `co_yield` — iteration *is* resumption.
3. The sequence ends when the body falls off the end or says `co_return;` (§3.2) — there
   are no more values to hand over.

**Check:** what runs if you call `fib()` and never iterate it? → *Nothing: the frame is
created suspended at `initial_suspend`, exactly like a lazy `task` (§3.2) — the body
only starts when `begin()` resumes it to the first `co_yield`. Generators pull; tasks
get pushed.*

## 3.11 Run it yourself

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure   # the CTest target
.\build\Release\demo03.exe                              # the demo
```

`ctest` prints `test03: OK (all checks passed)`; `demo03.exe` prints the S1–S6 lines
(the FIFO transcript `A-1 B-1 A-2 B-2`, `now = 10ms virtual`, gather results `[1, 2]`
with one counted failure, fib `0 1 1 2 3 5`) and ends with
`demo03: all in-demo checks passed`, exiting 0 — any failing in-demo check prints
`DEMO CHECK FAILED: …` to stderr and exits 1.

## 3.12 ❓ Interview

**Q: What is a coroutine, mechanically?** — A function the compiler rewrites into a
resumable state machine: locals and the suspension point live in a heap **frame**,
`std::coroutine_handle` is a typed pointer to it, and `promise_type` is your channel of
hooks (`get_return_object`, `initial_suspend`, `final_suspend`, `return_value`,
`unhandled_exception`) that the compiler calls. (§3.1–§3.2)

**Q: Lazy vs. eager — what does `initial_suspend` decide?** — `suspend_always` = lazy:
the body runs only when someone resumes the handle, which is what a scheduler needs;
`suspend_never` = eager: the body runs at creation, on the creator's stack. (§3.2)

**Q: What are the three awaitable functions?** — `await_ready` (skip suspending if
already done), `await_suspend` (park the waiter: register a continuation, enqueue, or
set a timer — and optionally return a handle for symmetric transfer), `await_resume`
(extract the value or rethrow). (§3.3)

**Q: Who destroys a coroutine frame, and when?** — Exactly one owner, at a moment when
no `resume()` of that task is on the stack: the awaiter for `co_await`ed tasks (in
`await_resume`, after the value/exception is extracted), or the scheduler for spawned
tasks (at the end of a pump iteration, never inline). (§3.4, §3.6, §3.8)

**Q: What is the `std::coroutine_handle` gotcha?** — It is trivially copyable:
`std::move(h)` *copies* and leaves the source non-empty. Hand handles off with
`std::exchange` or you get a silent double-destroy. (§3.6)

**Q: Push vs. pull: `task` vs. `std::generator`?** — `task` is push: a scheduler drives
resumption, it needs an event loop, it is single-consumer, and exceptions travel as an
`exception_ptr`. `std::generator` is pull: the consumer's `++it` is the resumption, no
scheduler is involved, and the frame dies with the iterator. (§3.5, §3.10)

---

## Where the code lives

| File | What it shows |
|---|---|
| `include/coro/coro.hpp` | Everything: `task<T>` / `task<void>` (promise protocol, lazy `initial_suspend`, asynchronous `final_awaitor`, move-only semantics, the `co_await` awaiter with the `std::exchange` hand-off), the `scheduler` (ready queue + virtual-clock pump), `yield()` / `sleep()` awaitables, `gather_group` + `child_wrapper`, and the move-only `static_assert` proofs at the end. |
| `main.cpp` | `demo03` — six scenarios S1–S6: FIFO interleaving, the virtual-clock transcript, gather with one throwing child, value + exception through `co_await`, generator fib, and generator laziness; always-active `DEMO_CHECK`s (not `assert`) so failures survive Release builds. |
| `tests/test03.cpp` | The CTest target — the same deterministic transcripts (plus a fire-and-forget `spawn` check); prints `test03: OK (all checks passed)` or fails with a count. |
| `CMakeLists.txt` | Builds `demo03` + `test03` with `/std:c++latest /W4 /EHsc /permissive-` on MSVC and registers `test03` with CTest. |