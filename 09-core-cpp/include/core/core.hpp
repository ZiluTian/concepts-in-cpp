// core.hpp — Core C++: the language rules, the object model, and what the
// standard library actually does underneath.
//
// This chapter is the interview-prep backbone: the questions that are NOT
// about a library feature but about the language itself —
//
//   §9.1  construction & destruction order        (bases, then members in
//                                                 DECLARATION order, then body)
//   §9.2  copy elision & NRVO                     (prvalue elision guaranteed
//                                                 since C++17; NRVO not; NEVER
//                                                 `return std::move(local)`)
//   §9.3  noexcept move & move_if_noexcept        (vector only moves on
//                                                 reallocation if the move ctor
//                                                 is noexcept)
//   §9.4  undefined behaviour & safe punning      (std::bit_cast, sanitizers)
//   §9.5  casts & keywords                        (static/dynamic/reinterpret/
//                                                 const_cast, inline, static,
//                                                 volatile, mutable, noexcept)
//   §9.6  memory layout, alignment & padding      (proved with sizeof)
//   §9.7  compilation, linking & the ODR          (function-local statics,
//                                                 constinit, extern "C")
//   §9.8  lambdas & std::function                 (closure = unnamed class;
//                                                 type erasure vs template)
//   §9.9  floating point & numeric traps          (0.1+0.2, NaN, wraparound,
//                                                 Welford's stable variance)
//   §9.10 STL internals & complexity              (vector's 3 pointers, SSO,
//                                                 vector<bool>'s proxy refs)
//   §9.11 exception safety                        (basic/strong/nothrow and
//                                                 the copy-and-swap idiom)
//
// Every claim here is proven two ways where possible: a `static_assert` that
// fails the build if the claim is false, and a runtime check the demo runs.
// Standard library only — no dependencies.
#pragma once

#include <algorithm>     // std::is_sorted
#include <bit>           // std::bit_cast            (C++20)
#include <cmath>         // std::fabs, std::isnan
#include <cstddef>       // std::size_t
#include <cstdint>       // std::uint64_t
#include <cstring>       // std::memcpy
#include <functional>    // std::function
#include <limits>        // std::numeric_limits
#include <list>          // std::list
#include <map>           // std::map
#include <memory>        // std::unique_ptr, std::make_unique
#include <random>        // std::mt19937
#include <stdexcept>     // std::runtime_error
#include <string>        // std::string
#include <type_traits>   // std::is_class_v, ...
#include <utility>       // std::move, std::exchange, std::move_if_noexcept
#include <vector>        // std::vector

namespace core {

// ============================================================================
// §9.1 — CONSTRUCTION & DESTRUCTION ORDER
//
// The rule, in one line: base classes first, then members in DECLARATION
// order (NOT the order you wrote them in the init-list), then the ctor body.
// Destruction is the exact reverse. The init-list order cannot change any of
// this — it only controls WHAT each member is initialized WITH, and the
// compiler even warns when the two orders disagree (MSVC C5038) because the
// disagreement is almost always a bug: a member's ctor that reads another
// member would see garbage if it runs "early".
//
// The demo: traced members append to a global log; order_probe's init-list
// deliberately lists `second` BEFORE `first`, the exact opposite of the
// declaration order below. The log proves declaration order wins.
// ============================================================================

inline std::vector<std::string>& construction_order_log() {
    static std::vector<std::string> log;   // function-local static (§9.7)
    return log;
}

struct base_traced {
    base_traced()  { construction_order_log().push_back("base ctor"); }
    ~base_traced() { construction_order_log().push_back("~base dtor"); }
};

struct traced_member {
    std::string name_;
    explicit traced_member(std::string n) : name_(std::move(n)) {
        construction_order_log().push_back("member " + name_);
    }
    ~traced_member() { construction_order_log().push_back("~member " + name_); }
};

// MSVC warns (C5038) that the init-list order below contradicts the
// declaration order — which is exactly the trap this demo exists to show, so
// the warning is suppressed locally and the build stays /W4 clean.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(suppress: 5038)
#endif
struct order_probe : base_traced {
    // <- init-list says SECOND first; declarations below say FIRST first.
    //    Declaration order wins: first is constructed before second.
    order_probe() : second(std::string{"second"}), first(std::string{"first"}) {
        construction_order_log().push_back("derived ctor body");
    }
    ~order_probe() { construction_order_log().push_back("~derived dtor body"); }

    traced_member first;    // <- declared FIRST  -> constructed FIRST
    traced_member second;   // <- declared SECOND -> constructed SECOND
};
#ifdef _MSC_VER
#pragma warning(pop)
#endif

// ============================================================================
// §9.2 — COPY ELISION & NRVO
//
// Three different things get confused under the name "copy elision":
//
//  1. PRVALUE ELISION (guaranteed since C++17): `return T{args};` — the
//     temporary IS the return object. No copy/move exists at all; it's not an
//     optimization the compiler may skip, it's how the language is defined.
//  2. NRVO — named return value optimization: `T local{...}; return local;`
//     — the compiler MAY construct `local` directly in the caller's storage.
//     Allowed, not guaranteed. Always fine to rely on for performance, never
//     for correctness.
//  3. `return std::move(local);` — ANTI-PATTERN. It converts the named local
//     to an xvalue, which forces a real move and DEFEATS NRVO. Never write
//     this on a return.
//
// counted_value counts every construction so the demo can prove the counts.
// ============================================================================

struct counted_value {
    static inline long ctor_calls = 0;
    static inline long copy_calls = 0;
    static inline long move_calls = 0;

    int payload = 0;

    counted_value(int p) : payload(p) { ++ctor_calls; }
    counted_value(const counted_value& o) : payload(o.payload) { ++copy_calls; }
    counted_value(counted_value&& o) noexcept : payload(o.payload) { ++move_calls; }

    static void reset_counts() { ctor_calls = copy_calls = move_calls = 0; }
};

static_assert(std::is_nothrow_move_constructible_v<counted_value>);

// 1. returned temporary: guaranteed elision -> exactly 1 ctor, 0 move, 0 copy.
inline counted_value make_returned_temporary(int p) { return counted_value{p}; }

// 2. named local (NRVO): the compiler MAY elide; a conforming compiler may
//    also move once. Never write code whose CORRECTNESS depends on which.
inline counted_value make_named_local(int p) {
    counted_value local{p};
    return local;
}

// 3. the anti-pattern: std::move on the returned local forces a real move.
inline counted_value force_move_on_return(counted_value p) { return std::move(p); }

// ============================================================================
// §9.3 — NOEXCEPT MOVE & MOVE_IF_NOEXCEPT
//
// std::vector must preserve the STRONG exception guarantee across reallocation
// (commit-or-rollback). If growing the buffer throws halfway through, the
// vector must be left exactly as it was. A move ctor that can throw makes
// that impossible — some elements are already moved out of the old buffer.
// So the standard hands vector a choice: if `is_nothrow_move_constructible_v`
// is TRUE it moves; if FALSE it COPIES instead (a copy that throws leaves the
// old buffer untouched, so rollback is still possible).
//
// good_move:  move-only (copy deleted), noexcept move  -> vector MOVES.
// bad_move:   copyable,              throwing move     -> vector COPIES.
// ============================================================================

struct good_move {
    static inline long move_calls = 0;

    int value = 0;

    good_move() = default;
    explicit good_move(int v) : value(v) {}
    good_move(const good_move&) = delete;             // <- move-only
    good_move& operator=(const good_move&) = delete;
    good_move(good_move&& o) noexcept : value(std::exchange(o.value, 0)) { ++move_calls; }
    good_move& operator=(good_move&& o) noexcept {
        if (this != &o) value = std::exchange(o.value, 0);
        return *this;
    }

    static void reset_counts() { move_calls = 0; }
};

struct bad_move {
    static inline long move_calls = 0;
    static inline long copy_calls = 0;

    int value = 0;

    bad_move() = default;
    explicit bad_move(int v) : value(v) {}
    bad_move(const bad_move& o) : value(o.value) { ++copy_calls; }
    bad_move(bad_move&& o) noexcept(false) : value(std::exchange(o.value, 0)) { ++move_calls; }

    static void reset_counts() { move_calls = copy_calls = 0; }
};

static_assert(std::is_nothrow_move_constructible_v<good_move>);
static_assert(!std::is_nothrow_move_constructible_v<bad_move>);

// ============================================================================
// §9.4 — UNDEFINED BEHAVIOUR & SAFE PUNNING
//
// The interview list of common UB sources:
//   * signed arithmetic overflow          (e.g. INT_MAX + 1)
//   * out-of-bounds indexing              (v[i] with i >= v.size())
//   * dangling references/pointers        (use after lifetime ended)
//   * reading uninitialized memory
//   * data races                          (unsynchronized concurrent access)
//   * strict aliasing violations          (accessing an object through an
//                                          incompatible lvalue type)
//
// UB is not "a crash" — it's "the standard makes NO promises", so the
// compiler is allowed to assume it never happens and optimize around it.
//
// The classic punning trap: reinterpret_cast a float* to an int* and
// dereference — that violates strict aliasing. std::bit_cast (C++20) is the
// safe replacement: it COPIES the bytes through a well-defined path. It
// requires equal-size, trivially-copyable types — checked at compile time.
//
// Finding UB in practice: sanitizers. Clang/GCC: -fsanitize=address
// (out-of-bounds/use-after-free), -fsanitize=undefined (overflow, alignment,
// ...), -fsanitize=thread (data races). MSVC: /fsanitize=address. Run your
// tests under them; they turn "mystery corruption" into a named diagnosis.
// ============================================================================

inline constexpr const char* const ub_sources[] = {
    "signed arithmetic overflow",
    "out-of-bounds indexing",
    "dangling references/pointers (use after lifetime)",
    "reading uninitialized memory",
    "data races (unsynchronized concurrent access)",
    "strict aliasing violations (wrong-typed lvalue)",
};

static_assert(std::is_trivially_copyable_v<int>);
static_assert(std::is_trivially_copyable_v<float>);
static_assert(std::is_trivially_copyable_v<double>);
static_assert(std::is_trivially_copyable_v<std::uint64_t>);

inline double bits_to_double(std::uint64_t bits) { return std::bit_cast<double>(bits); }
inline std::uint64_t double_to_bits(double d)    { return std::bit_cast<std::uint64_t>(d); }

// ============================================================================
// §9.5 — CASTS & KEYWORDS
//
// The four C++ casts, each with ONE job:
//   static_cast      — well-defined conversions: numeric, void*->T*, and
//                      hierarchy up/down-casts WHEN YOU KNOW the type. No
//                      runtime check.
//   dynamic_cast     — runtime-checked down/cross-cast. Requires a POLYMORPHIC
//                      type (something virtual); the pointer form returns
//                      nullptr on failure, the reference form throws
//                      std::bad_cast. Costs an RTTI lookup — use only when the
//                      true type is genuinely unknown.
//   reinterpret_cast — raw bit reinterpretation of pointers/references. Low-
//                      level tool (hardware addresses, casting function
//                      pointers); dereferencing across incompatible types is
//                      strict-aliasing UB (§9.4) — prefer std::bit_cast.
//   const_cast       — adds/removes const (or volatile). Never changes the
//                      type's nature. The one safe use: the underlying object
//                      is NOT actually const, and an API insists on a
//                      non-const pointer/reference.
//
// KEYWORDS:
//   inline   — an ODR RELAXATION, not a speed hint: it lets the same
//              definition appear in multiple translation units (which is why
//              everything here can live in a header). The compiler inlining
//              it is a separate, optional decision.
//   static   — four meanings: (1) function-scope static => storage lasts for
//              the whole program, initialized once (§9.7); (2) static data
//              member => one per CLASS, not per object; (3) static member
//              function => no `this`, callable on the type; (4) namespace-
//              scope static => internal linkage (visible in this TU only).
//   volatile — "every read/write really touches memory". It is for
//              memory-mapped hardware and signal handlers — it is NOT a
//              threading primitive: it gives no atomicity and no ordering.
//              Use std::atomic / mutexes for threads.
//   mutable  — a member that stays modifiable inside a const member function
//              (for bookkeeping like caches and counters — the object's
//              OBSERVABLE state does not change).
//   noexcept — a promise the compiler checks: throwing from a noexcept
//              function calls std::terminate (NOT catchable). It's part of the
//              signature: `noexcept(f)` is a compile-time constant, and the
//              standard library keys container behaviour off it (§9.3).
// ============================================================================

struct shape    { virtual ~shape() = default; };   // <- polymorphic: has a vfunc
struct circle   : shape { int radius = 3; };
struct square   : shape { int side = 4; };

struct memo_probe {
    mutable long calls = 0;                    // <- bookkeeping survives const
    int doubled(int x) const { ++calls; return x * 2; }   // <- legal: mutable
};

inline int never_throws() noexcept { return 1; }
inline int throws_by_design() { return 2; }    // no noexcept: MAY throw

static_assert(noexcept(never_throws()));        // <- the promise is checkable
static_assert(!noexcept(throws_by_design()));   //    without calling anything

// The const_cast escape hatch: a "legacy" API that insists on a writable
// buffer. Legal HERE because the caller's underlying object is not const —
// render() only received a const REFERENCE to it.
inline void legacy_uppercase(char* buf, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
        if (buf[i] >= 'a' && buf[i] <= 'z') buf[i] = static_cast<char>(buf[i] - 32);
    }
}

inline void render_uppercased(const std::string& text) {
    // const_cast drops the const that the const std::string& handed us.
    // Safe ONLY because `text` names a non-const object back in the caller.
    legacy_uppercase(const_cast<char*>(text.data()), text.size());
}

// ============================================================================
// §9.6 — MEMORY LAYOUT, ALIGNMENT & PADDING
//
// A struct's alignment is the max alignment of its members; its size rounds
// UP to a multiple of that alignment (so arrays of the struct keep every
// element aligned). Padding fills the gaps — which is why member ORDER
// matters: declaring largest-first packs the struct tighter.
//
// Every claim below is a static_assert — if the layout rule were violated,
// the build itself would fail.
// ============================================================================

struct layout_small  { char a; int b; };                  // 1 + 3 pad + 4   = 8
struct layout_messy  { char a; double b; int c; };        // small-first     = 24
struct layout_sorted { double b; int c; char a; };        // largest-first   = 16
struct empty_plain   {};                                  // an object must have a size -> 1
struct empty_virtual { virtual ~empty_virtual() = default; };  // + a vptr -> 8 on x64

struct alignas(64) cache_line { char payload[64]; };      // force 64-byte alignment

// MSVC QUIRK: the standard [[no_unique_address]] only PERMITS the empty-member
// optimization — and MSVC ignores the standard spelling entirely (it would
// break its ABI-compatibility guarantees), offering [[msvc::no_unique_address]]
// instead. Clang-on-Windows defines _MSC_VER but honors the standard attribute,
// hence the __clang__ guard. Every other compiler honors the standard spelling.
#if defined(_MSC_VER) && !defined(__clang__)
#define CORE_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#define CORE_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif

struct empty_tag {};
struct has_no_unique_address { int x; CORE_NO_UNIQUE_ADDRESS empty_tag tag; };  // tag: 0 bytes
struct inherits_empty : empty_tag { int x; };             // empty base optimisation

struct packed_line { double x0, y0, x1, y1; };            // no padding: 32 bytes

static_assert(sizeof(layout_small) == 8);
static_assert(sizeof(layout_messy) == 24);
static_assert(sizeof(layout_sorted) == 16);   // <- 8 bytes saved per object
static_assert(sizeof(empty_plain) == 1);
static_assert(sizeof(empty_virtual) == 8);    // <- the vptr
static_assert(alignof(cache_line) == 64);
static_assert(sizeof(has_no_unique_address) == 4);   // empty member costs 0 bytes
static_assert(sizeof(inherits_empty) == 4);          // empty base optimisation
static_assert(std::is_trivially_copyable_v<packed_line>);

// Trivially copyable => byte copy is defined behaviour (the memcpy route).
inline void byte_copy(packed_line& dst, const packed_line& src) {
    std::memcpy(&dst, &src, sizeof dst);   // <- legal ONLY because of the trait above
}

// ============================================================================
// §9.7 — COMPILATION, LINKING & THE ODR
//
// The pipeline: preprocess (#include/#define) -> compile (one TU -> object
// file) -> assemble -> link (objects -> one program). A DECLARATION introduces
// a name; a DEFINITION gives it storage/behavior. The One Definition Rule:
// exactly one definition per entity across the whole program (with narrow
// exceptions: inline functions/classes, templates — which is why they live in
// headers: every TU that uses them must see the definition).
//
// Two classic linker errors, two different diseases:
//   "undefined reference" / "unresolved external" — a declaration exists but
//     no definition was ever linked in.
//   "multiple definition" / "LNK2005" — two definitions of the same entity.
//
// Name mangling: C++ encodes the signature into the symbol name so overloads
// can coexist. extern "C" emits the symbol UNMANGLED so C code can link —
// at the cost of overloading and namespaces.
//
// THE STATIC INITIALISATION ORDER FIASCO: namespace-scope statics in
// DIFFERENT translation units initialize in UNSPECIFIED order. If static A's
// ctor reads static B and A wins the race, A sees a half-built B. Two fixes:
//   1. function-local statics (the Meyers singleton below): initialized the
//      first time control passes through the declaration — guaranteed exactly
//      once, before any use, no cross-TU ordering problem.
//   2. constinit (C++20): the compiler ENFORCES constant initialization —
//      anything needing runtime state becomes a compile error.
// ============================================================================

inline long& registry_build_count() {
    static long n = 0;
    return n;
}

struct registry {
    registry() { ++registry_build_count(); }   // "expensive, order-sensitive" setup
    int magic() const { return 42; }
};

inline registry& the_registry() {
    static registry instance;   // <- built exactly once, on the first call
    return instance;
}

constinit long compile_time_constant = 42;   // <- constant-init or the build fails

// extern "C" — C language linkage: the symbol is emitted unmangled.
extern "C" inline int core_c_style_add(int a, int b) { return a + b; }

// ============================================================================
// §9.8 — LAMBDAS & STD::FUNCTION
//
// A lambda EXPRESSION is an unnamed CLASS with an operator(): the capture
// list becomes its data members. The closure type is unique per lambda
// expression, so `decltype(f)` is a distinct class type (provable with
// std::is_class_v below).
//
// Captures:
//   [x] / [&x]  — copy / reference. A by-REFERENCE capture that outlives the
//                referenced object dangles — the classic trap. (Taught, not
//                executed: that would be UB, §9.4.)
//   [p = expr]  — init-capture (C++17): `p` is initialized from expr, so a
//                MOVE-ONLY object can be captured and OWNED by the closure.
//   [this]      — captures the pointer to the enclosing object: the closure
//                sees later updates, and dangles if the object dies.
//   [*this]     — copies the enclosing object AT CAPTURE TIME: a snapshot.
//
// std::function = TYPE ERASURE: it can hold any callable with the matching
// signature, at the cost of an indirect call, a possible heap allocation
// (for callables too big for its small buffer), and no inlining. A template
// parameter `F` keeps the concrete type: inlinable, zero overhead. C++23's
// std::move_only_function is the move-only twin of std::function.
// ============================================================================

template<class F>
long apply_through_template(F f, long x) { return f(x); }   // <- F concrete: inlinable

struct sealed_payload {   // move-only: the closure must OWN it
    int value = 0;
    explicit sealed_payload(int v) : value(v) {}
    sealed_payload(sealed_payload&& o) noexcept : value(std::exchange(o.value, 0)) {}
    sealed_payload(const sealed_payload&) = delete;
    sealed_payload& operator=(const sealed_payload&) = delete;
};

struct readout_probe {
    int n = 1;

    int via_this() {
        ++n;
        auto f = [this] { return n; };   // <- stores a POINTER to *this
        return f();                      // reads through it: sees the update (2)
    }

    int via_copy() {
        auto f = [*this] { return n; };  // <- C++17: copies *this NOW (snapshot)
        ++n;
        return f();                      // sees the snapshot: still 1
    }
};

// ============================================================================
// §9.9 — FLOATING POINT & NUMERIC TRAPS
//
//   * NEVER compare floats with ==. 0.1 + 0.2 != 0.3 (binary fractions can't
//     represent decimal fractions), and NaN != NaN — even NaN == NaN is
//     false. Compare with a tolerance: std::fabs(a - b) < eps.
//   * Unsigned wraparound is DEFINED (0u - 1u == UINT32_MAX); signed
//     overflow is UB (§9.4). `v.size() - 1` on an empty vector wraps to
//     SIZE_MAX — check empty() first.
//   * Integer sums can overflow int: accumulate in int64_t.
//   * Integer division TRUNCATES toward zero: 7/2 == 3, -7/2 == -3.
//   * -ffast-math (GCC/Clang) / /fp:fast (MSVC) lets the compiler REASSOCIATE
//     float ops — (a+b)+c may differ from a+(b+c), and NaN/Inf handling
//     changes. It buys speed by sacrificing IEEE semantics.
//   * Welford's algorithm computes a running mean/variance in ONE pass,
//     numerically stable: it never forms the catastrophic E[x^2] - E[x]^2
//     difference that the naive one-pass formula does.
// ============================================================================

struct welford_accumulator {
    long n = 0;
    double mean = 0.0;
    double m2 = 0.0;   // running sum of (x - mean)^2

    void push(double x) {
        ++n;
        const double delta = x - mean;
        mean += delta / n;          // <- update the mean first...
        m2 += delta * (x - mean);   // <- ...then use the NEW mean here
    }

    double sample_variance() const { return n >= 2 ? m2 / (n - 1) : 0.0; }
};

// Deterministic sample data so every run of the demo/test agrees.
inline std::vector<double> deterministic_samples(long n, double offset, unsigned seed) {
    std::mt19937 rng(seed);
    std::vector<double> xs;
    xs.reserve(static_cast<std::size_t>(n));
    std::uniform_real_distribution<double> dist(-1.0, 1.0);
    for (long i = 0; i < n; ++i) xs.push_back(offset + dist(rng));
    return xs;
}

// The stable reference: two passes, mean computed first.
inline double two_pass_mean(const std::vector<double>& xs) {
    double sum = 0.0;
    for (double x : xs) sum += x;
    return xs.empty() ? 0.0 : sum / static_cast<double>(xs.size());
}

inline double two_pass_variance(const std::vector<double>& xs) {
    const double mean = two_pass_mean(xs);
    double acc = 0.0;
    for (double x : xs) acc += (x - mean) * (x - mean);
    return xs.size() < 2 ? 0.0 : acc / static_cast<double>(xs.size() - 1);
}

// The UNSTABLE one-pass formula: E[x^2] - E[x]^2. Catastrophic cancellation
// when the values are large relative to their spread (§9.9 demo B).
inline double one_pass_variance(const std::vector<double>& xs) {
    double sum = 0.0, sum_sq = 0.0;
    for (double x : xs) { sum += x; sum_sq += x * x; }
    const double n = static_cast<double>(xs.size());
    if (n < 2) return 0.0;
    return (sum_sq - sum * sum / n) / (n - 1.0);
}

// ============================================================================
// §9.10 — STL INTERNALS & COMPLEXITY
//
//   vector  — a CONTIGUOUS heap array behind THREE pointers (begin, end,
//             capacity-end — 24 bytes on x64, proved below). push_back is
//             amortised O(1); when capacity runs out it REALLOCATES (move or
//             copy per §9.3) and EVERY pointer/iterator/reference into the
//             old buffer is invalidated. clear() destroys the elements but
//             KEEPS the buffer — capacity is unchanged.
//   deque   — a sequence of fixed-size BLOCKS plus an array of pointers to
//             them: O(1) push_front AND push_back, no single contiguous span.
//   list    — one allocation per node: iterators/references are STABLE across
//             insertions, and splice() moves nodes in O(1) (no element copied).
//   map/set — red-black trees: ordered iteration, O(log n) insert/find,
//             iterators stable across insertions.
//   unordered_map — separate chaining (a bucket array of node lists): O(1)
//             average find, NO order. Rehashing invalidates iterators — but
//             REFERENCES to elements stay valid (nodes never move).
//   string  — SMALL STRING OPTIMIZATION: short strings live INSIDE the string
//             object (MSVC: up to 15 chars), so no heap allocation happens at
//             all. The demo counts operator new calls to prove it.
//   vector<bool> — BIT-PACKED: one bit per element. Its `reference` is a
//             PROXY class, not bool& (static_assert below) — there is no
//             per-element address, which is why `&v[0]` is not even expressible
//             on implementations like MSVC's.
// ============================================================================

// MSVC's Debug configuration turns iterator debugging ON
// (_ITERATOR_DEBUG_LEVEL != 0), which injects debug metadata into every STL
// container and inflates sizeof(std::vector<int>) past the bare three-pointer
// layout. "vector is 3 pointers" is only provable with iterator debugging
// OFF — hence the guard (it is 0 in Release, 1/2 in Debug).
#if defined(_MSC_VER) && defined(_ITERATOR_DEBUG_LEVEL) && (_ITERATOR_DEBUG_LEVEL != 0)
#define CORE_STL_INFLATED_BY_ITERATOR_DEBUGGING 1
#else
#define CORE_STL_INFLATED_BY_ITERATOR_DEBUGGING 0
#endif

#if !CORE_STL_INFLATED_BY_ITERATOR_DEBUGGING
static_assert(sizeof(std::vector<int>) == 3 * sizeof(void*));   // begin/end/cap-end
#endif
static_assert(std::is_class_v<std::vector<bool>::reference>);        // <- proxy class
static_assert(!std::is_same_v<std::vector<bool>::reference, bool&>); // <- NOT bool&

// ============================================================================
// §9.11 — EXCEPTION SAFETY
//
// The three guarantees a function can offer:
//   NOTHROW — never lets an exception escape (e.g. swap, vector<T>::clear for
//             trivially destructible T).
//   BASIC   — on exception, the object is left in a VALID but unspecified
//             state; no leaks, no corruption (e.g. vector operations).
//   STRONG  — commit-or-rollback: on exception, the state is EXACTLY as it
//             was before the call.
//
// The copy-and-swap idiom delivers STRONG with one assignment operator:
// take the source BY VALUE (the copy — the only throwing step — happens in
// the PARAMETER, so *this is never touched if it throws), then SWAP (the
// swap only exchanges pointers: noexcept). One operator serves both copy
// and move assignment.
// ============================================================================

struct strong_buffer {
    std::vector<int> data_;

    explicit strong_buffer(std::vector<int> d) : data_(std::move(d)) {}

    // Copying a LARGE payload fails (simulated allocation failure): the throw
    // happens in the by-value PARAMETER of operator=, never inside *this.
    strong_buffer(const strong_buffer& o) : data_(o.data_) {
        if (o.data_.size() > 500) throw std::runtime_error("simulated copy failure");
    }
    strong_buffer(strong_buffer&&) = default;   // noexcept: vector's move is noexcept

    strong_buffer& operator=(strong_buffer other) {   // <- copy-or-move happens HERE
        swap(*this, other);                           // <- swap is noexcept
        return *this;
    }

    const std::vector<int>& data() const { return data_; }

    friend void swap(strong_buffer& a, strong_buffer& b) noexcept {
        using std::swap;
        swap(a.data_, b.data_);   // vector::swap exchanges pointers: noexcept
    }
};

static_assert(noexcept(swap(std::declval<strong_buffer&>(), std::declval<strong_buffer&>())));

} // namespace core