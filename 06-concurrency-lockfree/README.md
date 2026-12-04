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

Reading that snippet piece by part:

1. `std::thread producer([&] { ... });` starts a new thread whose entry function is the **lambda** that follows. `[&]` is its capture list — the body uses enclosing-scope variables (`q`, `total`, `producer_done`) *by reference*, which is why the thread must be `join`ed before those locals die.
2. `std::this_thread::yield()` says "this thread has nothing to do right now — let another run": the spin that waits for queue room.
3. `producer_done.store(true, std::memory_order_release)` writes `true` into an atomic with an explicit *memory order* — first argument is the value, second the order; what `release` guarantees is §6.3's subject.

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

Reading the operations piece by part:

1. `head_.load(std::memory_order_acquire)` atomically *reads* the counter — its one argument is the memory order, and it returns the current value. `tail_.store(t + 1, std::memory_order_release)` atomically *writes*: first argument is the value, second the order.
2. `buf_[t & (N - 1)]` maps the counter to a slot: `&` is bitwise AND, and for a power-of-two `N`, `x & (N - 1)` keeps `x`'s low bits — the same as `x % N`, but cheaper. That is what makes `N`'s power-of-two-ness load-bearing (§6.2's `static_assert` enforces it).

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

Reading the parameter `int (&out)[4]`, from the identifier `out` outward:

1. `&out` declares `out` a **reference**; `[4]` says it refers to an **array of 4 `int`s** — the caller's own array (here, the demo's `int got[4]`), not a copy.
2. The parens are what make it legal: without them, `int out[4]` as a parameter would decay to `int*` (size lost — and the function could not write back into the caller's array), and `int &out[4]` would parse as an *array of 4 references* (ill-formed). `(&out)` binds the reference first, then `[4]` applies to it.
3. The size `4` is part of the parameter's type, mirroring `message::payload[4]`; inside the body, `out[i] = m.payload[i]` writes straight through into the caller's array.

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

Reading the worker construction piece by part:

1. `workers_.emplace_back([this] { run(); });` constructs one `std::jthread` in place in the vector and starts it immediately; its entry function is the lambda that follows.
2. `[this]` is the capture list — the lambda captures a pointer to *this* pool, so the `run()` in the body is the pool's own member function: every worker thread enters `run()` and starts pulling tasks (§6.9).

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

Reading the registration piece by part:

1. `std::stop_callback on_stop(st, [&] { ... });` constructs a *guard object*: while `on_stop` lives, the callable is registered on `st` and fires — on the thread that calls `request_stop()` — when cancellation is requested; destroying `on_stop` unregisters it.
2. Inside, `std::lock_guard lock(m);` — type deduced from `m` — locks the mutex for the callback's scope, so `woken = true` and `cv.notify_all()` are synchronized with the task's `cv.wait` on the same mutex (§6.16). The `[&]` capture works as in §6.1: the body may touch `m`, `woken`, `cv` by reference.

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

Reading that loop piece by part:

1. `[this, &st]` is a mixed capture list: `this` (the pool) is captured by pointer, and `st` — the worker's local `std::stop_token` — by reference; the predicate calls `st.stop_requested()` and reads `tasks_` through `this`.
2. `cv_.wait(lock, pred)` is the predicate form of wait — the full story (spurious/lost wakeups) is §6.16; enough here that it re-checks the predicate on every wake, and that `lock` is a `std::unique_lock` which `wait` may temporarily unlock.
3. `task = std::move(tasks_.front()); tasks_.pop_front();` takes the oldest task out of the deque — `std::move` moves the `std::function` out rather than copying it — and in the full code the lock's scope ends before `task()` runs, so no worker holds the mutex while running a task.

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

`ctest` runs two targets — `test06` (queue + pool) and `test06b` (spinlock, seqlock,
Treiber stack, `scoped_lock`, bounded buffer) — each finishing with `OK (all checks
passed)`; the demo prints one line per scenario — S1 ring capacity/FIFO, S2 100,000
items across two threads with the correct sum, S3a all 1000 pool tasks ran and
post-stop submits were rejected, S3b a blocked task woken by `stop_callback`, S4 the
`{11,22,33,44}` message transfer, S5 spinlock: two threads × 50,000 locked increments
= exact total, S6 seqlock: consistent triples only, zero torn reads, S7 Treiber stack:
every element returned exactly once, S8 `scoped_lock` in reverse lock order: exact
sum, S9 bounded buffer: strict FIFO across threads — and ends with `demo06: all
in-demo checks passed`, exiting 0. Any failed in-demo check prints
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

**Q: What is the ABA problem, and where does a lock-free Treiber stack hit it?** — CAS
compares a pointer's *value*, not its history: while a thread is stalled, the head goes
A → B → A (the node is popped and a new node reuses the same address), so the stalled
CAS *succeeds* on state it never validated. Fixes: tagged pointers (a counter stamped
into the head's low bits), hazard pointers / epoch-based reclamation, or never reusing
an address while it might be referenced. (§6.14)

**Q: `compare_exchange_weak` vs `compare_exchange_strong`?** — weak may fail
*spurious* (report failure although the value never changed); strong only fails when
the value really changed. Weak is harmless inside a retry loop — that is exactly where
it belongs — and often compiles to a cheaper instruction sequence. (§6.14)

**Q: How do you prevent deadlock?** — Deadlock needs all four Coffman conditions
(mutual exclusion, hold-and-wait, no preemption, circular wait); break any one. The
two practical moves: a global lock ordering (kills circular wait by decree), or
`std::scoped_lock`, which locks a set of mutexes deadlock-free regardless of order.
(§6.15)

**Q: Why must `condition_variable` always be waited on with a predicate?** — `wait()`
can wake spuriously without any notify, and a notify can land between "condition
false" and "parked"; `wait(lock, pred)` re-checks the predicate before sleeping and
after every wake, so both hazards vanish. (§6.16)

## 6.12 Spinlock: test-and-test-and-set with a pause

A mutex parks a waiting thread in the OS scheduler — right for a long critical
section, overkill for a few instructions. A **spinlock** does the opposite: the
waiting thread loops, re-checking, burning CPU but paying no scheduler round-trip.
The naive version — a bare `exchange(true)` in a loop — has a pathology: every spin
iteration is a read-modify-write that claims the cache line exclusively, so N
spinners on one word keep invalidating each other's copies and saturate coherence
traffic even while the lock is held. **Test-and-test-and-set (TTAS)** splits the
operation: *test* with a plain load (cheap, shareable, repeatable), and only when
the load reads free pay for the *set* (the atomic RMW). Between tests, a **pause**
instruction (`_mm_pause` on x86) yields the pipeline, calms the bus, and saves
power; the cross-platform fallback is `std::this_thread::yield()`.

```cpp
void lock() noexcept {
    for (;;) {
        while (locked_.load(std::memory_order_relaxed))  // TEST: plain load
            cpu_pause();                                 // <- PAUSE between tests
        if (!locked_.exchange(true, std::memory_order_acquire))  // SET: acquire the lock
            return;
    }
}
```

Reading the SET line piece by part:

1. `locked_.exchange(true, std::memory_order_acquire)` atomically *writes* `true` into the flag and *returns the value it replaced* — one read-modify-write, with the order named as the second argument.
2. So `if (!locked_.exchange(...))` is the whole test: the returned old value `false` means the flag was free and this thread's write just claimed the lock; `true` means somebody got there first, and the loop tries again.

The guard is the usual RAII shape — `spinlock_guard g(lk)` locks on construction
and unlocks on every exit path — and the demo's proof is exact: two `jthread`s
doing 50,000 locked increments each must land on exactly 100,000 (S5).

**Check:** why is the TEST load `relaxed` instead of `acquire`? → *The test phase
only reads the flag to decide whether to try the SET — it publishes and consumes
nothing, so ordering it buys nothing and costs coherence traffic. The ordering you
actually need — acquire, so the critical section can't float above the lock
acquisition — rides on the `exchange` in the SET phase.*

## 6.13 Seqlock: readers that never block

A mutex makes readers queue behind the writer even when the write is a few
nanoseconds. A **seqlock** flips that: the writer bumps a sequence counter to ODD
before touching the payload and back to EVEN when done; a reader loads the counter
twice around its payload read and keeps the snapshot only if both reads saw the
same EVEN number. A reader that lands mid-write sees ODD — or a counter that
changed between the two reads — and retries. No blocking, no queueing, just a
cheap retry loop. Ideal when reads dominate and writes are short; the price is
that a reader can spin — there is no "sleep until stable", only retry.

```cpp
void write(const T& v) {
    seq_.fetch_add(1, std::memory_order_relaxed);        // -> ODD: "writing"
    std::atomic_thread_fence(std::memory_order_release);
    payload_ = v;                                        // mutate the payload
    std::atomic_thread_fence(std::memory_order_release);
    seq_.fetch_add(1, std::memory_order_relaxed);        // -> EVEN: "done"
}
```

Reading the writer piece by part:

1. `seq_.fetch_add(1, std::memory_order_relaxed)` atomically adds `1` to the counter — first argument the amount, second the order — and returns the old value (ignored here); the two bumps take EVEN → ODD → EVEN.
2. `std::atomic_thread_fence(std::memory_order_release)` is a *free* ordering operation: it names an order, touches no variable, and constrains how this thread's surrounding memory operations may be observed reordered — that is how the plain (non-atomic) `payload_` takes part in the protocol.

The two release fences are load-bearing: the first keeps the ODD bump from sliding
past the payload writes (so a reader can never miss an in-flight write), the second
keeps the payload writes from sliding past the EVEN bump (so a reader that accepts
a snapshot never accepts a half-written payload).

**Check:** why must the counter be ODD *during* the write, instead of just "some
new value"? → *Parity is a flag a reader can test with a single load: ODD means "a
write is in flight — do not trust my snapshot". Any even value means "no write in
flight", and two equal even reads around the payload mean nothing changed in
between. A plain incrementing counter would force the reader to reason about which
specific value it saw.*

## 6.14 Treiber stack: CAS, weak vs strong, and ABA

The **Treiber stack** is the classic lock-free data structure: a singly-linked
list whose head is one atomic pointer, arbitrated with compare-and-swap. Push
allocates a node, snapshots the head as `expected`, and CASes the head to the
node; on failure `expected` is reloaded with the current head, the node is
re-linked against it, and the CAS retries. Pop mirrors it: CAS the head to
`head->next`, then read the node. Two interview traps live here.

The first is `compare_exchange_weak`: it is *allowed* to fail spuriously — report
failure although the head never changed. Inside a retry loop that is harmless (one
more iteration) and it is the standard choice because it maps to cheaper hardware
sequences (load-linked/store-conditional). `compare_exchange_strong` never fails
spuriously — the right tool for a one-shot "try once" operation, the wrong one to
reach for inside a loop.

The second is the **ABA problem**: CAS compares a pointer *value*, not *history*.
Thread 1 reads `head == A` and stalls; thread 2 pops A, pops B, and pushes a node
that reuses A's address; the list is now completely different, but `head == A`
again — and thread 1's CAS *succeeds*, on state it never validated. A → B → A is
invisible to CAS. The fixes: **tagged pointers** (stamp a counter into the head's
low bits so A → B → A changes the tag), **hazard pointers / epoch-based
reclamation** (never reuse an address while any thread might still hold it), or
**never reuse addresses at all** — which is what this chapter's teaching version
does: popped nodes are parked on a `recycled_` list and freed by the destructor, so
no address comes back while the stack is running, and a stalled CAS can never be
fooled. The demo (S7) pushes 10,000 unique values from 4 threads and requires
every one back exactly once.

```cpp
node* expected = head_.load(std::memory_order_relaxed);
n->next = expected;
// compare_exchange_WEAK: may fail spuriously — inside this retry loop
// that is harmless, and on success the node is published with RELEASE.
while (!head_.compare_exchange_weak(expected, n,
                                    std::memory_order_release,   // publish the node
                                    std::memory_order_relaxed)) {
    n->next = expected;              // head moved: re-link, retry
}
```

Reading the four-argument CAS call piece by part:

1. First argument, `expected`: the pointer value the head is *expected* to hold — the snapshot loaded above. On failure the call overwrites it with the head's actual current value; that reload is what the retry re-links against.
2. Second argument, `n`: the value to write if the comparison succeeds — the new node, which becomes the head.
3. Third argument, `std::memory_order_release`: the order applied *on success* — it publishes the node and its `next` link to every thread that later acquires the head.
4. Fourth argument, `std::memory_order_relaxed`: the order applied *on failure* — a failed read of the head needs atomicity, not ordering.

**Check:** why must `expected` be a separate variable from the node pointer `n`? →
*The failed CAS overwrites `expected` with the current head — that reload is the
whole retry mechanism. If expected and desired alias one variable, the retry CASes
the head to *itself*: a silent no-op that looks like success and pushes nothing.
The node must also be re-linked (`n->next = expected`) against the head it just
lost the race to.*

## 6.15 Deadlock: the four conditions, lock ordering, `scoped_lock`

Deadlock is not bad luck — it is the conjunction of four **Coffman conditions**,
all of which must hold at once: **mutual exclusion** (the mutex has exactly one
holder), **hold and wait** (a thread holds one lock while waiting for another),
**no preemption** (a lock is released only by its holder), and **circular wait**
(T1 waits for T2, T2 waits for T1, …). Kill any one and deadlock is impossible.
The two practical kills: (1) **consistent lock ordering** — decree one global
order (everyone takes `m1` before `m2`) and no cycle can ever form; (2)
**`std::scoped_lock`** — locks a *set* of mutexes deadlock-free regardless of
order, by an internal try-and-back-off arbitration, so you never have to promise
ordering discipline. The demo (S8) runs two threads taking the same two mutexes in
*reverse* order through `scoped_lock` — safe by construction, exact sum guaranteed.

```cpp
void bump_from_left(long long n) {        // lock order: m1 -> m2
    std::scoped_lock lock(m1, m2);
    sum.fetch_add(n, std::memory_order_relaxed);
}

void bump_from_right(long long n) {       // lock order: m2 -> m1  <- REVERSED
    std::scoped_lock lock(m2, m1);
    sum.fetch_add(n, std::memory_order_relaxed);
}
```

Reading `std::scoped_lock lock(m1, m2)` piece by part:

1. Nothing is written in `<...>`: the guard's template arguments are *deduced* from the constructor's arguments — here two `std::mutex`es — so one spelling locks any number of mutexes (that is the variadic part).
2. The constructor acquires *all* of them deadlock-free by an internal try-and-back-off protocol, regardless of the order listed — which is why two threads in reverse order cannot form a cycle.
3. `lock` unlocks every mutex it holds when it goes out of scope (RAII), and `sum.fetch_add(n, ...)` then runs inside the critical section — the atomic-add shape from §6.13.

One guard distinction to keep straight: `std::lock_guard` is the cheap
always-locks-now RAII wrapper; `std::unique_lock` is the **deferrable** one
(`defer_lock` / `try_to_lock` / `adopt_lock`) — and it is the only guard a
condition variable can use, because `cv.wait()` must temporarily *unlock* the
mutex and relock it on the way out (§6.16).

**Check:** which Coffman condition does consistent lock ordering kill — and what
does `scoped_lock` kill it *with*? → *Both kill **circular wait**: ordering makes a
cycle unexpressible by decree (one global order), while `scoped_lock` breaks the
cycle by arbitration (a global acquire protocol with back-off), which is why two
threads in reverse order are safe without any ordering promise.*

## 6.16 `condition_variable`: always wait WITH a predicate

A condition variable parks a thread until notified — but a bare `wait()` has two
traps. **Spurious wakeup:** `wait()` may return although nobody notified it.
**Lost wakeup:** a `notify` can land in the window between "condition still
false" and "thread parked" — the notification is spent before the waiter exists.
One idiom kills both: **always wait with a predicate**, `wait(lock, pred)`. The
predicate is checked before sleeping and re-checked after every wake, so a
spurious wakeup just falls back asleep, and a notify that landed in the window is
seen on the first check. The predicate must be evaluated under the same mutex the
notifier holds — which is why the buffer's waits take `std::unique_lock`, not
`std::lock_guard` (only `unique_lock` can be temporarily unlocked).

```cpp
void push(T v) {
    std::unique_lock lock(m_);
    not_full_.wait(lock, [this] { return buf_.size() < N; });  // <- predicate, not if
    buf_.push_back(std::move(v));
    not_empty_.notify_one();
}

T pop() {
    std::unique_lock lock(m_);
    not_empty_.wait(lock, [this] { return !buf_.empty(); });   // <- predicate
    T v = std::move(buf_.front());
    buf_.pop_front();
    not_full_.notify_one();
    return v;
}
```

Reading `not_full_.wait(lock, [this] { return buf_.size() < N; })` piece by part:

1. First argument, `lock`: the `std::unique_lock` (type deduced from `m_`) that owns the mutex — passed by reference so `wait` can unlock it while parked and relock it on the way out (§6.15).
2. Second argument: the predicate `[this] { return buf_.size() < N; }` — a lambda with the same `[this]` capture as §6.7, reading `buf_` through `this`, the buffer itself.

The demo (S9) pushes 5,000 items through a 64-slot buffer from one thread and pops
them from another: the producer blocks when full and the consumer blocks when
empty, and strict FIFO order proves no wakeup was lost and no wake was wasted.

**Check:** why is `wait(lock, pred)` equivalent to `while (!pred()) wait(lock);` —
and why write the one-call form? → *Semantically the predicate form IS that loop:
check, park, re-check on every wake. Writing it as one call makes the "always
re-check" guarantee impossible to forget — and the check is atomic with respect to
the mutex, so no notify can slip between the last check and the park.*

## 6.17 Lock-free ≠ wait-free ≠ fast: cache lines and memory models

Two vocabulary upgrades interviews ask for. **Lock-free** means: at least one
thread makes progress in a bounded number of steps — but an unlucky thread can
starve (spin, retry, fail CAS repeatedly). **Wait-free** means: *every* thread
finishes in a bounded number of steps — no starvation, at the cost of usually more
work per operation. And lock-free is *not* automatically faster: a contended atomic
word is a **cache-line bouncing** contest — every RMW claims the line exclusively,
invalidating every other core's copy, and the next core's access is a
coherence-miss round-trip. Under heavy contention a well-behaved mutex (which
parks losers and lets the line settle) can beat a CAS loop. Lock-free bounds the
worst-case *system* progress; it bounds nothing about per-operation cost.

The same goes for the memory model. x86 is **TSO** (total store order): stores
are never reordered with later stores, loads never with earlier loads — the only
reordering the hardware lets you observe is store→load. ARM/POWER are **weakly
ordered**: many more reorderings are permitted, so the acquire/release fences this
chapter uses are *more* load-bearing there — code that "works by accident" on x86
can tear on ARM.

The seqlock's reader shows the price lock-free can charge a *reader*: no blocking,
but a retry loop that re-reads the payload whenever a write slipped in.

```cpp
bool read(T& out) const {
    for (;;) {
        const unsigned s1 = seq_.load(std::memory_order_acquire);
        if (s1 & 1u) continue;                    // ODD: write in flight -> retry
        const T snapshot = payload_;              // read the payload
        std::atomic_thread_fence(std::memory_order_acquire);
        const unsigned s2 = seq_.load(std::memory_order_relaxed);
        if (s1 == s2) {                          // counter unchanged -> stable
            out = std::move(snapshot);
            return true;
        }
        // s2 != s1: a write slipped in between — retry from scratch.
    }
}
```

**Check:** why can a mutex-based counter beat a lock-free CAS-loop counter under
heavy contention? → *The CAS loop makes every loser retry an RMW that claims the
cache line exclusively — the line bounces between cores and each hop is a
coherence-miss round-trip. A mutex parks the losers in the scheduler, the line
settles in one core's cache, and throughput goes up. "Lock-free" is a guarantee
about the system, not a speed promise about the operation.*

---

## Where the code lives

| File | What it shows |
|---|---|
| `include/spsc/spsc.hpp` | Everything: `spsc_queue` (ownership model, acquire/release orders, the `t - h == N - 1` full test, power-of-two `static_assert`), `worker_pool` (`jthread` + `stop_source` trio, draining shutdown), and the `message` / `send_message` / `recv_message` release-acquire handshake. |
| `include/sync/spinlock.hpp` | `spinlock`: test-and-test-and-set loop (`relaxed` TEST + pause, `acquire` SET), `_mm_pause`/`yield` fallback, `spinlock_guard` RAII, `try_lock`. |
| `include/sync/seqlock.hpp` | `seqlock`: ODD/EVEN sequence counter, release/acquire fences on both sides, retrying readers that never block; the `triple` payload. |
| `include/sync/treiber.hpp` | `treiber_stack`: CAS push/pop with `compare_exchange_weak` in retry loops, the expected-vs-desired re-link, and deferred reclamation (`recycled_` list) that keeps ABA from ever firing. |
| `include/sync/deadlock.hpp` | `two_lock_counters`: two threads, two mutexes, reverse lock orders — `std::scoped_lock` deadlock-free. |
| `include/sync/bounded_buffer.hpp` | `bounded_buffer`: two condition variables + predicate waits (`wait(lock, pred)`), `unique_lock` not `lock_guard`, spurious/lost-wakeup proof. |
| `main.cpp` | `demo06` — S1 capacity/FIFO, S2 100k items across threads, S3 pool draining + `stop_callback` cancellation, S4 message transfer, S5 spinlock exact total, S6 seqlock zero torn reads, S7 Treiber every element once, S8 reverse-order `scoped_lock`, S9 bounded-buffer FIFO; always-active `DEMO_CHECK`s (not `assert`) so failures survive Release builds. |
| `tests/test06.cpp` | The first CTest target — re-checks the queue across 10k index wraps, the two-thread transfer, pool drain-on-stop, and callback cancellation; `ctest` goes red if anything breaks. |
| `tests/test06b.cpp` | The second CTest target — spinlock exact total + `try_lock`, seqlock torn-read invariant, Treiber every-element-exactly-once, reverse-order `scoped_lock` sum, bounded-buffer blocking + strict FIFO. |
| `CMakeLists.txt` | Build setup — `/std:c++latest /W4 /EHsc /permissive-` on MSVC, `demo06` + `test06` + `test06b` targets, `enable_testing()`. |