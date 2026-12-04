---
name: Modern C++ Book Editing
description: Write or revise a concepts-in-cpp chapter README as a bite-sized, self-checking teaching lesson — explain each concept in plain English, show a verbatim snippet, and test understanding inline — instead of a reference sheet the reader must reverse-engineer from the source.
---

## When to use

Use this whenever you edit a chapter `README.md` in `concepts-in-cpp`, or add a new
chapter. The failure mode to avoid: a "reference sheet" — a concept table plus a pile of
"key takeaways" that dumps the reader into `main.cpp` with no prose. A beginner keen on
modern C++ clicks a chapter from the site and needs to be *taught*, not handed source.

## The shape of a good chapter (mirror `01-concepts-geometry/README.md`)

1. **One-sentence thesis** in a blockquote right under the H1, plus a "how to read this
   chapter" line telling the reader each section is bite-sized with an inline Check.
2. **Bite-sized sections**, one idea each (`## 1.1`, `## 1.2`, …). Each section is:
   - **Explain** the concept in 2–4 sentences of plain English — *why it exists* and
     *what changes*, not a restatement of the signature.
   - **Show a small snippet copied verbatim** from the library (5–12 lines), with the
     lines that matter annotated by `// <-` comments. Never paste a whole function body
     the reader must decode.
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
- **Audits are insertions, never rewrites.** Syntax-gap fixes insert new prose between
  a snippet and its `**Check:**`; existing snippets, annotations, and Checks stay
  byte-identical. Verify with `git diff --numstat`: zero deletions.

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
- **Verbatim snippets.** Copy real code from the header; keep it short; annotate the
  load-bearing line. If you can't find a short snippet, the concept may need its own
  section rather than a bullet.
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
- **The site renders this file.** `docs/index.html` fetches each `README.md` and renders
  it as the "in-depth" chapter body, so the formatting above is also what readers see on
  GitHub Pages. Keep headings/anchors stable.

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
- [ ] ≥ 6 bite-sized sections, each with explain + verbatim snippet + inline `**Check:**`.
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
- [ ] Audit-style edits are pure insertions: `git diff --numstat` shows 0 deletions.
- [ ] Every snippet compiles as shown (complete program, or dependency preamble with
      includes + verbatim user-defined declarations + provenance); snippets that claim
      an output were executed and match.