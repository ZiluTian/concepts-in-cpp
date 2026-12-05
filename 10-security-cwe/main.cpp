// demo10 — Security through the CWE Top 25 lens: one scenario (S1..S14) per
// weakness group in include/security/security.hpp.
//
// Every claim is checked with DEMO_CHECK — a real runtime check, NOT assert,
// so it survives Release builds (which define NDEBUG and compile assert out).
// A failing check prints the condition and exits 1.
//
// Safety rule: attacks are simulated. Payloads are inert strings aimed at
// in-process mocks — nothing here executes a shell command, opens a network
// connection, or writes outside its own containers.
#include "security/security.hpp"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace sec;

namespace {
[[noreturn]] void check_failed(const char* c) {
    std::fprintf(stderr, "DEMO CHECK FAILED: %s\n", c);
    std::exit(1);
}
#define DEMO_CHECK(cond) do { if (!(cond)) check_failed(#cond); } while (0)
} // namespace

int main() {
    // --- S1: buffer bounds — CWE-787 / CWE-119 / CWE-125 ------------------
    {
        std::printf("S1: bounds: the attack range ends at 14 in an 8-byte buffer; the safe writer rejects it\n");
        // The vulnerable pattern would write dst[6 .. 14) — compute the range
        // it intends and prove it leaves the buffer. (No UB executed.)
        DEMO_CHECK(bounds::write_end(6, 8) == 14);
        DEMO_CHECK(bounds::write_end(6, 8) > bounds::BoundedWriter::capacity);

        bounds::BoundedWriter w;
        DEMO_CHECK(!w.write(6, "0123456789"));   // range does not fit -> rejected
        DEMO_CHECK(!w.write(7, "xy"));           // 2 bytes > 1 byte left -> rejected
        DEMO_CHECK(w.write(2, "abc"));           // fits -> accepted
        DEMO_CHECK(w.write(8, ""));              // empty write at the edge -> accepted
        DEMO_CHECK(w.buf[2] == 'a' && w.buf[3] == 'b' && w.buf[4] == 'c');
        DEMO_CHECK(w.buf[0] == '\0' && w.buf[7] == '\0'); // untouched bytes stay put
    }

    // --- S2: use after free — CWE-416 -------------------------------------
    {
        std::printf("S2: lifetime: raw cache leaves a dangling pointer (live 1 -> 0); shared ownership keeps it alive\n");
        lifetime::Session::live = 0;
        {
            lifetime::RawSessionCache raw;
            lifetime::Session* p = raw.get("a");
            DEMO_CHECK(lifetime::Session::live == 1);
            raw.erase("a");
            // p now dangles — never dereferenced; the counter proves it:
            DEMO_CHECK(lifetime::Session::live == 0);
            (void)p; // the vulnerable caller still HOLDS the pointer
        }
        DEMO_CHECK(lifetime::Session::live == 0);
        {
            lifetime::SafeSessionCache safe;
            std::shared_ptr<lifetime::Session> holder = safe.get("b");
            safe.erase("b"); // cache forgets...
            DEMO_CHECK(holder.use_count() == 1);
            DEMO_CHECK(lifetime::Session::live == 1); // ...but the caller's copy lives on
            holder.reset();
            DEMO_CHECK(lifetime::Session::live == 0); // released exactly when the caller lets go
        }
    }

    // --- S3: integer overflow — CWE-190 -----------------------------------
    {
        std::printf("S3: arithmetic: count * 8 wraps to 0 unchecked; the division test rejects it\n");
        constexpr std::size_t max_count = std::numeric_limits<std::size_t>::max() / 8;
        const std::size_t huge = max_count + 1; // 2^61 on a 64-bit size_t
        // Unchecked: huge * 8 == 2^64 == 0 (mod 2^64) — a tiny "allocation".
        DEMO_CHECK(arithmetic::unchecked_bytes(huge) == 0);
        DEMO_CHECK(arithmetic::unchecked_bytes(huge) < huge);
        std::size_t bytes = 0;
        DEMO_CHECK(!arithmetic::checked_bytes(huge, bytes));          // rejected
        DEMO_CHECK(arithmetic::checked_bytes(1024, bytes));           // fits
        DEMO_CHECK(bytes == 8192);
    }

    // --- S4: NULL pointer dereference — CWE-476 ---------------------------
    {
        std::printf("S4: pointers: find_raw reports missing as nullptr; find_checked makes it a value\n");
        pointers::Registry reg;
        reg.add(1, pointers::Config{42});
        DEMO_CHECK(reg.find_raw(1) != nullptr && reg.find_raw(1)->value == 42);
        DEMO_CHECK(reg.find_raw(404) == nullptr); // the vulnerable caller derefs this
        auto checked = reg.find_checked(404);
        DEMO_CHECK(!checked.has_value());         // the safe caller must branch
        DEMO_CHECK(reg.find_checked(1).value().get().value == 42);
    }

    // --- S5: input validation — CWE-20 ------------------------------------
    {
        std::printf("S5: validation: from_chars + whole-input + range check; '+7', ' 7', '12abc' all rejected\n");
        DEMO_CHECK(validation::parse_bounded_int("42", 0, 100).value() == 42);
        DEMO_CHECK(validation::parse_bounded_int("100", 0, 100).value() == 100); // inclusive edge
        auto neg = validation::parse_bounded_int("-1", 0, 100);
        DEMO_CHECK(!neg.has_value() && neg.error().kind == validation::ParseError::out_of_range);
        auto big = validation::parse_bounded_int("99999999999999999999", 0, 100);
        DEMO_CHECK(!big.has_value() && big.error().kind == validation::ParseError::out_of_range);
        auto junk = validation::parse_bounded_int("12abc", 0, 100);
        DEMO_CHECK(!junk.has_value() && junk.error().kind == validation::ParseError::not_numeric);
        DEMO_CHECK(!validation::parse_bounded_int("", 0, 100).has_value());
        DEMO_CHECK(!validation::parse_bounded_int("+7", 0, 100).has_value());  // from_chars rejects '+'
        DEMO_CHECK(!validation::parse_bounded_int(" 7", 0, 100).has_value());  // leading space
    }

    // --- S6: command injection — CWE-78 / CWE-77 --------------------------
    {
        std::printf("S6: commands: the payload's ';' survives into the vulnerable string; the plan keeps args opaque\n");
        const std::string payload = "report.txt; del /q *";
        // The vulnerable pattern: one string, shell-parsed. We never execute;
        // we prove the metacharacter survives into the command string:
        const std::string vulnerable_cmd = "report " + payload;
        DEMO_CHECK(vulnerable_cmd.find(';') != std::string::npos);
        DEMO_CHECK(commands::contains_shell_metacharacters(payload));
        DEMO_CHECK(!commands::contains_shell_metacharacters("q1-report.pdf"));
        // Mitigation: allowlisted program + arguments as separate elements.
        DEMO_CHECK(commands::allowed_program("report"));
        DEMO_CHECK(!commands::allowed_program("rm"));
        auto planned = commands::plan("report", {payload});
        DEMO_CHECK(planned.has_value());
        DEMO_CHECK(planned->args.size() == 1 && planned->args[0] == payload); // inert data
        DEMO_CHECK(!commands::plan("rm", {"-rf"}).has_value());               // not allowlisted
    }

    // --- S7: path traversal — CWE-22 --------------------------------------
    {
        std::printf("S7: paths: '../' escapes, absolute/drive paths rejected; lexical normalization stays under the base\n");
        DEMO_CHECK(!paths::safe_join("reports", "../../etc/passwd").has_value());
        DEMO_CHECK(!paths::safe_join("reports", "../outside.txt").has_value());
        DEMO_CHECK(!paths::safe_join("reports", "/etc/passwd").has_value());
        DEMO_CHECK(!paths::safe_join("reports", "C:\\win\\system32\\cmd.exe").has_value());
        auto plain = paths::safe_join("reports", "q1/summary.txt");
        DEMO_CHECK(plain.has_value() && *plain == "reports/q1/summary.txt");
        auto dots = paths::safe_join("reports", "q1/../q2/notes.txt");
        DEMO_CHECK(dots.has_value() && *dots == "reports/q2/notes.txt"); // ".." cancels inside
        auto trail = paths::safe_join("reports", "q1/");
        DEMO_CHECK(trail.has_value() && *trail == "reports/q1");         // trailing separator dropped
    }

    // --- S8: cross-site scripting — CWE-79 --------------------------------
    {
        std::printf("S8: html: the <script> payload renders as inert escaped text; javascript: hrefs rejected\n");
        const std::string xss = "<script>alert('xss')</script>";
        const std::string rendered = html::render_comment(xss);
        DEMO_CHECK(rendered.find("<script") == std::string::npos);       // no live markup
        DEMO_CHECK(rendered == "<p>&lt;script&gt;alert(&#39;xss&#39;)&lt;/script&gt;</p>");
        DEMO_CHECK(!html::safe_href("javascript:alert(1)").has_value());
        DEMO_CHECK(!html::safe_href("http://example.com").has_value());  // https only
        DEMO_CHECK(html::safe_href("https://example.com/a?b=1").has_value());
    }

    // --- S9: SQL injection — CWE-89 ---------------------------------------
    {
        std::printf("S9: sql: the concatenated query's predicate becomes always-true; the template never changes\n");
        const std::string sqli = "' OR '1'='1' --";
        const std::string concat = sql::vulnerable_find_user(sqli);
        DEMO_CHECK(concat.find("'1'='1'") != std::string::npos); // payload became a predicate
        const sql::ParameterizedQuery q = sql::find_user(sqli);
        DEMO_CHECK(q.statement == "SELECT * FROM users WHERE name = ?"); // template fixed
        DEMO_CHECK(q.params.size() == 1 && q.params[0] == sqli);         // payload stays data
    }

    // --- S10: deserialization — CWE-502 / CWE-94 ---------------------------
    {
        std::printf("S10: wire: closed registry — unknown tags and malformed payloads rejected before parsing\n");
        const wire::Decoder dec;
        auto counter = dec.decode("counter", "42");
        DEMO_CHECK(counter.has_value());
        DEMO_CHECK(counter.value()->kind() == "counter");
        auto* typed = dynamic_cast<wire::CounterRecord*>(counter.value().get());
        DEMO_CHECK(typed != nullptr && typed->value == 42);
        DEMO_CHECK(!dec.decode("system", "rm -rf /").has_value()); // unknown tag
        DEMO_CHECK(!dec.decode("counter", "not-a-number").has_value()); // malformed payload
        DEMO_CHECK(!dec.decode("counter", "").has_value());              // empty payload
    }

    // --- S11: race condition / TOCTOU — CWE-362 -----------------------------
    {
        std::printf("S11: race: check-then-set lets both threads through; test-and-set admits exactly one\n");
        // Force the vulnerable interleaving deterministically: both "threads"
        // check before either sets — the window is real, no threads needed.
        race::Claim c;
        DEMO_CHECK(c.check());   // thread A passes the check...
        DEMO_CHECK(c.check());   // ...thread B passes too — double booking
        c.set();
        c.set();
        // Mitigation: the check IS the claim. 1000 trials, exactly one winner.
        for (int trial = 0; trial < 1000; ++trial) {
            race::Claim s;
            int winners = 0;
            if (s.safe_claim()) ++winners;
            if (s.safe_claim()) ++winners; // the second attempt always loses
            DEMO_CHECK(winners == 1);
        }
    }

    // --- S12: authorization family — CWE-862/287/306/269/863 ----------------
    {
        std::printf("S12: access: the vulnerable check says yes to everyone; the safe one reports WHY it denies\n");
        const access::Resource db{"alice", {"admin"}, true};
        const access::Principal anon; // not authenticated
        DEMO_CHECK(access::vulnerable_authorize(anon, db)); // the bug: yes to everyone
        auto r = access::authorize(anon, db);
        DEMO_CHECK(!r.has_value() && r.error() == access::DenyReason::anonymous);
        const access::Principal bob{"bob", false, {"user"}};
        r = access::authorize(bob, db);
        DEMO_CHECK(!r.has_value() && r.error() == access::DenyReason::mfa_required);
        const access::Principal carol{"carol", true, {"user"}};
        r = access::authorize(carol, db);
        DEMO_CHECK(!r.has_value() && r.error() == access::DenyReason::missing_role);
        const access::Principal admin{"admin", true, {"admin", "user"}};
        DEMO_CHECK(access::authorize(admin, db).has_value());
        // Ownership: a stranger is denied even on an open resource.
        const access::Resource open{"alice", {}, false};
        const access::Principal dave{"dave", false, {}};
        r = access::authorize(dave, open);
        DEMO_CHECK(!r.has_value() && r.error() == access::DenyReason::not_owner);
        const access::Principal owner{"alice", false, {}};
        DEMO_CHECK(access::authorize(owner, open).has_value());
    }

    // --- S13: upload / SSRF / CSRF gates — CWE-434 / CWE-918 / CWE-352 ------
    {
        std::printf("S13: gates: upload allowlist, https-only + no internal hosts, CSRF token must match\n");
        DEMO_CHECK(gates::allowed_upload("report.pdf", "application/pdf"));
        DEMO_CHECK(!gates::allowed_upload("evil.exe", "application/pdf"));        // extension
        DEMO_CHECK(!gates::allowed_upload("report.pdf", "application/x-msdownload")); // lying MIME
        DEMO_CHECK(gates::allowed_upload("REPORT.PDF", "APPLICATION/PDF"));       // case-insensitive
        DEMO_CHECK(!gates::allowed_upload("archive", "text/plain"));              // no extension
        DEMO_CHECK(!gates::safe_fetch_url("http://example.com/a").has_value());   // scheme
        DEMO_CHECK(!gates::safe_fetch_url("https://169.254.169.254/latest/meta-data/").has_value());
        DEMO_CHECK(!gates::safe_fetch_url("https://localhost/x").has_value());
        DEMO_CHECK(!gates::safe_fetch_url("https://127.0.0.1:8080/admin").has_value());
        DEMO_CHECK(gates::safe_fetch_url("https://example.com/a").has_value());
        DEMO_CHECK(gates::safe_fetch_url("https://example.com:8443/a").has_value()); // port stripped
        DEMO_CHECK(gates::csrf_ok("t0ken", "t0ken"));
        DEMO_CHECK(!gates::csrf_ok("t0ken", "wrong"));
        DEMO_CHECK(!gates::csrf_ok("", "")); // empty is never valid
    }

    // --- S14: credentials & defaults — CWE-798 / CWE-276 --------------------
    {
        std::printf("S14: secrets: token fails closed until the environment provides one; defaults deny\n");
        // CWE-798: the secret ships in the binary — anyone with the binary has it.
        DEMO_CHECK(secrets::vulnerable_pattern.find("hunter2") != std::string_view::npos);
        DEMO_CHECK(!secrets::api_token().has_value()); // fail closed: no env -> no token
#ifdef _WIN32
        _putenv_s("CONCEPTS_DEMO_TOKEN", "rotated-at-runtime");
#else
        setenv("CONCEPTS_DEMO_TOKEN", "rotated-at-runtime", 1);
#endif
        DEMO_CHECK(secrets::api_token().value() == "rotated-at-runtime");
        // CWE-276: the default must deny by default.
        DEMO_CHECK(!secrets::secure_default.grantsEveryone());
        DEMO_CHECK(secrets::insecure_default.grantsEveryone());
    }

    std::printf("demo10: all in-demo checks passed\n");
    return 0;
}
