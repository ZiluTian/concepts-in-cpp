// demo08 — RAII: the resource's lifetime IS the scope's lifetime.
//
// Demonstrates: hand-rolled RAII over new[]/delete[] (with a live-block
// counter so "no leak" is a measurable fact), exception safety (the
// destructor runs even on a throw mid-scope), a Windows HANDLE as the
// "file descriptor" (move-only guard, idempotent close), unique_ptr with
// custom stateful deleters (malloc/free, FILE*/fclose), the shared_ptr
// reference cycle (leak) vs. the weak_ptr fix, and locks/scoped flags as
// resources that release across early return and exception.
//
// We use plain C APIs (fopen/fprintf/free) on purpose — they are the
// resources RAII wraps; MSVC's CRT "unsafe" warnings are silenced for
// the demo (this is teaching code, not a product).
#define _CRT_SECURE_NO_WARNINGS
#include "raii/raii.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

using namespace rm;

namespace {
[[noreturn]] void check_failed(const char* c) {
    std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c);
    std::exit(1);
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)
} // namespace

int main() {
    // ------------------------------------------------------------------
    // S1 — heap_buffer: new[] in the ctor, delete[] in the dtor,
    // move = transfer. The live-block counter makes leaks measurable.
    // ------------------------------------------------------------------
    {
        DEMO_CHECK(heap_buffer<int>::live_block_count() == 0);
        heap_buffer<int> a(1000);
        long long sum = 0;
        for (int i = 0; i < 1000; ++i) { a[i] = i; sum += i; }
        DEMO_CHECK(sum == 499500);
        DEMO_CHECK(heap_buffer<int>::live_block_count() == 1);

        heap_buffer<int> b(std::move(a));       // ownership transferred
        DEMO_CHECK(a.data() == nullptr && b.size() == 1000);
        DEMO_CHECK(b[999] == 999);
        DEMO_CHECK(heap_buffer<int>::live_block_count() == 1);  // move doesn't allocate

        heap_buffer<int> c(4), d(7);
        d = std::move(c);                       // move-assign releases d's old block,
        DEMO_CHECK(c.data() == nullptr && d.size() == 4);  // then takes c's (size 4)
        DEMO_CHECK(heap_buffer<int>::live_block_count() == 2);  // b + d
    }
    DEMO_CHECK(heap_buffer<int>::live_block_count() == 0);      // scope exit released all
    std::cout << "S1: heap_buffer: 1000-int buffer, move, move-assignment; "
              << "live blocks back to 0\n";

    // ------------------------------------------------------------------
    // S2 — exception safety: a throw mid-scope STILL runs the destructor.
    // ------------------------------------------------------------------
    {
        auto risky = [](int n) -> long long {
            heap_buffer<int> buf(n);                     // resource acquired
            for (int i = 0; i < n; ++i) buf[i] = i * i;
            if (n % 2) throw std::runtime_error("odd counts not supported");
            return buf[n - 1];
        };
        bool thrown = false;
        try { risky(101); } catch (const std::runtime_error&) { thrown = true; }
        DEMO_CHECK(thrown);
        DEMO_CHECK(heap_buffer<int>::live_block_count() == 0);   // dtor ran despite throw

        DEMO_CHECK(risky(100) == 9801);               // n=100 is even => no throw; buf[99]=99*99
        DEMO_CHECK(heap_buffer<int>::live_block_count() == 0);
    }
    std::cout << "S2: exception safety: throw mid-scope, counter back to 0\n";

    // ------------------------------------------------------------------
    // S3 — file_handle: RAII over a Windows HANDLE (the "file descriptor").
    // ------------------------------------------------------------------
    {
        const wchar_t* path = L"rm08_demo_tmp.txt";
        const char* payload = "RAII-CHAPTER-08\n";      // 16 bytes
        {
            std::ofstream out(path, std::ios::binary);  // ofstream: RAII too
            out << payload;
        }
        DEMO_CHECK(file_handle::live_handle_count() == 0);

        file_handle fh(path);                           // CreateFileW in the ctor
        DEMO_CHECK(fh.is_open());
        DEMO_CHECK(file_handle::live_handle_count() == 1);

        char buf[32] = {};
        DWORD got = 0;
        DEMO_CHECK(fh.read_some(buf, sizeof buf, got));
        DEMO_CHECK(got == 16);
        DEMO_CHECK(std::string(buf, got) == payload);

        file_handle moved(std::move(fh));               // handle transferred
        DEMO_CHECK(!fh.is_open() && moved.is_open());
        moved.close();
        moved.close();                                  // idempotent: 2nd close is a no-op
        DEMO_CHECK(!moved.is_open());
        DEMO_CHECK(file_handle::live_handle_count() == 0);
        DEMO_CHECK(::DeleteFileW(path) != FALSE);       // tidy up

        bool threw = false;                             // failure => exception, not a -1
        try { file_handle nope(L"rm08_demo_no_such_xyz.txt"); }
        catch (const std::system_error&) { threw = true; }
        DEMO_CHECK(threw);
    }
    std::cout << "S3: file_handle: open/read/move/idempotent-close; "
              << "open failure throws std::system_error\n";

    // ------------------------------------------------------------------
    // S4 — unique_ptr with custom (stateful) deleters: the deleter is part
    // of the TYPE, and it runs exactly once — even on throw.
    // ------------------------------------------------------------------
    {
        std::atomic<long> frees{0};
        struct counting_free {
            std::atomic<long>* f;
            void operator()(int* p) const { if (p) { ++(*f); std::free(p); } }
        };
        {
            int* raw = static_cast<int*>(std::malloc(64 * sizeof(int)));
            DEMO_CHECK(raw != nullptr);
            std::unique_ptr<int, counting_free> p(raw, counting_free{&frees});
            // unique_ptr<int, D> gives * and -> (and .get()); it has NO
            // operator[] (that form exists only for unique_ptr<T[], D>).
            p.get()[63] = 42;
            DEMO_CHECK(frees.load() == 0);              // deleter not run yet
        }
        DEMO_CHECK(frees.load() == 1);                  // ran exactly once, at scope exit

        // C's stdio: FILE* is released by fclose, not delete — same pattern.
        const char* fpath = "rm08_demo_fp.txt";
        {
            std::unique_ptr<FILE, decltype(&std::fclose)> fp(std::fopen(fpath, "w"),
                                                             &std::fclose);
            DEMO_CHECK(fp != nullptr);
            std::fprintf(fp.get(), "file-c resource\n");
        }
        {
            std::ifstream in(fpath);
            std::string line;
            std::getline(in, line);
            DEMO_CHECK(line == "file-c resource");      // flushed + closed by the RAII
        }
        DEMO_CHECK(std::remove(fpath) == 0);
    }
    std::cout << "S4: unique_ptr + custom deleters: 1 alloc / 1 free counted; "
              << "FILE* closed by its fclose-deleter\n";

    // ------------------------------------------------------------------
    // S5 — shared_ptr vs weak_ptr: a reference cycle is a leak;
    // a weak back-reference breaks it.
    // ------------------------------------------------------------------
    {
        DEMO_CHECK(parent_cyclic::live == 0 && child_cyclic::live == 0);
        {
            auto p = std::make_shared<parent_cyclic>();
            p->child = std::make_shared<child_cyclic>();
            p->child->parent = p;                       // parent<->child, both strong
        }
        // Both still alive: neither can reach refcount 0. This is the demo's
        // POINT (the leak lives on for the process lifetime on purpose).
        DEMO_CHECK(parent_cyclic::live == 1 && child_cyclic::live == 1);

        DEMO_CHECK(parent_acyclic::live == 0 && child_acyclic::live == 0);
        {
            auto p = std::make_shared<parent_acyclic>();
            p->child = std::make_shared<child_acyclic>();
            p->child->parent = p;                       // weak back-reference
        }
        DEMO_CHECK(parent_acyclic::live == 0 && child_acyclic::live == 0);
    }
    std::cout << "S5: strong parent<->child cycle leaks (1,1); "
              << "weak back-reference releases (0,0)\n";

    // ------------------------------------------------------------------
    // S6 — locks (and any "enter/exit" resource) are RAII too: release
    // across early return AND exception, in reverse order of acquisition.
    // ------------------------------------------------------------------
    {
        std::mutex m;
        std::atomic<long> inside{0};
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
        work();
        DEMO_CHECK(inside.load() == 0);                 // released on early exit

        bool thrown = false;
        try {
            std::unique_lock<std::mutex> ul(m);         // the movable/closable variant
            enter_cs in(inside);
            throw std::runtime_error("boom");
        } catch (const std::runtime_error&) { thrown = true; }
        DEMO_CHECK(thrown && inside.load() == 0);       // exception skipped no destructor
    }
    std::cout << "S6: locks + scoped flag: released on early return and on exception\n";

    std::cout << "demo08: all in-demo checks passed\n";
    return 0;
}
