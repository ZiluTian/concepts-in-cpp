// test10 — CTest target: security through the CWE Top 25 lens.
// Re-checks every claim the demo makes (plus the edges the demo skips), with
// a plain check() counter; prints "test10: OK (all checks passed)" or lists
// failures and exits non-zero.
//
// Safety rule: attacks are simulated — inert payloads against in-process
// mocks only. Nothing here executes a shell command or opens a connection.
#include "security/security.hpp"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace sec;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}
} // namespace

int main() {
    // --- S1: buffer bounds — CWE-787 / CWE-119 / CWE-125 ------------------
    {
        check(bounds::write_end(6, 8) == 14, "vulnerable range end computed unchecked");
        check(bounds::write_end(6, 8) > bounds::BoundedWriter::capacity, "range leaves the buffer");

        bounds::BoundedWriter w;
        check(!w.write(6, "0123456789"), "overlong write rejected");
        check(!w.write(7, "xy"), "write past the last byte rejected");
        check(!w.write(std::numeric_limits<std::size_t>::max(), "x"), "huge index rejected (overflow-safe test)");
        check(w.write(2, "abc"), "in-range write accepted");
        check(w.write(8, ""), "empty write at the edge accepted");
        check(w.buf[2] == 'a' && w.buf[3] == 'b' && w.buf[4] == 'c', "bytes landed at the right offsets");
        check(w.buf[0] == '\0' && w.buf[7] == '\0', "untouched bytes stay put");
    }

    // --- S2: use after free — CWE-416 --------------------------------------
    {
        lifetime::Session::live = 0;
        {
            lifetime::RawSessionCache raw;
            lifetime::Session* p = raw.get("a");
            check(lifetime::Session::live == 1, "raw cache: object alive while cached");
            raw.erase("a");
            check(lifetime::Session::live == 0, "raw cache: erase destroys the object (p dangles)");
            (void)p; // held, never dereferenced
        }
        {
            lifetime::SafeSessionCache safe;
            std::shared_ptr<lifetime::Session> holder = safe.get("b");
            check(safe.get("b") == holder, "safe cache: same object handed out twice");
            check(holder.use_count() == 2, "cache + caller share ownership");
            safe.erase("b");
            check(holder.use_count() == 1, "after erase, only the caller's copy remains");
            check(lifetime::Session::live == 1, "caller's copy keeps the object alive");
            holder.reset();
            check(lifetime::Session::live == 0, "released exactly when the caller lets go");
        }
    }

    // --- S3: integer overflow — CWE-190 ------------------------------------
    {
        constexpr std::size_t unit = sizeof(std::uint64_t);
        constexpr std::size_t max_count = std::numeric_limits<std::size_t>::max() / unit;
        check(arithmetic::bytes_fit(max_count), "boundary count fits");
        check(!arithmetic::bytes_fit(max_count + 1), "boundary+1 rejected");
        check(arithmetic::bytes_fit(1024) && !arithmetic::bytes_fit(std::numeric_limits<std::size_t>::max()),
              "static-assert pair holds at runtime too");

        const std::size_t huge = max_count + 1;
        check(arithmetic::unchecked_bytes(huge) == 0, "unchecked wrap: huge*unit == 0");
        std::size_t bytes = 0;
        check(!arithmetic::checked_bytes(huge, bytes), "checked rejects the wrapping count");
        check(arithmetic::checked_bytes(max_count, bytes), "checked accepts the boundary count");
        check(bytes == std::numeric_limits<std::size_t>::max() - (unit - 1),
              "boundary product is exactly max-(unit-1)");
        check(arithmetic::checked_bytes(1024, bytes) && bytes == 8192, "1024 * 8 == 8192");
    }

    // --- S4: NULL pointer dereference — CWE-476 ----------------------------
    {
        pointers::Registry empty_reg;
        check(empty_reg.find_raw(1) == nullptr, "empty registry: raw lookup is nullptr");
        check(!empty_reg.find_checked(1).has_value(), "empty registry: checked lookup is nullopt");

        pointers::Registry reg;
        reg.add(1, pointers::Config{42});
        check(reg.find_raw(1)->value == 42, "raw lookup finds the config");
        check(reg.find_raw(404) == nullptr, "raw lookup reports missing as nullptr");
        auto checked = reg.find_checked(404);
        check(!checked.has_value(), "checked lookup makes missing a value");
        check(reg.find_checked(1).value().get().value == 42, "checked lookup finds the config");
    }

    // --- S5: input validation — CWE-20 -------------------------------------
    {
        using validation::ParseError;
        check(validation::parse_bounded_int("42", 0, 100).value() == 42, "plain integer parses");
        check(validation::parse_bounded_int("0", 0, 0).value() == 0, "inclusive lower edge");
        check(validation::parse_bounded_int("100", 0, 100).value() == 100, "inclusive upper edge");
        auto neg = validation::parse_bounded_int("-1", 0, 100);
        check(!neg.has_value() && neg.error().kind == ParseError::out_of_range, "below range: out_of_range");
        auto big = validation::parse_bounded_int("99999999999999999999", 0, 100);
        check(!big.has_value() && big.error().kind == ParseError::out_of_range, "beyond int: out_of_range");
        auto junk = validation::parse_bounded_int("12abc", 0, 100);
        check(!junk.has_value() && junk.error().kind == ParseError::not_numeric, "trailing garbage: not_numeric");
        check(!validation::parse_bounded_int("", 0, 100).has_value(), "empty: rejected");
        check(!validation::parse_bounded_int("+7", 0, 100).has_value(), "leading '+': rejected by from_chars");
        check(!validation::parse_bounded_int(" 7", 0, 100).has_value(), "leading space: rejected");
        check(!validation::parse_bounded_int("0x10", 0, 100).has_value(), "hex-looking: rejected");
    }

    // --- S6: command injection — CWE-78 / CWE-77 ---------------------------
    {
        const std::string payload = "report.txt; del /q *";
        const std::string vulnerable_cmd = "report " + payload; // never executed
        check(vulnerable_cmd.find(';') != std::string::npos, "metacharacter survives into the vulnerable string");
        check(commands::contains_shell_metacharacters(payload), "';' detected");
        for (const char* meta : {"|", "&", "$", "`", ">", "<", "\n", "\"", "'", "\\"}) {
            check(commands::contains_shell_metacharacters(meta), "shell metacharacter detected");
        }
        check(!commands::contains_shell_metacharacters("q1-report.pdf"), "plain filename is clean");
        check(commands::allowed_program("report"), "allowlisted program passes");
        check(!commands::allowed_program("rm"), "non-allowlisted program rejected");
        check(!commands::allowed_program("REPORT"), "allowlist is case-sensitive (deliberately strict)");
        auto planned = commands::plan("report", {payload});
        check(planned.has_value() && planned->args.size() == 1 && planned->args[0] == payload,
              "payload travels as one opaque argument");
        check(!commands::plan("rm", {"-rf"}).has_value(), "plan rejects non-allowlisted program");
    }

    // --- S7: path traversal — CWE-22 ---------------------------------------
    {
        check(!paths::safe_join("reports", "../../etc/passwd").has_value(), "double escape rejected");
        check(!paths::safe_join("reports", "../outside.txt").has_value(), "single escape rejected");
        check(!paths::safe_join("reports", "..\\q2\\notes.txt").has_value(), "backslash escape rejected");
        check(!paths::safe_join("reports", "/etc/passwd").has_value(), "absolute path rejected");
        check(!paths::safe_join("reports", "C:\\win\\cmd.exe").has_value(), "drive-qualified path rejected");
        check(!paths::safe_join("reports", "").has_value(), "empty path rejected");
        auto plain = paths::safe_join("reports", "q1/summary.txt");
        check(plain.has_value() && *plain == "reports/q1/summary.txt", "plain join stays under base");
        auto dots = paths::safe_join("reports", "q1/../q2/notes.txt");
        check(dots.has_value() && *dots == "reports/q2/notes.txt", "interior '..' cancels");
        auto trail = paths::safe_join("reports", "q1/");
        check(trail.has_value() && *trail == "reports/q1", "trailing separator dropped");
        auto self = paths::safe_join("reports", ".");
        check(self.has_value() && *self == "reports", "'.' alone is the base");
    }

    // --- S8: cross-site scripting — CWE-79 ----------------------------------
    {
        const std::string xss = "<script>alert('xss')</script>";
        const std::string rendered = html::render_comment(xss);
        check(rendered.find("<script") == std::string::npos, "no live markup survives");
        check(rendered == "<p>&lt;script&gt;alert(&#39;xss&#39;)&lt;/script&gt;</p>", "exact escaped rendering");
        check(html::escape("&") == "&amp;", "ampersand escaped (double-escape safe)");
        check(html::escape("onmouseover=\"x\"") == "onmouseover=&quot;x&quot;", "attribute context escaped");
        check(!html::safe_href("javascript:alert(1)").has_value(), "javascript: rejected");
        check(!html::safe_href("http://example.com").has_value(), "http rejected");
        check(html::safe_href("https://example.com/a?b=1").has_value(), "https accepted");
    }

    // --- S9: SQL injection — CWE-89 ----------------------------------------
    {
        const std::string sqli = "' OR '1'='1' --";
        const std::string concat = sql::vulnerable_find_user(sqli); // never executed
        check(concat.find("'1'='1'") != std::string::npos, "payload became a predicate");
        check(concat.find("--") != std::string::npos, "comment token survived");
        const sql::ParameterizedQuery q = sql::find_user(sqli);
        check(q.statement == "SELECT * FROM users WHERE name = ?", "template is fixed");
        check(q.params.size() == 1 && q.params[0] == sqli, "payload stays in params");
    }

    // --- S10: deserialization — CWE-502 / CWE-94 ----------------------------
    {
        const wire::Decoder dec;
        auto counter = dec.decode("counter", "42");
        check(counter.has_value(), "registered tag decodes");
        check(counter.value()->kind() == "counter", "kind round-trips");
        auto* typed = dynamic_cast<wire::CounterRecord*>(counter.value().get());
        check(typed != nullptr && typed->value == 42, "payload parsed as data");
        auto neg = dec.decode("counter", "-5");
        check(neg.has_value() && dynamic_cast<wire::CounterRecord*>(neg.value().get())->value == -5,
              "negative payload parses as data");
        check(!dec.decode("system", "rm -rf /").has_value(), "unknown tag rejected");
        check(!dec.decode("counter", "not-a-number").has_value(), "malformed payload rejected");
        check(!dec.decode("counter", "4 2").has_value(), "trailing payload rejected");
        check(!dec.decode("counter", "").has_value(), "empty payload rejected");
    }

    // --- S11: race condition / TOCTOU — CWE-362 -----------------------------
    {
        race::Claim c;
        check(c.check(), "fresh claim passes the check");
        check(c.check(), "second caller also passes — the window is real");
        c.set();
        c.set(); // vulnerable pattern: both proceed (double booking)

        for (int trial = 0; trial < 1000; ++trial) {
            race::Claim s;
            int winners = 0;
            if (s.safe_claim()) ++winners;
            if (s.safe_claim()) ++winners;
            if (winners != 1) { check(false, "safe_claim admits exactly one winner"); break; }
        }
        check(true, "1000 race trials: exactly one winner each (no double booking)");
    }

    // --- S12: authorization family — CWE-862/287/306/269/863 ----------------
    {
        using access::DenyReason;
        const access::Resource db{"alice", {"admin"}, true};
        const access::Principal anon;
        check(access::vulnerable_authorize(anon, db), "vulnerable check: yes to everyone");
        auto r = access::authorize(anon, db);
        check(!r.has_value() && r.error() == DenyReason::anonymous, "anonymous denied");
        const access::Principal bob{"bob", false, {"user"}};
        r = access::authorize(bob, db);
        check(!r.has_value() && r.error() == DenyReason::mfa_required, "MFA required: denied");
        const access::Principal carol{"carol", true, {"user"}};
        r = access::authorize(carol, db);
        check(!r.has_value() && r.error() == DenyReason::missing_role, "missing role: denied");
        const access::Principal admin{"admin", true, {"admin", "user"}};
        check(access::authorize(admin, db).has_value(), "owner with role and MFA: allowed");
        const access::Resource open{"alice", {}, false};
        const access::Principal dave{"dave", false, {}};
        r = access::authorize(dave, open);
        check(!r.has_value() && r.error() == DenyReason::not_owner, "stranger denied on open resource");
        const access::Principal owner{"alice", false, {}};
        check(access::authorize(owner, open).has_value(), "owner allowed on open resource");
    }

    // --- S13: upload / SSRF / CSRF gates — CWE-434 / CWE-918 / CWE-352 ------
    {
        check(gates::to_lower("REPORT.PDF") == "report.pdf", "to_lower works");
        check(gates::allowed_upload("report.pdf", "application/pdf"), "allowed pair passes");
        check(gates::allowed_upload("REPORT.PDF", "APPLICATION/PDF"), "case-insensitive allowlist");
        check(!gates::allowed_upload("evil.exe", "application/pdf"), "bad extension rejected");
        check(!gates::allowed_upload("report.pdf", "application/x-msdownload"), "lying MIME rejected");
        check(!gates::allowed_upload("archive", "text/plain"), "no extension rejected");
        check(!gates::allowed_upload("report.", "text/plain"), "trailing dot rejected");
        check(!gates::safe_fetch_url("http://example.com/a").has_value(), "non-https rejected");
        check(!gates::safe_fetch_url("https://169.254.169.254/latest/meta-data/").has_value(),
              "metadata address rejected");
        check(!gates::safe_fetch_url("https://localhost/x").has_value(), "localhost rejected");
        check(!gates::safe_fetch_url("https://127.0.0.1:8080/admin").has_value(), "loopback rejected");
        check(!gates::safe_fetch_url("https://192.168.0.1/").has_value(), "private range rejected");
        check(!gates::safe_fetch_url("https://").has_value(), "empty host rejected");
        check(gates::safe_fetch_url("https://example.com/a").has_value(), "public https accepted");
        check(gates::safe_fetch_url("https://example.com:8443/a").has_value(), "port stripped from host");
        check(gates::csrf_ok("t0ken", "t0ken"), "matching token passes");
        check(!gates::csrf_ok("t0ken", "wrong"), "mismatched token rejected");
        check(!gates::csrf_ok("", ""), "empty token never valid");
    }

    // --- S14: credentials & defaults — CWE-798 / CWE-276 --------------------
    {
        check(secrets::vulnerable_pattern.find("hunter2") != std::string_view::npos,
              "vulnerable pattern: secret lives in the binary");
        check(!secrets::api_token().has_value(), "no env token: fail closed");
#ifdef _WIN32
        _putenv_s("CONCEPTS_DEMO_TOKEN", "rotated-at-runtime");
#else
        setenv("CONCEPTS_DEMO_TOKEN", "rotated-at-runtime", 1);
#endif
        check(secrets::api_token().value() == "rotated-at-runtime", "env token read at runtime");
        check(!secrets::secure_default.grantsEveryone(), "secure default denies");
        check(secrets::insecure_default.grantsEveryone(), "insecure default grants (the bug)");
    }

    if (failures != 0) {
        std::printf("test10: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("test10: OK (all checks passed)\n");
    return 0;
}
