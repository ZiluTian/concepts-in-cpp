// coro.hpp — a single-threaded, deterministic coroutine scheduler.
//
// This header builds, in one file, the machinery you would expect to discuss
// in a C++ coroutines interview:
//
//   * task<T>          — a lazy, move-only, single-consumer coroutine (the
//                        "fire-and-forget" end of the push/pull spectrum)
//   * scheduler        — a ready-queue + virtual-clock event loop
//   * yield() / sleep()— awaitables that re-enqueue the current coroutine
//   * gather_group     — structured concurrency: wait for a set of children
//   * std::generator   — (C++23, contrasted in the demo) the PULL-based twin
//
// Design choices worth knowing (each is a classic interview question):
//
//  1. Lazy tasks: initial_suspend() returns suspend_always, so the body never
//     runs until the scheduler resumes the handle. (The alternative,
//     suspend_never, runs the body at creation — on the CALLER'S stack, which
//     is wrong for a scheduler that must control when work runs.)
//
//  2. All resumption goes through the ready queue. The custom final_awaitor
//     does NOT resume the continuation inline; it enqueues it. This keeps the
//     resume stack shallow and makes it safe to destroy coroutine state (the
//     awaited task is destroyed from the AWAITER side, in a later pump
//     iteration, never while the awaited task's own resume() is on the stack).
//
//  3. Single consumer: a task has exactly one continuation. co_awaiting the
//     same task twice is ill-defined — like a move-only future.
//
//  4. Virtual clock: sleep() uses a scheduler-advanced "now", so tests are
//     deterministic and take no real time. A production loop would use a real
//     timerfd/IOCP timer and thread; the shape is identical.
//
//  5. Handle hand-off must NULL the source. `std::coroutine_handle` is
//     trivially copyable: `std::move(h)` does NOT leave the source empty. So
//     `operator co_await()` takes the handle out with `std::exchange(h_, {})`
//     — if it merely "moved" (i.e. copied) it, the temporary task object's
//     destructor would destroy a frame the awaiter already freed: a silent
//     double-destroy that only crashes when the allocator happens to reuse
//     the block. (This is exactly the class of bug that makes hand-rolled
//     task implementations dangerous, and a favorite interview follow-up.)
#pragma once

#include <coroutine>
#include <chrono>
#include <cstddef>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <functional> // std::move_only_function (C++23) lives here on MSVC
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace coro {

class scheduler; // fwd

// Two-phase-lookup workaround: task<T> is a template, so names that do NOT
// depend on its template parameters are bound at the point of definition —
// where `scheduler` is still an incomplete type. Calling a TEMPLATE function
// makes the call dependent, deferring lookup to instantiation (after
// scheduler is complete). These are declared here and defined after scheduler.
namespace detail {
template<class H> inline void start_fresh(H h);   // mark started + enqueue
template<class H> inline void resume_later(H h);  // enqueue (e.g. a continuation)
} // namespace detail

// ============================================================================
// task<T> — lazy, move-only, single-consumer.
// ============================================================================
template<class T>
class task;

template<class T>
class task {
public:
    struct promise_type {
        // --- state the scheduler / awaiter need to reach ---
        bool started = false;                       // has the handle ever been enqueued?
        bool done_ = false;                         // set in final_suspend
        std::coroutine_handle<> continuation = {};  // the single task waiting on us
        std::exception_ptr exception = {};
        std::optional<T> value;

        // --- the coroutine protocol (what an interview expects you to name) ---
        task<T> get_return_object() {
            // MSVC quirk: coroutine_handle has no standard from_this();
            // from_promise(*this) is the portable way to self-identify.
            return task<T>{std::coroutine_handle<promise_type>::from_promise(*this)};
        }

        // LAZY: do not start on the creator's stack.
        std::suspend_always initial_suspend() noexcept { return {}; }

        struct final_awaitor {
            bool await_ready() const noexcept { return false; }

            std::coroutine_handle<> await_suspend(std::coroutine_handle<promise_type> h) noexcept {
                auto& p = h.promise();
                p.done_ = true;
                if (p.continuation) {
                    // Asynchronous hand-off: let the pump resume the waiter.
                    // (Resuming inline here would run the waiter's destructor
                    //  of our temp task *inside* our resume() — deep and fragile.)
                    detail::resume_later(p.continuation);
                }
                return std::noop_coroutine(); // stay suspended; we are done
            }

            void await_resume() noexcept {}
        };

        final_awaitor final_suspend() noexcept { return {}; }

        void return_value(T v) { value = std::move(v); }
        void unhandled_exception() { exception = std::current_exception(); }
    };

private:
    std::coroutine_handle<promise_type> h_ = {};

public:
    explicit task(std::coroutine_handle<promise_type> h) noexcept : h_(h) {}

    task(const task&) = delete;
    task& operator=(const task&) = delete;

    task(task&& o) noexcept : h_(std::exchange(o.h_, {})) {}
    task& operator=(task&& o) noexcept {
        if (this != &o) {
            if (h_) h_.destroy();
            h_ = std::exchange(o.h_, {});
        }
        return *this;
    }

    ~task() {
        if (h_) h_.destroy(); // destroy whatever still lives (e.g. a fresh task
                              // that was never started)
    }

    std::coroutine_handle<promise_type> handle() const noexcept { return h_; }

    // Move-only co_await: the handle is moved OUT of the task into the awaiter,
    // so the (usually temporary) task object becomes inert and its destructor
    // is a no-op. The awaiter owns the state and destroys it in await_resume.
    struct awaiter {
        std::coroutine_handle<promise_type> h = {};

        bool await_ready() const noexcept { return h.promise().done_; }

        void await_suspend(std::coroutine_handle<> waiter) noexcept {
            auto& p = h.promise();
            p.continuation = waiter;
            if (!p.started) detail::start_fresh(h); // start a fresh task
            // NOTE: a started task that is already enqueued (suspended at a
            // yield) needs no re-enqueue; its final_awaitor will resume us.
        }

        T await_resume() {
            auto& p = h.promise();
            T out = p.value ? std::move(*p.value) : T{};
            auto ex = p.exception;
            h.destroy(); // the awaited state is now ours
            h = {};
            if (ex) std::rethrow_exception(ex);
            return out;
        }

        ~awaiter() { if (h) h.destroy(); } // belt-and-braces fast path
    };

    awaiter operator co_await() && {
        // CRITICAL: std::coroutine_handle is trivially copyable — std::move on
        // it does NOT null the source. Explicitly take the handle out with
        // exchange so the task object becomes inert; otherwise its destructor
        // would destroy a frame the awaiter already freed (double destroy).
        return awaiter{std::exchange(h_, {})};
    }
};

// ---------------------------------------------------------------------------
// task<void> — the full specialization (the classic "void task" pattern:
// no value storage, return_void instead of return_value).
// ---------------------------------------------------------------------------
template<>
class task<void> {
public:
    struct promise_type {
        bool started = false;
        bool done_ = false;
        std::coroutine_handle<> continuation = {};
        std::exception_ptr exception = {};
        std::function<void()> on_done = {}; // set by scheduler::spawn (owned tasks)

        task<void> get_return_object() {
            // MSVC quirk: no standard from_this() — use from_promise(*this).
            return task<void>{std::coroutine_handle<promise_type>::from_promise(*this)};
        }

        std::suspend_always initial_suspend() noexcept { return {}; }

        struct final_awaitor {
            bool await_ready() const noexcept { return false; }

            std::coroutine_handle<> await_suspend(std::coroutine_handle<promise_type> h) noexcept {
                auto& p = h.promise();
                p.done_ = true;
                if (p.continuation) {
                    detail::resume_later(p.continuation);
                } else if (p.on_done) {
                    p.on_done(); // scheduler destroys this task at end of iteration
                }
                return std::noop_coroutine();
            }

            void await_resume() noexcept {}
        };

        final_awaitor final_suspend() noexcept { return {}; }

        void return_void() {}
        void unhandled_exception() { exception = std::current_exception(); }
    };

private:
    std::coroutine_handle<promise_type> h_ = {};

public:
    explicit task(std::coroutine_handle<promise_type> h) noexcept : h_(h) {}

    task(const task&) = delete;
    task& operator=(const task&) = delete;

    task(task&& o) noexcept : h_(std::exchange(o.h_, {})) {}
    task& operator=(task&& o) noexcept {
        if (this != &o) {
            if (h_) h_.destroy();
            h_ = std::exchange(o.h_, {});
        }
        return *this;
    }

    ~task() {
        if (h_) h_.destroy();
    }

    std::coroutine_handle<promise_type> handle() const noexcept { return h_; }
    promise_type& promise() noexcept { return h_.promise(); }
    void release_and_destroy() noexcept { // used by the scheduler
        if (h_) h_.destroy();
        h_ = {};
    }

    struct awaiter {
        std::coroutine_handle<promise_type> h = {};

        bool await_ready() const noexcept { return h.promise().done_; }

        void await_suspend(std::coroutine_handle<> waiter) noexcept {
            auto& p = h.promise();
            p.continuation = waiter;
            if (!p.started) detail::start_fresh(h);
        }

        void await_resume() {
            auto ex = h.promise().exception;
            h.destroy();
            h = {};
            if (ex) std::rethrow_exception(ex);
        }

        ~awaiter() { if (h) h.destroy(); }
    };

    awaiter operator co_await() && {
        // Same CRITICAL exchange as task<T>: null h_ so the (usually
        // temporary) task object cannot double-destroy the frame.
        return awaiter{std::exchange(h_, {})};
    }
};

// ============================================================================
// scheduler — ready queue + virtual clock, one thread.
// ============================================================================
class scheduler {
public:
    scheduler() = default;
    scheduler(const scheduler&) = delete;
    scheduler& operator=(const scheduler&) = delete;

    // Take ownership of a FRESH task<void> and start it on the next pump.
    void spawn(task<void> t) {
        owned_.push_back(std::move(t));
        auto& s = owned_.back(); // deque: references stay valid across push_back
        auto& p = s.promise();
        p.on_done = [this, &s]() { completed_.push_back(&s); };
        if (!p.started) {
            p.started = true;
            ready_.push_back(s.handle());
        }
    }

    void run_until_complete() {
        scheduler* prev = s_current;
        s_current = this;
        while (!ready_.empty() || !timers_.empty()) {
            if (ready_.empty()) {
                // Drained: jump the virtual clock to the next deadline.
                auto it = timers_.begin();
                now_ = it->first;
                ready_.push_back(it->second);
                timers_.erase(it);
                continue;
            }
            auto h = ready_.front();
            ready_.pop_front();
            h.resume();
            // Destroy tasks that just completed (their on_done marked them).
            // Deferred to here — never inline — so destruction happens with
            // no resume() of that task on the stack.
            for (auto* t : completed_) t->release_and_destroy();
            completed_.clear();
        }
        s_current = prev;
    }

    // --- used by awaitables (yield / sleep / gather / task::awaiter) ---
    void enqueue(std::coroutine_handle<> h) { ready_.push_back(h); }
    void schedule(std::coroutine_handle<> h, std::chrono::steady_clock::time_point at) {
        timers_.emplace(at, h);
    }
    std::chrono::steady_clock::time_point now() const { return now_; }

    static scheduler& current() {
        if (!s_current) throw std::logic_error("coro::scheduler::current() outside run_until_complete");
        return *s_current;
    }

private:
    std::deque<std::coroutine_handle<>> ready_;
    std::map<std::chrono::steady_clock::time_point, std::coroutine_handle<>> timers_;
    std::deque<task<void>> owned_;     // fire-and-forget tasks (stable addresses)
    std::vector<task<void>*> completed_;// destroyed at end of each pump iteration
    std::chrono::steady_clock::time_point now_{}; // VIRTUAL clock

    inline static thread_local scheduler* s_current = nullptr;
};

// Definitions (after scheduler is complete — that's why the task templates
// could only forward-declare and call these as dependent names).
namespace detail {
template<class H>
inline void start_fresh(H h) {
    h.promise().started = true;
    scheduler::current().enqueue(h);
}

template<class H>
inline void resume_later(H h) {
    scheduler::current().enqueue(h);
}
} // namespace detail

// ============================================================================
// yield() / sleep() — awaitables that hand the queue back to the scheduler.
// Both are tiny wrapper coroutines: the wrapper is the handle that gets
// re-enqueued, and its completion hands off to whoever co_awaited it.
// ============================================================================
inline task<void> yield() {
    struct awaitor {
        bool await_ready() const noexcept { return false; }
        void await_suspend(std::coroutine_handle<> h) noexcept {
            scheduler::current().enqueue(h);
        }
        void await_resume() noexcept {}
    };
    co_await awaitor{};
}

inline task<void> sleep(std::chrono::steady_clock::duration d) {
    struct awaitor {
        std::chrono::steady_clock::duration d;
        bool await_ready() const noexcept { return false; }
        void await_suspend(std::coroutine_handle<> h) noexcept {
            auto& s = scheduler::current();
            s.schedule(h, s.now() + d);
        }
        void await_resume() noexcept {}
    };
    co_await awaitor{d};
}

// ============================================================================
// gather_group — structured concurrency.
//
// std::move_only_function<task<void>()> is the C++23 point: a std::function
// CANNOT store a callable whose result is a move-only task (std::function
// requires a copyable return type); move_only_function can.
// ============================================================================
class gather_group {
public:
    explicit gather_group(scheduler* s) : sched_(s) {}

    void spawn(std::move_only_function<task<void>()> f) {
        children_.push_back(std::move(f));
        ++remaining_;
    }

    std::size_t failures() const { return failures_; }

    struct awaiter {
        gather_group* g;
        bool await_ready() const noexcept { return g->remaining_ == 0; }
        void await_suspend(std::coroutine_handle<> waiter) noexcept {
            g->parent_ = waiter;
            for (auto& f : g->children_)
                g->sched_->spawn(child_wrapper(*g, std::move(f)));
        }
        void await_resume() noexcept {}
    };
    awaiter operator co_await() & noexcept { return awaiter{this}; }

private:
    scheduler* sched_;
    std::vector<std::move_only_function<task<void>()>> children_;
    std::size_t remaining_ = 0;
    std::size_t failures_ = 0;
    std::coroutine_handle<> parent_ = {};

    void child_done() {
        if (--remaining_ == 0 && parent_) sched_->enqueue(parent_);
    }

    friend task<void> child_wrapper(gather_group&, std::move_only_function<task<void>()>);
};

// Wrap each child so that (a) exceptions are caught and counted, and
// (b) the group is notified exactly once per child.
inline task<void> child_wrapper(gather_group& g, std::move_only_function<task<void>()> f) {
    try {
        co_await f();
    } catch (...) {
        ++g.failures_;
    }
    g.child_done();
}

} // namespace coro

// ============================================================================
// Compile-time proofs.
// ============================================================================
namespace {
// A MOVE-ONLY callable: std::function demands a CopyConstructible callable,
// std::move_only_function (C++23) does not.
struct move_only_callable {
    std::unique_ptr<int> p;
    int operator()() const { return *p; }
};
} // namespace

// A task is move-only (like a future): no copies, but movable.
static_assert(!std::is_copy_constructible_v<coro::task<int>>);
static_assert(std::is_move_constructible_v<coro::task<int>>);

// std::move_only_function (C++23) accepts a move-only callable. The standard
// REQUIRES std::function callables to be CopyConstructible — but MSVC's
// std::function deviates and accepts move-only ones anyway (verified), so
// don't rely on std::function rejecting them on this toolchain.
static_assert(std::is_constructible_v<std::move_only_function<int()>, move_only_callable>);
