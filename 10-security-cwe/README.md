# Chapter 10 — Security through the CWE Top 25 lens (`security-cwe`)

> 🎯 **The one sentence:** the [CWE Top 25](https://cwe.mitre.org/top25/archive/2023/2023_top25_list.html)
> is MITRE's annual ranking of the software weaknesses that actually get exploited — and
> this chapter takes every entry a dependency-free C++ program can express, shows its
> **vulnerable shape** next to the **modern-C++ mitigation**, and proves each claim with a
> runtime check. Read §10.1–§10.14 for the fourteen weakness families, §10.15 to own a
> change, §10.16 to run it, §10.17 to test yourself.

**How to read this chapter:** each section is bite-sized — the attack in plain English,
the vulnerable shape, the structural fix, and a **Check:** question with the answer right
after it. Don't scroll past a Check without answering it in your head.
Every ```cpp fence below is a complete program that compiles and runs standalone: the
chapter's own lines appear verbatim inside it (from `include/security/security.hpp`), and
`// <-` comments give every other name's provenance (standard library header, or the
snippet's own proof lines).

**Safety rule for this whole chapter: attacks are simulated.** Payloads are inert strings
aimed at in-process mocks. Nothing here executes a shell command, opens a network
connection, or writes outside its own containers. The point is to recognize the *shapes* —
the vulnerable strings are built and inspected, never run. Your own system is the real
target, and this chapter refuses to be one.

Everything lives in one header-only library, `include/security/security.hpp`, standard
library only — no dependencies. The demo (`demo10`) runs one scenario per weakness group,
S1–S14.

---

## 10.1 Buffer bounds: the rank-1 weakness is a missing comparison — CWE-787 / CWE-119 / CWE-125

Out-of-bounds **write** (CWE-787) is the most dangerous weakness on the 2023 list; its
siblings are out-of-bounds **read** (CWE-125) and the general "operations within the
bounds of a memory buffer" failure (CWE-119). The shape is always the same: an
attacker-controlled index and/or length are used to address memory with **no comparison
against the buffer's real size**.

Executing an out-of-bounds write is undefined behavior, so this chapter does the next
best honest thing: compute the range the vulnerable code *would* write and prove it
leaves the buffer. The fix is one comparison — but note *which* comparison:
`idx > size || len > size - idx` can never overflow, while the "obvious"
`idx + len > size` can (§10.3 is exactly that overflow).

```cpp
// Complete program — sec::bounds is verbatim from include/security/security.hpp (§10.1).
#include <array>       // <- standard library: std::array (BoundedWriter::buf)
#include <cstddef>     // <- standard library: std::size_t
#include <cstdio>      // <- standard library: std::printf (this snippet's proof lines)
#include <string_view> // <- standard library: std::string_view

namespace sec {

// ---------------------------------------------------------------------------
// S1 — CWE-787 / CWE-119 / CWE-125: buffer bounds (ranks 1, 17, 7).
//
// The vulnerable pattern trusts an attacker-controlled index and length and
// writes dst[idx .. idx+len) without checking the range against the buffer.
// Executing such a write is undefined behavior, so this chapter does the next
// best honest thing: compute the range the vulnerable code would write and
// prove it leaves the buffer. The mitigation is the same shape in every
// language: check the whole range BEFORE the first byte moves, with an
// overflow-safe comparison.
// ---------------------------------------------------------------------------
namespace bounds {

// The arithmetic the vulnerable pattern performs — and does not check.
// (Even this addition is unchecked; arithmetic:: below is where that gets
// fixed, which is exactly how CWE-190 rides along with CWE-787.)
inline std::size_t write_end(std::size_t idx, std::size_t len) {
    return idx + len; // vulnerable shape: no comparison against any capacity
}

struct BoundedWriter {
    static constexpr std::size_t capacity = 8;
    std::array<char, capacity> buf{};

    // Mitigation: reject any write whose range is not fully inside the buffer.
    // Note the overflow-safe test — `idx > size || len > size - idx` can never
    // overflow, whereas `idx + len > size` can (see arithmetic::).
    bool write(std::size_t idx, std::string_view data) {
        if (idx > buf.size()) return false;
        if (data.size() > buf.size() - idx) return false;
        data.copy(buf.data() + idx, data.size());
        return true;
    }
};

} // namespace bounds

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::bounds; // <- the section's sub-namespace; demo10 writes bounds::Name
    // The attack: an index of 6 with a length of 8 wants to write dst[6..14)
    // into an 8-byte buffer. Compute the range the vulnerable shape intends:
    std::printf("vulnerable range: [%zu, %zu) — capacity %zu\n",
                std::size_t{6}, write_end(6, 8), BoundedWriter::capacity);
    BoundedWriter w;
    std::printf("overlong write accepted: %s\n", w.write(6, "0123456789") ? "yes" : "no");
    std::printf("in-range write accepted: %s\n", w.write(2, "abc") ? "yes" : "no");
    std::printf("bytes landed at offsets 2..4: %c%c%c\n", w.buf[2], w.buf[3], w.buf[4]);
    return 0;
}
```

**Check:** why is `data.size() > buf.size() - idx` safer than `idx + data.size() > buf.size()`?
→ *Because the first form is computed only after `idx <= size` is proven, so the
subtraction can never underflow and no addition can overflow; the second form adds two
attacker-controlled values first, and that addition is itself an overflowable operation
(§10.3).*

## 10.2 Use after free: ownership, not vigilance — CWE-416

Use after free climbed to rank 4 in 2023. The vulnerable shape: hand out raw pointers
from a container, then free the object — every pointer handed out earlier now dangles.
The instinctive fix ("check the pointer before use") fails because a dangling pointer is
still a valid-looking address; there is nothing to check.

The structural fix is **ownership**: hand out `std::shared_ptr`, and a caller that keeps
its copy keeps the object alive exactly as long as it needs it. The demo proves the
difference with a live-object counter — the dangling pointer is *never dereferenced*; the
counter shows the object was destroyed while the caller still held it.

```cpp
// Complete program — sec::lifetime is verbatim from include/security/security.hpp (§10.2).
#include <cstdio>                    // <- standard library: std::printf
#include <memory>                    // <- standard library: std::shared_ptr, std::make_shared
#include <string>                    // <- standard library: std::string
#include <unordered_map>             // <- standard library: std::unordered_map

namespace sec {

// ---------------------------------------------------------------------------
// S2 — CWE-416: use after free (rank 4).
//
// The vulnerable pattern hands out raw pointers from a cache and later frees
// the object; every pointer handed out earlier now dangles. This chapter never
// dereferences the dangling pointer (that would be UB); instead a live-object
// counter proves the object was destroyed while the caller still held the
// pointer. The mitigation is not "check harder" — it is ownership: hand out
// shared_ptr, and a caller that keeps its copy keeps the object alive exactly
// as long as it needs it.
// ---------------------------------------------------------------------------
namespace lifetime {

// A session with a global live counter, so destruction is observable.
struct Session {
    inline static int live = 0;
    Session() { ++live; }
    ~Session() { --live; }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
};

class RawSessionCache {
    std::unordered_map<std::string, Session*> m_storage;
public:
    Session* get(const std::string& key) {
        auto it = m_storage.find(key);
        if (it == m_storage.end()) {
            it = m_storage.emplace(key, new Session()).first;
        }
        return it->second; // a raw pointer outlives nothing we control
    }
    void erase(const std::string& key) {
        auto it = m_storage.find(key);
        if (it != m_storage.end()) {
            delete it->second; // every earlier pointer is now dangling
            m_storage.erase(it);
        }
    }
    // No destructor cleanup: entries left here leak — the second half of the
    // vulnerable pattern. (The demo always erases before the cache dies.)
};

class SafeSessionCache {
    std::unordered_map<std::string, std::shared_ptr<Session>> m_storage;
public:
    std::shared_ptr<Session> get(const std::string& key) {
        auto it = m_storage.find(key);
        if (it == m_storage.end()) {
            it = m_storage.emplace(key, std::make_shared<Session>()).first;
        }
        return it->second; // shared ownership: the caller decides lifetime
    }
    void erase(const std::string& key) { m_storage.erase(key); }
};

} // namespace lifetime

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::lifetime; // <- the section's sub-namespace; demo10 writes lifetime::Name
    Session::live = 0;
    {
        RawSessionCache raw;
        Session* p = raw.get("a");
        raw.erase("a"); // p now dangles — never dereferenced; the counter proves it:
        std::printf("raw cache: live objects after erase: %d (p dangles)\n", Session::live);
        (void)p;        // <- the vulnerable caller still HOLDS the pointer
    }
    {
        SafeSessionCache safe;
        std::shared_ptr<Session> holder = safe.get("b");
        safe.erase("b"); // the cache forgets...
        std::printf("safe cache: caller's copy keeps live == %d, use_count == %llu\n",
                    Session::live, static_cast<unsigned long long>(holder.use_count()));
        holder.reset();
        std::printf("after the caller lets go: live == %d\n", Session::live);
    }
    return 0;
}
```

**Check:** after `safe.erase("b")`, when is the `Session` destroyed — and who decides?
→ *When the caller's `shared_ptr` copy is the last owner (here, at `holder.reset()`).
The cache no longer decides anything; that is the whole point — ownership follows the
reference, not the container.*

## 10.3 Integer overflow: the size computation that sizes nothing — CWE-190

The classic allocation attack: `total = count * sizeof(T)` wraps modulo 2⁶⁴ when `count`
is huge, so a *small* allocation is made and the later loop writes past it. The demo
picks `count = 2⁶¹`, so `count * 8 == 2⁶⁴ == 0` — a zero-byte "allocation".

The mitigation is to **divide before you multiply**: if `count` fits under
`max / sizeof(T)`, the product cannot overflow. C++23 packages this as
`std::mul_overflow` / `std::add_overflow`; the chapter spells it out by hand so the
arithmetic is visible. The `static_assert`s are compile-time proofs that the division
test is the right test.

```cpp
// Complete program — sec::arithmetic is verbatim from include/security/security.hpp (§10.3).
#include <cstddef>     // <- standard library: std::size_t
#include <cstdint>     // <- standard library: std::uint64_t (the unit being sized)
#include <cstdio>      // <- standard library: std::printf
#include <limits>      // <- standard library: std::numeric_limits

namespace sec {

// ---------------------------------------------------------------------------
// S3 — CWE-190: integer overflow or wraparound (rank 14).
//
// The classic size-computation attack: total = count * sizeof(T) wraps modulo
// 2^N when count is huge, a small allocation is made, and the later loop
// writes past it. The mitigation is to divide before you multiply — C++23
// also provides std::mul_overflow / std::add_overflow for exactly this.
// ---------------------------------------------------------------------------
namespace arithmetic {

inline constexpr bool bytes_fit(std::size_t count) {
    return count <= std::numeric_limits<std::size_t>::max() / sizeof(std::uint64_t);
}

// Compile-time proofs that the division test is the right test:
static_assert(bytes_fit(1024));
static_assert(!bytes_fit(std::numeric_limits<std::size_t>::max()));

inline std::size_t unchecked_bytes(std::size_t count) {
    return count * sizeof(std::uint64_t); // wraps silently — the vulnerability
}

inline bool checked_bytes(std::size_t count, std::size_t& out) {
    if (!bytes_fit(count)) return false;
    out = count * sizeof(std::uint64_t);
    return true;
}

} // namespace arithmetic

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::arithmetic; // <- the section's sub-namespace; demo10 writes arithmetic::Name
    constexpr std::size_t huge = std::numeric_limits<std::size_t>::max() / 8 + 1; // 2^61
    std::printf("unchecked: %zu * 8 == %zu (wrapped)\n", huge, unchecked_bytes(huge));
    std::size_t bytes = 0;
    std::printf("checked rejects the wrapping count: %s\n",
                checked_bytes(huge, bytes) ? "no" : "yes");
    std::printf("checked accepts 1024: %s (bytes == %zu)\n",
                checked_bytes(1024, bytes) ? "yes" : "no", bytes);
    return 0;
}
```

**Check:** why does `count <= max / sizeof(T)` prove the product fits, instead of just
checking the product after the fact? → *Because the check happens BEFORE the multiply:
if the division test passes, overflow is arithmetically impossible, so no wrapped value
ever exists to inspect. Checking after the fact is too late — the damage (a small
allocation) already happened.*

## 10.4 NULL dereference: make "missing" a value — CWE-476

The vulnerable shape: a lookup reports "not found" as `nullptr`, and the caller
dereferences without looking. The mitigation is not "check harder" — it is to make
"missing" a value the caller **cannot ignore**: `std::optional`, or a reference the type
system refuses to hand back empty.

```cpp
// Complete program — sec::pointers is verbatim from include/security/security.hpp (§10.4).
#include <cstdio>          // <- standard library: std::printf
#include <optional>        // <- standard library: std::optional
#include <unordered_map>   // <- standard library: std::unordered_map
#include <utility>         // <- standard library: std::reference_wrapper, std::ref

namespace sec {

// ---------------------------------------------------------------------------
// S4 — CWE-476: NULL pointer dereference (rank 12).
//
// The vulnerable pattern reports "missing" as a nullptr and invites the caller
// to dereference without looking. The mitigation makes "missing" a value the
// caller cannot ignore: std::optional, or better, a reference/pointer the
// type system refuses to hand back empty.
// ---------------------------------------------------------------------------
namespace pointers {

struct Config { int value = 0; };

class Registry {
    std::unordered_map<int, Config> m_configs;
public:
    void add(int id, Config c) { m_configs.emplace(id, std::move(c)); }

    // Vulnerable shape: nullptr = missing. Non-const because it hands out a
    // mutable pointer — the same laziness that invites the deref.
    Config* find_raw(int id) {
        auto it = m_configs.find(id);
        return it == m_configs.end() ? nullptr : &it->second;
    }

    // Mitigation: "missing" is a value; the caller must branch on it.
    std::optional<std::reference_wrapper<const Config>> find_checked(int id) const {
        auto it = m_configs.find(id);
        if (it == m_configs.end()) return std::nullopt;
        return std::ref(it->second);
    }
};

} // namespace pointers

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::pointers; // <- the section's sub-namespace; demo10 writes pointers::Name
    Registry reg;
    reg.add(1, Config{42});
    std::printf("find_raw(404) is nullptr: %s\n", reg.find_raw(404) == nullptr ? "yes" : "no");
    std::printf("find_checked(404) has_value: %s\n", reg.find_checked(404).has_value() ? "yes" : "no");
    std::printf("find_checked(1) value: %d\n", reg.find_checked(1).value().get().value);
    return 0;
}
```

**Check:** `find_checked` returns `optional<reference_wrapper<const Config>>` — why a
*reference* wrapper instead of `optional<Config>` (a copy)? → *A copy would let the
caller mutate a private copy of registry state and believe it changed the registry; the
reference points at the real object, and `const` keeps it read-only. The optional forces
the branch; the wrapper keeps the identity.*

## 10.5 Input validation: parse, consume everything, then range-check — CWE-20

Improper input validation is rank 6 and the umbrella every other "untrusted input"
weakness hangs from. The defense is a three-step discipline, all visible in one function:

1. **Parse with `std::from_chars`** — no exceptions, no locale, no truncation.
2. **Demand the entire input was consumed** — `res.ptr == last`, so `"12abc"` is not
   the number 12.
3. **Check the explicit range** — `lo <= value <= hi`, because a validly-parsed number
   can still be an attack (`-1`, `2⁶⁴`).

`from_chars` also rejects the classic bypasses for free: leading `+`, leading spaces,
trailing garbage.

```cpp
// Complete program — sec::validation is verbatim from include/security/security.hpp (§10.5).
#include <charconv>      // <- standard library: std::from_chars
#include <cstdio>        // <- standard library: std::printf
#include <expected>      // <- standard library: std::expected (C++23)
#include <string_view>   // <- standard library: std::string_view
#include <system_error>  // <- standard library: std::errc

namespace sec {

// ---------------------------------------------------------------------------
// S5 — CWE-20: improper input validation (rank 6).
//
// Every "parse untrusted input" bug in this chapter funnels through this
// shape: parse with from_chars (no exceptions, no truncation), demand that
// the ENTIRE input was consumed, then check the explicit range. Note what
// from_chars also rejects for free: leading '+', leading spaces, and trailing
// garbage — all classic bypasses of hand-rolled validation.
// ---------------------------------------------------------------------------
namespace validation {

struct ParseError {
    enum Kind { empty, not_numeric, out_of_range };
    Kind kind;
};

inline std::expected<int, ParseError> parse_bounded_int(std::string_view s, int lo, int hi) {
    if (s.empty()) return std::unexpected(ParseError{ParseError::empty});
    int value = 0;
    const char* first = s.data();
    const char* last = s.data() + s.size();
    const auto res = std::from_chars(first, last, value);
    if (res.ec == std::errc::result_out_of_range) {
        return std::unexpected(ParseError{ParseError::out_of_range});
    }
    if (res.ec != std::errc{}) {
        return std::unexpected(ParseError{ParseError::not_numeric});
    }
    if (res.ptr != last) { // trailing garbage — "12abc" is not the number 12
        return std::unexpected(ParseError{ParseError::not_numeric});
    }
    if (value < lo || value > hi) {
        return std::unexpected(ParseError{ParseError::out_of_range});
    }
    return value;
}

} // namespace validation

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::validation; // <- the section's sub-namespace; demo10 writes validation::Name
    std::printf("'42' parses to %d\n", parse_bounded_int("42", 0, 100).value());
    auto junk = parse_bounded_int("12abc", 0, 100);
    std::printf("'12abc' rejected as not_numeric: %s\n",
                !junk.has_value() && junk.error().kind == ParseError::not_numeric ? "yes" : "no");
    std::printf("'+7' rejected (from_chars refuses '+'): %s\n",
                !parse_bounded_int("+7", 0, 100).has_value() ? "yes" : "no");
    auto big = parse_bounded_int("99999999999999999999", 0, 100);
    std::printf("'99999999999999999999' rejected as out_of_range: %s\n",
                !big.has_value() && big.error().kind == ParseError::out_of_range ? "yes" : "no");
    return 0;
}
```

**Check:** why check `res.ptr != last` *after* checking `res.ec`? → *Because a partial
parse can succeed with no error code: `from_chars("12abc", ...)` returns `errc{}` with
`ptr` pointing at the `a`. Only the whole-input check turns "12" + garbage into a
rejection — the exact bypass hand-rolled validators miss.*

## 10.6 Command injection: the shell is the attacker's interpreter — CWE-78 / CWE-77

OS command injection (rank 5) works because the vulnerable pattern builds **one command
string** from user input and lets a **shell** parse it: `system("report " + filename)`.
With `filename = "report.txt; del /q *"`, the shell — not your program — decides that
`;` starts a new command. This chapter never executes anything; it proves the payload
changes the command's meaning by showing the metacharacter surviving into the string.

The mitigation is structural, two gates:

1. **Allowlist the program.** User data never chooses *what* runs.
2. **Pass arguments as separate array elements, with no shell in between.** Each element
   is opaque data to the program — a `;` inside one argument can never start a new
   command.

```cpp
// Complete program — sec::commands is verbatim from include/security/security.hpp (§10.6).
#include <cstdio>          // <- standard library: std::printf
#include <expected>        // <- standard library: std::expected (C++23)
#include <string>          // <- standard library: std::string
#include <string_view>     // <- standard library: std::string_view
#include <unordered_set>   // <- standard library: std::unordered_set
#include <vector>          // <- standard library: std::vector

namespace sec {

// ---------------------------------------------------------------------------
// S6 — CWE-78 / CWE-77: OS command injection (ranks 5, 16).
//
// The vulnerable pattern builds ONE command string from user input and lets a
// shell parse it: system("report " + filename). A filename of "a.txt; del ..."
// becomes two commands, because the shell — not the program — decides what a
// separator means. This chapter never executes anything; it proves the payload
// changes the command's meaning by showing the metacharacter surviving into
// the string. The mitigation is structural: an allowlist of programs (user
// data never chooses the program) and arguments as separate array elements —
// with no shell in between, each element is opaque data.
// ---------------------------------------------------------------------------
namespace commands {

inline bool contains_shell_metacharacters(std::string_view s) {
    return s.find_first_of(";|&$`><\r\n\"'\\") != std::string_view::npos;
}

inline bool allowed_program(std::string_view program) {
    static const std::unordered_set<std::string_view> kAllowed{
        "report", "list", "status"};
    return kAllowed.contains(program);
}

struct Plan {
    std::string program;
    std::vector<std::string> args; // separate elements: never re-joined by a shell
};

inline std::expected<Plan, std::string> plan(std::string_view program,
                                             std::vector<std::string> args) {
    if (!allowed_program(program)) {
        return std::unexpected("program not allowed: " + std::string(program));
    }
    return Plan{std::string(program), std::move(args)};
}

} // namespace commands

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::commands; // <- the section's sub-namespace; demo10 writes commands::Name
    const std::string payload = "report.txt; del /q *";
    // The vulnerable pattern: ONE string, shell-parsed. Never executed — we only
    // prove the metacharacter survives into the command string:
    const std::string vulnerable_cmd = "report " + payload;
    std::printf("vulnerable string keeps ';': %s\n",
                vulnerable_cmd.find(';') != std::string::npos ? "yes" : "no");
    auto planned = plan("report", {payload});
    std::printf("plan accepts the allowlisted program: %s\n", planned.has_value() ? "yes" : "no");
    std::printf("payload stays one opaque argument: %s\n",
                planned->args.size() == 1 && planned->args[0] == payload ? "yes" : "no");
    std::printf("plan rejects 'rm': %s\n", !plan("rm", {"-rf"}).has_value() ? "yes" : "no");
    return 0;
}
```

**Check:** why is an allowlist of programs stronger than a denylist of metacharacters?
→ *A denylist is an ever-growing enumeration of everything that can mean "do something
else" across shells, encodings, and quoting rules — and every miss is a breach. An
allowlist is a small, closed set you can fully enumerate: if the program is not on the
list, it does not run. The argument array then removes the interpreter entirely.*

## 10.7 Path traversal: `..` is a door out of the base — CWE-22

Path traversal (rank 8) joins a user-supplied relative path onto a base directory and
opens the result: `base + "/" + "../../etc/passwd"`. Absolute paths, drive letters, and
UNC shares are the same door with different knobs.

The mitigation is **lexical normalization, then a proof**: split on both separator
flavors, drop `.` segments, cancel `..` against the previous segment, and reject any
`..` with nothing left to cancel — that one would escape the base. The chapter's version
is pure string logic, so the check is deterministic and testable without touching a
filesystem. (On a real system you must also resolve symlinks and re-check the canonical
path — lexical checks alone can be bypassed by a symlink planted inside the base.)

```cpp
// Complete program — sec::paths::safe_join is verbatim from include/security/security.hpp (§10.7).
#include <cstddef>     // <- standard library: std::size_t (the loop's counters)
#include <cstdio>      // <- standard library: std::printf
#include <expected>    // <- standard library: std::expected (C++23)
#include <string>      // <- standard library: std::string
#include <string_view> // <- standard library: std::string_view
#include <vector>      // <- standard library: std::vector

namespace sec {

// ---------------------------------------------------------------------------
// S7 — CWE-22: path traversal (rank 8).
//
// The vulnerable pattern joins a user-supplied relative path onto a base
// directory and opens the result. ".." segments (and absolute paths, drive
// letters, UNC shares) walk out of the base. The mitigation is lexical
// normalization followed by a proof that the result stays under the base —
// pure string logic here, so the check is deterministic and testable without
// touching a filesystem. (On a real system, also resolve symlinks and re-check
// the canonical path — see the README.)
// ---------------------------------------------------------------------------
namespace paths {

inline std::expected<std::string, std::string> safe_join(std::string_view base,
                                                         std::string_view user_path) {
    if (user_path.empty()) return std::unexpected("empty path");
    if (user_path[0] == '/' || user_path[0] == '\\') {
        return std::unexpected("absolute path rejected");
    }
    if (user_path.size() >= 2 && user_path[1] == ':') {
        return std::unexpected("drive-qualified path rejected");
    }

    // Normalize lexically: drop "." segments, cancel ".." against the previous
    // segment, and REJECT any ".." with nothing to cancel — that would escape
    // the base. (parts.size() IS the depth, so there is nothing to desync.)
    std::vector<std::string_view> parts;
    std::size_t i = 0;
    while (i <= user_path.size()) {
        std::size_t j = user_path.find_first_of("/\\", i);
        if (j == std::string_view::npos) j = user_path.size();
        std::string_view part = user_path.substr(i, j - i);
        if (part == "..") {
            if (parts.empty()) return std::unexpected("path escapes the base directory");
            parts.pop_back();
        } else if (!part.empty() && part != ".") {
            parts.push_back(part);
        }
        i = j + 1;
    }

    std::string out(base);
    for (std::string_view part : parts) {
        out += '/';
        out.append(part);
    }
    return out;
}

} // namespace paths

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::paths; // <- the section's sub-namespace; demo10 writes paths::Name
    std::printf("'../../etc/passwd' rejected: %s\n",
                !safe_join("reports", "../../etc/passwd").has_value() ? "yes" : "no");
    auto dots = safe_join("reports", "q1/../q2/notes.txt");
    std::printf("interior '..' cancels to: %s\n", dots.has_value() ? dots->c_str() : "(rejected)");
    auto abs = safe_join("reports", "/etc/passwd");
    std::printf("absolute path rejected: %s\n", !abs.has_value() ? "yes" : "no");
    return 0;
}
```

**Check:** why does the loop treat `/` and `\` as the same separator, and why reject a
colon in second position? → *Windows path handling accepts both separators and drive
qualifiers (`C:`), so a validator that only knows `/` is bypassed by every Windows
convention the target platform honors. The check must cover the platform's full grammar,
not the one you happen to type.*

## 10.8 Cross-site scripting: markup is an interpreter too — CWE-79

XSS is rank 2. The vulnerable pattern interpolates untrusted text into markup raw, so a
payload like `<script>alert('xss')</script>` becomes live code **in the reader's
browser** — the injection point is your output, and the interpreter is the HTML parser.

The mitigation is context-aware escaping of the characters that are meaningful in HTML
(`& < > " '`): the payload becomes visible, inert text. Links need one more gate — the
scheme — because `javascript:` URLs execute even when the text looks harmless.

```cpp
// Complete program — sec::html is verbatim from include/security/security.hpp (§10.8).
#include <cstdio>      // <- standard library: std::printf
#include <expected>    // <- standard library: std::expected (C++23)
#include <string>      // <- standard library: std::string
#include <string_view> // <- standard library: std::string_view

namespace sec {

// ---------------------------------------------------------------------------
// S8 — CWE-79: cross-site scripting (rank 2).
//
// The vulnerable pattern interpolates untrusted text into markup raw, so a
// payload like <script>...</script> becomes live code in the reader's browser.
// The mitigation is context-aware escaping of the characters that are
// meaningful in HTML — the payload becomes visible, inert text. Links need one
// more gate: the scheme, because javascript: URLs execute even when the text
// looks harmless.
// ---------------------------------------------------------------------------
namespace html {

inline std::string escape(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (const char c : s) {
        switch (c) {
            case '&':  out += "&amp;";  break;
            case '<':  out += "&lt;";   break;
            case '>':  out += "&gt;";   break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&#39;";  break;
            default:   out += c;        break;
        }
    }
    return out;
}

// A comment renderer: user text only ever appears inside <p>...</p>, escaped.
inline std::string render_comment(std::string_view user_text) {
    return "<p>" + escape(user_text) + "</p>";
}

inline std::expected<std::string, std::string> safe_href(std::string_view url) {
    if (url.starts_with("https://")) return std::string(url);
    return std::unexpected("only https:// links are allowed");
}

} // namespace html

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::html; // <- the section's sub-namespace; demo10 writes html::Name
    const std::string xss = "<script>alert('xss')</script>";
    const std::string rendered = render_comment(xss);
    std::printf("rendered: %s\n", rendered.c_str());
    std::printf("live <script> present: %s\n",
                rendered.find("<script") == std::string::npos ? "no" : "yes");
    std::printf("javascript: href accepted: %s\n",
                safe_href("javascript:alert(1)").has_value() ? "yes" : "no");
    return 0;
}
```

**Check:** why must `&` be escaped *first* (or via a single pass like this `switch`),
and what goes wrong if you escape `<` then `>` on a string that already contains
`&lt;`? → *Escaping is not idempotent: a second pass turns `&lt;` into `&amp;lt;`,
corrupting legitimate text (and in some pipelines, re-enabling tricks). One pass over
the input, mapping each meaningful character exactly once, is the whole discipline.*

## 10.9 SQL injection: data became syntax — CWE-89

SQL injection (rank 3) is the cleanest example of the chapter's core idea: the
vulnerable pattern builds the query by **concatenation**, so user data can change the
query's *meaning*. With `username = "' OR '1'='1' --"` the predicate becomes always-true
and the rest of the statement is commented out.

The mitigation keeps the statement template **fixed** and lets user data travel only in
the parameter list, bound by the database driver. Data can never become syntax, because
the driver never re-parses parameters.

```cpp
// Complete program — sec::sql is verbatim from include/security/security.hpp (§10.9).
#include <cstdio>      // <- standard library: std::printf
#include <string>      // <- standard library: std::string
#include <string_view> // <- standard library: std::string_view
#include <vector>      // <- standard library: std::vector

namespace sec {

// ---------------------------------------------------------------------------
// S9 — CWE-89: SQL injection (rank 3).
//
// The vulnerable pattern builds the query by concatenation, so user data can
// change the query's MEANING: with username = "' OR '1'='1' --" the predicate
// becomes always-true and the rest of the statement is commented out. The
// mitigation keeps the statement template fixed and lets user data travel
// only in the parameter list, bound by the database driver — data can never
// become syntax.
// ---------------------------------------------------------------------------
namespace sql {

inline std::string vulnerable_find_user(std::string_view username) {
    return "SELECT * FROM users WHERE name = '" + std::string(username) + "'";
}

struct ParameterizedQuery {
    std::string statement;           // fixed template; never contains user data
    std::vector<std::string> params; // user data stays data
};

inline ParameterizedQuery find_user(std::string_view username) {
    return ParameterizedQuery{"SELECT * FROM users WHERE name = ?",
                              {std::string(username)}};
}

} // namespace sql

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::sql; // <- the section's sub-namespace; demo10 writes sql::Name
    const std::string sqli = "' OR '1'='1' --";
    std::printf("concatenated (never executed): %s\n", vulnerable_find_user(sqli).c_str());
    const ParameterizedQuery q = find_user(sqli);
    std::printf("parameterized statement: %s\n", q.statement.c_str());
    std::printf("payload stays in params[0]: %s\n",
                q.params.size() == 1 && q.params[0] == sqli ? "yes" : "no");
    return 0;
}
```

**Check:** why doesn't "just escape the quotes" fix SQL injection the way escaping `<`
fixes XSS? → *It can help in narrow contexts, but it is an enumeration game against the
target grammar (encodings, multi-byte quirks, second-order injection), while parameter
binding removes the interpreter entirely: the driver sends statement and parameters on
separate channels, so parameters are never parsed. Prefer the structural fix; treat
escaping as a last resort with a proven grammar.*

## 10.10 Deserialization: a closed registry, or data becomes execution — CWE-502 / CWE-94

Deserialization of untrusted data (rank 15) and code injection (rank 23) meet at the
same boundary: bytes arrive with a **type tag**, and the vulnerable pattern lets the tag
choose the behavior. A tag that names "code", or an unregistered handler reachable by
name, turns data into execution.

C++ has no runtime `eval`, which is why the real CWE-94 surface here is template/DSL
boundaries and plugin loaders that trust names from data. The mitigation is a **closed
registry**: only tags registered at startup can be deserialized, payloads are parsed as
data only, and anything else is rejected *before* parsing begins.

```cpp
// Complete program — sec::wire is verbatim from include/security/security.hpp (§10.10).
#include <charconv>        // <- standard library: std::from_chars
#include <cstdio>          // <- standard library: std::printf
#include <expected>        // <- standard library: std::expected (C++23)
#include <functional>      // <- standard library: std::function
#include <memory>          // <- standard library: std::unique_ptr, std::make_unique
#include <string>          // <- standard library: std::string
#include <string_view>     // <- standard library: std::string_view
#include <system_error>    // <- standard library: std::errc
#include <unordered_map>   // <- standard library: std::unordered_map

namespace sec {

// ---------------------------------------------------------------------------
// S10 — CWE-502 / CWE-94: deserialization of untrusted data (ranks 15, 23).
//
// Untrusted bytes arrive with a type tag. The vulnerable pattern lets the tag
// choose the behavior — a tag that names "code", or an unregistered handler,
// turns data into execution. The mitigation is a CLOSED REGISTRY: only tags
// registered at startup can be deserialized, payloads are parsed as data
// only, and anything else is rejected before parsing begins. (C++ has no
// runtime eval, which is why the real CWE-94 surface here is template/DSL
// boundaries and plugin loaders that trust names from data.)
// ---------------------------------------------------------------------------
namespace wire {

struct Record {
    virtual ~Record() = default;
    virtual std::string kind() const = 0;
};

struct CounterRecord : Record {
    long long value = 0;
    std::string kind() const override { return "counter"; }
};

class Decoder {
    std::unordered_map<std::string,
                       std::function<std::unique_ptr<Record>(std::string_view)>> m_factories;
public:
    Decoder() {
        m_factories["counter"] = [](std::string_view payload) -> std::unique_ptr<Record> {
            int v = 0;
            const auto res = std::from_chars(payload.data(),
                                             payload.data() + payload.size(), v);
            if (res.ec != std::errc{} || res.ptr != payload.data() + payload.size()) {
                return nullptr; // malformed payload: rejected, never guessed
            }
            auto rec = std::make_unique<CounterRecord>();
            rec->value = v;
            return rec;
        };
    }

    std::expected<std::unique_ptr<Record>, std::string> decode(std::string_view tag,
                                                               std::string_view payload) const {
        // std::unordered_map has no transparent lookup, so the tag is copied
        // into a string before the search — the registry stays closed either way.
        auto it = m_factories.find(std::string(tag));
        if (it == m_factories.end()) {
            return std::unexpected("unknown type tag: " + std::string(tag));
        }
        auto rec = it->second(payload);
        if (!rec) {
            return std::unexpected("malformed payload for tag: " + std::string(tag));
        }
        return std::move(rec);
    }
};

} // namespace wire

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::wire; // <- the section's sub-namespace; demo10 writes wire::Name
    const Decoder dec;
    auto counter = dec.decode("counter", "42");
    std::printf("'counter' decodes: %s (kind: %s)\n",
                counter.has_value() ? "yes" : "no",
                counter.has_value() ? counter.value()->kind().c_str() : "-");
    std::printf("unknown tag 'system' rejected: %s\n",
                !dec.decode("system", "rm -rf /").has_value() ? "yes" : "no");
    std::printf("malformed payload rejected: %s\n",
                !dec.decode("counter", "not-a-number").has_value() ? "yes" : "no");
    return 0;
}
```

**Check:** why reject an unknown tag *before* looking at the payload? → *Because every
byte of payload you parse is attack surface you have not vetted. The tag gate is a
closed, tiny decision (is this name registered?) made before any untrusted structure is
interpreted — the same order as §10.5's "consume everything, then range-check", applied
one level up.*

## 10.11 Race conditions: check-then-act is two steps — CWE-362

Concurrent execution with improper synchronization (rank 21) shows up in C++ most often
as **TOCTOU** — time-of-check to time-of-use. The classic file version:
`if (access(path, W_OK) == 0) open(path, ...)` — an attacker swaps the file in the
window between the two calls. The thread version: two threads race to claim a one-shot
resource with `if (!claimed) { claimed = true; ... }`.

The demo forces the vulnerable interleaving **deterministically** — no threads, no
sleeps, no luck: both "threads" check before either sets, and both pass. The mitigation
is to make the check *be* the claim: one atomic `exchange`. The demo then runs 1000
trials in `demo10`/`test10`; this snippet runs the same logic once.

```cpp
// Complete program — sec::race::Claim is verbatim from include/security/security.hpp (§10.11).
#include <atomic>    // <- standard library: std::atomic
#include <cstdio>    // <- standard library: std::printf

namespace sec {

// ---------------------------------------------------------------------------
// S11 — CWE-362: race condition, the TOCTOU shape (rank 21).
//
// Check something, then act on it, with shared state changing in between. The
// classic file version: if (access(path, W_OK) == 0) open(path, ...) — an
// attacker swaps the file in the window. The thread version below makes the
// window visible: two threads race to claim a one-shot resource. The
// vulnerable pattern is check-then-set (two steps, both threads can pass);
// the safe pattern is a single atomic exchange — the check IS the claim.
// ---------------------------------------------------------------------------
namespace race {

struct Claim {
    std::atomic<bool> claimed{false};

    // The two halves of the vulnerable pattern, exposed so the demo can force
    // the interleaving deterministically (no threads, no sleeps, no luck).
    bool check() const { return !claimed.load(); }
    void set() { claimed.store(true); }

    // Mitigation: test-and-set in ONE atomic step. Exactly one caller wins.
    bool safe_claim() { return !claimed.exchange(true); }
};

} // namespace race

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::race; // <- the section's sub-namespace; demo10 writes race::Name
    Claim c;
    std::printf("vulnerable: first check passes: %s\n", c.check() ? "yes" : "no");
    std::printf("vulnerable: second check ALSO passes (the window): %s\n",
                c.check() ? "yes" : "no");
    c.set();
    c.set(); // both "threads" proceed — the double booking
    Claim s;
    int winners = 0;
    if (s.safe_claim()) ++winners;
    if (s.safe_claim()) ++winners; // the second attempt always loses
    std::printf("safe: winners out of two attempts: %d\n", winners);
    return 0;
}
```

**Check:** why is `claimed.exchange(true)` the right primitive here instead of a mutex?
→ *Because the operation is a single atomic read-modify-write — exactly what exchange
provides in one instruction, with no lock to hold, no deadlock surface, and no window.
A mutex would also work, but it is heavier than the problem: the invariant is "one
winner", and exchange enforces it directly.*

## 10.12 The authorization family: one question, asked properly — CWE-862 / 287 / 306 / 269 / 863

Five of the Top 25 are one family: the program forgot to ask **"may this principal do
this?"** — or asked the wrong question. Missing authorization (rank 11), improper
authentication (13), missing authentication for a critical function (20), improper
privilege management (22), and incorrect authorization (24) all reduce, in code, to
checks that are absent, inverted, or applied to the wrong subject.

The vulnerable pattern returns `true` for everyone. The mitigation checks identity,
MFA, role, and ownership in a fixed order — and reports **why** it said no, so the
denial is auditable. (The reason goes to your logs; the client gets "denied".)

```cpp
// Complete program — sec::access is verbatim from include/security/security.hpp (§10.12).
#include <cstdio>          // <- standard library: std::printf
#include <expected>        // <- standard library: std::expected (C++23)
#include <optional>        // <- standard library: std::optional
#include <string>          // <- standard library: std::string
#include <unordered_set>   // <- standard library: std::unordered_set

namespace sec {

// ---------------------------------------------------------------------------
// S12 — CWE-862 / CWE-287 / CWE-306 / CWE-269 / CWE-863: the authorization
// family (ranks 11, 13, 20, 22, 24).
//
// One family, one bug: the program forgot to ask "may this principal do this?"
// — or asked the wrong question. The vulnerable pattern returns true for
// everyone. The mitigation checks identity, MFA, role, and ownership in a
// fixed order, and reports WHY it said no (the reason is for logs, never for
// the client's benefit beyond "denied").
// ---------------------------------------------------------------------------
namespace access {

enum class DenyReason { anonymous, mfa_required, missing_role, not_owner };

struct Principal {
    std::optional<std::string> name; // nullopt = not authenticated
    bool mfa = false;
    std::unordered_set<std::string> roles;
};

struct Resource {
    std::string owner;
    std::unordered_set<std::string> required_roles;
    bool requires_mfa = false;
};

// The bug, kept for contrast: every principal gets in.
inline bool vulnerable_authorize(const Principal&, const Resource&) { return true; }

inline std::expected<void, DenyReason> authorize(const Principal& p, const Resource& r) {
    if (!p.name) return std::unexpected(DenyReason::anonymous);
    if (r.requires_mfa && !p.mfa) return std::unexpected(DenyReason::mfa_required);
    for (const std::string& role : r.required_roles) {
        if (!p.roles.contains(role)) return std::unexpected(DenyReason::missing_role);
    }
    if (p.name != r.owner && !p.roles.contains("admin")) {
        return std::unexpected(DenyReason::not_owner);
    }
    return {};
}

} // namespace access

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::access; // <- the section's sub-namespace; demo10 writes access::Name
    const Resource db{"alice", {"admin"}, true};
    const Principal anon; // not authenticated
    std::printf("vulnerable check says yes to anonymous: %s\n",
                vulnerable_authorize(anon, db) ? "yes" : "no");
    auto r = authorize(anon, db);
    std::printf("safe check denies anonymous as: %s\n",
                r.has_value() ? "(allowed)" : "anonymous");
    const Principal carol{"carol", true, {"user"}};
    r = authorize(carol, db);
    std::printf("carol (MFA, no admin role) denied as: %s\n",
                r.has_value() ? "(allowed)" : "missing_role");
    const Principal admin{"admin", true, {"admin", "user"}};
    std::printf("admin allowed: %s\n", authorize(admin, db).has_value() ? "yes" : "no");
    return 0;
}
```

**Check:** why does `authorize` return a *reason* enum instead of a bare `bool`? → *So
denials are auditable: logs can distinguish "not authenticated" from "lacks role", which
is the difference between a user bug and a configuration bug — and between an attack
probe and a misconfigured client. The reason never goes to the client beyond "denied",
so it leaks nothing.*

## 10.13 Upload, SSRF, and CSRF gates — CWE-434 / CWE-918 / CWE-352

Three server-side shapes that reduce, in C++, to three validation gates:

- **Unrestricted upload (rank 10):** allowlist the extension *and* the declared MIME
  type. Never trust the client's story about what a file is — both halves of the story
  must agree with the allowlist.
- **SSRF (rank 19):** the server fetches a URL the user chose. Gate the scheme and the
  host, and block the addresses that answer with credentials — `169.254.169.254` is the
  classic cloud metadata endpoint, loopback and private ranges next.
- **CSRF (rank 9):** every state-changing request must carry a token the attacker's
  origin cannot read. An empty token is never valid — the `static_assert`s below prove
  it at compile time, because `string_view` comparison is `constexpr`.

```cpp
// Complete program — sec::gates is verbatim from include/security/security.hpp (§10.13).
#include <cctype>        // <- standard library: std::tolower
#include <cstdio>        // <- standard library: std::printf
#include <expected>      // <- standard library: std::expected (C++23)
#include <string>        // <- standard library: std::string
#include <string_view>   // <- standard library: std::string_view
#include <unordered_set> // <- standard library: std::unordered_set

namespace sec {

// ---------------------------------------------------------------------------
// S13 — CWE-434 / CWE-918 / CWE-352: upload, SSRF, and CSRF gates
// (ranks 10, 19, 9).
//
// Three server-side shapes that reduce, in C++, to three validation gates:
//   - upload: allowlist the extension AND the MIME type; never trust the
//     client's story about what a file is.
//   - SSRF: the server fetches a URL the user chose; gate the scheme and the
//     host, and block link-local/metadata addresses that cloud providers
//     answer with credentials (169.254.169.254 is the classic one).
//   - CSRF: every state-changing request must carry a token the attacker's
//     origin cannot read; an empty token is never valid.
// ---------------------------------------------------------------------------
namespace gates {

inline std::string to_lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (const char c : s) {
        out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

inline bool allowed_upload(std::string_view filename, std::string_view mime) {
    static const std::unordered_set<std::string_view> kExt{
        ".pdf", ".png", ".jpg", ".txt"};
    static const std::unordered_set<std::string_view> kMime{
        "application/pdf", "image/png", "image/jpeg", "text/plain"};
    const auto dot = filename.find_last_of('.');
    if (dot == std::string_view::npos || dot + 1 >= filename.size()) return false;
    return kExt.contains(to_lower(filename.substr(dot)))
        && kMime.contains(to_lower(mime));
}

inline std::expected<std::string, std::string> safe_fetch_url(std::string_view url) {
    if (!url.starts_with("https://")) return std::unexpected("scheme must be https");
    const auto rest = url.substr(8);
    const auto end = rest.find_first_of("/:");
    const std::string_view host = rest.substr(0, end);
    if (host.empty()) return std::unexpected("empty host");
    if (host.starts_with("169.254.") || host.starts_with("127.") ||
        host.starts_with("10.") || host.starts_with("192.168.") ||
        host == "localhost") {
        return std::unexpected("internal address rejected");
    }
    return std::string(url);
}

// constexpr: string_view comparison is, so the static_asserts below are real
// compile-time proofs, not just demo claims.
inline constexpr bool csrf_ok(std::string_view session_token,
                              std::string_view form_token) {
    return !session_token.empty() && session_token == form_token;
}
static_assert(csrf_ok("t0ken", "t0ken"));
static_assert(!csrf_ok("", ""));
static_assert(!csrf_ok("t0ken", "wrong"));

} // namespace gates

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::gates; // <- the section's sub-namespace; demo10 writes gates::Name
    std::printf("report.pdf + application/pdf: %s\n",
                allowed_upload("report.pdf", "application/pdf") ? "allowed" : "rejected");
    std::printf("evil.exe claiming to be a PDF: %s\n",
                allowed_upload("evil.exe", "application/pdf") ? "allowed" : "rejected");
    std::printf("REPORT.PDF (case-insensitive): %s\n",
                allowed_upload("REPORT.PDF", "APPLICATION/PDF") ? "allowed" : "rejected");
    std::printf("metadata URL 169.254.169.254: %s\n",
                safe_fetch_url("https://169.254.169.254/latest/meta-data/").has_value()
                    ? "allowed" : "rejected");
    std::printf("public https URL: %s\n",
                safe_fetch_url("https://example.com/a").has_value() ? "allowed" : "rejected");
    return 0;
}
```

**Check:** why block `169.254.*` in `safe_fetch_url` even though it is "just another
host"? → *Because in cloud deployments that range is the metadata service: a request to
`169.254.169.254` answers with instance credentials. An SSRF that can reach it is a
credential theft even though no "secret" was ever stored in your code. The host gate is
a policy about WHERE the server may be tricked into talking, not about syntax.*

## 10.14 Credentials and defaults: fail closed, deny by default — CWE-798 / CWE-276

Hard-coded credentials (rank 18): the secret ships **in the binary** — anyone with the
binary has the secret, forever, with no rotation path. Incorrect default permissions
(rank 25): the system is permissive out of the box, and safety depends on someone
remembering to tighten it.

The mitigations are both *defaults*: read the secret from the environment/config at
runtime and **fail closed** when it is missing; make the default deny (owner-only) and
widen it explicitly. Real systems go further — secret managers, rotation, audit — but
the shape starts here.

```cpp
// Complete program — sec::secrets is verbatim from include/security/security.hpp (§10.14).
#include <cstdio>      // <- standard library: std::printf
#include <cstdlib>     // <- standard library: _dupenv_s / _putenv_s (MSVC), std::getenv
#include <optional>    // <- standard library: std::optional
#include <string>      // <- standard library: std::string

namespace sec {

// ---------------------------------------------------------------------------
// S14 — CWE-798 / CWE-276: hard-coded credentials and incorrect defaults
// (ranks 18, 25).
//
// The vulnerable pattern ships the secret in the binary — anyone with the
// binary has the secret — and ships permissive defaults. The mitigation:
// read the secret from the environment/config at runtime and FAIL CLOSED when
// it is missing; make the default deny (owner-only), and widen it explicitly.
// Real systems go further (secret managers, rotation, audit), but the shape
// starts here.
// ---------------------------------------------------------------------------
namespace secrets {

// The vulnerable shape, kept as a string so the demo can point at it without
// compiling a real secret into the binary.
inline constexpr std::string_view vulnerable_pattern =
    "const char* kPassword = \"hunter2\";";

inline std::optional<std::string> api_token() {
#ifdef _WIN32
    // MSVC marks getenv deprecated; _dupenv_s is the blessed spelling.
    char* buf = nullptr;
    size_t len = 0;
    if (_dupenv_s(&buf, &len, "CONCEPTS_DEMO_TOKEN") != 0 || buf == nullptr) {
        return std::nullopt; // fail closed
    }
    std::string out(buf);
    std::free(buf);
    if (out.empty()) return std::nullopt; // fail closed
    return out;
#else
    const char* env = std::getenv("CONCEPTS_DEMO_TOKEN");
    if (env == nullptr || *env == '\0') return std::nullopt; // fail closed
    return std::string(env);
#endif
}

// A minimal permissions model: the default must deny by default.
struct Permissions {
    bool owner_rw = false;
    bool group_r = false;
    bool other_r = false;
    constexpr bool grantsEveryone() const { return other_r; }
};

inline constexpr Permissions secure_default{true, false, false};   // owner only
inline constexpr Permissions insecure_default{true, true, true};   // world-readable

static_assert(!secure_default.grantsEveryone());
static_assert(insecure_default.grantsEveryone());

} // namespace secrets

} // namespace sec

int main() {
    using namespace sec;
    using namespace sec::secrets; // <- the section's sub-namespace; demo10 writes secrets::Name
    std::printf("vulnerable pattern in the binary: %s\n",
                std::string(vulnerable_pattern).c_str());
    std::printf("token before env is set: %s\n",
                api_token().has_value() ? "present" : "absent (fail closed)");
#ifdef _WIN32
    _putenv_s("CONCEPTS_DEMO_TOKEN", "rotated-at-runtime");
#else
    setenv("CONCEPTS_DEMO_TOKEN", "rotated-at-runtime", 1);
#endif
    std::printf("token after env is set: %s\n", api_token().value().c_str());
    std::printf("secure default grants everyone: %s\n",
                secure_default.grantsEveryone() ? "yes" : "no");
    return 0;
}
```

**Check:** why does a *missing* token have to be an error rather than an empty-string
success? → *Because fail-open is the default failure mode of every "optional secret"
API: a misconfigured deploy silently runs with no auth, and nothing logs why. Failing
closed turns a silent downgrade into a loud startup failure — the same discipline as
`static_assert`: make the wrong configuration impossible to ship quietly.*

---

## The full 2023 Top 25, mapped

Every entry of the [2023 CWE Top 25](https://cwe.mitre.org/top25/archive/2023/2023_top25_list.html),
where this chapter handles it — or why a dependency-free C++ library cannot:

| Rank | CWE | Name | Where it lives |
|---|---|---|---|
| 1 | CWE-787 | Out-of-bounds Write | §10.1 (S1) |
| 2 | CWE-79 | Cross-site Scripting | §10.8 (S8) |
| 3 | CWE-89 | SQL Injection | §10.9 (S9) |
| 4 | CWE-416 | Use After Free | §10.2 (S2) |
| 5 | CWE-78 | OS Command Injection | §10.6 (S6) |
| 6 | CWE-20 | Improper Input Validation | §10.5 (S5) |
| 7 | CWE-125 | Out-of-bounds Read | §10.1 (S1) |
| 8 | CWE-22 | Path Traversal | §10.7 (S7) |
| 9 | CWE-352 | Cross-Site Request Forgery | §10.13 (S13) |
| 10 | CWE-434 | Unrestricted Upload of File with Dangerous Type | §10.13 (S13) |
| 11 | CWE-862 | Missing Authorization | §10.12 (S12) |
| 12 | CWE-476 | NULL Pointer Dereference | §10.4 (S4) |
| 13 | CWE-287 | Improper Authentication | §10.12 (S12) |
| 14 | CWE-190 | Integer Overflow or Wraparound | §10.3 (S3) |
| 15 | CWE-502 | Deserialization of Untrusted Data | §10.10 (S10) |
| 16 | CWE-77 | Command Injection | §10.6 (S6) |
| 17 | CWE-119 | Improper Restriction of Operations within the Bounds of a Memory Buffer | §10.1 (S1) |
| 18 | CWE-798 | Use of Hard-coded Credentials | §10.14 (S14) |
| 19 | CWE-918 | Server-Side Request Forgery | §10.13 (S13) |
| 20 | CWE-306 | Missing Authentication for Critical Function | §10.12 (S12) |
| 21 | CWE-362 | Race Condition (TOCTOU) | §10.11 (S11) |
| 22 | CWE-269 | Improper Privilege Management | §10.12 (S12) |
| 23 | CWE-94 | Code Injection | §10.10 (S10) |
| 24 | CWE-863 | Incorrect Authorization | §10.12 (S12) |
| 25 | CWE-276 | Incorrect Default Permissions | §10.14 (S14) |

Two honest notes on the table. First, the web-flavored entries (XSS, SQLi, CSRF, SSRF,
upload) are handled here at the **string-logic level** — the part a C++ program owns —
because a dependency-free chapter has no browser, no database, and no HTTP server; the
shapes transfer, the plumbing does not. Second, CWE-119 is the parent of CWE-787/125:
the bounds section fixes the whole family with one comparison.

## 10.15 Your turn: widen the upload gate, keep the demo green

One small task, five minutes, in `include/security/security.hpp` and `main.cpp`:

1. **Predict first.** The task: allow `.csv` uploads with MIME `text/csv`. Add `".csv"`
   to `kExt` and `"text/csv"` to `kMime` in `gates::allowed_upload`. Then predict: does
   `allowed_upload("data.CSV", "TEXT/CSV")` pass or fail? (Write the answer down
   BEFORE building.)
2. **Insert.** Both additions go inside the existing brace-init lists — nowhere else.
3. **Prove it.** In `main.cpp`'s S13 block, add one line:
   `DEMO_CHECK(gates::allowed_upload("data.CSV", "TEXT/CSV"));`
4. **Verify.** `cmake --build build --config Release` then
   `.\build\Release\demo10.exe`. If your prediction in step 1 was wrong, think about
   *which* of the two allowlists your case actually exercises — the check fails on the
   first `contains` that misses, and the error message names the gate.

## 10.16 Run it yourself

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure   # the CTest target
.\build\Release\demo10.exe                              # the demo
```

The demo prints one line per scenario S1–S14 — including
`S3: arithmetic: count * 8 wraps to 0 unchecked; the division test rejects it`,
`S11: race: check-then-set lets both threads through; test-and-set admits exactly one`
(1000 trials), and `S14: secrets: token fails closed until the environment provides
one; defaults deny` — and finishes with `demo10: all in-demo checks passed`, exiting 0.
Every claim is checked with `DEMO_CHECK` — a real runtime check, not `assert`, so it
survives Release builds (which define `NDEBUG` and compile `assert` out); a failing
check prints the condition and exits 1. `ctest` prints `test10: OK (all checks passed)`
when the same behavior holds under the test harness.

## 10.17 ❓ Interview

**Q: What is the CWE Top 25, and why do memory-safety weaknesses dominate it for C++?**
→ *MITRE's annual ranking of the most common and impactful software weaknesses, scored
by a normalized mix of CVE frequency and CVSS severity. For C/C++ codebases the top of
the list is dominated by memory errors — out-of-bounds write/read, use-after-free, NULL
deref — because those are the weaknesses the language permits by design; the fix is
never "be careful", it is ownership, bounds, and checked arithmetic (§10.1–§10.4).*

**Q: Why is `idx + len > size` the wrong bounds check?** → *The addition itself can
overflow, wrapping a huge range into a small "valid" one — CWE-190 riding inside
CWE-787. The overflow-safe form checks `idx > size` first, then `len > size - idx`, so
no attacker-controlled addition ever happens (§10.1, §10.3).*

**Q: A caller holds a pointer into a cache that later erases the entry. What is the bug
called, and what is the structural fix?** → *Use after free (CWE-416). Checking the
pointer cannot help — a dangling pointer looks valid. The fix is ownership: hand out
`shared_ptr` (or an index/handle into a stable container), so lifetime follows
references instead of the container (§10.2).*

**Q: What is TOCTOU, and why does a mutex-free `atomic::exchange` fix it?** → *Time-of-
check to time-of-use: state changes between the check and the act, so the act operates
on something the check never saw. `exchange(true)` merges check and claim into one
atomic read-modify-write — there is no window left to exploit, and exactly one caller
wins (§10.11).*

**Q: How does SQL injection work, and why does parameter binding stop it when escaping
quotes only mitigates it?** → *Concatenation lets user data become SQL syntax, changing
the query's meaning. Binding sends statement and parameters on separate channels, so
parameters are never parsed — data can never become syntax. Escaping fights the target
grammar character by character; binding removes the grammar from the equation (§10.9).*

**Q: Why fail closed on a missing secret, and why deny by default?** → *Fail-open turns
a misconfigured deploy into a silent security downgrade that nothing logs; fail-closed
turns it into a loud startup failure. The same reasoning makes permissions default to
owner-only: safety that depends on someone remembering to tighten it is not a default,
it is a trap (§10.14).*

---

## Where the code lives

| File | What it shows |
|---|---|
| `include/security/security.hpp` | The whole library, header-only: the §10.1 `bounds::BoundedWriter` (overflow-safe comparison), §10.2 `lifetime` raw-vs-shared caches with a live counter, §10.3 `arithmetic` division-checked size math with `static_assert` proofs, §10.4 `pointers::Registry` (nullptr vs optional), §10.5 `validation::parse_bounded_int` (from_chars + whole-input + range), §10.6 `commands` allowlist + argv plan, §10.7 `paths::safe_join` (lexical normalization), §10.8 `html` escaping + scheme gate, §10.9 `sql` concatenated vs parameterized, §10.10 `wire::Decoder` closed registry, §10.11 `race::Claim` (check-then-set vs exchange), §10.12 `access::authorize` decision table, §10.13 `gates` upload/SSRF/CSRF with constexpr proofs, §10.14 `secrets` fail-closed token + deny-by-default permissions. |
| `main.cpp` | `demo10` — scenarios S1–S14, one per weakness family; always-active `DEMO_CHECK`s (not `assert`) so failures survive Release builds; attacks simulated — inert payloads, in-process mocks, nothing executed. |
| `tests/test10.cpp` | The CTest target — re-checks every claim at runtime (plus the edges the demo skips: boundary counts, `SIZE_MAX` indices, case-insensitive gates, 1000 race trials); prints `test10: OK (all checks passed)` or lists failures and exits non-zero. |
| `CMakeLists.txt` | Builds `demo10` + `test10` with `/std:c++latest /W4 /EHsc /permissive-` under MSVC and registers `test10` with CTest. |

