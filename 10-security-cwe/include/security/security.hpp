// security.hpp — chapter 10: security through the lens of the CWE Top 25.
//
// The 2023 CWE Top 25 (https://cwe.mitre.org/top25/archive/2023/2023_top25_list.html)
// ranks the most common and most impactful software weaknesses. This chapter
// takes the entries that a dependency-free C++ program can actually express and
// turns each into one pattern pair: the VULNERABLE shape (described, and where
// it is safe to do so, computed — never executed as an exploit) and the
// MODERN-C++ mitigation, with every claim proven by a runtime check.
//
// Safety rule for this chapter: attacks are simulated. Payloads are inert
// strings aimed at in-process mocks. Nothing here executes a shell command,
// opens a network connection, or writes outside its own containers. The point
// is to recognize the shapes — the reader's own system is the real target.
//
// Scenario map (demo10 runs one section per group):
//   S1  bounds::     CWE-787 / CWE-119 / CWE-125  (ranks 1, 17, 7)
//   S2  lifetime::   CWE-416                      (rank 4)
//   S3  arithmetic:: CWE-190                      (rank 14)
//   S4  pointers::   CWE-476                      (rank 12)
//   S5  validation:: CWE-20                       (rank 6)
//   S6  commands::   CWE-78 / CWE-77              (ranks 5, 16)
//   S7  paths::      CWE-22                       (rank 8)
//   S8  html::       CWE-79                       (rank 2)
//   S9  sql::        CWE-89                       (rank 3)
//   S10 wire::       CWE-502 / CWE-94             (ranks 15, 23)
//   S11 race::       CWE-362                      (rank 21)
//   S12 access::     CWE-862/287/306/269/863      (ranks 11, 13, 20, 22, 24)
//   S13 gates::      CWE-434 / CWE-918 / CWE-352  (ranks 10, 19, 9)
//   S14 secrets::    CWE-798 / CWE-276            (ranks 18, 25)
#include <array>
#include <atomic>
#include <charconv>
#include <cstddef>
#include <cstdlib>
#include <cstdint>
#include <cctype>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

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
