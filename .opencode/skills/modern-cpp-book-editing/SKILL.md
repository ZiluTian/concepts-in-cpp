---
name: Modern C++ Book Editing
description: Design and revise the concepts-in-cpp book, from the primer's C++ mind map to self-checking chapters and the GitHub Pages reading experience. Teach the mental model first, then explain concrete behavior with runnable examples and inline checks.
---

## When to use

Use this when editing a chapter, the primer or dictionary, or how the book is presented
on the `docs/` site pages. The failure mode to avoid is a reference sheet: a list of terms
that makes the reader reverse-engineer the lesson from `main.cpp`.

## Design the reading path before writing the details

- **Open the primer with the language, not a running example.** Start with the C++
  abstract machine, observable behavior, the as-if rule, and where undefined behavior
  fits. Give readers a visual mind map: language and translation; objects and
  lifetimes; standard library; execution and composition. Make the branches lead to
  the relevant lessons. Keep the diagram and its terminology aligned in Markdown and
  on the site.
- **Make technical depth optional in the overview.** Keep the visible opening to
  a short explanation and the mind map. In the expandable background, explain what
  static typing and type deduction do, what runtime dispatch or a checked cast can discover, how classes and
  object lifetimes work, and why RAII and reference counting differ from tracing
  garbage collection. Trace preprocessing → translation unit → compilation → linking →
  loading and `main`. Distinguish language guarantees from implementation choices
  such as stack placement, virtual tables, ABIs, and compiler feature support.
- **Give each reading surface a job.** The overview connects the ideas; a primer card
  teaches one decision with a small problem, a runnable example, and a prediction
  check; the dictionary answers what a name or signature means; a chapter applies the
  ideas to a project. Keep runnable examples inside the lessons and keep interview
  follow-ups available after the main explanation.
- **Use two independent flashcard decks on the site.** The primer and dictionary each
  show one numbered card. Keep the numbered picker with titles above the deck, and
  put Previous and Next in a sticky footer beside the active card, so a reader can
  advance without scrolling back up. Advancing should reveal the start of the
  new card while keeping keyboard focus on the button. A layout-only change preserves
  the text, examples, numbering order, and follow-ups. The Markdown still works as
  a continuous document.
- **Decks live on the page grid, not in a floating column.** Deck controls, cards, and
  the sticky navigation span the full content width, like the section headings and
  every other surface. Readable width belongs on prose lines (left-aligned `ch`
  caps), never on panels: a fixed-width column centered inside a full-width wrap
  drifts from both edges, and the gap grows as the viewport widens.
- **The interview rehearsal is a flip-card deck.** One question per card: the front
  carries the question and the review links, the back a concise answer. Clicking the
  card or its button flips it; links inside a card must not flip it; navigating away
  and back resets the flip. Mirror every answer in the Markdown primer so both
  surfaces carry the same content.

## The shape of a good chapter (mirror `01-concepts-geometry/README.md`)

1. **One-sentence thesis** in a blockquote right under the H1, plus a "how to read this
   chapter" line telling the reader each section is bite-sized with an inline Check.
2. **Bite-sized sections**, one idea each (`## 1.1`, `## 1.2`, …). Each section is:
   - **Explain** the concept in 2–4 sentences of plain English — *why it exists* and
     *what changes*, not a restatement of the signature.
   - **Show the smallest complete example that proves the point.** Use the real
     chapter code where it fits, and annotate the important lines with `// <-`.
     A standalone teaching probe is useful when it isolates a language rule better
     than the production function would.
   - **End with a `**Check:**` question and the answer inline** in the same paragraph
     style: `**Check:** why …? → *the answer, one or two sentences.*` This is the
     comprehension test; the reader answers in their head before moving on.
3. **A "Run it yourself" section** with the exact `cmake` / `ctest` / demo commands and
   one sentence on what output to expect.
4. **An `❓ Interview` section**: 4–6 bold Q/A pairs, the questions an interviewer
   actually asks, each answered in one or two sentences with a cross-reference to the
   section that proves it.
5. **A "Where the code lives" table** mapping each file to what it demonstrates — so
   the reader goes to the source *after* understanding, not before.

## Rules of thumb

- **Step by step, never dense.** Explanations are numbered walkthroughs (an `<ol>` of
  3–6 steps), each step one concrete sentence. State *what each sentence refers to*:
  an expression, a variable, an object, or a type — e.g. "the name `x` is an lvalue
  expression", not "lvalues have identity". Never leave the reader guessing whether a
  comment describes the lhs, the rhs, or the whole expression.
- **Decompose every non-obvious syntax at first use.** If a snippet or prose line
  contains a syntactic element a motivated beginner would stall on — declarators
  (e.g. `const char (&s)[N]` = *reference to an array of N const char*, parens forced
  so the size survives decay), template parameter lists (which parameter is deduced vs
  fixed by the class), lambda capture lists, `requires`/concept clauses, `&&`-qualified
  members, memory-order arguments, CAS argument lists — the prose must say, in 2–5
  numbered steps, what it is, what each part refers to, and why it is written that way.
  Never assume declarator-precedence or deduction rules are known. If the same
  construct is already walked through elsewhere in the same chapter, a cross-reference
  is enough; do not repeat the walkthrough.
- **Define every name at first use.** Every `std::` type, function, variable template,
  cast, or language keyword a snippet or sentence names gets a one-sentence definition
  plus its signature at first use — `reinterpret_cast`, `std::bit_cast`,
  `std::exchange`, `std::in_place`, `std::move_if_noexcept`, `std::unexpected`, … —
  never a name-drop. Chapters define their own first-use terms and cross-reference the
  site primer's dictionary; the primer must define every important std entity it shows.
- **Probe the toolchain; teach the quirks.** Subtle claims — deduction outcomes,
  container growth factors, struct layout, move/copy counts — are verified by compiling
  probes on the book's toolchain, and the book quotes *measured* values, not folklore
  (MSVC's `vector` grows ~1.5×, not 2×: pin counts with `reserve()` so demos are
  deterministic). When the toolchain deviates from the standard's assumptions — MSVC
  ignores standard `[[no_unique_address]]`, iterator-debugging adds a per-container
  allocation — teach the deviation explicitly as a Check instead of papering over it.
- **Keep syntax-gap audits surgical.** If the code and explanation are correct, add
  missing prose without rewriting them. Replace misleading text or broken examples
  when correctness is the issue, then verify the replacement.

- **Problem first, always.** Open each section with the concrete problem — what
  breaks, what error you'd get, what you can't express — *before* the construct that
  fixes it (MiniShield-book pattern: "state the concrete problem first: what would
  break, why this step matters"). A construct without a problem is a label, not a lesson.
- **Mental model before API.** Give a tiny value trace, diagram, or 3-line sketch
  before the full signature. Trace real numbers through the code where possible
  (e.g. the exact tick values in the geometry engine, the exact index arithmetic in
  the SPSC queue).
- **Explain, don't just label.** A glossary term or a table row is not teaching. Every
  term on the site's flashcard must appear in prose somewhere in the chapter.
- **One variable at a time.** When comparing two constructs (SFINAE vs concepts,
  `if constexpr` vs plain `if`, partial-ordering overloads), change exactly one thing
  and name what outcome flips.
- **Keep provenance visible.** Use chapter declarations verbatim when presenting
  library code. If you are writing a separate teaching probe, define its functions
  and types in the snippet. `auto p = make();` is incomplete teaching until the reader
  can see where `make` comes from, what it returns, and what type `auto` deduces.
- **Check questions test reasoning, not recall.** "Why does `distance` need
  `same_as<A,B>`?" beats "what does `distance` return?". The answer must be inline so
  the reader can self-grade immediately.
- **A small task per chapter.** End the lesson body with one tiny hands-on task with
  an explicit insertion point ("add a `Pentagon` to `Scene` — what must change?") and
  the command that verifies it. The learner owns the code.
- **Track one concrete example through the chapter** where possible (here: the same
  `Vec2` / geometry engine from §1.1 to §1.9), so abstractions accumulate instead of
  resetting.
- **Preserve the interview voice.** The reader is prepping for C++ interviews; say so,
  and make the ❓ section the payoff.
- **Verify before committing.** Build and run: `cmake --build build --config Release`,
  `ctest --test-dir build -C Release`, and the demo exe. A README that claims a `static_assert`
  or a demo output must match what the code actually does — run it, don't assume.

## Turn questions and outside sources into lessons

- **Teach the decision the reader is trying to make.** When two facilities seem
  interchangeable, say what is shared, where their guarantees differ, and when to
  choose each. For example, both raw and weak pointers can observe; a raw borrow
  depends on an external lifetime guarantee, while `weak_ptr::lock()` attempts to
  acquire a shared owner before access. Explain the distinction where the term first
  appears, then demonstrate it in the relevant card or chapter.
- **Credit and adapt outside material.** Read the source, link to the author at the
  relevant section, and teach the idea with an original example suited to the book.
  For a broad reference such as Wikipedia, extract the concepts that orient a reader
  and group them by the mind map; leave history out of the primer. Keep proposed
  features, design goals, and author opinions distinct from current guarantees.
- **Show what each check actually establishes.** A concept can accept a comparator's
  signature without proving its ordering laws. A bounds check can establish that an
  index is valid without establishing that the caller may read the record. For
  security, distinguish language safety (type, bounds, initialization, and lifetime)
  from application controls such as authorization. Explain what tests and sanitizers
  can detect without implying that a passing run proves safety.

## Keep the repository and site in sync

- **Use the chapter README for full lessons.** The site fetches it on demand when a
  reader opens a chapter. Preserve existing section numbers and anchors; put new
  material under a related section or give it a descriptive heading. If the primer
  points to the lesson, verify the link on the actual reading surface.
- **Mirror primer and dictionary changes deliberately.** Their flashcards are inlined
  in `docs/primer.html` and `docs/dictionary.html`, so changing the Markdown alone does
  not update the site.
  Compare examples and checks across both surfaces, including the browser's rendered
  text. For a site change, try Previous and Next from midway down a long card,
  direct number selection, and mind-map links on desktop and a narrow viewport.
  Code may scroll inside its block; the page itself should stay within the viewport.
- **Make runnable examples observable.** Seed the editor from the displayed snippet
  and give the program output the reader can connect to the explanation. Send code
  to the compiler service only when the reader clicks Run. Test the original,
  an edited run, compiler errors, and reset.
- **Publish by default.** Unless the user requests a dry run, commit and push the
  requested book edits. If they affect the site, verify the Pages deployment and
  check that the new text or behavior is live before reporting publication.
- **The site is four pages sharing two assets.** `index.html` (front: hero, stats,
  big picture, demo terminal, field notes, rehearsal deck), `primer.html` (deck +
  runnable Godbolt runner), `dictionary.html` (deck), and `chapters.html` (chapter
  cards + in-depth articles). Every page loads `docs/style.css` and `docs/site.js`;
  all DOM lookups in `site.js` are guarded, so add a feature by checking its element
  id, never by assuming the element exists. Cross-page links are page hrefs
  (`chapters.html#chapter-09`), not bare fragments.
- **Adding a chapter touches six places.** The chapter directory (`CMakeLists.txt`,
  `include/<ns>/<lib>.hpp`, `main.cpp`, `tests/testNN.cpp`, `README.md`), the root
  `CMakeLists.txt` (`add_subdirectory`), the root `README.md` (study-path row and the
  chapter counts), and the site (`CHAPTERS` array in `docs/site.js`, plus the counts
  and meta descriptions in `docs/index.html` and `docs/chapters.html`). The site fetches
  each chapter README from raw.githubusercontent.com when a chapter is opened, so a
  pushed README plus a `CHAPTERS` entry is what makes the chapter appear — but the
  counts ("ten chapters", the CTest total) live in prose and meta tags and must be
  updated by hand. Build and `ctest` the WHOLE book from the root before pushing, so
  the new chapter is proven in the same harness as the rest.

## Syntax-gap families (audit checklist)

When auditing a chapter (or writing one from scratch), sweep these families — they are
where every gap found so far lived:

1. **Declarators** — reference-to-array (`const char (&s)[N]`, `int (&out)[4]`),
   pointer-to-function as a deleter (`decltype(&std::fclose)`), `auto`/`decltype(auto)`.
2. **Template parameter lists** — which parameter is deduced vs fixed by the class;
   non-type parameters (`template<int V>`, `template<policy P>`); unnamed defaulted
   switches (`class = std::enable_if_t<…>` = SFINAE); the explicit-specialization
   marker `template<>`.
3. **Lambda capture lists** — `[]`, `[&]`, `[this]`, mixed `[this, &st]`, init-capture;
   say *why* a by-ref capture is safe or unsafe at that point (join before scope end?).
4. **Ref-qualified / special operators** — `operator co_await() &&`, `operator<=>`
   returning `auto` (name the deduced ordering type).
5. **Requirement syntax** — requires-parameter list (body never runs), simple
   `{ e }` vs compound `{ e } -> concept`, trailing `requires A && B` clauses.
6. **Call shapes that look like declarations** — pipe-position CPOs
   (`ranges::to<std::vector>()` needs the empty `()`), `views::filter(pred)` as a *call*
   building an adaptor, `std::hash<int>{}(x)` functor temporary + immediate call.
7. **Structured bindings** — `const auto [ptr, ec] = std::from_chars(...)`: one returned
   struct split into two names.
8. **Atomic/sync argument shapes** — `store(v, order)`; `exchange` returns the *replaced*
   value; CAS's four arguments (snapshot-and-reload, desired, success order, failure
   order); variadic `std::scoped_lock`; `cv.wait(lock, pred)`.
9. **Overloaded keywords** — `inline` (ODR relaxation, not a hint), `static` (its four
   meanings), `explicit`, `mutable`, `volatile`, `noexcept` as a promise, `::` global
   scope prefix.
10. **Literal/format syntax** — format specs (`"{:>8}"`), bit masks (`t & (N - 1)`),
    `inline constexpr` header-defined constants.
11. **Dependency & provenance** — a user-defined function/type used in a snippet
    without a declaration or a provenance statement (`parse` in ch04 §4.1 was the
    caught example); missing `#include`s; an excerpt that cannot compile standalone.
    Every snippet gets the executable-or-preamble treatment above.

## Failure modes observed (do not repeat)

When feedback exposes a recurring problem, record **why it happened** and **how to
prevent it** here. Update the existing entry if it already covers the same cause.

1. **Verbatim became the goal instead of the means.** "Copy real code" produced
   fragments that were true to the source but insufficient for the reader:
   `parse(...)` appeared in a snippet with no declaration, no includes, and no
   provenance, so the reader could not tell whether it was standard, chapter-defined,
   or from an earlier chapter. Fidelity to source is necessary; *sufficiency for the
   reader* is the bar.
2. **The reader was imagined with the repo open.** The site renders each README alone —
   no headers, no include path, no `main.cpp` next to it. A snippet that only makes
   sense beside the library is broken on the primary reading surface.
3. **Verification measured the wrong thing.** "Snippets verbatim-verified" and
   "chapter builds clean" prove the *library* compiles; nothing extracted the snippets
   and compiled *them*. The checks measured fidelity, never executability.
4. **Audit families missed semantic dependencies.** The syntax-gap sweep covered
   declarators and template-parameter lists — syntactic gaps — but not provenance
   (where does this name come from, and can I compile this?). Both families must be
   swept on every pass.
5. **A worked example took the place of the primer overview.** It traced one
   program but didn't give readers a map of the language. Start with the abstract
   machine and show how typing, objects, storage, the library, and translation relate.
   A map with labels alone is too thin: give each branch a short explanation of the
   mechanisms it covers, including compile-time vs. runtime decisions and how a
   program is built and run. Introduce examples after readers know which question
   each example answers.
6. **An escaped cast rendered as `static_cast&lt;T&gt;(v)`.** The Markdown-to-HTML
   conversion escaped the text, then escaped it again while processing inline code
   nested in bold or italic. Escape raw text once at the HTML boundary. Verify
   `textContent` in the actual browser card: it should be `static_cast<T>(v)`,
   including when nested in formatting. Check nearby cards for the same bug.
7. **Navigation worked but was out of reach while reading.** Previous and Next were
   tested at the picker above the card, so the test missed the long-card reading
   path. Put the buttons beside the active content and test from below the picker:
   advance, confirm the next card begins in view, and check that the navigation
   stays reachable while reading on mobile as well as desktop.
8. **A definition left the choice unexplained.** Saying that `weak_ptr` observes
   without owning also describes a raw borrow, so the reader still couldn't choose.
   Explain whose responsibility it is to keep the object alive and what happens if
   that guarantee cannot be made. Use that same comparison pattern for other
   look-alike facilities.
9. **A previous dry run became an unnecessary publication gate.** A request for a
   preview applied to that task. The normal workflow is to commit and push unless
   the user requests a dry run for the current change.
10. **The landing page repeated the chapter order and build commands.** Study Path
    and Quick Start duplicated the chapter index and the README's build instructions.
    Give each section a distinct reader task; keep the chapter list on the site and
    build commands in the root README and each chapter's run instructions.
11. **Adding depth made the primer opening too long.** Every background topic was
    expanded inline before the reader reached a card. Keep the map on the first pass
    and put additional detail in an expandable section so readers can decide when to
    read it.
12. **Interview rehearsal revolved around one question.** The standards prompt was
    useful, but it didn't exercise the rest of the primer. Use the interview guide's
    quick-reference section to select varied C++ questions, group them by topic, and
    point readers to the relevant chapters. Omit industry-specific questions and
    framing.
13. **The runnable example module only reached the first card.** The runner was
    embedded in one card and seeded once at load, so every other card's example was
    unreachable on the reading surface. Keep one persistent module instance, re-seed
    it whenever the active card changes, and compile every card's snippet against the
    runner's toolchain and standard before exposing it.
14. **Public prose named the source guide.** The rehearsal credited the interview
    guide by name on the site and in the primer; the reader wants the questions
    without the source's branding. When material is adapted for a domain-neutral
    publication, also drop the source's name from public prose. Keep provenance notes
    in private files such as this skill.
15. **A warning read as a compile failure.** The casts card ran `dynamic_cast`
    directly on an object whose dynamic type the compiler already knew was `Base`,
    so GCC warned "can never succeed"; the runner's output stripper only removed SGR
    color codes, so raw `[K` erase sequences also leaked into the panel. Two causes,
    two rules: route a checked cast through a function whose parameter has an
    unknown dynamic type, and verify every snippet produces zero diagnostics — not
    just exit code 0. Strip every CSI escape sequence from runner output, not only
    color codes.
16. **MSVC-only diagnostics surfaced late in a new chapter.** The security chapter's
    first `/W4` build hit three: `std::getenv` (C4996, deprecated on MSVC), a mutable
    `Config*` returned from a `const` member (`&it->second` is `const Config*` —
    C2440 "conversion loses qualifiers"), and `unordered_map<std::string,…>::find`
    called with a `string_view` (no transparent lookup — C2663). Cause: these are
    MSVC-specific diagnostics; a GCC/Clang-only probe never shows them, so they appear
    at the first MSVC build of new code. Prevention: for new library code, read the
    environment through `_dupenv_s`/`_putenv_s` under `#ifdef _WIN32`, never hand out
    a mutable pointer from a `const` method, and build a `std::string` key (or use a
    transparent-hash container) for `string_view` lookups. "Zero diagnostics on MSVC
    `/W4`" is part of the first build, not a later cleanup.
17. **A security demo must be safe to run anywhere.** When teaching attack classes
    (the CWE Top 25 chapter), the vulnerable shapes are computed and inspected, never
    executed: no shell commands, no network, no filesystem writes outside the process,
    no dereferencing of dangling pointers, no UB invoked. Prove the properties instead:
    a live-object counter for the dangling pointer, deterministic forced interleaving
    for the race window, arithmetic for the overflow. Cause: a chapter that
    "demonstrates" an exploit is itself a hazard and breaks the book's run-it-yourself
    promise on any machine. Prevention: state the safety rule at the top of the chapter
    and in the demo's header comment; keep payloads as inert strings aimed at
    in-process mocks.
18. **External reference data fetched once and trusted.** The CWE Top 25 archive page
    renders its ranked table with JavaScript, so a single fetch returned the page
    without the list; the exact ranks had to be reconstructed by cross-checking several
    secondary sources. Cause: a reference page is not a static table, and a
    half-rendered fetch looks like success. Prevention: when the book cites ranks, IDs,
    or lists from an external source, verify the exact values against at least two
    independent sources, name the edition/year cited (e.g. "2023 CWE Top 25"), and link
    the archive page rather than a live "latest" page.
19. **Verbatim fences dropped comments and drifted after code edits.** Two header
    comments (the overflow-safe-comparison note, the leak note) were missing from the
    README fences, and every subsequent header fix — const-correctness, lookup, env
    access, `..` normalization — would silently desync the fences. Cause: "verbatim"
    was applied to code lines only, and the README was treated as a snapshot instead of
    a mirror. Prevention: copy whole blocks including comments into fences, and after
    ANY change to chapter code, re-diff every fence against the header before
    committing. Extract-and-compile catches compile drift; only a diff catches comment
    drift.
20. **PowerShell stringified a collection instead of joining it.** The site-split
    script built each page in a `System.Collections.ArrayList` and wrote it with
    `[string]::Join("`n", $list)` — in PS 5.1 that wrote the literal text
    `System.Collections.ArrayList` (29 bytes per "page") instead of the page, while
    the same function worked for the plain `object[]` used for `style.css`, which hid
    the bug. Prevention: join through an explicit cast — `[string]::Join("`n",
    [string[]]@($list))` — and treat "the script reported a line count" as no evidence
    about the bytes written.
21. **In `@(…)` literals the comma binds tighter than `-or`/`-and`.**
    `@("label", $a -or $b)` parses as `(@("label", $a)) -or $b`, so a verification
    entry collapsed to a bare `$true` and printed a misleading label (`MISS True`)
    while the real check passed. Prevention: parenthesize boolean expressions inside
    array literals: `@("label", ($a -or $b))`.
22. **Generated artifacts were committed without inspection — and amended into an
    unrelated commit.** Four 29-byte pages were staged, folded into the skill commit
    by `--amend`, and pushed: the live site served garbage and the log stopped
    describing what each commit did. Prevention: before any commit, check every
    generated file's size and first bytes (an HTML page starts with `<!DOCTYPE html>`);
    keep one logical change per commit so a bad artifact can be reverted without
    touching adjacent work.
23. **A fixed-width column centered inside a full-width grid floats.** The deck
    controls, cards, and navigation were capped at 760px with `margin-inline:auto`
    inside the 1120px `.wrap`, so "Jump to card" sat away from the section headings
    and the big-picture panels, and the inset grew as the viewport widened (worse in
    full screen). `.rehearsal-intro` had the same pattern. Prevention: give deck
    surfaces the full content width like every other surface (headings, card grids,
    terminals, notes); reserve width caps for prose lines (`ch` units, left-aligned),
    never for panels. Verify by measuring left edges of head/controls/deck/navbar per
    page — they must sit on the content edge at any width.
24. **`decltype` of a bare name yields the declared type, not the expression's
    category.** `decltype(p)` is `int` for an `int p`; reading an expression's value
    category needs `decltype((p))` → `int&`. Chapter 11 hit this while cross-checking
    `of()` against `decltype`, and the first prediction (bare `decltype` reads the
    category) was wrong. Prevention: teach the id-expression rule next to every
    `decltype` example, and measure both forms on the compiler before writing the
    claim — the same probe also caught a wrong prediction for the function designator
    `make_seed`, which is an **lvalue** (binds as a reference to function), not the
    prvalue intuition suggests.
25. **`constexpr` on the function does not make its argument a constant expression.**
    `static_assert(takes_rvalue(edit + 1))` failed with C2131 ("read of a variable
    outside its lifetime") because `+` reads `edit`'s value, and `edit` aliases a
    runtime variable; `static_assert` tests compile-time evaluability, not the
    predicate's truth. `std::move(p)` and bare `p` static_assert fine because they
    only bind or re-cast and never read the value. Prevention: when a chapter claims
    an expression "can be checked at compile time", compile the `static_assert` —
    and check run-time-value expressions at run time or over a `constexpr` subject.
26. **MSVC C4127 fires when a consteval result lands in a macro condition.**
    `DEMO_CHECK(proven(...) == ...)` warned "conditional expression is constant"
    because the consteval call makes the whole condition constant; a `const` local
    still folds, so the store must be a **mutable** local. Prevention: in demo
    checks whose condition is (or may be) constant-folded, store the result in a
    mutable local first, then `DEMO_CHECK` the stored value.
27. **A comma inside a `DEMO_CHECK(...)` argument splits the macro argument (C4002,
    "too many actual parameters").** `DEMO_CHECK(std::is_same_v<A, B>)` parses as two
    macro arguments. Prevention: wrap the whole condition in an extra paren pair —
    `DEMO_CHECK((std::is_same_v<A, B>))` — whenever it contains a template argument
    list or any top-level comma.
28. **A fence must demonstrate every step the card's prose teaches.** The keywords
    card listed seven keywords but its fence proved only three; the move-semantics
    card explained `std::move`, the transfer, and the `noexcept` promise, but its
    fence showed only perfect forwarding. Reader feedback flagged both. Prevention:
    after writing the numbered steps, mark the fence line that proves each step and
    verify every step number appears in the fence.
29. **An exit-code-only proof is invisible to the reader.** The runner shows the exit
    code in a status line, not the output console, so a fence ending in
    `return ... ? 0 : 1` looks unchanged when the reader mutates it ("(No output)"
    either way). Reported on the rule-of-five card; the audit found 24 of 25 primer
    fences return-only. Prevention: every fence prints the observable result its
    return check asserts; static_assert-only proofs also print the instantiated
    value.

## Snippets: executable or explicitly dependent

- **Every fenced snippet must compile as shown.** Two accepted forms:
  1. **Complete program** — `#include` lines, `int main()`, and the expected printed
     output as a comment (the teaching default; prefer this).
  2. **Excerpt with a dependency preamble** inside the same fence: the `#include`
     lines (std headers, plus the chapter header with the `-I` flag needed to find
     it), then the *verbatim* declaration of every user-defined name the snippet
     uses, each with a provenance comment: `// <- chapter-defined, §4.8` or
     `// <- standard library`.
- **Never a name without provenance.** Every function, type, and macro a snippet
  uses must be identified in prose or preamble as standard library (say which header),
  chapter-defined (say where, verbatim signature), or from an earlier chapter
  (cross-reference). The reader must never have to guess whether `parse` is a std
  function, this chapter's, or the previous chapter's.
- **Compile the fences, not just the chapter.** Before committing, extract each
  snippet to a temp file and compile it (`vcvars64` + `cl /std:c++latest /W4 /EHsc
  /I <chapter>/include`); run every snippet that claims an output. A snippet that
  does not compile is a bug in the lesson, not a feature of the prose.

## Voice

Write directly and concretely, to a reader *replaying* the lesson — never narrate
anyone's progress, no invented dialogue, no "the reader has already run X". Prefer
"An empty PHI worklist does not mean there are no cross-block values" over vague
hand-waving. Short paragraphs; every sentence carries information.

## Verification checklist

- [ ] One-sentence thesis + "how to read" line present.
- [ ] ≥ 6 bite-sized sections, each with an explanation, a runnable snippet, and an inline `**Check:**`.
- [ ] A `## … Run it yourself` section with real commands.
- [ ] A `## … ❓ Interview` section with 4–6 Q/A pairs.
- [ ] A small hands-on task with an insertion point and a verifying command.
- [ ] A "Where the code lives" table.
- [ ] `cmake --build` clean (`/W4`), `ctest` 100%, demo exits 0 — and any snippet/output
      quoted in the README matches the actual build.
- [ ] No dead "reference-sheet-only" sections; every concept is taught in prose.
- [ ] Every `std::` type/function/keyword named is defined at first use (or
      cross-referenced to the primer dictionary) — sweep the families above.
- [ ] Numeric/layout claims measured on the target toolchain (probe + `reserve()`
      where counts must be deterministic), not quoted from folklore.
- [ ] Syntax-gap-only edits preserve existing code and checks; correctness fixes are verified.
- [ ] Every snippet compiles as shown (complete program, or dependency preamble with
      includes + verbatim user-defined declarations + provenance); snippets that claim
      an output were executed and match.
- [ ] At a wide viewport, deck controls, cards, and navigation share the section
      headings' left edge (measured, not eyeballed) — no fixed-width panel floating
      inside the page grid.
