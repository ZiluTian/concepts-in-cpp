# 06 — Concurrency: a lock-free SPSC queue + `jthread`/`stop_token` pool

Two self-contained pieces of real concurrency:

- a **lock-free single-producer/single-consumer ring buffer** — where the
  memory model (acquire/release) *is* the synchronization;
- a **`std::jthread` worker pool** driven by `std::stop_source` /
  `std::stop_token` / `std::stop_callback` — cooperative cancellation with
  prompt, deadlock-free shutdown.

## Concepts illustrated

| # | Feature | Where |
|---|---------|-------|
| 1 | SPSC ownership model: producer writes `tail_`, consumer writes `head_`; each *reads the other's* index | `spsc_queue` |
| 2 | why **no CAS** is needed for SPSC (two threads, two indices, strict ownership) | `spsc_queue` |
| 3 | `memory_order_acquire` on the *other* index, `relaxed` on your *own* index; `release` on publish | `try_push`/`try_pop` |
| 4 | the message-passing pattern: release-store publishes prior writes, acquire-load orders them in | `message`, `send_message`/`recv_message` |
| 5 | N-1 usable capacity (one slot sacrificed so empty/full are distinguishable); power-of-two + mask | `capacity()`, `t & (N-1)` |
| 6 | `std::jthread` vs `std::thread`: destructor = `request_stop()` + `join()` | `worker_pool` |
| 7 | `std::stop_source`/`stop_token`/`stop_callback`: broadcast cancellation, observed without polling | S3b |
| 8 | draining shutdown: wait predicate includes `stop_requested()` (no worker left parked) and queued tasks run before exit | `worker_pool::run` |
| 9 | `submit()` after stop returns `false` (dropped, not queued) | `worker_pool::submit` |
| 10 | SPSC vs MPMC: why the lock-free proof only works with ONE producer and ONE consumer | header comment |

## The deep cut: why two loads/stores replace a lock

```
producer:  buf[slot] = v;            // write payload
           tail_.store(t+1, release) // PUBLISH
consumer:  t = tail_.load(acquire)   // SEE the publication
           out = buf[slot]           // read payload (ordered after acquire)
```

- `tail_.store(release)` + `tail_.load(acquire)` form a **happens-before**
  edge: every write the producer made *before* the store (the payload) is
  visible to the consumer *after* the load. That edge is the entire
  synchronization — there is no lock, no atomic on the payload, no memory
  fence.
- The *own* index can be loaded `relaxed`: you own it, nobody else writes
  it, and there is no data dependency to order.
- Why SPSC only: with multiple producers, two threads would write `tail_`
  — you'd need a CAS loop and an ABA story. That jump (SPSC → MPMC) is the
  classic interview follow-up; the answer is "CAS on the tail, plus a
  version/epoch or lock-based queue".

## The deep cut #2: shutdown must be prompt *and* clean

The pool's wait predicate is the whole trick:

```cpp
cv_.wait(lock, [this, &st] { return st.stop_requested() || !tasks_.empty(); });
if (tasks_.empty()) return;         // stop requested AND queue drained
```

A worker can only be blocked in `wait()`, and `wait()` is woken by
`request_stop()` (via `notify_all` after the token flips). A worker exits
only when the stop flag is set *and* the queue is empty — so every task that
was submitted before shutdown still runs, in order, and no worker sits
parked holding a mutex. The ABORTIVE alternative (drop the queue on stop) is
`if (st.stop_requested()) return;` in that spot. `std::jthread` then provides a *second* safety net —
even a pool that forgot `request_stop_and_join` gets a `request_stop()`
from each `jthread`'s destructor (though the pool's own `stop_source` is
what this code observes).

## Build & run (standalone)

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\demo06.exe
```

One-line no-CMake build:

```powershell
cmd /c "call ""C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"" >NUL && cl /nologo /std:c++latest /EHsc /W4 main.cpp /I include /Fe:demo06.exe && demo06.exe"
```

## Demo transcript (what the checks assert)

- **S1 — ring capacity/FIFO:** 16-slot ring → 15 usable; 15 pushes OK, the
  16th is rejected; drain in exact FIFO order; empty pop rejected.
- **S2 — two threads, 100k items:** producer `std::thread` + consumer main
  thread over the SPSC queue: every item present, in order, correct sum
  (`total*(total+1)/2`).
- **S3a — pool of 4:** all 1000 submitted tasks run; after
  `request_stop_and_join()`, `submit` returns `false` and the late task
  provably never runs.
- **S3b — cancellation:** a task blocks on a `condition_variable` woken by
  a `stop_callback` registered on the pool's `stop_token`; the pool's
  shutdown fires the callback, the task finishes, the join completes.
- **S4 — message passing:** `{11,22,33,44}` written by a sender thread,
  read by the receiver after the acquire-load of the release-published
  flag.

## Key interview takeaways

- **Name the model:** "SPSC lock-free because each index has exactly one
  writer; the other thread's acquire of my release is the happens-before
  edge that publishes the payload." Then say what breaks it: "a second
  producer → CAS on tail; a second consumer → CAS on head; both → version
  counters or a lock."
- **`relaxed` is a statement.** Loading your own index relaxed is an
  assertion that you own it — interviewers like hearing *which* order each
  operation uses and why.
- **`jthread` is a contract, not a convenience:** destructor semantics
  (`request_stop` + `join`) mean a leaked `jthread` self-cancels; but you
  still must design the *work* to observe the token (blocking calls that
  ignore cancellation are the classic "cancellation didn't work" bug).
- **`stop_callback` for resources, `stop_requested()` for loops:** the
  callback is how a blocked thread wakes *at the cancellation moment*
  instead of on its next polling tick — zero-spin shutdown.
- **Abortive vs drain shutdown** is a policy decision; the demo picks
  drain (every submitted task runs, in order, before the pool exits) and
  still makes `submit` *testable* after shutdown (returns `false` instead
  of enqueueing into a dying pool).
