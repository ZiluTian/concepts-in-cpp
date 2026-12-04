# Chapter 06 — Concurrency: lock-free by ownership (`concurrency-lockfree`)

> 🎯 **The one sentence:** a data race is what happens when two threads touch the same
> memory with no rules — and this chapter's answer is not "add a lock" but *ownership*:
> give every shared word exactly one writer, publish your writes with `release`, pull
> the other side's in with `acquire`, and let `std::jthread` + `stop_token` make every
> thread quit cooperatively. Read §6.1–§6.6 to learn the lock-free SPSC queue, §6.7–§6.9
> to learn the cancellable worker pool, §6.11 to test yourself.

**How to read this chapter:** each section is bite-sized — a plain-English explanation,
a small snippet taken verbatim from the library, and a **Check:** question with the
answer right after it. Don't scroll past a Check without answering it in your head.

---

## 6.1 Data races: why a lock is only one of the answers

Two threads touching the same memory, at least one of them writing, with no ordering
between the accesses is a **data race** — and in C++ that is not "you might get a weird
number", it is undefined behavior. A **mutex** is the classic answer: serialize every
access and the race disappears. But exclusivity is not the only way to make shared state
safe — if you can design a protocol where each thread has a *private* job on the shared
data, atomics plus memory orders do the same work with no lock at all. The demo's
producer shares the queue with the consumer thread without touching a mutex:

```cpp
std::thread producer([&] {
    for (int i = 1; i <= total; ++i) {
        while (!q.try_push(i)) { std::this_thread::yield(); }
    }
    producer_done.store(true, std::memory_order_release);  // <- shared flag: atomic + published
});
```

**Check:** why doesn't the producer need a `std::lock_guard` around `q.try_push`? →
*Because the queue enforces its own protocol (§6.3, §6.5): one writer per index, ordered
by acquire/release pairs. A lock is one way to make shared state safe; a strict ownership
protocol enforced by atomics is the other way.*

## 6.2 `std::atomic`: make the counters atomic, not the payload

Look at what is — and is not — atomic in the ring buffer. The items live in a plain,
non-atomic `std::array`; the only atomic words are the two counters. That is deliberate:
the payload never needs to be touched by both threads *at the same moment*, because the
protocol guarantees the producer finishes writing a slot before the consumer reads it,
and vice versa. What must be atomic are the *counters*, because those are the words both
threads read and write — and their atomicity is what makes the guarantee checkable.

```cpp
static_assert(N >= 2 && (N & (N - 1)) == 0, "N must be a power of two, >= 2");

std::array<std::optional<T>, N> buf_;            // <- plain payload: NOT atomic
std::atomic<std::size_t> head_{0};   // next slot the consumer reads
std::atomic<std::size_t> tail_{0};   // next slot the producer writes
```

**Check:** why is `buf_` a plain `std::array` instead of `std::atomic<std::optional<T>>`?
→ *The payload doesn't need atomicity, it needs **ordering**: the acquire/release
handshake around the counters (§6.3–§6.4) guarantees the producer's write to a slot
happens-before the consumer reads it. Making every slot atomic would pay for a guarantee
you already have — and an atomic too big for a machine word falls back to a lock, the
very thing this chapter avoids.*

## 6.3 Memory orders: `relaxed` / `acquire` / `release` / `seq_cst`

Every atomic operation in this chapter names its **memory order** explicitly. `relaxed`
means "atomic, but order me against nothing". `release`/`acquire` are a pair: a
release-store *publishes* everything the thread wrote before it, and a matching
acquire-load *pulls those writes in*. `seq_cst` is the default when you name no order —
the strongest guarantee (one total order across all `seq_cst` operations) — and nothing
here needs it, so every operation states exactly what it needs and no more. (The atomics
are C++17-era on purpose; the C++20 in this chapter starts at §6.7 with `jthread`.)

```cpp
bool try_push(T v) noexcept {
    const std::size_t h = head_.load(std::memory_order_acquire);  // other's index <- ACQUIRE
    const std::size_t t = tail_.load(std::memory_order_relaxed);  // own index      <- RELAXED
    if (t - h == N - 1) return false;                   // full (N-1 in flight)
    buf_[t & (N - 1)] = std::move(v);                 // write payload
    tail_.store(t + 1, std::memory_order_release);    // PUBLISH the payload <- RELEASE
    return true;
}
```

**Check:** why is loading your *own* index `relaxed` enough? → *You are the only writer
of your own index, so there is no other thread's write to order against — "atomic, no
ordering" is all you need. The ordering you DO need is against the other side's index,
and that is exactly the acquire-load on the line above.*

## 6.4 The release/acquire handshake: message passing

The **message-passing** pattern is the handshake in its purest form: a flag whose value
carries no meaning beyond "the data is ready", sitting next to plain, non-atomic payload.
The sender writes the payload, then `release`-stores the flag; the receiver spins on an
`acquire`-load of the flag, then reads the payload. The acquire-load synchronizes-with
the release-store, so every payload write happens-before every payload read — that edge
*is* the synchronization, with no lock and no atomic on the payload itself.

```cpp
inline void send_message(message& m, int a, int b, int c, int d) {
    m.payload[0] = a; m.payload[1] = b; m.payload[2] = c; m.payload[3] = d;
    m.ready.store(true, std::memory_order_release);   // publishes payload[]  <- PUBLISH
}
```

```cpp
inline bool recv_message(const message& m, int (&out)[4]) {
    while (!m.ready.load(std::memory_order_acquire)) {   // orders in payload[]  <- ORDER IN
        std::this_thread::yield();
    }
    for (int i = 0; i < 4; ++i) out[i] = m.payload[i];
    return true;
}
```

**Check:** what exactly does `ready.store(true, release)` publish? → *Everything the
sender wrote before that store — all four `payload` writes. The receiver may only read
`payload` after its acquire-load sees the flag, and the two orders are paired across the
threads. That is why plain `int payload[4]` is race-free here: not atomicity, ordering.*

## 6.5 The lock-free SPSC ring buffer: ownership replaces the lock

Now the queue itself. Two threads, two counters, strict ownership: the producer **writes
`tail_` and reads `head_`**; the consumer **writes `head_` and reads `tail_`**. Each side
loads the *other's* index with `acquire` and stores its *own* with `release` — `try_pop`
is `try_push` mirrored, down to the memory orders. That is why there is **no
compare-and-swap anywhere**: CAS exists to arbitrate *multiple writers to one word*, and
here every word has exactly one writer, so plain atomic loads/stores suffice. Add a
second producer and you would need a CAS loop on `tail_` (plus an ABA story) — which is
why MPMC is the classic interview follow-up and SPSC the one lock-free shape that is
trivially correct.

```cpp
bool try_pop(T& out) noexcept {
    const std::size_t t = tail_.load(std::memory_order_acquire);  // other's index <- ACQUIRE
    const std::size_t h = head_.load(std::memory_order_relaxed);  // own index      <- RELAXED
    if (h == t) return false;                           // empty
    out = std::move(*buf_[h & (N - 1)]);                // read payload
    buf_[h & (N - 1)].reset();                          // slot is reusable
    head_.store(h + 1, std::memory_order_release);      // PUBLISH the free slot <- RELEASE
    return true;
}
```

**Check:** why does SPSC need no CAS? → *Because CAS arbitrates contention between
writers, and there is no contention on any word: `tail_` has exactly one writer (the
producer), `head_` exactly one (the consumer). What remains is ordering between the two
threads — and acquire/release supplies that.*

## 6.6 The full test: `t - h == N - 1`, and why one slot is sacrificed

The counters are **monotonically increasing** — `head_`/`tail_` never wrap back to 0;
only the *slot* they select (`index & (N - 1)`) wraps, which is why `N` must be a power
of two (the `static_assert` in §6.2 enforces it). Empty is `head == tail`. Full is the
subtle one: the number of items in flight is `t - h`, and the producer stops at `N - 1`,
leaving one slot permanently empty so "full" and "empty" can never alias to the same
counter state. Unsigned arithmetic keeps `t - h` correct even when a 64-bit counter
eventually wraps. The demo proves it: a 16-slot ring accepts exactly 15 items.

```cpp
spsc_queue<int, 16> q;                    // 16 slots => 15 usable
DEMO_CHECK(q.capacity() == 15);

// Fill to capacity: 15 push, 16th must fail.
int pushed = 0;
while (q.try_push(pushed + 1)) ++pushed;   // pushed counts SUCCESSES
DEMO_CHECK(pushed == 15);
DEMO_CHECK(!q.try_push(9999));            // full: no 16th item
```

**Check:** why is the full test `t - h == N - 1` instead of the textbook `t + 1 == h`?
→ *The textbook test assumes indices that live in `[0, N)` and wrap around; these
counters are unbounded and monotonically increasing, so `t + 1 == h` would never be
true. And stopping at `N - 1` (not `N`) keeps one slot empty, so the full state
(`t - h == N - 1`) can never be confused with the empty state (`h == t`).*

## 6.7 `std::jthread`: the thread that cancels itself

Second half of the chapter: running work on threads, and *stopping* them cleanly. The
pool's workers are `std::jthread`s, not `std::thread`s. A `std::thread` destructor calls
`std::terminate` if the thread is still joinable — forget one join and the program dies.
A `std::jthread` destructor instead requests stop on its own stop source and joins: a
forgotten thread becomes a cancelled-and-joined thread, not a crash. The pool keeps the
same contract one level up — its destructor calls `request_stop_and_join()`.

```cpp
explicit worker_pool(std::size_t n) {
    for (std::size_t i = 0; i < n; ++i)
        workers_.emplace_back([this] { run(); });   // <- std::vector<std::jthread>
}

worker_pool(const worker_pool&) = delete;
worker_pool& operator=(const worker_pool&) = delete;

~worker_pool() { request_stop_and_join(); }         // <- dtor = stop + join
```

**Check:** if you always join your threads yourself, what does `jthread` actually buy
you? → *A safety net for the day you don't: a forgotten `std::thread` terminates the
program, while a forgotten `std::jthread` self-cancels and joins in its destructor. It
also carries a `stop_source` for cooperative cancellation — though note the pool's
workers observe the pool's own `stop_source_` (§6.8), not each jthread's personal token.*

## 6.8 `stop_source` / `stop_token` / `stop_callback`: cooperative cancellation

Cooperative cancellation means threads check *whether they should still be working*
instead of being killed from outside. C++20 gives you a trio: `std::stop_source` (the
switch — one `request_stop()` call flips it and broadcasts to every token derived from
it), `std::stop_token` (the read-only view a task polls), and `std::stop_callback` (a
resource that *reacts* at the cancellation moment — no polling). The pool exposes its
token, and the demo registers a callback on a task that is about to block:

```cpp
const std::stop_token st = pool.stop_token();
std::mutex m;
std::condition_variable cv;
bool woken = false;
std::atomic<bool> finished{false};

std::stop_callback on_stop(st, [&] {          // reacts WITHOUT polling  <- FIRES on request_stop()
    std::lock_guard lock(m);
    woken = true;
    cv.notify_all();
});
```

**Check:** why a `stop_callback` instead of checking `st.stop_requested()` inside the
task? → *The task parks in `cv.wait()` — a blocked thread evaluates its predicate only
when something wakes it. Polling would either burn CPU or sleep past the cancellation;
the callback runs at the exact moment `request_stop()` is called, so the task wakes in
time and finishes cleanly. Rule of thumb: loops poll `stop_requested()`, blocked
resources register a callback.*

## 6.9 The worker pool: draining shutdown, no parked workers

The pool itself is a mutex-guarded `std::deque` of tasks, one condition variable, and N
`jthread`s. The whole shutdown policy lives in the wait predicate: a worker wakes on *a
new task OR a stop request*, and exits only when it is stopped *and* the queue is
drained. That is **draining** shutdown — every task submitted before `request_stop()`
still runs, nothing is silently dropped, and no worker can sit parked in `wait()`
through a cancellation (the `notify_all()` inside `request_stop_and_join()` wakes them).
`submit()` after shutdown returns `false`: refused, not queued into a dying pool.

```cpp
cv_.wait(lock, [this, &st] {
    return st.stop_requested() || !tasks_.empty();   // <- stop is a wake condition
});
if (tasks_.empty()) return;   // stop requested AND queue drained  <- exit only when drained
task = std::move(tasks_.front());
tasks_.pop_front();
```

**Check:** what bug does `st.stop_requested()` inside the wait predicate prevent? → *A
hung shutdown: without it, an idle worker sits parked in `wait()` forever and
`request_stop()` has nothing left to wake it with. The predicate makes "please stop" a
legitimate wake-up condition — while the `tasks_.empty()` check right after still
guarantees drain-before-exit.*

## 6.10 Run it yourself

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure   # the CTest target
.\build\Release\demo06.exe                              # the demo
```

`ctest` finishes with `test06: OK (all checks passed)`; the demo prints one line per
scenario — S1 ring capacity/FIFO, S2 100,000 items across two threads with the correct
sum, S3a all 1000 pool tasks ran and post-stop submits were rejected, S3b a blocked task
woken by `stop_callback`, S4 the `{11,22,33,44}` message transfer — and ends with
`demo06: all in-demo checks passed`, exiting 0. Any failed in-demo check prints
`DEMO CHECK FAILED: …` to stderr and exits 1.

## 6.11 ❓ Interview

**Q: What is a data race, and why is a mutex only one of the answers?** — Two threads
access the same non-atomic memory, at least one writing, with no ordering between them:
undefined behavior. A mutex serializes access; an atomic protocol with explicit memory
orders (this chapter's SPSC queue) publishes and synchronizes with no lock at all.
(§6.1)

**Q: `relaxed` vs `acquire`/`release` vs `seq_cst`?** — `relaxed` = atomicity without
ordering. A `release`-store publishes all prior writes of that thread; a matching
`acquire`-load pulls them in — a happens-before edge. `seq_cst` is the default and adds
one total order across all `seq_cst` ops: strongest, costliest, unnecessary once you
know the protocol. (§6.3–§6.4)

**Q: Why is an SPSC queue lock-free with no compare-and-swap?** — Each index has exactly
one writer (producer → `tail_`, consumer → `head_`), so there is no word to arbitrate;
ordering comes from the other side's acquire/release pair. A second producer forces a
CAS loop on `tail_` (plus ABA handling) — that is the SPSC → MPMC jump. (§6.5)

**Q: Why does an N-slot ring hold only N − 1 items?** — One slot stays permanently empty
so the full state (`t - h == N - 1`) can never alias the empty state (`h == t`). The
counters are monotonic, so the textbook wrapping test `t + 1 == h` is simply wrong here;
`N` must be a power of two for the slot mask. (§6.6)

**Q: `std::jthread` vs `std::thread`?** — A joinable `std::thread`'s destructor terminates
the program; a `jthread`'s destructor requests stop and joins, and it carries a
`stop_source` for cooperative cancellation. (§6.7)

**Q: How do you shut down a worker pool without hanging or dropping tasks?** —
`request_stop()` + `notify_all()`; each worker's wait predicate includes
`stop_requested()` so nobody stays parked; a worker exits only when stopped *and* the
queue is drained; `submit()` after stop returns `false`. (§6.8–§6.9)

---

## Where the code lives

| File | What it shows |
|---|---|
| `include/spsc/spsc.hpp` | Everything: `spsc_queue` (ownership model, acquire/release orders, the `t - h == N - 1` full test, power-of-two `static_assert`), `worker_pool` (`jthread` + `stop_source` trio, draining shutdown), and the `message` / `send_message` / `recv_message` release-acquire handshake. |
| `main.cpp` | `demo06` — S1 capacity/FIFO, S2 100k items across threads, S3 pool draining + `stop_callback` cancellation, S4 message transfer; always-active `DEMO_CHECK`s (not `assert`) so failures survive Release builds. |
| `tests/test06.cpp` | The CTest target — re-checks the queue across 10k index wraps, the two-thread transfer, pool drain-on-stop, and callback cancellation; `ctest` goes red if anything breaks. |
| `CMakeLists.txt` | Build setup — `/std:c++latest /W4 /EHsc /permissive-` on MSVC, `demo06` + `test06` targets, `enable_testing()`. |