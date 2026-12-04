// raii.hpp — Resource Acquisition Is Initialization (RAII): the C++ discipline
// for buffers, file handles (the Windows "file descriptor"), locks, and any
// C resource whose release function is not `delete`.
//
// The one rule this chapter encodes:
//
//   "A resource is acquired in a constructor and released in a destructor,
//    and the object's lifetime IS the resource's lifetime."
//
// Everything else is consequences:
//   * move-only wrappers  — ownership can be TRANSFERRED, never copied
//                           (a copied guard would double-close, like double-free)
//   * live counters       — "no leak" is a measurable fact, not a belief
//   * exception safety    — a throw mid-scope still runs the destructor
//   * custom deleters     — RAII over C resources whose release function is
//                           not `delete` (fclose, free, CloseHandle)
//
// Platform note: on POSIX the "file descriptor" is an `int fd` (open/close);
// on Windows (this project's platform) it is a `HANDLE` (CreateFileW /
// CloseHandle). Same discipline, different resource type — the POSIX
// spelling of this chapter's file_handle would look like:
//
//   class fd_guard {
//       int fd_ = -1;
//   public:
//       explicit fd_guard(int fd) noexcept : fd_(fd) {}
//       fd_guard(const fd_guard&) = delete;
//       fd_guard& operator=(const fd_guard&) = delete;
//       fd_guard(fd_guard&& o) noexcept : fd_(o.fd_) { o.fd_ = -1; }
//       ~fd_guard() { if (fd_ >= 0) ::close(fd_); }
//   };
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <system_error>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace rm {

// ============================================================================
// heap_buffer<T> — hand-rolled RAII over new[]/delete[].
//
// The point is to SEE the mechanism: acquire = ctor (new[]), release = dtor
// (delete[]), move = transfer of the pointer (the source is left empty).
// A live-block counter makes "no leak" a measurable fact, not an assertion.
// ============================================================================
template<class T>
class heap_buffer {
    T* p_ = nullptr;
    std::size_t n_ = 0;
    static inline std::atomic<long> live_blocks{0};

public:
    explicit heap_buffer(std::size_t n) : p_(new T[n]()), n_(n) { ++live_blocks; }

    heap_buffer(const heap_buffer&) = delete;
    heap_buffer& operator=(const heap_buffer&) = delete;

    heap_buffer(heap_buffer&& o) noexcept : p_(o.p_), n_(o.n_) {
        o.p_ = nullptr;
        o.n_ = 0;
    }
    heap_buffer& operator=(heap_buffer&& o) noexcept {
        if (this != &o) {
            release();              // release what I own BEFORE taking his
            p_ = o.p_;
            n_ = o.n_;
            o.p_ = nullptr;
            o.n_ = 0;
        }
        return *this;
    }

    ~heap_buffer() { release(); }

    T* data() noexcept { return p_; }
    const T* data() const noexcept { return p_; }
    std::size_t size() const noexcept { return n_; }
    T& operator[](std::size_t i) { return p_[i]; }
    const T& operator[](std::size_t i) const { return p_[i]; }

    static long live_block_count() noexcept { return live_blocks.load(); }

private:
    void release() noexcept {
        if (p_) { delete[] p_; --live_blocks; }
        p_ = nullptr;
        n_ = 0;
    }
};

// ============================================================================
// file_handle — RAII over a Windows HANDLE (the "file descriptor").
//
// Move-only: you can transfer the handle, you cannot copy it (a copied guard
// would double-close — exactly like a double-free). close() is idempotent
// (the sentinel INVALID_HANDLE_VALUE plays the role the sentinel -1 plays
// for a POSIX fd): CloseHandle on a closed handle is UB, so the guard must
// remember whether it still owns the handle.
// ============================================================================
class file_handle {
    HANDLE h_ = INVALID_HANDLE_VALUE;
    static inline std::atomic<long> live_handles{0};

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

    file_handle(const file_handle&) = delete;
    file_handle& operator=(const file_handle&) = delete;

    file_handle(file_handle&& o) noexcept : h_(o.h_) {
        o.h_ = INVALID_HANDLE_VALUE;
    }
    file_handle& operator=(file_handle&& o) noexcept {
        if (this != &o) {
            close();
            h_ = o.h_;
            o.h_ = INVALID_HANDLE_VALUE;
        }
        return *this;
    }

    ~file_handle() { close(); }

    void close() noexcept {
        if (h_ != INVALID_HANDLE_VALUE) {
            ::CloseHandle(h_);
            --live_handles;
            h_ = INVALID_HANDLE_VALUE;
        }
    }
    bool is_open() const noexcept { return h_ != INVALID_HANDLE_VALUE; }
    HANDLE native() const noexcept { return h_; }

    // Read up to `bytes` into `buf` (synchronous). got = bytes actually read.
    bool read_some(void* buf, DWORD bytes, DWORD& got) noexcept {
        return ::ReadFile(h_, buf, bytes, &got, nullptr) != FALSE;
    }

    static long live_handle_count() noexcept { return live_handles.load(); }
};

// ============================================================================
// Reference-cycle fixtures.
//
// parent_cyclic/child_cyclic own each other STRONGLY: after the last external
// shared_ptr drops, each still has one reference (the other's member), so
// NEITHER destructor ever runs — the classic shared_ptr leak. The acyclic
// pair breaks the cycle with a weak_ptr back-reference ("observe, don't own").
//
// The destructors are defined OUT-OF-LINE, after both classes are complete:
// a shared_ptr<T> member's destructor needs T to be a complete type, and an
// in-class destructor would be instantiated at the closing brace — before
// the sibling class is declared.
// ============================================================================
struct parent_cyclic;
struct child_cyclic;
struct parent_acyclic;
struct child_acyclic;

struct parent_cyclic {
    static inline std::atomic<long> live{0};
    parent_cyclic() { ++live; }
    ~parent_cyclic();
    std::shared_ptr<child_cyclic> child;
};
struct child_cyclic {
    static inline std::atomic<long> live{0};
    child_cyclic() { ++live; }
    ~child_cyclic();
    std::shared_ptr<parent_cyclic> parent;
};
struct parent_acyclic {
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
inline parent_cyclic::~parent_cyclic() { --live; }
inline child_cyclic::~child_cyclic() { --live; }
inline parent_acyclic::~parent_acyclic() { --live; }
inline child_acyclic::~child_acyclic() { --live; }

} // namespace rm
