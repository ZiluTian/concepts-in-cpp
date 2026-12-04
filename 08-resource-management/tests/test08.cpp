// test08 — CTest target: RAII / resource management.
#define _CRT_SECURE_NO_WARNINGS
#include "raii/raii.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

using namespace rm;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}
} // namespace

int main() {
    // --- heap_buffer: acquisition and release are measurable ---------------
    {
        check(heap_buffer<int>::live_block_count() == 0, "baseline: 0 live blocks");
        heap_buffer<int> a(1000);
        long long sum = 0;
        for (int i = 0; i < 1000; ++i) { a[i] = i; sum += i; }
        check(sum == 499500, "buffer contents");
        check(heap_buffer<int>::live_block_count() == 1, "one live block after ctor");
        heap_buffer<int> b(std::move(a));
        check(a.data() == nullptr, "move leaves the source empty");
        check(b.size() == 1000 && b[999] == 999, "move transfers the payload");
        check(heap_buffer<int>::live_block_count() == 1, "move does not allocate");
        heap_buffer<int> c(4), d(7);
        d = std::move(c);
        check(c.data() == nullptr && d.size() == 4, "move-assignment transfers (d takes c's size)");
        check(heap_buffer<int>::live_block_count() == 2, "move-assignment released d's old block");
    }
    check(heap_buffer<int>::live_block_count() == 0, "scope exit released everything");

    // --- exception safety ---------------------------------------------------
    {
        auto risky = [](int n) -> long long {
            heap_buffer<int> buf(n);
            for (int i = 0; i < n; ++i) buf[i] = i * i;
            if (n % 2) throw std::runtime_error("odd not supported");
            return buf[n - 1];
        };
        bool thrown = false;
        try { risky(101); } catch (const std::runtime_error&) { thrown = true; }
        check(thrown, "odd input throws");
        check(heap_buffer<int>::live_block_count() == 0, "dtor ran despite throw (no leak)");
        check(risky(100) == 9801, "happy path: even n returns (n-1)^2");
    }

    // --- file_handle: the Windows "file descriptor" -------------------------
    {
        const wchar_t* path = L"rm08_test_tmp.txt";
        const char* payload = "RAII-CHAPTER-08\n";     // 16 bytes
        { std::ofstream out(path, std::ios::binary); out << payload; }
        check(file_handle::live_handle_count() == 0, "no handles before open");

        bool threw = false;
        try { file_handle nope(L"rm08_test_no_such_xyz.txt"); }
        catch (const std::system_error&) { threw = true; }
        check(threw, "open of a missing file throws system_error");

        file_handle fh(path);
        check(fh.is_open(), "open succeeded");
        check(file_handle::live_handle_count() == 1, "one live handle");
        char buf[32] = {};
        DWORD got = 0;
        check(fh.read_some(buf, sizeof buf, got), "read_some ok");
        check(got == 16 && std::string(buf, got) == payload, "payload read back");
        file_handle moved(std::move(fh));
        check(!fh.is_open() && moved.is_open(), "handle moved, not copied");
        moved.close();
        moved.close();
        check(!moved.is_open() && file_handle::live_handle_count() == 0,
              "close is idempotent and releases");
        check(::DeleteFileW(path) != FALSE, "temp file removed");
    }

    // --- unique_ptr with custom deleters ------------------------------------
    {
        std::atomic<long> frees{0};
        struct counting_free {
            std::atomic<long>* f;
            void operator()(int* p) const { if (p) { ++(*f); std::free(p); } }
        };
        {
            int* raw = static_cast<int*>(std::malloc(64 * sizeof(int)));
            check(raw != nullptr, "malloc ok");
            std::unique_ptr<int, counting_free> p(raw, counting_free{&frees});
            p.get()[63] = 42;
            check(frees.load() == 0, "deleter has not run yet");
        }
        check(frees.load() == 1, "deleter ran exactly once at scope exit");

        const char* fpath = "rm08_test_fp.txt";
        {
            std::unique_ptr<FILE, decltype(&std::fclose)> fp(std::fopen(fpath, "w"),
                                                             &std::fclose);
            check(fp != nullptr, "fopen ok");
            std::fprintf(fp.get(), "file-c resource\n");
        }
        {
            std::ifstream in(fpath);
            std::string line;
            std::getline(in, line);
            check(line == "file-c resource", "FILE* flushed and closed by RAII");
        }
        check(std::remove(fpath) == 0, "fp temp file removed");
    }

    // --- shared_ptr cycle vs weak_ptr ----------------------------------------
    {
        check(parent_cyclic::live == 0 && child_cyclic::live == 0, "cyclic baseline (0,0)");
        {
            auto p = std::make_shared<parent_cyclic>();
            p->child = std::make_shared<child_cyclic>();
            p->child->parent = p;
        }
        check(parent_cyclic::live == 1 && child_cyclic::live == 1,
              "strong parent<->child cycle leaks (1,1)");

        check(parent_acyclic::live == 0 && child_acyclic::live == 0, "acyclic baseline (0,0)");
        {
            auto p = std::make_shared<parent_acyclic>();
            p->child = std::make_shared<child_acyclic>();
            p->child->parent = p;
        }
        check(parent_acyclic::live == 0 && child_acyclic::live == 0,
              "weak back-reference releases (0,0)");
    }

    // --- locks and scoped flags as resources ---------------------------------
    {
        std::mutex m;
        std::atomic<long> inside{0};
        struct enter_cs {
            explicit enter_cs(std::atomic<long>& d) : d_(d) { ++d_; }
            ~enter_cs() { --d_; }
            std::atomic<long>& d_;
        };
        auto work = [&]() {
            std::lock_guard<std::mutex> lock(m);
            enter_cs in(inside);
            if (inside.load() != 1) std::abort();       // must be exactly 1 inside
        };
        work();
        check(inside.load() == 0, "released on early return");
        bool thrown = false;
        try {
            std::unique_lock<std::mutex> ul(m);
            enter_cs in(inside);
            throw std::runtime_error("boom");
        } catch (const std::runtime_error&) { thrown = true; }
        check(thrown && inside.load() == 0, "released across an exception");
    }

    if (failures == 0) { std::printf("test08: OK (all checks passed)\n"); return EXIT_SUCCESS; }
    std::printf("test08: %d check(s) FAILED\n", failures);
    return EXIT_FAILURE;
}
