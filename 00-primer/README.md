# 00 — The C++ Primer

> Start with the language model, then use the cards to test one idea at a time.

## The big picture: the C++ abstract machine

The **abstract machine** describes what a C++ program means: its objects,
its expressions, and their observable effects. The **as-if rule** lets
compilers choose how to run the program as long as those effects stay within
what the standard permits.

### Mind map

```mermaid
flowchart LR
    CPP["C++ abstract machine"]
    CPP --> Language["Language and translation<br/>Types · expressions · functions · templates"]
    CPP --> Objects["Objects and lifetimes<br/>Classes · storage · lifetime · ownership"]
    CPP --> Library["Standard library<br/>Containers · algorithms · views"]
    CPP --> Execution["Execution and composition<br/>Control flow · errors · concurrency"]
```

<details>
<summary>Go deeper: types, memory, execution, and builds</summary>

C++ inherits much of C's syntax and its close control over data and memory.
It adds abstractions such as classes and templates while aiming to keep their
cost comparable to a direct implementation of the same work. This is the
**zero-overhead principle**, a design goal rather than a claim that every
feature is free. One program can combine procedural code (functions and
control flow), object-oriented code (classes and virtual interfaces), and
generic code (algorithms written for families of types). If a program has
undefined behavior, the standard places no requirements on that behavior.

#### Types: what the compiler knows, and what execution can discover

C++ is **statically typed**: expression types are determined at compile time,
even when `auto` asks the compiler to deduce a type or a template has to wait
for its arguments. The compiler uses types to check operations,
choose function overloads, and check template constraints before execution.
An expression's **value category** also matters: naming an existing object
and producing a temporary value can select different reference overloads.
Constant-expression rules specify which computations can or must be completed
before the program runs.
C++ is also commonly called **strongly typed** because types constrain which
operations are allowed. That doesn't mean there are no implicit conversions,
or that every operation is safe once it compiles.

Classes and enumerations are generally **nominal types**: separately declared
types are distinct even if their members or underlying representations match.
Overloads give a function or operator different implementations for different
types, and templates describe families of functions or types. When the
compiler selects an overload or template specialization using the static
types, that's **static polymorphism**.

Some questions depend on the actual object at runtime. A reference declared as
`Base&` still gives you the `Base` interface even when it refers to an object
of a derived class. A virtual call chooses the implementation for that object's dynamic
type: **dynamic polymorphism**. A checked downcast such as
`dynamic_cast<Derived*>(p)` can find a `Derived` object through a pointer to
a polymorphic base and returns null on mismatch. A raw pointer access, by
contrast, generally does not check bounds or lifetime.
[Explore language and type rules](#part-1--core-c-language).

#### Objects, ownership, and garbage collection

A C++ **object** is a region of storage with a type and a lifetime;
an `int` is an object just as an instance of a class is. Classes group data
and operations, control access to their members, and can opt into inheritance
and virtual dispatch. Objects of a class can live directly in local variables,
inside other objects, or in dynamically allocated storage. Using a class
doesn't require allocating it separately. **Storage duration** describes
how long storage is available: *automatic* for ordinary block locals,
*static* for storage that lasts for the program, *thread* for storage tied
to a thread, and *dynamic* for storage managed through allocation and
deallocation. Lifetime is about the object itself; storage can outlive it.

C++ does not require a tracing garbage collector that scans for unreachable
objects. Its usual model is **RAII** (Resource Acquisition Is Initialization):
an object owns a resource and releases it
in its destructor. Leaving a scope normally or by exception unwinding destroys
its fully constructed local guards. For dynamic objects, `std::unique_ptr<T>`
represents one owner; `std::shared_ptr<T>` destroys the managed object when the
last owner releases it. Reference counting doesn't collect cycles: two objects
that own one another can both stay alive. A `std::weak_ptr<T>` observes shared
ownership without contributing to it.
A raw pointer can also observe an object, but somebody else must guarantee
that the object stays alive during access. A weak pointer to a shared object
can instead call `lock()` to acquire temporary ownership or find that the
object is no longer available.
At a lower level, `new` can allocate storage and construct an object, and
`delete` can destroy the object and release that storage. In everyday code,
containers and owning types usually handle those steps for you.
[Explore the object model](#part-2--core-c-object-model).

#### The standard library and the execution model

The ISO C++ standard defines the core language and the standard library.
The library gives you reusable types with contracts: containers manage
elements, algorithms process sequences, and views can expose data without
owning it. A contract tells you when references or iterators become invalid
and how work grows with input size. The Standard Template Library (STL) model
of containers, iterators, and algorithms is one part of the wider library,
which also covers strings, I/O, numerics, time, and concurrency. Some C library
functions are available through C++ headers such as `<cstdio>`.
[Explore library contracts](#part-3--core-c-standard-library).
Lazy ranges and coroutines can defer work until it is requested. When several
threads run, the memory model specifies how synchronization orders their
operations and which effects they can observe.
Lambda expressions create callable objects that can carry data from the
surrounding scope. Exceptions provide a separate path for failures: `throw`
can transfer control to a matching `catch`, unwinding scopes along the way.
[Explore composition and concurrency](#part-4--modern-library-features-c2026).

#### From source to execution

In a typical native build:

1. **Preprocess.** Expand directives such as `#include` and macros. A source file
   after preprocessing forms a **translation unit**, the input to compilation.
2. **Compile.** Parse each translation unit, check its types and rules, and
   normally emit an object file with machine code, data, and references to
   symbols defined elsewhere.
3. **Link.** Combine the object files and libraries and resolve references to
   definitions. A declaration can be enough to compile a call; the link can
   still fail if the called function's definition is missing.
4. **Load and run.** The operating system maps the executable and any required
   shared libraries. In a hosted program, startup code sets up the runtime
   and calls `main`. Static initialization occurs before dynamic initialization;
   some non-local dynamic initialization can be deferred.
   [Read the compilation and linking lesson](../09-core-cpp/README.md#97-compilation-linking--the-static-initialization-fiasco).

The traditional way to make library declarations available is to include a
header, such as `<iostream>` for the `std::cout` output stream. C++20 modules
let code import declarations exported by a named unit. C++23 also
defines the named standard-library module `std`; where the toolchain
supports it, `import std;` exposes library names such as `std::println`
for formatted output. The header-based form and the module form both
use the standard library. The `std.compat` module additionally exports
global names for the C library facilities provided by C++.

At a smaller scale, **scopes** control where names are visible, and
**namespaces** keep groups of declarations from colliding. Attributes such as
`[[nodiscard]]` communicate intent to the compiler, and `static_assert`
rejects the build if a required compile-time condition is false.

#### Portability, compatibility, and guidelines

Standard C++ source can be rebuilt for different platforms, but the
compiled files must agree on an **application binary interface (ABI)**:
calling conventions, data layout, and how names appear in object files.
C++ shares much of C's syntax, but some valid C programs are invalid C++.
For example, C allows an implicit conversion from `void*` to an object
pointer; C++ requires an explicit conversion. `extern "C"` asks for C language
linkage at an interface. Inline assembly is also possible on some toolchains,
but its syntax and meaning depend on the compiler and target processor.

Compilers and standard libraries implement different sets of features, so
the selected language version and toolchain matter, especially for newer
facilities such as modules, contracts, and reflection. The
[C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)
are recommendations for writing type- and resource-safe code; they are not
additional rules of the ISO language.

Further reading: Wikipedia's [C++: Language](https://en.wikipedia.org/wiki/C%2B%2B#Language),
[C++ syntax](https://en.wikipedia.org/wiki/C%2B%2B_syntax),
[Standard library](https://en.wikipedia.org/wiki/C%2B%2B#Standard_library),
and [Compatibility](https://en.wikipedia.org/wiki/C%2B%2B#Compatibility).

</details>

## How to read the primer

On your first pass, read the walkthrough and example in each card. Come back
for the interview follow-ups when you can explain the idea in your own words.
You can also take the big picture straight into
[Chapter 01](../01-concepts-geometry/README.md) and return to the relevant part
whenever a term slows you down.

Each card gives you a small problem to solve:

1. a **plain-English walkthrough** (numbered steps),
2. a tiny **example** you can compile,
3. a **check** to see if you can predict the outcome, and
4. an **"if they follow up…"** chain — the next question an interviewer asks, with the
   precise answer.

The companion [dictionary](dictionary.md) defines every important standard name and
keyword by signature — `reinterpret_cast`, `std::move`, memory orders, and the rest —
because interviewers ask about these *by name*.

---

## Part 1 — Core C++: language

_The grammar and semantics every chapter leans on: values, lifetimes, and the compile-time machine._

### value categories & lifetimes

When you store a reading, are you naming the number already in memory, computing a fresh value, or offering an existing object as a source for a move? Those are three different ways to use an expression.

1. `reading` is an **lvalue**: it identifies the existing object. `int& same = reading` gives that object a second name.
2. `reading + 1` is a **prvalue**: it computes a value used here to initialize a new object, `next`.
3. `std::move(reading)` from `<utility>` is an **xvalue**: it still identifies `reading`, but makes it eligible to bind to an rvalue-reference overload. `int&& offered` binds to the same object.
4. **Lifetime** is a separate question: an alias can still be written in your code after the object it refers to has been destroyed, but reading through it is invalid.
5. **The category belongs to the expression, not the type.** That is why `<type_traits>` has no `std::is_xvalue_reference_v` — or any trait that asks an expression's value category. `std::is_lvalue_reference_v<T>` and `std::is_rvalue_reference_v<T>` answer "is the type `T` a reference of that kind?", not "is this expression an lvalue?". The same type `int&&` covers an xvalue (`std::move(reading)`) and an lvalue (a named `int&&` parameter used by name), and a prvalue often has no reference type at all. The only readers are the language's own: what template deduction does with the argument (the next card) and `decltype` at the call site. [Chapter 11](../11-value-categories/README.md) builds the smallest honest reader for exactly this gap.

```cpp
#include <iostream> // std::cout writes text to standard output.
#include <utility>  // std::move

int main() {
    int reading = 42;
    int& same = reading;                 // step 1: lvalue — a second name for the object.
    int next = reading + 1;              // step 2: prvalue — computes a fresh value.
    int&& offered = std::move(reading);  // step 3: xvalue — eligible to bind to a move.
    same = 50;                           // writing through the alias changes the object.
    std::cout << "next = " << next << "\n";
    std::cout << "offered = " << offered << "\n";
    return next == 43 && offered == 50 ? 0 : 1;
}
```

**Check:** why does `offered` read `50` while `next` stays `43`? → *`offered` refers to the original object; `next` holds the earlier computed result.*

**If they follow up…**

- **Q:** is `offered` an xvalue when you use its name? **A:** no. Its declared type is `int&&`, but the expression `offered` is an lvalue. The expression `std::move(offered)` is an xvalue.
- **Q:** if a `Reading` has an `int value` member, what category is `std::move(reading).value`? **A:** it is an xvalue for a non-reference member. You can bind it to `int&&`; you can't assign through the built-in `=` because that requires a modifiable lvalue.
- **Q:** can a computed value bind to `const int&`? **A:** yes. In `const int& next = reading + 1;`, the temporary integer lives as long as that local reference. Passing a temporary to a function by reference does not keep it alive beyond the call's full expression.

### type deduction & reference binding

In `auto p = make();`, `make` is an ordinary function defined below. It returns the integer `42`, so `auto` deduces `int` and `p` starts at `42`. The name `p` doesn't make it a pointer. To edit a reading in place, you need a reference rather than a new value.

1. `auto copy = p` creates a new `int`. Changing `copy` cannot change `p`.
2. `auto& edit = p` deduces `int&`, an alias that can change `p`. `const auto& inspect = p` deduces `const int&`, a read-only way to access the same integer.
3. In `takes_lvalue(T&&)`, `T` is deduced from the argument. This is a **forwarding reference**: an lvalue `int` deduces `T` as `int&`; the two reference markers collapse to `int&`. An integer literal deduces `T` as `int`, so the parameter is `int&&`.
4. The mirror-image `takes_rvalue(T&&)` is where a first attempt fails. `std::move(p)` is an rvalue, yet the forwarding reference still deduces `T` as the plain `int` — the rvalue-ness is recorded in the parameter type after collapsing (`int&&`), not in `T`. So `std::is_rvalue_reference_v<T>` asks "is `T` itself of the form `X&&`?"; for `T = int` the answer is `false`, and `static_assert(takes_rvalue(std::move(p)))` fails to compile. The fix reads the collapsed parameter: `std::is_rvalue_reference_v<T&&>` is `true` exactly when the argument was an rvalue. `takes_lvalue` works only by coincidence — an lvalue's lvalue-ness *is* recorded in `T` (`int&`) — and no matching coincidence exists for rvalues.
5. `static_assert` asks a different question than the predicate: it demands a **constant expression**. `edit + 1` is genuinely a prvalue and `takes_rvalue` answers `true`, but `+` must read `edit`'s value, and `edit` aliases `p`, which the non-constexpr `make()` initialized — so that value exists only at run time, and reading it inside a constant expression is ill-formed. `static_assert(takes_rvalue(edit + 1))` will not compile. The contrast is the lesson: `std::move(p)` and bare `p` static_assert fine because they only bind or re-cast the value category and never read `p`'s value. An expression carrying a run-time value can only be checked at run time — `if (!takes_rvalue(edit + 1)) return 1;` — or over a `constexpr` subject.

```cpp
#include <iostream>     // std::cout writes text to standard output.
#include <type_traits>  // std::is_lvalue_reference_v<T> tests whether T is T1&.
#include <utility>      // std::move names an existing object as an xvalue.

int make() { return 42; }  // This example's function; not a standard-library name.

template<class T>
constexpr bool takes_lvalue(T&&) {
    return std::is_lvalue_reference_v<T>;    // an lvalue argument deduces T as int&.
}

template<class T>
constexpr bool takes_rvalue(T&&) {
    return std::is_rvalue_reference_v<T&&>;  // the collapsed parameter type, not T.
}

int main() {
    auto p = make();         // auto deduces int by value.
    auto copy = p;           // step 1: a new int; changing it can't change p.
    auto& edit = p;          // step 2: int& alias that can change p.
    const auto& inspect = p; // step 2: const int& read-only view of the same int.
    edit = 50;
    static_assert(takes_lvalue(p));            // step 3: an lvalue deduces T as int&.
    static_assert(takes_rvalue(std::move(p))); // step 4: an rvalue deduces T as int; T&& is int&&.
    static_assert(!takes_lvalue(42));          // step 3: a literal deduces T as int (int&&).
    if (!takes_rvalue(edit + 1)) return 1;     // step 5: edit + 1 is an rvalue; checked at run time, not by static_assert.
    std::cout << "copy = " << copy << ", p = " << p << ", inspect = " << inspect << "\n";
    return copy == 42 && inspect == 50 ? 0 : 1;
}
```

**Check:** why does `inspect` show `50` even though it is `const`? → *The reference can't write the object; another alias can still change it.*

**If they follow up…**

- **Q:** what does `auto copy = inspect;` deduce? **A:** `int`. A by-value declaration drops the reference and the top-level `const`.
- **Q:** what do `decltype(p)` and `decltype((p))` give? **A:** the first uses the declared type, `int`; the second applies the expression rule to an lvalue, giving `int&`.
- **Q:** how do references collapse? **A:** if either reference marker is `&`, the result is `&`. Only `&&` combined with `&&` stays `&&`.

### the four casts: one job each

Turning `3.99` into `3` and checking whether a base pointer actually points to a derived object are different requests. Choose a cast that states which request you are making.

1. **`static_cast<T>(v)`** names the target type `T`. It handles conversions such as `double` to `int` (discarding the fractional part) and permitted downcasts from base to derived. A downcast to the wrong derived type is undefined behavior (UB).
2. **`dynamic_cast<T>(v)`** checks a downcast at runtime using runtime type information (RTTI). The source class must be polymorphic (have a virtual function). On mismatch a pointer cast returns `nullptr`; a reference cast throws `std::bad_cast` (declared in `<typeinfo>`).
3. **`reinterpret_cast<T>(v)`** can convert a pointer to a different pointer type without converting the pointed-to object. Using that pointer to read an incompatible type can violate strict aliasing. To copy a value's bit representation into a suitable same-size, trivially copyable type, use C++20's `std::bit_cast<T>(v)` from `<bit>`.
4. **`const_cast<T>(v)`** can remove `const` from a pointer or reference. In the example, `view` refers to the non-const `value`, so the write is legal. Writing to an object that was actually declared `const` is UB.

```cpp
#include <iostream>  // std::cout writes text to standard output.

struct Base { virtual ~Base() = default; };  // polymorphic: it has a virtual function.
struct Derived : Base {};

bool is_derived(Base& base) {  // step 2: the dynamic type is unknown here.
    return dynamic_cast<Derived*>(&base) != nullptr;  // step 2: checked at runtime (RTTI).
}

int main() {
    constexpr int n = static_cast<int>(3.99);  // step 1: name the target type; drops the fraction.
    static_assert(n == 3);
    Derived object;
    Base* base = &object;
    Base plain;
    int value = 1;
    const int& view = value;
    const_cast<int&>(view) = 2;  // step 4: remove const; legal because value isn't const.
    std::cout << "static_cast(3.99) = " << n << ", const_cast wrote value = " << value << "\n";
    std::cout << "is_derived(plain) = " << (is_derived(plain) ? "yes" : "no") << "\n";
    return dynamic_cast<Derived*>(base) == &object &&
           !is_derived(plain) && value == 2 ? 0 : 1;
}
```

**Cost / pitfall:** a checked downcast can cost runtime work; an unchecked downcast requires you to prove the object's type yourself. See [Chapter 09 §9.4–9.5](../09-core-cpp/README.md#95-casts--keywords-one-job-each) for more examples.

**Check:** why does `is_derived(plain)` return false? → *`plain` is an actual `Base` object; it has no enclosing `Derived` object to point to. The cast inspects the dynamic type at runtime, and the answer is no.*

**If they follow up…**

- **Q:** why check the result of a pointer `dynamic_cast`? **A:** a mismatch returns `nullptr`, so only dereference the result after checking it.
- **Q:** does `reinterpret_cast<float*>(&value)` make `value` a `float`? **A:** no. The original object is still an `int`; reading it as a `float` violates the type-access rules.
- **Q:** what if `value` were declared `const int`? **A:** the `const_cast` could still compile, but writing through its result would be UB.

### keywords with more than one meaning

None of these keywords is decoration or an optimization hint — each one changes a specific rule the compiler follows, and several change by context. `static` at namespace scope changes linkage, inside a function it changes storage, and in a class it changes sharing. `noexcept` on a declaration is a promise; `noexcept(f())` in an expression is a question. The take-away: for every keyword, ask *which rule does this change, in this context?*

1. **`inline`** — relaxes the one-definition rule (ODR): a function or variable may have matching definitions in multiple translation units; the linker keeps one. Whether a call is actually inlined is the compiler's choice — the specifier is permission, not a speed request.
2. **`static`** — changes storage or linkage, by context. Four meanings, none of them "fast": namespace scope gives internal linkage (one entity per translation unit), function scope gives a persistent local (initialized once), a static data member is shared by every instance, and a static member function has no `this`.
3. **`volatile`** — makes every access observable: accesses through a volatile-qualified expression happen as written, useful for interfaces such as memory-mapped hardware. It gives no atomicity or synchronization between threads.
4. **`mutable`** — carves an exception into `const`: a member that may be modified inside a `const` method — bookkeeping (counters, caches, mutexes) that does not change the object's observable state.
5. **`explicit`** — refuses implicit conversion: the constructor takes one argument, `Counter(2)` works, but `Counter c = 2;` is ill-formed.
6. **`override` / `final`** — verify or seal virtual dispatch: `override` makes the compiler verify you really override a base virtual; `final` seals a method (no further overriding) or a class (no further derivation) — and lets the compiler devirtualize.
7. **`noexcept`** — a promise or a question, by syntax: as a specifier it declares that exceptions cannot escape the function — if one escapes, C++ calls `std::terminate()` (declared in `<exception>`); as an operator, `noexcept(f())` checks whether a call is potentially throwing without running it.

```cpp
#include <iostream>  // std::cout writes text to standard output.

struct Base { virtual int draw() const { return 0; } };
struct Circle final : Base {                  // step 6: final seals further derivation.
    int draw() const override { return 1; }   // step 6: override verifies the base virtual.
};

inline int clamp(int v) { return v < 0 ? 0 : v; }  // step 1: an inline function may be
                                            // defined in every translation unit.

int nextId() {
    static int id = 0;               // step 2: a persistent local — one entity for the
    return ++id;                     // whole program, initialized on first use.
}

struct Counter {
    int value;
    explicit Counter(int initial) : value(initial) { ++made; }
                                            // step 5: refuses implicit conversion —
                                            // Counter(2) works, Counter c = 2 is not.
    mutable int hits = 0;                   // step 4: writable inside a const method.
    int read() const { ++hits; return value; }  // step 4: bookkeeping under const.
    inline static int made = 0;             // step 2: one entity shared by every instance.
};

int safe() noexcept { return 42; }    // step 7: the specifier — exceptions can't escape.
int mayThrow() { return 7; }          // never promised not to throw (nothing throws here).
static_assert(noexcept(safe()));      // step 7: the operator — asks without running.
static_assert(!noexcept(mayThrow())); // no promise was made, so the answer is false.

int main() {
    volatile int status = 0;          // step 3: a memory-mapped-register stand-in; every
    status = 1;                       // access through it is observable.
    int seen = status;                // the read is observable too.
    const Counter counter(2);         // step 5: direct-init calls the constructor;
                                      // Counter c = 2 would be ill-formed.
    const Circle circle;
    const Base& base = circle;
    int id = nextId();                // step 2: first call initializes id to 0, returns 1.
    int second = nextId();            // step 2: the same entity persists — returns 2.
    std::cout << "nextId() gave " << id << " then " << second << "\n";
    std::cout << "Counter::made = " << Counter::made << ", clamp(seen) = " << clamp(seen) << "\n";
    return clamp(seen) == 1 && counter.read() == 2 && counter.hits == 1
        && base.draw() == 1 && id == 1 && second == 2
        && Counter::made == 1 && safe() == 42 ? 0 : 1;
}
```

**Cost / pitfall:** protect shared mutable state with atomics or a mutex. `volatile` does not make a shared flag safe to read while another thread writes it.

**Check:** `static int id` inside a function and `inline static int made` in a class — what rule does each change? → *The local gives `id` one persistent entity for the whole program; the member gives `made` one entity shared by every instance. Same keyword — the context chose the rule.*

**If they follow up…**

- **Q:** does `inline` make a function faster? **A:** not necessarily. `inline` grants permission for the definition to appear in multiple translation units; whether a call is inlined is the compiler's own decision. The specifier changed an ODR rule, not a speed.
- **Q:** can a `noexcept` function catch an exception internally? **A:** yes; termination occurs only if the exception escapes the function.
- **Q:** when does `override` earn its keep? **A:** it turns silent bugs into compile errors — a typo'd signature would otherwise hide as a new non-overriding function instead of overriding.

### classic traps: the quick-fire list

The five traps interviewers fire, each with its mechanism — and the card that proves it in depth:

1. **Reading an uninitialized local `int`** — `int x;` gives you no usable value. Reading it is undefined behavior through C++23; C++26 classifies this ordinary local-variable case as erroneous behavior. Write `int x{}` for zero.
2. **Data races on non-atomics** — two threads touch the same memory, at least one writes, no synchronization → UB, not "slow". See [atomics & memory order](#atomics--memory-order).
3. **`const_cast` on a truly-const object** — writing through it is UB; legal only when the object was never const (see [the four casts](#the-four-casts-one-job-each)).
4. **Strict-aliasing violations** — punning via `reinterpret_cast` + dereference is UB; use `std::bit_cast` or `memcpy`. See [the object model](#the-object-model).
5. **Iterator invalidation** — `push_back` may reallocate; every iterator and reference into the old buffer dangles. See [algorithms over loops](#algorithms-over-loops).

```cpp
#include <iostream>  // std::cout writes text to standard output.
#include <vector>    // std::vector is a resizable contiguous array.

int main() {
    int x{};                   // trap 1: value-initialize instead of reading garbage.
    std::vector<int> values{1, 2};
    values.push_back(3);          // trap 5: append BEFORE taking an iterator — the safe order.
    auto first = values.begin();  // trap 5: taken after the append; it sees the current buffer.
    std::cout << "x{} = " << x << ", *first = " << *first << "\n";
    return x == 0 && *first == 1 ? 0 : 1;
}
```

**Cost / pitfall:** invalidation itself is safe. The bug is using an iterator after it has been invalidated. A clean compile or a passing Debug run cannot prove these bugs are absent.

**Check:** why take `first` after calling `push_back`? → *If the append replaces the buffer, `first` will refer to the current buffer rather than the old one.*

For a security review, group these checks by **type, bounds, initialization,
and lifetime**. [Chapter 09: Security](../09-core-cpp/README.md#security-language-safety-is-one-layer)
shows how to validate an index before reading a record and why that check
doesn't authorize a caller to see it.

**If they follow up…**

- **Q:** what can help you find these bugs? **A:** AddressSanitizer can catch many out-of-bounds and use-after-free accesses; ThreadSanitizer detects data races. UndefinedBehaviorSanitizer checks selected UB cases, and Valgrind's Memcheck can flag uses of uninitialized values.
- **Q:** does `push_back` always invalidate `first`? **A:** it invalidates iterators to existing elements if it reallocates. The old end iterator is invalidated even without reallocation.
- **Q:** can compiler warnings catch every case? **A:** no. MSVC can diagnose a direct uninitialized read with C4700, but a stale iterator may compile without a warning.

### the rule of five

If a class owns a dynamic allocation, an ordinary member-by-member copy of a raw pointer can make two objects think they own the same allocation. Decide whether copying should duplicate the resource, share it, or be disallowed.

1. The **rule of five** concerns the destructor, copy constructor and assignment, and move constructor and assignment. When you define one for a resource-owning class, consider what each of the other four should do.
2. A user-declared destructor suppresses the implicit move constructor and move assignment. It does not by itself delete the copy operations.
3. Prefer the **rule of zero**: put ownership in a member that already manages it. This example uses `std::unique_ptr<int>` from `<memory>`, an exclusive owner that can move but cannot copy.

```cpp
#include <iostream>     // std::cout writes text to standard output.
#include <memory>       // std::unique_ptr, std::make_unique
#include <type_traits>  // std::is_copy_constructible_v
#include <utility>      // std::move

struct Owner { std::unique_ptr<int> value; };  // step 3: rule of zero — ownership lives in a member.
static_assert(!std::is_copy_constructible_v<Owner>);  // step 3: unique_ptr cannot copy.

int main() {
    Owner source{std::make_unique<int>(42)};
    Owner target = std::move(source);  // step 2: move transfers ownership via the member's move.
    // The move's effect is now observable: the source is emptied, the target holds the value.
    std::cout << "source.value after the move: " << (source.value == nullptr ? "null" : "set") << "\n";
    int transferred = target.value ? *target.value : -1;
    std::cout << "target.value reads " << transferred << "\n";
    return !source.value && target.value && *target.value == 42 ? 0 : 1;
}
```

**Cost / pitfall:** an implicit copy of a raw owning pointer copies only the address. If both objects then delete that address, the second deletion is undefined behavior.

**Check:** why can `Owner` move without defining a move constructor? → *Its member already knows how to transfer ownership, so the compiler-generated move uses that member's move operation.*

**If they follow up…**

- **Q:** what exactly does declaring a destructor suppress? **A:** the implicit move operations. Copy operations can still be generated when the members permit it, though relying on implicit copy definitions alongside a user-declared destructor is deprecated.
- **Q:** rule of zero vs three vs five? **A:** zero delegates ownership to members; three considers destruction and copying together; five also considers moving.
- **Q:** does a reference member prevent move construction? **A:** no. A new reference member can bind to the same object. Defaulted copy and move assignment are deleted because the existing reference cannot be reseated.

### move semantics & perfect forwarding

Copying a large collection duplicates its values. Moving can hand off its existing storage when the source is no longer needed. A generic wrapper has a different problem: it should preserve the caller's choice of passing an lvalue or rvalue.

1. `std::move(x)` from `<utility>` casts `x` to an rvalue reference to its underlying type. The cast itself transfers no resource; it enables an overload that may do so.
2. A move constructor may transfer resources. Standard-library objects are generally left valid but unspecified unless documented otherwise: operations without preconditions are still safe.
3. **Why `noexcept` matters:** during vector reallocation, a non-throwing move is safe to use. When move can throw and copying is available, copying can preserve the original elements if construction fails.
4. In a template, `T&&` with deduced `T` is a **forwarding reference**; `std::forward<T>(a)` reproduces `a`'s original value category — that is perfect forwarding.

```cpp
#include <iostream>     // std::cout writes text to standard output.
#include <memory>       // std::unique_ptr, std::make_unique
#include <type_traits>  // std::is_nothrow_move_constructible_v
#include <utility>      // std::move, std::forward

struct Bag {
    std::unique_ptr<int> value;                 // step 2: the resource handed off (rule of zero).
    explicit Bag(int n) : value(std::make_unique<int>(n)) {}
    Bag(Bag&& other) noexcept                   // step 3: the promise vector relies on.
        : value(std::move(other.value)) {}      // step 2: storage hands off; source emptied.
};
static_assert(std::is_nothrow_move_constructible_v<Bag>);  // step 3: the promise is checkable.

constexpr int select(int&) { return 1; }
constexpr int select(int&&) { return 2; }

template<class T>
constexpr int wrap(T&& arg) {              // step 4: T&& with deduced T is a forwarding ref.
    return select(std::forward<T>(arg));   // step 4: restores the caller's value category.
}

int main() {
    Bag first{40};
    Bag second = std::move(first);  // step 1: std::move offers first; the move constructor runs.
    std::cout << "first.value empty: " << (first.value == nullptr ? "yes" : "no")
              << ", second.value reads " << *second.value << "\n";
    int value = 42;
    const int fromLvalue = wrap(value);
    const int fromRvalue = wrap(42);
    std::cout << "wrap(value) = " << fromLvalue << " (lvalue), wrap(42) = " << fromRvalue << " (rvalue)\n";
    return first.value == nullptr && *second.value == 40
        && fromLvalue == 1 && fromRvalue == 2 ? 0 : 1;
}
```

**Check:** why use `std::forward<T>(arg)` instead of `arg` alone? → *The parameter name is an lvalue inside the wrapper. Forwarding restores rvalue binding for `wrap(42)` while preserving lvalue binding for `wrap(value)`.*

**If they follow up…**

- **Q:** what is wrong with `return std::move(local);`? **A:** it prevents optional named return value optimization (NRVO). Use `return local;` for an eligible local: if NRVO is skipped, the language already permits an implicit move.
- **Q:** what if copying is unavailable and moving can throw? **A:** vector can use the potentially throwing move; if it throws during reallocation, the operation may lose its strong guarantee.
- **Q:** what does `std::move` do to a const object? **A:** it preserves `const`. The result cannot bind to a conventional move constructor's `T&&`, but it can bind to a copy constructor's `const T&`.

### templates & two-phase lookup

Suppose a helper can read any object with a `get<int>()` method and then add an offset. When the compiler first reads the helper, it already knows what `offset` means, but it doesn't know which object will supply `get`.

1. **At definition:** the compiler finds `offset()` immediately. Its meaning doesn't depend on `T`.
2. `source` has type `T`, so the member name `get` is **dependent**. The keyword after the dot in `source.template get<int>()` tells the parser that `<int>` is a template argument, rather than the start of a comparison.
3. **At instantiation:** `read(Reading{})` supplies `T = Reading`. The compiler can now find and check `Reading::get<int>()`.

```cpp
#include <iostream>  // std::cout writes text to standard output.

constexpr int offset() { return 2; }  // step 1: found at definition; not dependent on T.

struct Reading {
    template<class Number>
    constexpr Number get() const { return Number{40}; }
};

template<class T>
constexpr int read(const T& source) {
    return offset() + source.template get<int>();  // step 2: .template tells the parser <int> is args.
}

int main() {
    static_assert(read(Reading{}) == 42);  // step 3: instantiation checks Reading::get<int>.
    std::cout << "read(Reading{}) = " << read(Reading{}) << "\n";
    return read(Reading{}) == 42 ? 0 : 1;
}
```

**Check:** which problem can the compiler diagnose without a call to `read`: a missing declaration of `offset`, or a `Reading` with no `get`? → *The missing `offset`; finding the dependent member requires the chosen `T`.*

**If they follow up…**

- **Q:** must every dependent return type go at the end? **A:** no. `T` can be written before the function name. The trailing form is useful when the return type refers to parameter names that are declared later.
- **Q:** what is argument-dependent lookup (ADL)? **A:** an unqualified function call can consider functions from namespaces associated with the argument types. A member call such as `source.get<int>()` uses member lookup instead.

### constexpr vs. consteval vs. constinit

Say the initial threshold is known at build time, but the program can tune it later. Separately, a calculation might need to work both for that known threshold and for a number read at runtime.

1. `constexpr int twice(int n)` makes the function usable in a constant expression. In `static_assert` the result must be known at compile time; calling the same function on runtime input is also allowed.
2. `consteval int reading_limit(int n)` is an **immediate function**. A direct call from ordinary code must produce a constant expression; it cannot use a number read at runtime.
3. `constinit` requires **static initialization** for a variable with static or thread storage duration, so it doesn't have to wait for dynamic initialization. It doesn't make the variable `const`.

```cpp
#include <iostream>  // std::cout writes text to standard output.

constexpr int twice(int n) { return 2 * n; }  // step 1: usable at compile time and at runtime.
consteval int reading_limit(int n) { return twice(n); }  // step 2: immediate function.
constinit int threshold = reading_limit(21);  // step 3: static initialization, not const.

int main(int argc, char**) {
    static_assert(twice(21) == 42);
    ++threshold;  // step 3: allowed; constinit only constrains initialization.
    std::cout << "threshold after ++ = " << threshold << ", twice(argc) = " << twice(argc) << "\n";
    return threshold == 43 && twice(argc) >= 2 ? 0 : 1;
}
```

**Check:** why can `++threshold` compile even though its initial value was computed at build time? → *`constinit` constrains initialization. Later writes are allowed because `threshold` isn't const.*

**If they follow up…**

- **Q:** does `constexpr` mean the same thing on a variable? **A:** a `constexpr` variable must have a constant initializer and is const. A `constexpr` function can also be called at runtime.
- **Q:** what happens if you replace `twice(argc)` with `reading_limit(argc)`? **A:** it fails to compile because `argc` is runtime input and that call must be a constant expression.
- **Q:** can `constinit` help with initialization across source files? **A:** yes, for a variable that can be statically initialized: its initialization no longer depends on the order of dynamic initializers.

---

## Part 2 — Core C++: object model

_How the language describes objects: types, memory layout, and polymorphism._

### the object model

A pointer can still contain an address even when there is nothing safe to read there. The object model tells you what object occupies storage, when it exists, and how you may access it.

1. **Storage** is memory for an object. **Lifetime** is the interval during which the object exists there. After `d` goes out of scope, reading it through an old pointer is a dangling access.
2. While `d` is alive, `*pointer` accesses it as a `double`. A cast that produces a `float*` changes the pointer's type but doesn't turn the `double` object into a `float`; reading it that way violates the type-access rules.
3. `std::bit_cast<To>(value)` from `<bit>` makes a separate value from a representation, with size and type requirements. The example turns an `unsigned char` containing `42` into a `std::byte`, without reading the original object through a different pointer type.

```cpp
#include <bit>       // std::bit_cast copies the representation into a new value.
#include <cstddef>   // std::byte represents a byte without integer arithmetic.
#include <iostream>  // std::cout writes text to standard output.
#include <utility>   // std::to_integer reads std::byte back as an int.

int main() {
    double d = 1.0;
    // step 2: float f = *reinterpret_cast<float*>(&d); // UB: changes pointer type, not object.
    double* pointer = &d;  // step 1: storage + lifetime; read it as its own type.
    constexpr auto byte = std::bit_cast<std::byte>(static_cast<unsigned char>(42));  // step 3.
    static_assert(byte == std::byte{42});
    std::cout << "*pointer = " << *pointer << ", byte reads as " << std::to_integer<int>(byte) << "\n";
    return *pointer == 1.0 ? 0 : 1;
}
```

**Cost / pitfall:** the optimizer is entitled to assume the object model holds, so UB-compiling code can pass Debug and misbehave in Release (or vice versa) — "it ran" is not evidence.

**Check:** would changing the pointer cast to a different pointer type convert the number? → *No. Use a numeric conversion such as `static_cast<float>(d)` to create a new floating-point value.*

**If they follow up…**

- **Q:** UB vs "unspecified behavior"? **A:** UB imposes no requirements. Unspecified behavior allows a choice among defined alternatives, such as which of two ordinary function arguments is evaluated first.
- **Q:** can you inspect the representation of a `double` without treating it as another number? **A:** yes. `char`, `unsigned char`, and `std::byte` may access object representations.
- **Q:** why does the optimizer get to assume strict aliasing? **A:** because then it may keep values in registers and skip reloads between accesses — code that violates aliasing breaks that assumption, which is exactly why Debug passes and Release breaks.
- **Q:** how does `std::bit_cast` differ from a pointer cast? **A:** `bit_cast` produces a separate value; the source and destination types must be trivially copyable and the same size, and the representation must support the result. Casting a pointer doesn't create a new object at its address.

### inspecting an object's bytes

You may read an object through only a few of its types, but the type-access rule names a standing exception: `char`, `signed char`, `unsigned char`, and `std::byte` lvalues may access any object's representation, so you can inspect a value's bytes without turning it into another number.

1. **The rule and its exception.** Reading a `double` through a `float*` is undefined behavior, but the same rule lets `char`, `signed char`, `unsigned char`, and `std::byte` lvalues access any object's representation.
2. **The idiom.** `std::memcpy` copies the value's bytes into an `unsigned char` array and you inspect the bytes; no numeric conversion happens, so nothing is violated.
3. **Proof it is faithful.** Copying the bytes back with `memcpy` leaves the value unchanged — you moved the representation, never reinterpreted the number.

```cpp
#include <cstring>    // std::memcpy moves bytes between objects.
#include <iomanip>    // std::hex, std::setw, std::setfill format the byte dump.
#include <iostream>   // std::cout writes text to standard output.

int main() {
    double d = 1.0;                          // the value whose representation we inspect.
    unsigned char bytes[sizeof d] = {};
    std::memcpy(bytes, &d, sizeof d);        // step 1/2: unsigned char may access any representation; memcpy is the idiom.

    std::cout << std::hex << std::setfill('0');
    for (unsigned char b : bytes)            // step 2: inspect each byte, not a number.
        std::cout << "0x" << std::setw(2) << static_cast<int>(b) << ' ';
    std::cout << std::dec << "\n";

    double restored = 0.0;                   // step 3: copy the bytes back ...
    std::memcpy(&restored, bytes, sizeof restored);
    const bool faithful = (restored == 1.0); // step 3: ... and the value survives untouched.
    std::cout << "round trip reads 1.0: " << faithful << "\n";
    return faithful ? 0 : 1;
}
```

**Cost / pitfall:** the exception is narrow — only the char family and `std::byte` may access another object's bytes. Reading through any other mismatched pointer type is UB, and the optimizer may assume it never happens (Debug passes, Release breaks).

**Check:** why is copying into `unsigned char` allowed where reading through a `float*` is not? → *The type-access rule explicitly permits `char`, `signed char`, `unsigned char`, and `std::byte` to access any object's representation; a `float*` read changes the pointer's type without changing the object, which the rule forbids.*

**If they follow up…**

- **Q:** why `unsigned char` rather than plain `char` for the dump? **A:** `char` may be signed, so a byte like `0xf0` widens to `-16` when printed; `unsigned char` keeps it `240`. `std::byte` works too, but printing needs `std::to_integer<int>`.
- **Q:** is the byte order guaranteed? **A:** no. The order of bytes within an object's representation is implementation-defined — little-endian puts the least-significant byte first — and only the set of bytes is fixed.
- **Q:** can I read the bytes in place without copying? **A:** yes; the same exception allows reading through an `unsigned char*` or `char*` lvalue, e.g. `reinterpret_cast<const unsigned char*>(&d)[i]`. `memcpy` is just the clearer, more portable idiom.
- **Q:** does this work for every type? **A:** `memcpy` copies the representation of any trivially copyable type; types with padding have indeterminate padding bytes, and non-trivially-copyable types must not be inspected this way.

### virtual functions & the vtable

If a drawing tool holds a reference to a generic shape, `sides()` should still give `3` for a triangle. The reference type tells you which operations are available; the actual shape decides which implementation runs.

1. In `const Base& shape = triangle`, the reference is declared as `Base`, but the object's **dynamic type** is `Triangle`. `virtual` makes `shape.sides()` call `Triangle::sides()`.
2. A typical implementation stores the targets in a **vtable** and keeps a hidden **vptr** in the object. C++ specifies the dispatch behavior; the table and pointer are implementation details.
3. For ordinary `delete` through a base pointer that points to a derived object, the base needs a **virtual destructor**. Otherwise the behavior is undefined.

```cpp
#include <iostream>  // std::cout writes text to standard output.

struct Base {
    virtual ~Base() = default;  // step 3: virtual destructor for delete through a base.
    virtual int sides() const { return 0; }
};
struct Triangle : Base {
    int sides() const override { return 3; }
};

int main() {
    Triangle triangle;
    const Base& shape = triangle;  // step 1: declared Base, dynamic type Triangle.
    std::cout << "shape.sides() = " << shape.sides() << "\n";
    return shape.sides() == 3 ? 0 : 1;  // step 2: dispatch via the vtable picks Triangle::sides.
}
```

**Cost / pitfall:** the pointer can increase object size, and dispatch can require an indirect call. A compiler that knows the target can call it directly or inline it.

**Check:** what would `shape.sides()` return if the base `sides()` were not virtual and `override` were removed? → *`0`. The call would choose the base function using the reference's declared type.*

**If they follow up…**

- **Q:** can the pointer size tell you the exact cost? **A:** no. Layout is implementation-dependent, and a virtual call may be devirtualized.
- **Q:** what if a base constructor calls a virtual member on the object under construction? **A:** it calls the base's override, because the derived part is not constructed yet. A virtual call to a pure virtual function in that situation is UB.
- **Q:** what are the alternatives? **A:** CRTP picks the implementation at compile time. `std::variant` holds one of a fixed set of types, and `std::visit` selects an overload based on the active alternative at runtime.

### run-time type information (RTTI)

The declared type tells you which operations are available; the dynamic type tells you what the object actually is. RTTI lets you ask that question at run time — `typeid` to inspect the type, `dynamic_cast` to convert safely or fail visibly.

1. **`typeid` asks for the type.** `typeid(expr)` yields a `const std::type_info&`, and `==` compares types rather than addresses. Applied to a polymorphic glvalue it reports the object's **dynamic** type, not the expression's static type.
2. **The dynamic type is what is reported.** A `Base&` bound to a `Derived` reports `Derived`; a `Base&` bound to a plain `Base` reports `Base`.
3. **`dynamic_cast` consults the same information.** The pointer form returns `nullptr` on a mismatch; the reference form throws `std::bad_cast`, because a reference must bind to something.
4. **RTTI needs polymorphism.** Only a type with at least one virtual function has a dynamic type; for a non-polymorphic type, `typeid` just names the static type.

```cpp
#include <iostream>  // std::cout writes text to standard output.
#include <typeinfo>  // typeid, std::type_info, std::bad_cast

struct Base { virtual ~Base() = default; };  // step 4: a virtual function makes it polymorphic.
struct Derived : Base {};
struct Gauge { int value; };                 // step 4: no virtual function — not polymorphic.

int main() {
    Derived derived;
    Base plain;
    Base& maybeDerived = derived;  // step 2: declared Base, actually a Derived.
    Base& reallyPlain = plain;     // step 2: declared Base, actually a Base.

    const bool derivedIsDerived = (typeid(maybeDerived) == typeid(Derived));  // step 1/2: == compares type_info.
    const bool plainIsBase = (typeid(reallyPlain) == typeid(Base));           // step 2: a plain Base stays Base.

    Derived* asDerived = dynamic_cast<Derived*>(&maybeDerived);  // step 3: the object is a Derived.
    Derived* notDerived = dynamic_cast<Derived*>(&plain);        // step 3: the object is a plain Base.

    bool threwBadCast = false;
    try {
        dynamic_cast<Derived&>(reallyPlain);  // step 3: reference form on a plain Base.
    } catch (const std::bad_cast&) {
        threwBadCast = true;
    }

    Gauge gauge{};  // step 4: no virtual function, so there is no dynamic type to find.
    const bool gaugeIsGauge = (typeid(gauge) == typeid(Gauge));  // step 4: typeid names the static type.

    std::cout << "maybeDerived is a Derived: " << derivedIsDerived << "\n";
    std::cout << "reallyPlain is a Base: " << plainIsBase << "\n";
    std::cout << "cast a Derived to Derived*: " << (asDerived ? "ok" : "null") << "\n";
    std::cout << "cast a plain Base to Derived*: " << (notDerived ? "ok" : "null") << "\n";
    std::cout << "reference cast on a plain Base threw bad_cast: " << threwBadCast << "\n";
    std::cout << "a Gauge is a Gauge: " << gaugeIsGauge << "\n";

    return derivedIsDerived && plainIsBase && asDerived && !notDerived
        && threwBadCast && gaugeIsGauge ? 0 : 1;
}
```

**Cost / pitfall:** `dynamic_cast` is a run-time operation — it consults type information (typically walking the hierarchy), so it is slower than a `static_cast` you already know is safe. A mismatched pointer cast is not an error either; it quietly returns `nullptr`.

**Check:** why does a failed `dynamic_cast` return `nullptr` in pointer form but throw in reference form? → *Both detect the same mismatch. A pointer can represent "no object" with `nullptr`, but a reference must refer to something, so the only way to signal failure is to throw `std::bad_cast`.*

**If they follow up…**

- **Q:** what happens if I `dynamic_cast` a non-polymorphic type? **A:** it is a compile error — there is no dynamic type to consult. Add a virtual function, or use `static_cast` when you already know the type.
- **Q:** does `typeid` work on non-polymorphic types? **A:** yes; it names the static type, since there is no dynamic type to discover.
- **Q:** is `dynamic_cast` cheap? **A:** no — it consults run-time type information. Prefer `static_cast` when you already know the object's type; reach for `dynamic_cast` only when the type is genuinely uncertain.
- **Q:** can `dynamic_cast` target any type? **A:** only types related through inheritance from a polymorphic type. Casting to an unrelated type is a compile error.

### CRTP & static polymorphism

You want several types to share a `show()` operation, but each type supplies its own reading. If the concrete type is already known to the caller, the shared code can call that type directly.

1. In the **curiously recurring template pattern (CRTP)**, `Sensor` derives from `Display<Sensor>`. The argument to the base-class template is the derived type itself.
2. Inside `Display<Derived>`, `this` is a pointer to the base subobject. `static_cast<const Derived&>(*this)` names the enclosing derived object as long as this base belongs to a `Derived`.
3. `show()` calls that object's `reading()` directly. The compiler chooses the member using the template argument; no virtual dispatch is needed for this call.

```cpp
#include <iostream>  // std::cout writes text to standard output.

template<class Derived>
struct Display {
    constexpr int show() const {
        return static_cast<const Derived&>(*this).reading();  // step 2/3: name derived, call directly.
    }
};

struct Sensor : Display<Sensor> {  // step 1: CRTP — the base takes the derived type.
    constexpr int reading() const { return 42; }
};

int main() {
    static_assert(Sensor{}.show() == 42);
    std::cout << "Sensor{}.show() = " << Sensor{}.show() << "\n";
    return Sensor{}.show() == 42 ? 0 : 1;
}
```

**Check:** could `Display<Sensor>` and `Display<OtherSensor>` serve as one common base type for a container? → *No. They are different instantiations. Use a common virtual base or a type-erased wrapper if you need one runtime type.*

**If they follow up…**

- **Q:** can you safely call `Display<Sensor>{}.show()`? **A:** no. The cast assumes it is operating on the base subobject of a real `Sensor`; a standalone `Display<Sensor>` is not one.
- **Q:** when is this pattern useful? **A:** when the base supplies common behavior using operations furnished by the derived type, with no need for a single common runtime base.

### type erasure

One source measures a reading; another returns a fallback value. They may be different C++ types, but the caller should only need to know how to ask for an `int`.

1. `std::function<int()>` from `<functional>` stores a callable that takes no arguments and returns an `int`-compatible result. The caller sees that signature instead of the callable's concrete type.
2. The wrapper still knows how to invoke and destroy what it holds. A typical implementation saves operations for the stored type when it constructs the wrapper.
3. `std::any` from `<any>` takes the idea in a different direction: it can store a copyable value, but you need `std::any_cast<T>` to recover the value as its actual stored type.

```cpp
#include <any>          // std::any, std::any_cast
#include <functional>   // std::function
#include <iostream>     // std::cout writes text to standard output.

int fallback() { return 40; }

int main() {
    const int measured = 42;
    // [measured] captures the variable by copy so the body can read it.
    std::function<int()> read = [measured] { return measured; };  // step 1: signature int().
    std::any saved = read();
    read = fallback;  // step 1/2: same signature, different target.
    const int* first = std::any_cast<int>(&saved);  // step 3: recover the stored type.
    std::cout << "any_cast<int> recovered " << (first ? *first : -1)
              << ", reassigned read() = " << read() << "\n";
    return first && *first == 42 && read() == 40 ? 0 : 1;
}
```

**Check:** why can `read()` still be called the same way after `read = fallback`? → *Both targets support the signature `int()`. The wrapper changes which target it invokes.*

**If they follow up…**

- **Q:** does a type-erased call always allocate? **A:** no. A wrapper can store some targets internally. The invocation may still need an indirect call.
- **Q:** what if `saved` contains a `double` and you ask for `int`? **A:** `any_cast<int>(&saved)` returns null; the value form `any_cast<int>(saved)` throws `std::bad_any_cast`. Neither converts the `double`.
- **Q:** when would you prefer `std::variant`? **A:** when you can list all allowed alternatives in advance. With `std::any`, the set of possible stored types is open.

---

## Part 3 — Core C++: standard library

_The containers, algorithms, and smart pointers you should reach for by default._

### containers & complexity

Do you ask for the third reading, for yesterday's reading by ID, or for all readings in ID order? Choose a container based on the question you ask most often.

1. `std::vector<int>` from `<vector>` stores readings contiguously. Indexing by position takes constant time, written O(1). Appending is also constant time on average across a sequence of appends, even though some appends grow and relocate the buffer.
2. `std::map<int, int>` from `<map>` associates a key with a value and visits entries in key order. Looking up a key takes logarithmic time, O(log n), where `n` is the number of entries.
3. `std::unordered_map<int, int>` from `<unordered_map>` also looks up a key, using its hash to choose a bucket. Lookup is O(1) on average but can be O(n) if many keys collide; iteration has no sorted order.

```cpp
#include <iostream>
#include <map>
#include <unordered_map>
#include <vector>

int main() {
    const std::vector<int> readings{42, 39};  // step 1: contiguous, O(1) indexing.
    const std::map<int, int> sorted{{7, 42}, {3, 39}};  // step 2: key order, O(log n).
    const std::unordered_map<int, int> by_id{{7, 42}, {3, 39}};  // step 3: hash, O(1), no order.
    std::cout << "readings[0] = " << readings[0] << "\n";
    std::cout << "map first key = " << sorted.begin()->first
              << ", by_id.at(7) = " << by_id.at(7) << "\n";
    return readings[0] == 42 && sorted.begin()->first == 3
        && by_id.at(7) == 42 ? 0 : 1;
}
```

**Check:** which container makes `begin()->first` reliably return the smallest key? → *The map; the unordered map does not sort its keys.*

**If they follow up…**

- **Q:** why is `push_back` amortised-O(1) but not worst-case-O(1)? **A:** growing reallocates and move/copies every element — that one operation is O(n), but it happens geometrically less often, so the average cost per push is O(1); a single push can still be O(n).
- **Q:** why use `at(7)` for the lookup? **A:** `at` accesses an existing value or throws when the key is missing. `operator[]` on a mutable map can insert a missing key.
- **Q:** why does `vector` invalidate iterators on `push_back` but `unordered_map` keeps references valid across a rehash? **A:** vector moves elements into a new buffer, so every reference/iterator into the old buffer dangles; unordered_map keeps nodes (each element separately allocated), so references stay valid — only iterators (bucket order) change.
- **Q:** does `std::vector<bool>` give you a `bool&`? **A:** no. This specialization can pack values into bits and use a proxy object that reads or writes an individual bit.

### smart pointers

Before passing a pointer around, decide who is responsible for deleting its object. Ownership can stay with one caller, be shared, or be absent from a pointer that merely observes.

1. `<memory>` provides `std::make_unique<T>(...)`, which creates an object with one `std::unique_ptr<T>` owner. Moving the owner transfers that responsibility.
2. A `std::shared_ptr<T>` shares responsibility through a **control block**. Copying the pointer adds an owner, and the last owner to release it destroys the object.
3. A `std::weak_ptr<T>` is an observer. `lock()` tries to acquire a shared owner: it succeeds while the object still has an owner and returns an empty pointer once ownership expires.

```cpp
#include <iostream>  // std::cout writes text to standard output.
#include <memory>    // make_unique, shared_ptr, weak_ptr
#include <utility>   // std::move lets the shared_ptr constructor take ownership.

int main() {
    auto only = std::make_unique<int>(42);         // step 1: a single owner.
    std::shared_ptr<int> owner = std::move(only);  // step 2: shared ownership via a control block.
    std::weak_ptr<int> watch = owner;              // step 3: observer, no ownership.
    const bool could_read = watch.lock() == owner; // step 3: lock acquires a shared owner.
    std::cout << "lock() while owned: " << (could_read ? "shared owner" : "empty") << "\n";
    owner.reset();
    std::cout << "lock() after reset: " << (watch.lock() ? "shared owner" : "empty") << "\n";
    return !only && could_read && !watch.lock() ? 0 : 1;
}
```

**Choosing an observer.** Use a raw pointer `T*` for a borrow whose lifetime
is guaranteed elsewhere, such as a synchronous call where the caller keeps the
object alive until the call returns. The pointer carries an address; it does
not become null when the object dies.

Use `std::weak_ptr<T>` when a shared object's lifetime may end before the
observer uses it, such as a callback that runs later. `lock()` checks for a
remaining owner and acquires shared ownership in one operation. Keep the
returned `shared_ptr` for the whole access; if it is empty, skip the access.
In the example, the first `lock()` succeeds, and its temporary owner is
released at the end of that statement. After `owner.reset()` there is no
owner left, so the second `lock()` returns empty.

**Check:** why is the second `lock()` empty even though `watch` still exists? → *The observer keeps no ownership. `reset()` removed the last owner.*

**If they follow up…**

- **Q:** what if two objects each hold a `shared_ptr` to the other? **A:** their ownership counts may never reach zero. Make a non-owning relationship, such as a back-reference, a `weak_ptr`.
- **Q:** can a weak observer keep memory allocated? **A:** it can keep the control block alive. When `std::make_shared<T>` combines the object and control block in one allocation, that allocation can stay reserved even after the object's destructor runs.
- **Q:** does sharing ownership make writes to the pointed-to value thread-safe? **A:** no. The ownership bookkeeping and accesses to the object are separate.

### algorithms over loops

Two sensors report `42`. You want readings sorted by value, but tied reports should stay in arrival order. A sorting algorithm can express that requirement.

1. An **iterator** is a position in a sequence. `begin()` and `end()` give a half-open range: the first position is included and the end position is past the last element.
2. The comparison function returns `true` when its first argument should precede the second. Here it only looks at the value, so the two reports of `42` compare as equivalent.
3. `std::stable_sort` from `<algorithm>` preserves the arrival order of equivalent readings. `std::sort` also sorts by value but gives no guarantee about the order of ties.

```cpp
#include <algorithm>  // std::stable_sort
#include <array>      // std::array<T, N>, a fixed-size sequence
#include <iostream>   // std::cout writes text to standard output.

struct Reading { int value; char sensor; };

int main() {
    std::array<Reading, 3> data{{{42, 'B'}, {39, 'C'}, {42, 'A'}}};
    std::stable_sort(data.begin(), data.end(), [](Reading left, Reading right) {
        return left.value < right.value;  // step 2: true when left precedes right.
    });  // step 3: stable keeps equal values in arrival order.
    std::cout << "sorted sensors: " << data[0].sensor << data[1].sensor << data[2].sensor << "\n";
    return data[0].sensor == 'C' && data[1].sensor == 'B'
        && data[2].sensor == 'A' ? 0 : 1;
}
```

**Check:** what does stability guarantee about `B` and `A`? → *`B` stays before `A` because they have equal values and `B` arrived first.*

**If they follow up…**

- **Q:** can sorting use a linked list's iterators? **A:** `std::sort` and `std::stable_sort` both need random-access iterators, which can jump directly to an offset. `std::list` provides its own `sort()` instead.
- **Q:** can you pass old vector iterators after a reallocation? **A:** no. Obtain new iterators from the current buffer before calling an algorithm.

### string_view & span

If a function only needs to examine a few readings, copying the collection is unnecessary. Give it a window over the existing storage and make sure the owner stays alive.

1. `std::string_view` from `<string_view>` describes a sequence of characters. A string literal can back a view for the whole program; a local string generally cannot.
2. `std::span<const int>` from `<span>` describes a contiguous sequence of integers that this view can't modify. It can refer to an array or a vector without copying the elements.
3. Copying either view copies its description, not the data. The owner still decides the storage lifetime, so resizing an owning vector can invalidate a span into it.

```cpp
#include <iostream>
#include <span>
#include <string_view>

int main() {
    const std::string_view field = "reading";  // step 1: describes characters, no copy.
    int readings[] = {39, 42};
    const std::span<const int> window{readings};  // step 2: read-only window over storage.
    readings[0] = 41;  // step 3: the owner can still change the data.
    std::cout << "field.size() = " << field.size() << ", window[0] = " << window[0] << "\n";
    return field.size() == 7 && window[0] == 41 ? 0 : 1;
}
```

**Check:** why does `window[0]` change even though the span is read-only? → *It accesses the array's actual element. The array owner can still update it.*

**If they follow up…**

- **Q:** what is the classic `string_view` dangling trap? **A:** building a view from a temporary `std::string` (e.g. returning a `string_view` of a local string) — the view does not extend the temporary's lifetime, so it dangles the moment the temporary dies.
- **Q:** can a `string_view` be built from a non-null-terminated buffer? **A:** yes — from `(ptr, len)` or from a `std::string`; unlike C strings, no NUL terminator is required.
- **Q:** is there a `string_view` equivalent for non-contiguous ranges? **A:** no — `span` requires contiguous storage; for a general range use the range itself (a `begin`/`end` pair) — range-based algorithms accept it directly.

---

## Part 4 — Modern library features (C++20–26)

_The chapter-specific machinery — each one gets its own chapter below._

### concepts

A generic `sum` should accept values you can add. Without a constraint, the compiler may only discover the problem when it tries to compile the function body for an unsuitable type.

1. A **concept** gives a name to a compile-time test on a type. `Addable<T>` checks whether `a + b` can be formed with two expressions of type `T`.
2. In `requires(T a, T b) { a + b; }`, `a` and `b` are placeholders. The compiler checks the expression for validity; it doesn't create the objects or run an addition.
3. `template<Addable T>` applies that test while choosing a function. If the test fails, that overload is not a candidate.

```cpp
#include <iostream>  // std::cout writes text to standard output.

template<class T>
concept Addable = requires(T a, T b) { a + b; };  // step 1/2: names the compile-time test.

template<Addable T>  // step 3: only Addable types are candidates.
constexpr auto sum(T a, T b) { return a + b; }

struct ReadingId { int value; };

int main() {
    static_assert(Addable<int> && !Addable<ReadingId>);
    static_assert(sum(40, 2) == 42);
    std::cout << "sum(40, 2) = " << sum(40, 2) << "\n";
    return sum(40, 2) == 42 ? 0 : 1;
}
```

**Check:** does `ReadingId` pass just because its member `value` is an `int`? → *No. The test asks whether two whole `ReadingId` objects can be added; the struct doesn't define that operation.*

**If they follow up…**

- **Q:** how does this compare with SFINAE? **A:** substitution failure is not an error (SFINAE) can also drop unsuitable overloads. A named constraint states the requirement directly and can make a failure easier to diagnose.
- **Q:** does this concept guarantee the result is also `T`? **A:** no. It only tests the expression. That's why the example lets `auto` deduce the result type.
- **Q:** does passing a concept prove the operation behaves as intended? **A:** no. For example, a comparator can return `bool` for every pair and still return `true` when comparing an element with itself. [Chapter 01 §1.9.1](../01-concepts-geometry/README.md#191-structural-concepts-a-match-is-not-a-proof-of-behavior) shows what structural checking can prove and when to add an explicit opt-in or opt-out.

### std::ranges

To report readings above 40, you could build a second collection of matches. A range pipeline lets you describe the selection and only find matches as the caller asks for them.

1. A **range** gives you a start and an end. The `readings` array is the source range; the `|` passes it to an adaptor from `<ranges>`.
2. `std::views::filter(predicate)` wraps the source. The predicate is the function that answers “keep this reading?” When the loop begins, the filter skips `39`, yields `42`, skips `40`, and yields `45`.
3. `std::ranges::to<std::vector>()` is a C++23 way to collect the view into an owning container when you do want to keep the results.

```cpp
#include <iostream>  // std::cout writes text to standard output.
#include <ranges>    // std::views::filter

int main() {
    const int readings[]{39, 42, 40, 45};  // step 1: the source range.
    auto hot = readings | std::views::filter([](int n) { return n > 40; });  // step 2: lazy filter.
    int total = 0;
    for (int value : hot) total += value;  // step 2: finds matches while traversing.
    std::cout << "sum of filtered readings = " << total << "\n";
    return total == 87 ? 0 : 1;
}
```

**Check:** does constructing `hot` create a new array containing `42` and `45`? → *No. The filter finds those values while traversing the original array.*

**If they follow up…**

- **Q:** are all views non-owning? **A:** no. This one refers to `readings`, but views such as `std::ranges::owning_view` hold their source.
- **Q:** is asking for the first match always cheap? **A:** no. The filter may have to examine every source element, especially if none match.

### coroutines

A caller wants one reading now and might ask for more later. A coroutine can pause in the middle of its body, give the caller a value, then continue from that same spot.

1. `std::generator<int>` from `<generator>` is a C++23 sequence whose values are produced on demand. Calling `readings()` creates the generator; iteration starts the body.
2. The first `co_yield` supplies `sample` (40) and pauses. Moving to the next element resumes just after that yield, increments `sample`, and delivers 41.
3. The coroutine **frame** is the state that survives a pause, including the resume point and locals needed afterward. A generator owns its coroutine state and cleans it up when destroyed.

```cpp
#include <generator>
#include <iostream>  // std::cout writes text to standard output.

std::generator<int> readings() {
    int sample = 40;
    co_yield sample;  // step 1/2: supplies 40 and pauses.
    ++sample;         // step 2: runs only when resumed.
    co_yield sample;  // step 2: delivers 41 after resuming.
}

int main() {
    auto source = readings();  // step 1: creates the generator; iteration starts the body.
    auto it = source.begin();
    std::cout << "first value = " << *it << "\n";  // step 1/2: 40, paused at the first yield.
    if (*it != 40) return 1;
    ++it;               // step 2: resumes just after the first yield.
    std::cout << "second value = " << *it << "\n";  // step 2: 41 after resuming.
    return *it == 41 ? 0 : 1;
}
```

**Check:** if the consumer stops after `40`, does `++sample` run? → *No. The coroutine is paused at the first yield and will only reach the increment if resumed.*

**If they follow up…**

- **Q:** does a coroutine automatically start a background thread? **A:** no. This generator runs on the thread advancing its iterator. A scheduler can arrange other execution for a task; coroutine syntax alone doesn't do it.
- **Q:** how does `co_await` differ from this `co_yield`? **A:** `co_await` asks an awaitable object whether to pause and how to resume; it may be ready immediately. This generator's `co_yield` hands a sample to its consumer and pauses.
- **Q:** does every frame require a heap allocation? **A:** no. A compiler can omit the allocation when it can safely place the coroutine state in its caller.

### consteval

A configuration written into the program can be checked before the program ever runs. Here a positive compile-time threshold is allowed; a negative one is rejected at the call.

1. `consteval` makes `checked_threshold` an immediate function. Its direct calls in ordinary code must be evaluated as constant expressions.
2. `checked_threshold(40)` returns normally and gives a usable constant. If you substitute `-1`, the call reaches `throw`, which makes this constant evaluation fail.
3. For a value typed by a user at runtime, use a runtime check instead. Chapter 04 applies the same idea to parsing a configuration string known during the build.

```cpp
#include <iostream>  // std::cout writes text to standard output.

consteval int checked_threshold(int value) {  // step 1: immediate function.
    if (value <= 0) throw "threshold must be positive";  // step 2: -1 fails constant evaluation.
    return value;
}

int main() {
    constexpr int threshold = checked_threshold(40);  // step 2: returns a usable constant.
    static_assert(threshold == 40);
    std::cout << "threshold = " << threshold << "\n";
    // checked_threshold(-1);  // step 2/3: uncomment to see the compile-time rejection.
    return threshold == 40 ? 0 : 1;
}
```

**Check:** could a runtime `try`/`catch` recover from the commented-out call? → *No. The program fails to compile because the call can't produce a constant expression.*

**If they follow up…**

- **Q:** can a `constexpr` function do the same validation? **A:** yes in a context that requires a constant expression, such as this initializer. `consteval` also requires constant evaluation at direct calls that would otherwise be allowed to run at runtime.
- **Q:** what's the cost of validating a large configuration during compilation? **A:** it adds build work and may hit compiler limits on evaluation steps or recursion.

### std::expected&lt;T,E&gt;

If a sensor reading can be negative, `-1` can't safely mean both “a real reading” and “failed.” The return value needs two distinguishable states.

1. `std::expected<T, E>` from `<expected>` holds either a success value of type `T` or an error of type `E`. Here the two types are `int` and `ReadingError`.
2. Returning `value` puts the result in its success state. Returning `std::unexpected(ReadingError::out_of_range)` puts it in its error state.
3. Test `has_value()` before using `*result` for the reading. If the result holds an error, use `error()` to see why.

```cpp
#include <expected>  // std::expected, std::unexpected
#include <iostream>  // std::cout writes text to standard output.

enum class ReadingError { out_of_range };

std::expected<int, ReadingError> validate(int value) {  // step 1: success int or error.
    if (value < -60 || value > 70)
        return std::unexpected(ReadingError::out_of_range);  // step 2: error state.
    return value;  // step 2: success state.
}

int main() {
    const auto cold = validate(-1);
    const auto invalid = validate(100);
    std::cout << "validate(-1): has_value = " << cold.has_value() << ", value = " << *cold << "\n";
    std::cout << "validate(100): has_value = " << invalid.has_value()
              << ", error is out_of_range: " << (invalid.error() == ReadingError::out_of_range ? "yes" : "no") << "\n";
    return cold.has_value() && *cold == -1 && !invalid.has_value()  // step 3: test before use.
        && invalid.error() == ReadingError::out_of_range ? 0 : 1;
}
```

**Check:** why are `-1` and `100` distinguishable? → *`-1` is stored as an integer success value. `100` produces a result in the error state with a named reason.*

**If they follow up…**

- **Q:** `expected` vs `optional`? **A:** `std::optional<T>` from `<optional>` says value or no value. `expected` carries a reason when there is no successful result.
- **Q:** what if the caller skips the check? **A:** the compiler doesn't force a check. `value()` throws `std::bad_expected_access<E>` on error; dereferencing with `*` requires the success state and is not a throwing accessor.
- **Q:** how do you chain another operation? **A:** `transform(f)` maps a success value, `and_then(f)` calls a function that returns another `expected`, and `or_else(f)` handles the error branch.

### strong types (newtypes)

Adding a distance to a duration makes no sense, but if both are plain `double`, the compiler can't tell them apart.

1. `Meters` and `Seconds` are separate types even though both store a `double`. The names now carry meaning that the compiler can use.
2. `operator+(Meters left, Meters right)` defines that one combination. It adds the two underlying numbers and wraps the result back into `Meters`.
3. With no overload for mixed units and no implicit conversion between them, `distance + duration` has no matching operation.

```cpp
#include <iostream>  // std::cout writes text to standard output.

struct Meters { double value; };  // step 1: distinct types storing a double.
struct Seconds { double value; };

constexpr Meters operator+(Meters left, Meters right) {  // step 2: defines that one combination.
    return Meters{left.value + right.value};
}

int main() {
    constexpr Meters distance = Meters{40} + Meters{2};
    static_assert(distance.value == 42);
    std::cout << "distance.value = " << distance.value << "\n";
    // auto mixed = distance + Seconds{2};  // step 3: no matching operator.
    return distance.value == 42 ? 0 : 1;
}
```

**Check:** why doesn't C++ add `Seconds{2}.value` for you? → *The expression passes a `Seconds` object. Access to its member or any conversion must be explicitly requested or defined.*

**If they follow up…**

- **Q:** does the compiler insert a runtime units check? **A:** no. Overload selection rejects unsuitable types at compile time. The wrapper does not guarantee a particular object size or binary layout.
- **Q:** how do you stop implicit conversions? **A:** make the constructor `explicit`, expose a named accessor, and define operators only where they are meaningful — never convert implicitly back to the underlying type.
- **Q:** newtype vs enum? **A:** a scoped `enum class` gives a distinct type but carries no operations or data; a newtype wraps a value and can define the full operator set — enums for fixed named constants, newtypes for quantities.

### atomics & memory order

One thread fills in a reading and another consumes it. The consumer has to learn that the reading is ready before accessing the non-atomic value.

1. `std::atomic<bool>` from `<atomic>` provides atomic operations on the `ready` flag. That alone doesn't protect the separate integer `reading`.
2. The producer writes `42` and then uses a **release store** on `ready`. The consumer repeats an **acquire load** until it observes the `true` from that store.
3. When the acquire sees the released value, the two operations synchronize. The earlier `reading = 42` is ordered before the consumer's later read of `reading`.

```cpp
#include <atomic>   // std::atomic, memory-order constants
#include <iostream> // std::cout writes text to standard output.
#include <thread>   // std::jthread, std::this_thread::yield

int main() {
    int reading = 0;                 // step 1: a non-atomic value that needs ordering.
    std::atomic<bool> ready{false};  // step 1: the atomic flag alone doesn't protect reading.
    std::jthread producer([&] {
        reading = 42;
        ready.store(true, std::memory_order_release);  // step 2: release store publishes.
    });
    while (!ready.load(std::memory_order_acquire))  // step 2/3: acquire load synchronizes.
        std::this_thread::yield();
    std::cout << "reading = " << reading << "\n";
    return reading == 42 ? 0 : 1;
}
```

**Check:** what breaks if both flag operations use `std::memory_order_relaxed`? → *The flag is still atomic, but it no longer establishes the ordering needed to read the separate integer without a data race.*

**If they follow up…**

- **Q:** why does `yield()` appear in the loop? **A:** it gives the scheduler a chance to run another thread; it doesn't publish data. The acquire load provides the ordering.
- **Q:** when is relaxed ordering enough? **A:** for an independent counter when you only need the update itself to be atomic, such as counting completed readings without publishing the readings.
- **Q:** what does `seq_cst` add? **A:** sequentially consistent operations also participate in a single total order. That doesn't turn unrelated loads and stores into a single atomic transaction.

### RAII

A function locks a mutex and then discovers invalid data. It must unlock the mutex whether it returns normally, returns early, or throws.

1. **Resource Acquisition Is Initialization (RAII)** ties responsibility for a resource to an object's lifetime. Here `std::lock_guard`, from `<mutex>`, locks a `std::mutex` when the guard is created.
2. At the closing brace, or if a return or exception leaves the scope, the fully constructed guard is destroyed. Its destructor unlocks the mutex.
3. Declare the guard where the protection is needed. A lock guard around the whole function would also protect work that doesn't use the shared data.

```cpp
#include <iostream>  // std::cout writes text to standard output.
#include <mutex>     // std::mutex, std::lock_guard

bool store(std::mutex& mutex, int& reading, int value) {
    std::lock_guard guard(mutex);  // step 1: locks on creation (RAII).
    if (value > 70) return false;  // step 2: early return still destroys the guard -> unlocks.
    reading = value;
    return true;
}

int main() {
    std::mutex mutex;
    int reading = 0;
    const bool rejected = !store(mutex, reading, 100);
    const bool stored = store(mutex, reading, 42);
    std::cout << "first store rejected: " << (rejected ? "yes" : "no")
              << ", second stored: " << (stored ? "yes" : "no") << "\n";
    return rejected && stored && reading == 42 ? 0 : 1;
}
```

**Check:** why can the second `store` acquire the same mutex? → *The early return in the first call destroyed its guard and released the lock.*

**If they follow up…**

- **Q:** can you move a `std::lock_guard`? **A:** no. It is neither movable nor copyable. Some other RAII owners are movable, including `std::unique_ptr`.
- **Q:** what happens if a constructor fails halfway through? **A:** already-constructed members are destroyed, but the enclosing object's destructor does not run. Ownership in those members can still release resources already acquired.
- **Q:** does unlocking restore an interrupted update? **A:** no. Cleanup and rollback are separate. If an operation must leave state unchanged on failure, prepare the update first and commit it only when it can succeed.

---

## Interview rehearsal

One question per prompt. Answer each aloud, then check the answer and the
suggested chapters.

### Modern C++ by version

1. **Pick three or four features from each of C++20, C++23, and C++26.**
   For each, explain the problem it solves, show a short runnable example,
   name a cost or trade-off, and say when you would choose something else.
   Use these as starting points:
   - **C++20:** concepts, ranges, coroutines, `std::span`.
   - **C++23:** `std::expected`, `std::generator`, `std::mdspan`, `std::ranges::to`.
   - **C++26:** `std::inplace_vector`, `std::hive`, static reflection.
     Check feature support on the compiler and standard library you plan to use.

   *Answer:* This is a drill, not a recall. A strong answer names the problem
   each feature solves, gives a short example, names one cost, and says when
   you would choose something else. Worked example — concepts (C++20):
   problem: template errors are unreadable; example: a concept or `requires`
   clause; cost: extra compile-time checks and possible ambiguity; choose
   something else: a plain function when no type parameter is needed. Verify
   C++26 support on your toolchain before promising it.
2. **Separate the language feature from the library facility.** What did
   C++20 coroutines make possible, and what does C++23's `std::generator`
   add? When would a direct loop be simpler?

   *Answer:* Coroutines are a language feature: functions that can suspend
   with `co_await`/`co_yield`/`co_return` and resume later, with locals in a
   heap-allocated frame. `std::generator` is a C++23 library type built on
   coroutines: it exposes the suspended function as a lazy, single-pass range
   you can loop over and pipe into ranges. The library layer adds the range
   protocol and handle lifetime management. A direct loop is simpler when the
   sequence needs no suspension — it avoids the frame allocation.
3. **Defend one trade-off.** If you say a feature is cheaper, identify what
   it avoids (a copy, allocation, or runtime dispatch) and what the caller
   still has to do. How would you verify the claim?

   *Answer:* Checklist for the claim: what it avoids (a copy, an allocation,
   or a runtime dispatch); what the caller still owes (valid arguments,
   lifetime guarantees, correct ordering); and how to verify (count moves
   with a counting type, time a benchmark, or prove a property with
   `static_assert`). A trade-off you cannot verify is a guess.

### Construction, moves, and ownership

1. What determines the order in which class members are initialized? What
   happens if one member reads another that is declared later?

   *Answer:* Members initialize in declaration order within the class, never
   in the order of the constructor's member-init list (the compiler may warn
   about the mismatch). An initializer that reads a later-declared member
   reads it before it is initialized — undefined behavior for built-in types.
   Fix by reordering declarations or computing the shared value before the
   constructor.
2. What do `std::move` and `std::forward<T>` do by themselves? Why would a
   forwarding wrapper use one rather than the other?

   *Answer:* Both are casts, not moves. `std::move(x)` unconditionally casts
   to an rvalue, making `x` eligible for a move. `std::forward<T>(x)` casts
   to an rvalue only when `T` was deduced as an rvalue reference, so a
   forwarding wrapper preserves the caller's value category. Using
   `std::move` inside a wrapper would steal from lvalue callers.
3. How does RAII handle an early return or an exception? How can a resource
   member let its enclosing class follow the rule of zero?

   *Answer:* A fully constructed object with automatic storage is destroyed
   on every exit from its scope — normal return, early return, or exception
   unwind — so its destructor releases the resource deterministically. Rule
   of zero: hold every resource in a member that already manages itself
   (`std::vector`, `std::unique_ptr`, `std::lock_guard`, …). The
   compiler-generated special members are then correct; declare none.
4. What does a `std::shared_ptr` control block track? Why can sharing ownership
   be thread-safe without making writes to the managed object thread-safe?
   How would you break an ownership cycle?

   *Answer:* The control block holds atomic strong and weak counts, the
   deleter and allocator, and the managed object. Atomic count updates make
   sharing and breaking the last reference thread-safe, but the counts govern
   lifetime only — concurrent writes to the managed object still need your
   own synchronization. A cycle (each side holds a `shared_ptr` to the
   other) keeps both alive forever; break it with a `std::weak_ptr` and
   `lock()` to observe.

Review [Chapter 08: Resource management](../08-resource-management/README.md)
and [Chapter 09: Core C++](../09-core-cpp/README.md).

### Object model, generic code, and builds

1. Which override runs when a base constructor calls a virtual function on
   the object being built? Why does ordinary deletion through a base pointer
   need a virtual destructor when the object is actually derived?

   *Answer:* During a base constructor or destructor, the dynamic type is the
   class being constructed or destroyed, so the base's override runs — the
   derived override is never called. Deleting through a base pointer runs
   the base destructor; without a virtual destructor the derived part is not
   destroyed — undefined behavior. Give polymorphic bases a virtual
   destructor, or never delete through a base pointer.
2. When is a pointer downcast checked at runtime? How would you inspect a
   value's bits without reading its storage through an incompatible pointer?

   *Answer:* `dynamic_cast` checks at runtime through RTTI; the source must
   be polymorphic, and a failed pointer cast yields `nullptr`. `static_cast`
   downcasts are unchecked — a wrong type is undefined behavior. To inspect
   bits safely, use `std::bit_cast<T>(v)` (C++20), which copies the
   representation into a same-size trivially-copyable type. Reading storage
   through an incompatible pointer violates strict aliasing.
3. Which of `constexpr`, `consteval`, and `constinit` constrains a function
   call, and which constrains initialization of a variable? Give a use for each.

   *Answer:* `constexpr` on a function permits constant-expression use but
   still allows runtime calls. `consteval` makes every call a constant
   expression — no runtime fallback. `constinit` applies to variables and
   guarantees constant initialization, before any dynamic initialization
   runs. Use `constexpr` for compile-time-or-runtime utilities, `consteval`
   for validation that must happen at compile time, and `constinit` for
   globals that must be ready first.
4. What is a translation unit? Why are template definitions usually visible in
   headers, and how does a missing definition at link time differ from a type error?

   *Answer:* A translation unit is one `.cpp` plus everything it includes
   after preprocessing — compiled independently. Template definitions live in
   headers so every using translation unit can instantiate them. A type error
   is diagnosed by the compiler within one TU; a missing definition fails at
   link time, when the linker cannot join a reference to its symbol — the
   code compiled, but the pieces were never connected.

Review [Chapter 01: Concepts](../01-concepts-geometry/README.md),
[Chapter 04: Compile-time evaluation](../04-consteval-dsl/README.md), and
[Chapter 09: Core C++](../09-core-cpp/README.md).

### Standard library and performance

1. Why might a vector copy its existing elements when it reallocates even
   though the element type has a move constructor? What changes if copying
   is unavailable?

   *Answer:* On reallocation, vector transfers elements to the new storage.
   It moves only when the move constructor is `noexcept`; otherwise it copies
   if it can, because copying preserves the strong exception guarantee
   (`move_if_noexcept`). For a move-only type with no copy, vector must move
   even if the move constructor can throw.
2. Which vector iterators are invalidated by an append with and without
   reallocation? What happens to iterators and references when an unordered
   map rehashes?

   *Answer:* A vector append with reallocation invalidates every iterator,
   pointer, and reference; without reallocation, existing iterators stay
   valid and only `end()` may change. An unordered map rehash invalidates all
   iterators but keeps references and pointers to elements valid, because
   nodes are stable. Erase invalidates only the erased element's iterators
   and references.
3. Why can iteration through a vector be faster than iteration through a
   linked list despite both taking linear time? What would you measure?

   *Answer:* Both are O(n), but vector elements are contiguous: iteration is
   sequential, prefetchable, and cache-friendly. List nodes are scattered:
   every step is a pointer chase and a likely cache miss. Measure wall-clock
   time over a large container, cache misses, and instructions per element —
   not the asymptotic class.
4. When is capturing by reference in a lambda safe? What flexibility does
   `std::function` add when storing a callback, and what can it cost?

   *Answer:* A by-reference capture is safe only while every referent outlives
   the lambda's last call — join threads before their scope ends, and never
   return a by-reference lambda. `std::function` erases the callable's type,
   so one type can store different callbacks, own them, and cross interfaces.
   The cost is type-erasure indirection and possible heap allocation when
   captures are large.

Review [Chapter 02: Ranges](../02-ranges-stream/README.md) and
[Chapter 09: Core C++](../09-core-cpp/README.md).

### Concurrency

1. When does an acquire load make a producer's earlier writes visible to
   the consumer? When would relaxed ordering be enough instead, and what
   does sequential consistency add?

   *Answer:* A release store publishes every write the storing thread made
   before it; an acquire load that reads the released value synchronizes-with
   that store, so the consumer observes those writes. Relaxed ordering
   suffices for independent counters or flags with no data to publish.
   Sequential consistency adds a single global order observed by every thread
   — stronger than pairwise acquire/release synchronization.
2. Why can `compare_exchange_weak` fail even when its expected value still
   matches? What must the retry loop do after a failed exchange?

   *Answer:* `compare_exchange_weak` may fail spuriously — even when the
   expected value matches — because on LL/SC architectures a spurious failure
   is cheaper. The retry loop must re-read the current value and try again; a
   failure does not prove the value changed. Use the strong form when failure
   must mean a real mismatch.
3. Why recheck a condition-variable predicate after waking? Can a
   notification alone tell you that there is work to do?

   *Answer:* A notification is only a hint: wakeups can be spurious, and
   another thread may take the work between the notification and your wake.
   The lock and predicate are the source of truth, so wait with a predicate
   (`cv.wait(lock, pred)`) or recheck in a loop under the lock.
4. In a single-producer, single-consumer queue, who writes each index?
   Which operation publishes a new element, and what must happen before
   its slot can be reused?

   *Answer:* Each index has exactly one writer: the producer writes only the
   write index, the consumer writes only the read index. The producer's
   release store on the write index publishes the element stored before it;
   the consumer's acquire load observes it. A slot can be reused only after
   the producer's acquire load sees the consumer's release store on the read
   index — proof that the read finished.

Review [Chapter 06: Concurrency](../06-concurrency-lockfree/README.md).

*Next: the [dictionary](dictionary.md) — every important standard name and keyword, defined by signature.*
