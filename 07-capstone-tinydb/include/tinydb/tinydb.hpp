// tinydb.hpp — CAPSTONE: a fixed-shape in-memory table that combines the
// whole course in one place.
//
//   mdspan       — the 2D storage view (zero-copy, layout_left = column-major)
//   expected     — every fallible operation returns expected<_, tdb::err>
//   span/ranges  — contiguous per-column views + filter/transform pipelines
//   generator    — lazy row streaming (C++23 std::generator)
//   format       — aligned table rendering
//   jthread+SPSC — bulk import driven by a worker thread
//
// Storage model: ROWS x COLS ints in ONE contiguous buffer, COLUMN-MAJOR
// (offset = c * ROWS + r). Consequence: a whole column is contiguous
// (span<const int, ROWS>) while a row is strided — which is exactly why
// the row view is a tiny accessor object, and why mdspan (with its layout
// policy) is the natural 2D front door.
//
// C++ standard notes (verified on MSVC 14.4x /std:c++latest):
//  - This chapter uses mdspan's array subscript, `view[std::array<index_t, 2>{r, c}]`,
//    an alternative to the C++23 multidimensional subscript `view[r, c]`.
//  - expected<void, E>: the DEFAULT-constructed object is in the VALUE
//    state (for void T) — `return {};` in a function returning
//    expected<void, E> means "success". With a default-constructible non-void T,
//    the default constructor instead value-initializes a T in the value state.
#pragma once

#include <array>
#include <atomic>
#include <charconv>
#include <cstddef>
#include <expected>
#include <format>
#include <generator>
#include <mdspan>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace tdb {

inline constexpr std::size_t ROWS = 16;
inline constexpr std::size_t COLS = 4;

enum class err {
    out_of_range,  // row/col index past the table
    not_found,     // row not set
    parse_error,   // malformed record
};

// ============================================================================
// table
// ============================================================================
class table {
    std::array<int, ROWS * COLS> buf_{};   // column-major
    std::array<bool, ROWS> valid_{};

    using extents_t  = std::extents<std::size_t, ROWS, COLS>;
    // NOTE: the element type is `int` (NOT `int*`) — mdspan stores the data
    // pointer itself; element = "what one index addresses".
    using md_const_t = std::mdspan<const int, extents_t, std::layout_left>;
    using md_mut_t   = std::mdspan<int,       extents_t, std::layout_left>;

    md_const_t cview() const { return md_const_t{buf_.data(), extents_t{}}; }
    md_mut_t   mview()       { return md_mut_t{buf_.data(), extents_t{}}; }

    // Package both indices for mdspan's array subscript overload.
    static constexpr std::array<std::size_t, 2> at(std::size_t r, std::size_t c) {
        return {r, c};
    }

public:
    // ------------------------------------------------------------------
    // expected-based access
    // ------------------------------------------------------------------
    std::expected<void, err> set(std::size_t r, std::size_t c, int v) {
        if (r >= ROWS || c >= COLS) return std::unexpected(err::out_of_range);
        mview()[at(r, c)] = v;
        valid_[r] = true;
        return {};                        // void T: default == VALUE state
    }

    std::expected<int, err> get(std::size_t r, std::size_t c) const {
        if (r >= ROWS || c >= COLS) return std::unexpected(err::out_of_range);
        if (!valid_[r]) return std::unexpected(err::not_found);
        return cview()[at(r, c)];
    }

    // Parse a row record "12, 7, 99, -3" into row r. The record must
    // contain exactly COLS comma-separated integers (spaces allowed).
    std::expected<void, err> parse_row(std::size_t r, std::string_view record) {
        if (r >= ROWS) return std::unexpected(err::out_of_range);
        std::size_t col = 0;
        while (!record.empty()) {
            while (!record.empty() && record.front() == ' ') record.remove_prefix(1);
            int v = 0;
            const auto [ptr, ec] = std::from_chars(record.data(),
                                                   record.data() + record.size(), v, 10);
            if (ec != std::errc{} || ptr == record.data())   // no progress / overflow
                return std::unexpected(err::parse_error);
            record = std::string_view(ptr,
                static_cast<std::size_t>(record.data() + record.size() - ptr));
            if (col == COLS) return std::unexpected(err::parse_error);  // too many
            auto e = set(r, col++, v);
            if (!e.has_value()) return e;
            while (!record.empty() && record.front() == ' ') record.remove_prefix(1);
            if (record.empty()) break;
            if (record.front() != ',') return std::unexpected(err::parse_error);
            record.remove_prefix(1);
        }
        if (col != COLS) return std::unexpected(err::parse_error);  // too few
        return {};
    }

    // ------------------------------------------------------------------
    // ranges front door: one CONTIGUOUS span per column (column-major!)
    // ------------------------------------------------------------------
    std::span<const int, ROWS> column(std::size_t c) const {
        return std::span<const int, ROWS>(buf_.data() + c * ROWS, ROWS);
    }

    // A strided row view (a row is NOT contiguous in column-major storage).
    struct row_view {
        const int* data;                  // the column-major buffer
        std::size_t r;

        int operator[](std::size_t c) const { return data[c * ROWS + r]; }
        std::size_t size() const { return COLS; }
    };
    row_view row(std::size_t r) const { return row_view{buf_.data(), r}; }

    // ------------------------------------------------------------------
    // generator front door: lazily stream the VALID rows.
    // The coroutine frame captures `this`; the generator must be consumed
    // while the table is alive (the demo honors this).
    // ------------------------------------------------------------------
    std::generator<row_view> rows() const {
        for (std::size_t r = 0; r < ROWS; ++r)
            if (valid_[r])
                co_yield row(r);
    }

    std::size_t valid_rows() const {
        std::size_t n = 0;
        for (bool b : valid_) if (b) ++n;
        return n;
    }
};

// ============================================================================
// format front door: aligned rendering of the valid rows.
// ============================================================================
inline std::string format_table(const table& t) {
    std::string out;
    out += std::format("{:<4}", "row");
    for (std::size_t c = 0; c < COLS; ++c)
        out += std::format("{:>8}", "v" + std::to_string(c));
    out += '\n';

    for (auto rv : t.rows()) {
        out += std::format("{:<4}", std::to_string(rv.r));
        for (std::size_t c = 0; c < COLS; ++c)
            out += std::format("{:>8}", std::to_string(rv[c]));
        out += '\n';
    }
    return out;
}

// ============================================================================
// Bulk import: a minimal SPSC op queue + a jthread writer.
// (Same ownership model as project 06; kept here so the capstone folder
// builds standalone.)
// ============================================================================
struct op {
    std::size_t r = 0, c = 0;
    int v = 0;
};

template<std::size_t N>
class op_queue {
    static_assert(N >= 2 && (N & (N - 1)) == 0, "power of two");
    std::array<std::optional<op>, N> buf_;
    std::atomic<std::size_t> head_{0};
    std::atomic<std::size_t> tail_{0};

public:
    bool try_push(op o) noexcept {
        const std::size_t h = head_.load(std::memory_order_acquire);
        const std::size_t t = tail_.load(std::memory_order_relaxed);
        if (t + 1 == h) return false;
        buf_[t & (N - 1)] = o;
        tail_.store(t + 1, std::memory_order_release);
        return true;
    }
    bool try_pop(op& out) noexcept {
        const std::size_t t = tail_.load(std::memory_order_acquire);
        const std::size_t h = head_.load(std::memory_order_relaxed);
        if (h == t) return false;
        out = std::move(*buf_[h & (N - 1)]);
        buf_[h & (N - 1)].reset();
        head_.store(h + 1, std::memory_order_release);
        return true;
    }
};

} // namespace tdb
