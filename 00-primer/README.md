# 00 — The C++ Primer

> Modern C++ gives you ways to say what your data means, who keeps it alive, and
> how to work with it. This primer connects those decisions before teaching the syntax.

## The big picture: from text to a result

Imagine a program that reads temperature readings and shows the numbers above 40.
It receives `"42"` and `"oops"` as text. It accepts `42`, reports that `"oops"`
isn't a number, and keeps `42` for later. When it shows the readings above 40,
it can scan the stored numbers without making a second collection.

Each part of the primer answers a question about that same program:

1. **[What does a piece of code mean?](#part-1--core-c-language)** The core language
   distinguishes the text `"42"` from the integer `42`. It also lets you tell
   whether an operation works with an existing number or produces a new one.
2. **[Where does the data live, and for how long?](#part-2--core-c-object-model)**
   Once the program stores `42`, other code can refer to that stored number.
   Those references can only be used while the number is still there. This is
   the object model: what exists in memory and how long it can be used.
3. **[What tools are already available?](#part-3--core-c-standard-library)**
   A standard-library container can own all the readings. A *view* lets another
   part of the program read the same data without copying or owning it.
4. **[How do the pieces fit together?](#part-4--modern-library-features-c2026)**
   Modern C++ can represent “number or reason for failure” as one result, and can
   express “show only readings above 40” as a filter that runs as you read it.

**Check:** If the program discards the collection, can a view still read `42`?
→ *No. The collection owns the reading; the view only gives access to it.*

## How to read the primer

On your first pass, read the walkthrough and example in each card. Come back
for the interview follow-ups when you can explain the idea in your own words.
You can also take the big picture straight into
[Chapter 01](../01-concepts-geometry/README.md) and return to the relevant part
whenever a term slows you down.

Each card gives you four things:

1. a **plain-English walkthrough** (numbered steps),
2. a tiny **example** you can compile,
3. the **cost / pitfall** to remember, and
4. an **"if they follow up…"** chain — the next question an interviewer asks, with the
   precise answer.

The companion [dictionary](dictionary.md) defines every important standard name and
keyword by signature — `reinterpret_cast`, `std::move`, memory orders, and the rest —
because interviewers ask about these *by name*.

---

## Part 1 — Core C++: language

_The grammar and semantics every chapter leans on: values, lifetimes, and the compile-time machine._

### value categories & lifetimes

1. **Classify the expression** (not the variable): if `&e` is well-formed, `e` is an **lvalue** — the name `x`, or `*p`, both denote an object with identity.
2. If `e` denotes only a value with no identity, it's a **prvalue** — `make()`, `x + y`, `T{}`.
3. If `e` denotes an object you're allowed to move from, it's an **xvalue** — `std::move(x)` is exactly this.
4. **Object lifetime** is separate: the window from an object's construction to its destruction. Any expression that denotes an object outside that window is UB.

```cpp
int x = 42;
int&  r = x;              // x: lvalue expr -> r refers to the object x names
int&& q = std::move(x);   // std::move(x): xvalue -> q binds to x's object
auto  s = make();         // make(): prvalue -> s initializes from its value
int*  p = &x;             // ok: x has identity
// int* d = &make();      // ill-formed: a prvalue has no identity
```

**Cost / pitfall:** `std::move(x)` moves nothing — it only re-casts `x` (an lvalue) to an xvalue so a move ctor becomes eligible. And keeping `r`/`p`/`q` past the object's lifetime dangles; the compiler won't stop you.

**If they follow up…**

- **Q:** is the object itself an lvalue? **A:** no — the classification belongs to *expressions*: the name `x` is an lvalue expression denoting an object; the object has identity, it is not "an lvalue".
- **Q:** what other expressions are xvalues besides `std::move`? **A:** any `static_cast<T&&>`, and member access on an xvalue/rvalue object keeps the xvalue category — the object expression's category carries through the `.` operator:

  ```cpp
  struct S { int m; };
  S&& f();            // f() is an xvalue
  void sink(int&);    // lvalue overload
  void sink(int&&);   // xvalue overload
  S s;
  sink(s.m);          // s.m   is an lvalue  -> sink(int&)
  sink(f().m);        // f().m is an xvalue  -> sink(int&&)
  ```

  But "keeps the xvalue" is **not** "you may assign to it": the left operand of the built-in `=` must be a modifiable *lvalue*, so `f().m = 1;` is ill-formed — an xvalue member binds to `T&&`, it cannot be overwritten.
- **Q:** can a prvalue bind to `const T&`? **A:** yes — the temporary is materialized and its lifetime extended to the reference's; that is how `void f(const T&)` accepts `f(42)`.

### type deduction & reference binding

1. **Reference binding** is fixed by the reference's type, not the argument's: `T&` binds lvalues of type T only; `const T&` binds lvalues and rvalues (and extends a bound temporary's lifetime); `T&&` binds rvalues only.
2. **Reference collapsing** decides what reference-to-reference becomes: `& &`, `& &&`, `&& &` all collapse to `&`; only `&& &&` stays `&&` — that is why a forwarding reference bound to an lvalue becomes an lvalue reference.
3. **`auto` is template deduction in disguise:** `auto` ≡ by-value parameter, `auto&` ≡ `T&`, `const auto&` ≡ `const T&`, `auto&&` ≡ forwarding reference. Same rules, same failures.
4. **Template deduction cases** (verified on MSVC 14.44): by-value `f(T)` strips top-level const — `f(ci)` deduces `T = int`; `g(const T&)` deduces `T = int` from const and non-const lvalues alike; forwarding `h(T&&)` deduces `T = int&` from an lvalue, `T = int` from an rvalue; `k(T&)` plus an rvalue is a hard compile error; arrays decay — `f(arr)` deduces `T = int*`.

```cpp
template<class T> void f(T);        f(ci);  // T = int   (const stripped)
template<class T> void g(const T&); g(ci);  // T = int
template<class T> void h(T&&);     h(i);   // T = int& (collapses)
                                   h(1);   // T = int
template<class T> void k(T&);      k(1);   // ERROR: lvalue ref, rvalue arg
```

**Cost / pitfall:** `auto& r = make();` does not compile (an lvalue ref cannot bind a prvalue), and `auto x = v;` silently copies — deduction picks the type, you don't get a vote.

**If they follow up…**

- **Q:** difference between `decltype(x)` and `decltype((x))`? **A:** the first gives the declared type `T`; the extra parentheses make the expression a named lvalue, so the second gives `T&` (`const T&` for a const name).
- **Q:** why does `auto& r = make();` fail but `auto&& rr = make();` compile? **A:** `auto&` is `T&` — an lvalue ref cannot bind a prvalue; `auto&&` deduces `T = U`, which collapses to `U&&` and binds.
- **Q:** what does `f(T&&)` deduce from a string literal? **A:** the literal is an lvalue array, so `T` deduces as `const char (&)[N]` — an lvalue ref to the array; that is how the ch04 constructor sees `N`.

### the four casts: one job each

1. **`static_cast<T>(v)`** names the target type `T`. It handles conversions such as `double` to `int` (discarding the fractional part) and permitted downcasts from base to derived. A downcast to the wrong derived type is undefined behavior (UB).
2. **`dynamic_cast<T>(v)`** checks a downcast at runtime using runtime type information (RTTI). The source class must be polymorphic (have a virtual function). On mismatch a pointer cast returns `nullptr`; a reference cast throws `std::bad_cast` (declared in `<typeinfo>`).
3. **`reinterpret_cast<T>(v)`** can convert a pointer to a different pointer type without converting the pointed-to object. Using that pointer to read an incompatible type can violate strict aliasing. To copy a value's bit representation into a suitable same-size, trivially copyable type, use C++20's `std::bit_cast<T>(v)` from `<bit>`.
4. **`const_cast<T>(v)`** can remove `const` from a pointer or reference. In the example, `view` refers to the non-const `value`, so the write is legal. Writing to an object that was actually declared `const` is UB.

```cpp
struct Base { virtual ~Base() = default; };
struct Derived : Base {};

int main() {
    constexpr int n = static_cast<int>(3.99);
    static_assert(n == 3);
    Derived object;
    Base* base = &object;
    Base plain;
    int value = 1;
    const int& view = value;
    const_cast<int&>(view) = 2;
    return dynamic_cast<Derived*>(base) == &object &&
           dynamic_cast<Derived*>(&plain) == nullptr && value == 2 ? 0 : 1;
}
```

**Cost / pitfall:** a checked downcast can cost runtime work; an unchecked downcast requires you to prove the object's type yourself. See [Chapter 09 §9.4–9.5](../09-core-cpp/README.md#95-casts--keywords-one-job-each) for more examples.

**If they follow up…**

- **Q:** why check the result of a pointer `dynamic_cast`? **A:** a mismatch returns `nullptr`, so only dereference the result after checking it.
- **Q:** does `reinterpret_cast<float*>(&value)` make `value` a `float`? **A:** no. The original object is still an `int`; reading it as a `float` violates the type-access rules.
- **Q:** what if `value` were declared `const int`? **A:** the `const_cast` could still compile, but writing through its result would be UB.

### keywords with more than one meaning

1. **`inline`** — an exception to the one-definition rule (ODR): a function or variable can have matching definitions in multiple translation units under the ODR's conditions. The compiler may inline calls with or without this specifier.
2. **`static`** — four meanings: namespace scope (internal linkage), function scope (persistent local, with dynamic initialization on first execution of the declaration), static data member (shared by instances), static member function (no `this`).
3. **`volatile`** — makes accesses through a volatile-qualified expression observable, useful for interfaces such as memory-mapped hardware. It gives no atomicity or synchronization between threads.
4. **`mutable`** — a member that may be modified inside a `const` method: bookkeeping (counters, caches, mutexes) that does not change the object's observable state.
5. **`explicit`** — the constructor takes one argument but refuses implicit conversion: `Counter(2)` works, `Counter c = 2;` is ill-formed.
6. **`override` / `final`** — `override` makes the compiler verify you really override a base virtual; `final` seals a method (no further overriding) or a class (no further derivation) — and lets the compiler devirtualize.
7. **`noexcept`** — declares that exceptions cannot escape the function. If one does, C++ calls `std::terminate()` (the termination handler, declared in `<exception>`). The `noexcept` operator, as in `noexcept(f())`, checks whether a call is potentially throwing without running it.

```cpp
struct Base { virtual int draw() const { return 0; } };
struct Circle final : Base {
    int draw() const override { return 1; }
};
struct Counter {
    int value;
    explicit Counter(int initial) : value(initial) {}
    mutable int hits = 0;
    int read() const { ++hits; return value; }
};

int main() {
    const Counter counter(2);
    const Circle circle;
    const Base& base = circle;
    return counter.read() == 2 && counter.hits == 1 && base.draw() == 1 ? 0 : 1;
}
```

**Cost / pitfall:** protect shared mutable state with atomics or a mutex. `volatile` does not make a shared flag safe to read while another thread writes it.

**If they follow up…**

- **Q:** what are the four meanings of `static`? **A:** namespace-scope internal linkage; function-local static storage (initialized once, thread-safely since C++11); a static data member (one per class); a static member function (no `this`). None of them means "fast".
- **Q:** can a `noexcept` function catch an exception internally? **A:** yes; termination occurs only if the exception escapes the function.
- **Q:** when does `override` earn its keep? **A:** it turns silent bugs into compile errors — a typo'd signature would otherwise hide as a new non-overriding function instead of overriding.

### classic traps: the quick-fire list

The five traps interviewers fire, each with its mechanism — and the card that proves it in depth:

1. **Reading an uninitialized local `int`** — `int x;` gives you no usable value. Reading it is undefined behavior through C++23; C++26 classifies this ordinary local-variable case as erroneous behavior. Write `int x{}` for zero.
2. **Data races on non-atomics** — two threads touch the same memory, at least one writes, no synchronization → UB, not "slow". See *atomics & memory order*.
3. **`const_cast` on a truly-const object** — writing through it is UB; legal only when the object was never const (casts card).
4. **Strict-aliasing violations** — punning via `reinterpret_cast` + dereference is UB; use `std::bit_cast` or `memcpy`. See *the object model*.
5. **Iterator invalidation** — `push_back` may reallocate; every iterator and reference into the old buffer dangles. See *algorithms over loops*.

```cpp
#include <vector>  // std::vector is a resizable contiguous array.

int main() {
    int x{};
    std::vector<int> values{1, 2};
    values.push_back(3);             // Append before taking an iterator.
    auto first = values.begin();     // Get the iterator for the current buffer.
    return x == 0 && *first == 1 ? 0 : 1;
}
```

**Cost / pitfall:** invalidation itself is safe. The bug is using an iterator after it has been invalidated. A clean compile or a passing Debug run cannot prove these bugs are absent.

**If they follow up…**

- **Q:** what can help you find these bugs? **A:** AddressSanitizer can catch many out-of-bounds and use-after-free accesses; ThreadSanitizer detects data races. UndefinedBehaviorSanitizer checks selected UB cases, and Valgrind's Memcheck can flag uses of uninitialized values.
- **Q:** does `push_back` always invalidate `first`? **A:** it invalidates iterators to existing elements if it reallocates. The old end iterator is invalidated even without reallocation.
- **Q:** can compiler warnings catch every case? **A:** no. MSVC can diagnose a direct uninitialized read with C4700, but a stale iterator may compile without a warning.

### the rule of five

1. The **rule of five** concerns the destructor, copy constructor and assignment, and move constructor and assignment. When you define one for a resource-owning class, consider what each of the other four should do.
2. A user-declared destructor suppresses the implicit move constructor and move assignment. It does not by itself delete the copy operations.
3. Prefer the **rule of zero**: put ownership in a member that already manages it. This example uses `std::unique_ptr<int>` from `<memory>`, an exclusive owner that can move but cannot copy.

```cpp
#include <memory>       // std::unique_ptr, std::make_unique
#include <type_traits>  // std::is_copy_constructible_v
#include <utility>      // std::move

struct Owner { std::unique_ptr<int> value; };
static_assert(!std::is_copy_constructible_v<Owner>);

int main() {
    Owner source{std::make_unique<int>(42)};
    Owner target = std::move(source);
    return !source.value && target.value && *target.value == 42 ? 0 : 1;
}
```

**Cost / pitfall:** an implicit copy of a raw owning pointer copies only the address. If both objects then delete that address, the second deletion is undefined behavior.

**If they follow up…**

- **Q:** what exactly does declaring a destructor suppress? **A:** the implicit move operations. Copy operations can still be generated when the members permit it, though relying on implicit copy definitions alongside a user-declared destructor is deprecated.
- **Q:** rule of zero vs three vs five? **A:** zero delegates ownership to members; three considers destruction and copying together; five also considers moving.
- **Q:** does a reference member prevent move construction? **A:** no. A new reference member can bind to the same object. Defaulted copy and move assignment are deleted because the existing reference cannot be reseated.

### move semantics & perfect forwarding

1. `std::move(x)` is defined as `static_cast<T&&>(x)`. It moves nothing — it re-casts the lvalue `x` to an xvalue so overload resolution may pick a move ctor/assign.
2. A move constructor may transfer resources. Standard-library objects are generally left valid but unspecified unless documented otherwise: operations without preconditions are still safe.
3. **Why `noexcept` matters:** during vector reallocation, a non-throwing move is safe to use. When move can throw and copying is available, copying can preserve the original elements if construction fails.
4. In a template, `T&&` with deduced `T` is a **forwarding reference**; `std::forward<T>(a)` reproduces `a`'s original value category — that is perfect forwarding.

```cpp
#include <utility>  // std::forward preserves lvalue/rvalue binding.

constexpr int select(int&) { return 1; }
constexpr int select(int&&) { return 2; }

template<class T>
constexpr int wrap(T&& arg) {
    return select(std::forward<T>(arg));
}

int main() {
    int value = 42;
    return wrap(value) == 1 && wrap(42) == 2 ? 0 : 1;
}
```

**Cost / pitfall:** `std::move` never moves — it only casts. Moving from a value you still use leaves it in a valid-but-unspecified state.

**If they follow up…**

- **Q:** what is wrong with `return std::move(local);`? **A:** it prevents optional named return value optimization (NRVO). Use `return local;` for an eligible local: if NRVO is skipped, the language already permits an implicit move.
- **Q:** what if copying is unavailable and moving can throw? **A:** vector can use the potentially throwing move; if it throws during reallocation, the operation may lose its strong guarantee.
- **Q:** what does `std::move` do to a const object? **A:** it preserves `const`. The result cannot bind to a conventional move constructor's `T&&`, but it can bind to a copy constructor's `const T&`.

### templates & two-phase lookup

1. A template is compiled once per **instantiation** actually used, not per declaration.
2. **Phase 1 (definition):** non-dependent names are looked up now — anything that doesn't mention `T` must exist at the definition.
3. **Phase 2 (instantiation):** dependent names (those mentioning `T`) are resolved only when the template is instantiated with concrete arguments.
4. That split is why the syntax below is required: `p.template get<int>()` tells the parser `get` is a template name, and a trailing return type is needed because `T` isn't known at the definition.

```cpp
t.x                       // ok: dependent
p.template get<int>();   // 'template' disambiguator
auto f()->decltype(auto);// trailing return type
```

**Cost / pitfall:** errors surface deep inside instantiation — walls of template noise. That pain is exactly what concepts (Part 4) remove.

**If they follow up…**

- **Q:** why is `p.template get<int>()` spelled that way? **A:** the parser reads `<` as less-than unless told otherwise; `template` after `p.` declares `get` a template-id so `<int>` parses as template arguments.
- **Q:** why do dependent return types need a trailing return type? **A:** at the definition point the return type mentions `T` and cannot be written before the parameter list is parsed; `-> decltype(auto)` or `-> T` defers it to instantiation.
- **Q:** what is ADL and when does it bite? **A:** argument-dependent lookup adds the namespaces of class-type arguments to unqualified call lookup; it is why `operator<<` for your type is found — and why unqualified calls can resolve somewhere unexpected.

### constexpr vs. consteval vs. constinit

1. `constexpr`: the function/object **may** be evaluated at compile time; called with runtime arguments it simply runs at runtime.
2. `consteval`: the function **must** be evaluated at compile time — a call with a runtime argument is a hard error, never a fallback.
3. `constinit`: the **variable** is guaranteed initialized at compile time (static initialization, fixing the static-init-order fiasco) but the object may still be mutated later.

```cpp
constexpr int f(){return 6*7;}   // may be runtime
consteval  int g(){return 6*7;}  // must be compile-time
constinit  int h = f();          // static-initialized
```

**Cost / pitfall:** a `consteval` call with a runtime argument is a hard error, not a fallback — pick it only when the value truly is fixed.

**If they follow up…**

- **Q:** can a `constexpr` function run at runtime? **A:** yes — `constexpr` is a *permission*, not a command: the function may be evaluated at compile time, but a call with runtime arguments simply executes normally.
- **Q:** when is `constinit` the right tool? **A:** to fix the static initialization-order fiasco: a `constinit` variable is statically initialized before any dynamic initialization, so no other translation unit can observe it half-built — but it is *not* const and may be mutated afterwards.
- **Q:** `constinit` vs `const`? **A:** `const` forbids mutation after initialization; `constinit` only guarantees the initialization happens at compile time. Orthogonal guarantees.

---

## Part 2 — Core C++: object model

_How the language describes objects: types, memory layout, and polymorphism._

### the object model

1. The object model is the standard's **abstract machine**: for every object it states where the object's storage lives, its **dynamic type**, and its **lifetime** (the window from construction to destruction).
2. Rule 1 — **lifetime:** reading storage through a pointer/reference to an object **outside its lifetime** is undefined behaviour — that's a dangling pointer/read.
3. Rule 2 — **strict aliasing:** storage of type `double` may only be read through lvalues of compatible type (e.g. `double`, `const double`, `double&`) — reading it through a `float` lvalue is UB even though the bit pattern is the same.
4. Why it matters: the **optimizer is entitled to assume these rules hold**, so UB code can pass Debug and misbehave in Release — "it ran" is not evidence.

```cpp
#include <bit>      // std::bit_cast copies the representation into a new value.
#include <cstddef>  // std::byte represents a byte without integer arithmetic.

int main() {
    double d = 1.0;
    // float f = *reinterpret_cast<float*>(&d); // UB if evaluated: d is a double.
    double* pointer = &d;
    constexpr auto byte = std::bit_cast<std::byte>(static_cast<unsigned char>(42));
    static_assert(byte == std::byte{42});
    return *pointer == 1.0 ? 0 : 1;
}
```

**Cost / pitfall:** the optimizer is entitled to assume the object model holds, so UB-compiling code can pass Debug and misbehave in Release (or vice versa) — "it ran" is not evidence.

**If they follow up…**

- **Q:** UB vs "unspecified behavior"? **A:** UB imposes no requirements. Unspecified behavior allows a choice among defined alternatives, such as which of two ordinary function arguments is evaluated first.
- **Q:** which lvalues may legally read a `double`'s storage? **A:** lvalues of a compatible type (`double`, `const double`, `double&`, …) plus `char`/`unsigned char`/`std::byte`, which may alias anything. A `float` lvalue is NOT compatible.
- **Q:** why does the optimizer get to assume strict aliasing? **A:** because then it may keep values in registers and skip reloads between accesses — code that violates aliasing breaks that assumption, which is exactly why Debug passes and Release breaks.
- **Q:** how does `std::bit_cast` differ from `reinterpret_cast`? **A:** `bit_cast` copies the bit pattern as a *value* into a same-size trivially-copyable target — no pointer, no aliasing involved, fully defined; `reinterpret_cast` reinterprets the storage through a pointer and is UB where aliasing rules forbid it.

### virtual functions & the vtable

1. A `virtual` call through a base reference or pointer selects the final override for the object's dynamic type.
2. A typical implementation stores the targets in a **vtable** and keeps a hidden **vptr** in the object. C++ specifies the dispatch behavior; the table and pointer are implementation details.
3. For ordinary `delete` through a base pointer that points to a derived object, the base needs a **virtual destructor**. Otherwise the behavior is undefined.

```cpp
struct Base {
    virtual ~Base() = default;
    virtual int sides() const { return 0; }
};
struct Triangle : Base {
    int sides() const override { return 3; }
};

int main() {
    Triangle triangle;
    const Base& shape = triangle;
    return shape.sides() == 3 ? 0 : 1;
}
```

**Cost / pitfall:** the pointer can increase object size, and dispatch can require an indirect call. A compiler that knows the target can call it directly or inline it.

**If they follow up…**

- **Q:** can the pointer size tell you the exact cost? **A:** no. Layout is implementation-dependent, and a virtual call may be devirtualized.
- **Q:** what if a base constructor calls a virtual member on the object under construction? **A:** it calls the base's override, because the derived part is not constructed yet. A virtual call to a pure virtual function in that situation is UB.
- **Q:** what are the alternatives? **A:** CRTP (the next card) picks the implementation at compile time. `std::variant` holds one of a fixed set of types, and `std::visit` selects an overload based on the active alternative at runtime.

### CRTP & static polymorphism

1. The **pattern**: the derived class passes itself to its own base — `struct D : Base<D>`.
2. Inside `Base`, methods `static_cast<D*>(this)` to reach the derived's implementations, so the base's code runs with **static** knowledge of the derived type.
3. Result: no vtable, no vptr, no indirect call — the "virtual" call is **resolved at compile time**. Ideal for mixins and static interfaces.

```cpp
template<class D>
struct Base { void iface(){ static_cast<D*>(this)->impl(); } };
struct D : Base<D> { void impl(); };
```

**Cost / pitfall:** the base can't be stored polymorphically — you lose runtime heterogeneity, and the template is heavier to compile.

**If they follow up…**

- **Q:** why is CRTP called "static polymorphism"? **A:** the "virtual" call is resolved by `static_cast<D*>(this)` at compile time — no vptr, no vtable, no indirect call; the base knows the derived type from the template argument.
- **Q:** what breaks if a derived class forgets `: Base<D>`? **A:** the `static_cast<D*>(this)` inside `Base` is invalid (D is not derived from Base) — a confusing error deep in the template, the classic CRTP footgun.
- **Q:** when do you pick CRTP over virtual functions? **A:** CRTP for mixins, hooks, and zero-overhead interfaces where the type set is known at compile time; virtual when you need runtime heterogeneity (a container of mixed types).

### type erasure

1. **The problem it solves:** store many different concrete types in one container and call a common interface on each — without a virtual base class.
2. **The mechanism:** allocate a storage buffer big enough for the concrete type; construct it there via placement new; keep a small vtable of function pointers that operate on that buffer. The **concrete type** is known to the buffer, invisible to the holder.
3. **The standard's versions:** `std::function` (erase callable types) and `std::any` (erase any copyable value, recover with `any_cast`).

```cpp
std::function<int()> f = []{ return 42; };
std::any a = 3.14;              // type stored, erased
int v = any_cast<int>(a);       // must match
```

**Cost / pitfall:** costs an allocation + an indirect call, and a wrong `any_cast` throws (or returns null) at runtime, not compile time.

**If they follow up…**

- **Q:** type erasure vs inheritance-based polymorphism? **A:** inheritance needs a shared base known at compile time and couples interface to hierarchy; type erasure stores the concrete type in a buffer behind function pointers — no shared base, the interface is independent of the stored types.
- **Q:** why does `std::function` sometimes allocate? **A:** its storage must hold a callable of arbitrary size; large callables heap-allocate. (Implementations often add a small-buffer optimization, but the standard does not require one.)
- **Q:** `std::any` vs `std::variant`? **A:** `any`: open set, runtime type check via `any_cast`, throws on mismatch. `variant`: closed set known at compile time, type-safe `visit`, no exceptions — prefer `variant` when the type set is finite.

---

## Part 3 — Core C++: standard library

_The containers, algorithms, and smart pointers you should reach for by default._

### containers & complexity

1. **Pick by the operation you need.** `vector`: O(1) random access via `v[i]`, amortised-O(1) `push_back` (reallocates and copies/moves when capacity runs out).
2. `map`/`set`: red-black trees, O(log n) insert/find, and elements stay **sorted** by the comparator.
3. `unordered_map`: hash table, O(1) *average* lookup (worst case O(n) with adversarial keys), no ordering — references stay valid across a rehash, **iterators do not**.

```cpp
std::vector<int> v;    // v[i]  O(1)
std::unordered_map<K,V> m;  // m[k] O(1) avg
std::map<K,V> ord;    // ord[k] O(log n), sorted
```

**Cost / pitfall:** `std::vector<bool>` is a specialization commonly packed into bits. Its element access may give you a proxy rather than a `bool&`. Hash-table lookup can degrade to O(n).

**If they follow up…**

- **Q:** why is `push_back` amortised-O(1) but not worst-case-O(1)? **A:** growing reallocates and move/copies every element — that one operation is O(n), but it happens geometrically less often, so the average cost per push is O(1); a single push can still be O(n).
- **Q:** when does `unordered_map` degrade to O(n)? **A:** worst case — all keys collide into one bucket (adversarial or poor hash), or repeated rehashing as it grows; `std::hash` is not designed to be collision-resistant.
- **Q:** why does `vector` invalidate iterators on `push_back` but `unordered_map` keeps references valid across a rehash? **A:** vector moves elements into a new buffer, so every reference/iterator into the old buffer dangles; unordered_map keeps nodes (each element separately allocated), so references stay valid — only iterators (bucket order) change.

### smart pointers

1. **Make ownership explicit.** `unique_ptr<T>` owns `*p` exclusively; it's **move-only** (copying is deleted) and is a single raw pointer at runtime — same size and speed as `T*`.
2. `shared_ptr<T>` owns `*p` with a **shared refcount**; the last owner to die destroys the object. The count is **atomic**, so every copy/destroy is a real memory operation.
3. `weak_ptr<T>` observes without owning; `lock()` returns a `shared_ptr` only if the object is still alive — the standard way to break `shared_ptr` cycles (otherwise both counts stay ≥ 1 and the memory leaks).

```cpp
auto p = std::make_unique<Widget>();  // owns, move-only
std::shared_ptr<Widget> s = std::move(p);  // now shared
std::weak_ptr<Widget> w = s;            // observe, no own
```

**Cost / pitfall:** `shared_ptr`'s refcount is **atomic** — real cost. Cyclic `shared_ptr`s leak; break them with `weak_ptr`.

**If they follow up…**

- **Q:** what is `shared_ptr`'s overhead over `unique_ptr`? **A:** an atomic refcount pair (the control block) — every copy/destroy is a locked read-modify-write; `make_shared` fuses the allocations, but the control block keeps the object alive as long as any `weak_ptr` exists.
- **Q:** `make_shared` vs `shared_ptr(new T)`? **A:** `make_shared` allocates control block + object in one allocation (exception-safe, memory-tight); `shared_ptr(new T)` does two allocations and can leak if an exception fires between `new` and the ownership transfer.
- **Q:** when does `weak_ptr::lock()` fail? **A:** when `use_count` has hit 0 (object already destroyed) — `lock()` returns an empty `shared_ptr`; there is a race window between `use_count()==0` and `lock()`, so always `lock()`, never check `use_count`.

### algorithms over loops

1. **Use `<algorithm>` / `<ranges>` over hand-rolled loops**: they're tested, express the intent ("sort", "find"), and compose in pipelines.
2. **Know stability:** `std::sort` may reorder equal elements; `std::stable_sort` preserves their relative order (costs memory).
3. **Iterator categories matter:** algorithms require a valid range of the right category; after a `vector` grows, every iterator into it is invalidated — using one is UB, not a graceful error.

```cpp
std::sort(v.begin(), v.end());
std::stable_sort(v.begin(), v.end());
auto ev = v | std::views::filter(is_even);  // lazy
```

**Cost / pitfall:** algorithms demand valid iterator ranges — an invalidated iterator (e.g. after `push_back`) is UB, not a graceful error.

**If they follow up…**

- **Q:** what iterator-category requirements do the algorithms impose? **A:** `std::sort` needs random-access iterators; `std::stable_sort` needs bidirectional; `std::find`/`for_each` only need input iterators.
- **Q:** why `std::sort` over `qsort`? **A:** type-safe, comparator-aware, no `void*` casts, no per-comparison function-pointer callback (a template comparator inlines), and no UB-prone C interface.
- **Q:** what does "amortised" NOT cover for `vector`? **A:** middle `insert`/`erase` are worst-case-O(n) (they shift elements) with no amortisation — only `push_back` amortises, because growth is geometric.

### string_view & span

1. Both are **non-owning windows** over memory that exists elsewhere — just a **(pointer, length)** pair. Passing one by value is as cheap as passing two words: no allocation, no copy of the data.
2. `std::string_view` is a window over characters; `std::span<T>` is a window over a contiguous sequence of `T` — the same idea for arbitrary containers.
3. The catch: **the view does not extend any lifetime.** A `string_view` built from a temporary `std::string` dangles the moment the temporary dies — the classic dangling read.

```cpp
void log(std::string_view s);   // no copy
std::span<int> sp(v);           // window over v
log("literal");                 // view into rodata
```

**Cost / pitfall:** a view **must not outlive** its source — a `string_view` to a dead temporary is the classic dangling read.

**If they follow up…**

- **Q:** what is the classic `string_view` dangling trap? **A:** building a view from a temporary `std::string` (e.g. returning a `string_view` of a local string) — the view does not extend the temporary's lifetime, so it dangles the moment the temporary dies.
- **Q:** can a `string_view` be built from a non-null-terminated buffer? **A:** yes — from `(ptr, len)` or from a `std::string`; unlike C strings, no NUL terminator is required.
- **Q:** is there a `string_view` equivalent for non-contiguous ranges? **A:** no — `span` requires contiguous storage; for a general range use the range itself (a `begin`/`end` pair) — range-based algorithms accept it directly.

---

## Part 4 — Modern library features (C++20–26)

_The chapter-specific machinery — each one gets its own chapter below._

### concepts

1. A concept is a **named compile-time predicate** over a template parameter — e.g. `concept Addable = requires(T a, T b){ a + b; };` says "T supports `a + b`".
2. Write `template<Addable T>` and the compiler checks every **instantiation** against the contract; a failing argument produces a readable error *at the call site*, naming the constraint that failed.
3. That replaces **SFINAE**: instead of a substitution failing silently inside overload resolution, you get one clear diagnostic — and the constraint is documentation too.

```cpp
template<class T>
concept Addable = requires(T a, T b){ a + b; };
template<Addable T> T sum(T a, T b){ return a+b; }
```

**Cost / pitfall:** over-constraining rejects valid uses; a concept that's too loose hides errors until deep inside an instantiation anyway.

**If they follow up…**

- **Q:** concepts vs SFINAE? **A:** SFINAE silently removes overloads on substitution failure — the error surfaces elsewhere or the call just disappears; a concept checks the constraint and gives one clear diagnostic at the call site, and concepts are first-class (nameable, combinable, usable in abbreviated template parameters).
- **Q:** `template<Addable T>` vs `template<class T> requires Addable<T>`? **A:** same meaning; the requires-clause form is preferred when you stack several constraints or overload on the same template name.
- **Q:** can you constrain a member function? **A:** yes — a requires-clause on the member; C++23 adds concept-deduction-this for explicit object parameters, letting the member's own type be constrained by a concept.

### std::ranges

1. A **range** is anything with `begin()`/`end()`; a **view** is a range over another range (e.g. `filter`).
2. **Views are lazy:** `v | views::filter(f)` constructs a wrapper and runs **nothing** — the pipeline describes work, and only consuming the range (a loop, `ranges::to`) pulls elements through the adapters.
3. `ranges::to<Container>` materialises the result into a real container; `to<std::vector>` copies the pipeline into a vector.

```cpp
auto sq = v | views::filter(is_even)
                | views::transform([](int x){return x*x;})
                | views::take(3);   // nothing runs yet
auto out = sq | ranges::to<std::vector>;
```

**Cost / pitfall:** views are **non-owning** — a view over a dead container dangles; and lazy chains can hide O(n) work you didn't expect to run.

**If they follow up…**

- **Q:** difference between a range and a view? **A:** a range is anything with `begin()`/`end()` (owning or not); a view is a lightweight, non-owning range adaptor — the set of ranges that satisfy the `view` concept.
- **Q:** why are views lazy? **A:** each adaptor constructs a wrapper object and elements flow through it on demand — no intermediate container is built, so composing adapters is zero-cost until you consume the range.
- **Q:** what does `ranges::to` do that a vector constructor doesn't? **A:** it materialises any range into a container through the generic container API; the pipe form `ranges::to<std::vector>()` (C++23) inserts the whole pipeline's elements in one call.

### coroutines

1. A function containing `co_yield`/`co_await`/`co_return` is a **coroutine**: the compiler rewrites it into a **state machine** plus a heap-allocated **frame** holding its locals and the suspended point.
2. `co_yield i` **suspends** the coroutine — control returns to the caller with `i` handed out; a later `resume()` continues exactly where it left off, locals intact.
3. That's all generators (`std::generator`), async tasks, and cooperative schedulers are built on.

```cpp
std::generator<int> seq(){
  for(int i=0;;++i) co_yield i;   // suspend, resume
}
for(int x : seq()) { /* pulled lazily */ }
```

**Cost / pitfall:** each coroutine allocates a frame; awaitables and symmetric transfer are subtle, and a forgotten `co_await`/`resume` silently does nothing.

**If they follow up…**

- **Q:** what lives in a coroutine frame? **A:** the locals, parameters, the suspension point, the awaitable's state, and the promise object — heap-allocated via `operator new` (customisable), with its lifetime managed by the handle.
- **Q:** `co_await` vs `co_yield`? **A:** `co_await` suspends until an awaited operation completes and receives a value (via the awaitable's `await_ready`/`await_suspend`/`await_resume`); `co_yield` hands a value to the caller and suspends — what generators use via the promise's `yield_value`.
- **Q:** why does a coroutine need a promise object? **A:** the promise type customises the frame's behaviour — `initial_suspend`, `final_suspend`, `return_value`, `yield_value`, `await_transform` — the framework hooks that turn the raw state machine into a generator or task.

### consteval

1. A `consteval` function **must** be evaluated at compile time; a call with a runtime argument is a hard error — there is no runtime fallback (contrast `constexpr`, which may run either way).
2. So the binary contains the **result**, not the code that computed it — the mechanism behind compile-time DSLs, parsers, and lookup tables.

```cpp
consteval int square(int x){ return x*x; }
constexpr int y = square(7);   // computed at compile time
// square(runtimeVal) -> hard compile error
```

**Cost / pitfall:** heavy compile-time work bloats build time and can blow constexpr recursion/evaluation limits — you pay in the compiler, not the binary.

**If they follow up…**

- **Q:** `constexpr` vs `consteval`? **A:** `constexpr` = allowed at compile time but may also run at runtime; `consteval` = must be a constant expression, a runtime argument is a hard error.
- **Q:** what does `consteval` guarantee that `constexpr` doesn't? **A:** that every call IS evaluated at compile time — so you can build compile-time DSLs, parsers, and lookup tables where a runtime fallback would be dangerous or meaningless.
- **Q:** what limits compile-time evaluation? **A:** recursion depth and evaluation step counts (e.g. MSVC's `/constexpr:depth`, `/constexpr:steps`); exceeding them is a hard error, tunable via compiler flags.

### std::expected&lt;T,E&gt;

1. `std::expected<T,E>` is in **exactly one** state: it holds a `T` (checked via `has_value()`) or an `E` (`error()`) — never both, never neither.
2. It replaces "return -1 on failure" and exceptions-for-expected-failures: the caller is **forced** to handle both states (check `if(!e)` before `*e`).
3. Monadic helpers `and_then`/`map` chain operations without nested ifs.

```cpp
std::expected<int,Err> parse(s);
if(!parse) handle(parse.error());
auto mapped = parse.and_then(validate);  // chains
```

**Cost / pitfall:** calling `*e`/`e.value()` on an error throws `bad_expected_access` — you must check first, or it bites.

**If they follow up…**

- **Q:** `expected` vs `optional`? **A:** `optional` = value or nothing; `expected` = value or a typed error `E` — the error carries information, forcing the caller to handle the *why*, not just the failure.
- **Q:** `e.value()` vs `*e`? **A:** `value()` throws `bad_expected_access` in the error state; `operator*` is undefined behaviour there (asserts in debug) — check `has_value()`/`operator bool` first either way.
- **Q:** what monadic operations does `expected` offer? **A:** `map`/`transform` (apply f to the value), `and_then`/`bind` (chain an expected-returning function), `or_else` (recover from the error), `value_or` (supply a default).

### strong types (newtypes)

1. Wrap a scalar in a **distinct type** (`struct Meters{double v;}`) so the type system — not a comment — enforces which quantities may mix.
2. Adding two `Meters` is well-formed; adding a `Meters` to a `Seconds` is a **compile error**, catching unit confusion at build time.
3. The wrapper is an empty-or-1-member struct: same size as the scalar, zero runtime cost — the safety is purely compile-time.

```cpp
struct Meters{ double v; };
struct Seconds{ double v; };
auto d = a_m + b_m;   // Meters + Meters only
// Meters + Seconds  -> compile error
```

**Cost / pitfall:** every operation needs manual plumbing (no implicit arithmetic), and forgetting an explicit conversion makes otherwise-fine code fail.

**If they follow up…**

- **Q:** what is the runtime cost of a newtype? **A:** none — an empty or single-member struct is the same size as the scalar it wraps; every bit of safety is compile-time.
- **Q:** how do you stop implicit conversions? **A:** make the constructor `explicit`, expose a named accessor, and define operators only where they are meaningful — never convert implicitly back to the underlying type.
- **Q:** newtype vs enum? **A:** a scoped `enum class` gives a distinct type but carries no operations or data; a newtype wraps a value and can define the full operator set — enums for fixed named constants, newtypes for quantities.

### atomics & memory order

1. An `atomic` operation is **indivisible**: no other thread can observe it half-done, and it's safe without a mutex.
2. The **memory order** argument decides what other threads must see around it: `relaxed` (only this atomic's own ordering), `release` (my prior writes are visible to whoever `acquire`-loads this), `acquire` (I see their prior writes), `seq_cst` (a single global order — the safe default).
3. The **pairing** is the point: a `release` store on one thread publishes data to a thread that `acquire`-loads the flag.

```cpp
std::atomic<int> flag{0};
data.store(42, std::memory_order_release);
if(flag.load(std::memory_order_acquire)==1)
  use(data);   // sees the store
```

**Cost / pitfall:** wrong ordering = heisenbugs that pass 99% of the time; `seq_cst` is safest but costs fences. Get the acquire/release pair right.

**If they follow up…**

- **Q:** `seq_cst` vs acquire/release? **A:** `seq_cst` imposes a single total order across all seq_cst ops, so the classic store-load race is visible; acquire/release gives pairwise synchronisation only — that store-load race is *invisible* under acq/rel and only `seq_cst` (or a fence) prevents it.
- **Q:** when is `relaxed` enough? **A:** counters and statistics where only the atomicity of the single operation matters and no neighbouring ordering is needed — e.g. a `fetch_add` metrics counter.
- **Q:** how do memory orders cost differently on x86 vs ARM? **A:** x86 is TSO — acquire loads and release stores are plain moves (nearly free), only `seq_cst` stores need an `xchg`/fence; ARM is weakly ordered, so every order can cost a fence.

### RAII

1. **Acquire the resource in the constructor**, **release it in the destructor** — the resource's lifetime is then tied to the object's.
2. Because destructors run on **every** exit path — normal return, early return, and **exception unwinding** — the release is guaranteed, which is exactly why this is the answer to "how do you avoid leaks?"
3. The object itself should be cheap to move and non-copyable if the resource is exclusive (a mutex must never be double-unlocked).

```cpp
struct Lock {
  std::mutex& m;
  Lock(std::mutex& mm):m(mm){ m.lock(); }
  ~Lock(){ m.unlock(); }
  Lock(const Lock&)=delete;   // move-only
};
```

**Cost / pitfall:** a resource grabbed **after** the constructor can throw and leak; and a move that forgets to null the source double-releases.

**If they follow up…**

- **Q:** why is an RAII wrapper move-only and not copyable? **A:** copying would double-unlock/double-free when both copies are destroyed — ownership must be unique, so the copy ctor is deleted and a move transfers it.
- **Q:** what if the constructor throws after grabbing part of the resource? **A:** destructors of already-constructed members run (releasing their resources), but a raw resource grabbed before the throw point leaks unless handled — hence acquire-then-construct and commit/rollback patterns.
- **Q:** is RAII enough for exception safety? **A:** it prevents *leaks*, but not by itself the *strong* guarantee — for state consistency you still need commit/rollback (copy-and-swap) so a mid-operation throw leaves the object as it was.

---

*Next: the [dictionary](dictionary.md) — every important standard name and keyword, defined by signature.*
