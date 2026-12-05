# 00 — The C++ Dictionary

> **Every important name, defined.** The [primer](README.md) names a lot of standard
> entities and keywords. Here is each one: a one-sentence definition and the signature
> to remember. Interviewers ask about these *by name* — "what does `reinterpret_cast`
> actually do?" — so know them cold.

---

## Casts

**reinterpret_cast&lt;T&gt;(v)**

Reinterprets v's bits as a pointer/reference of type T with no conversion; well-defined only where T may alias the source's storage, else UB. For punning values, prefer `std::bit_cast`.

```cpp
float f = *reinterpret_cast<float*>(&d); // UB when d is double
```

**static_cast&lt;T&gt;(v)**

The compile-time cast for well-defined conversions: numeric conversions, base&lt;-&gt;derived within a known hierarchy, void*-&gt;T. No runtime check; you assert correctness.

```cpp
Derived* d = static_cast<Derived*>(base);
```

**dynamic_cast&lt;T&gt;(v)**

Runtime-checked cast through polymorphic types via RTTI. Pointer form returns nullptr on mismatch; reference form throws `std::bad_cast`. Costs a vtable walk.

```cpp
Derived* d = dynamic_cast<Derived*>(base); // nullptr if not
```

**const_cast&lt;T&gt;(v)**

Adds or removes cv-qualifiers. Only legitimate use: casting away const from an object that was never const; through a truly const object it is UB.

```cpp
auto& m = const_cast<int&>(ci); // UB to write if ci const
```

## Keywords

**constexpr**

A permission: this function/object may be evaluated at compile time; a constexpr function may also be called at runtime with runtime arguments.

```cpp
constexpr int square(int x){ return x*x; }
```

**consteval**

C++20 "immediate function": every call MUST be a constant expression. A call with runtime arguments is a hard error — no runtime fallback exists.

```cpp
consteval int f(int);  // f(runtime_value) = compile error
```

**constinit**

C++20: guarantees a variable is initialized at compile time (static initialization, fixing the static-init-order fiasco) but not that it stays constant — it may be mutated later.

```cpp
constinit int registry = make_registry();
```

**virtual**

Marks a member for dispatch through the object's vtable: the override chosen is the dynamic type's, at runtime. A polymorphic base needs a virtual destructor.

```cpp
virtual void draw() const = 0;  // pure -> abstract class
```

**mutable**

A member declared mutable may be modified even inside a const member function (caches, mutexes, counters). It exempts only that member.

```cpp
struct C { mutable std::mutex m; };
```

**volatile**

Every read/write of the object is observable and not optimized away — for memory-mapped hardware. NOT a threading primitive: no atomicity, no ordering.

```cpp
volatile std::uint32_t* reg;  // hardware register, not a lock
```

**noexcept**

A promise the function will not throw; violating it calls `std::terminate`. It also drives library decisions: vector moves on reallocation only if the move is noexcept.

```cpp
void f() noexcept;  // throw inside -> terminate
```

**static**

Four meanings: (1) file-scope name with internal linkage; (2) function-local variable with static storage; (3) class member shared by the class, not per object; (4) never in a parameter list. It does not mean "fast".

```cpp
static int count = 0;  // one per class, not per object
```

**inline**

An ODR relaxation: the function/variable may be defined in every translation unit with identical definitions. Historically a "run fast" hint; since C++11 only the linkage meaning survives.

```cpp
inline int helper(){ return 42; }  // header-safe definition
```

**extern "C"**

Gives the enclosed declarations C language linkage: no name mangling, so C compilers and C ABIs can link them. The bridge to C libraries.

```cpp
extern "C" void c_api();  // unmangled symbol
```

**auto**

Deduced type — template deduction in disguise: by-value parameter rules (strips top-level const and refs, decays arrays). `auto&` / `const auto&` / `auto&&` behave like `T&` / `const T&` / `T&&`.

```cpp
auto x = v;   // copy   auto& r = v;  // reference
```

**decltype / decltype(auto)**

Yields the type of an expression without evaluating it: `decltype(x)` is T, `decltype(x_ref)` is T&amp;, `decltype((x))` adds a reference. `decltype(auto)` preserves exactly what the expression would yield.

```cpp
decltype(x.f) g;  // type of member f, exactly
```

**explicit**

A constructor (or conversion operator) marked `explicit` refuses implicit conversion: `Counter(2)` and `Counter{2}` work, but `Counter c = 2;` is ill-formed. One-argument constructors stop becoming silent conversions.

Declaration: `explicit Counter(int);` inside `Counter`.

**override**

Declares "this member must override a virtual of the base": if no matching base virtual exists — typo'd name, wrong signature, missing `const` — it is a compile error instead of a silently new, non-overriding function.

Declaration: `void draw() const override;` inside a derived class.

**final**

Seals a virtual function (no further overriding) or a whole class (no further derivation). Knowing a call target is final also lets the compiler devirtualize it.

Declarations: `struct Seal final {};` for a class, or `virtual void f() final;` inside a class.

## std:: functions

**std::bit_cast&lt;T&gt;(v)**

C++20: copies the bit pattern of a trivially-copyable source object into a same-size target type. The defined alternative to `reinterpret_cast` for value puns.

```cpp
int bits = std::bit_cast<int>(f); // same size, trivially copyable
```

**std::move(x)**

Defined as `static_cast<T&&>(x)`: re-casts lvalue x to an xvalue so overload resolution may pick a move ctor/assign. It moves nothing by itself.

```cpp
v = std::move(other);  // other left valid-but-unspecified
```

**std::forward&lt;T&gt;(a)**

Perfect forwarding in a template: returns a with exactly the value category it arrived with — lvalues stay lvalues, rvalues stay rvalues — via the deduced T.

```cpp
store(std::forward<T>(arg));
```

**std::move_if_noexcept(x)**

Yields an xvalue only when the move ctor is noexcept; otherwise a const lvalue (copy). Containers use it so a throwing move can't destroy the old contents.

```cpp
std::move_if_noexcept<T>(x)  // move | copy, decided by noexcept
```

**std::exchange(obj, new)**

Returns the old value of obj and stores new into it, in one expression; the source ends holding new.

```cpp
auto old = std::exchange(h, nullptr);
```

**views::filter / transform / take**

Lazy views: each call builds an adaptor object describing a transformation; nothing runs until the range is consumed. Chain them with `|`.

```cpp
v | views::filter(f) | views::take(3)  // describes, runs nothing
```

**ranges::to&lt;C&gt;()**

C++23: materialises a range or view into container C. In pipe position the empty `()` is mandatory: `to<std::vector>()` inserts the pipeline's elements.

```cpp
auto out = v | pipeline | ranges::to<std::vector>();
```

**std::sort**

Unstable O(n log n) comparison sort over a random-access range; equal elements may be reordered.

```cpp
std::sort(v.begin(), v.end());
```

**std::stable_sort**

Sorts while preserving the relative order of equal elements; may use extra memory when it can't do so in place.

```cpp
std::stable_sort(v.begin(), v.end());
```

**std::from_chars**

Allocation-free numeric parsing from a character range into a number; returns a `{ptr, ec}` result struct. Does not accept a leading '+' for integers.

```cpp
auto [p, ec] = std::from_chars(b, e, out);
```

## std:: types

**std::unique_ptr / make_unique**

Exclusive ownership of a dynamic object: move-only, destroyed when the last owner dies. One raw pointer at runtime — zero overhead over `T*`.

```cpp
std::unique_ptr<Widget> p = std::make_unique<Widget>();
```

**std::shared_ptr / make_shared**

Shared ownership via an atomic refcount; the object dies with the last owner. The count is atomic, so every copy/destroy is a real memory operation.

```cpp
std::shared_ptr<Widget> s = std::make_shared<Widget>();
```

**std::weak_ptr**

Non-owning observer of a shared_ptr's object; `lock()` returns a shared_ptr only if it is still alive. The standard cure for ownership cycles.

```cpp
std::weak_ptr<Widget> w = s;  // observe, never own
```

**std::vector**

Contiguous dynamic array: O(1) random access, amortised O(1) `push_back` that reallocates (invalidating every iterator/reference) when full. `clear()` keeps capacity.

```cpp
std::vector<int> v; v.push_back(1);
```

**std::map**

Red-black tree key-&gt;value: O(log n) insert/find/erase and elements stay sorted by the comparator. Iterators survive insertion.

```cpp
std::map<K,V> m; m[k] = v;  // ord[k] = O(log n)
```

**std::unordered_map**

Hash table: O(1) average lookup (worst case O(n)), no ordering. References stay valid across a rehash; iterators do not.

```cpp
std::unordered_map<K,V> m;  // m[k] = O(1) avg
```

**std::string_view**

Non-owning (pointer, length) window over character data; cheap to pass by value. Must not outlive the data it views.

```cpp
void log(std::string_view s);  // no copy of the text
```

**std::span&lt;T&gt;**

Non-owning window over a contiguous sequence of T — from a container, an array, or pointer+length. The generic twin of string_view.

```cpp
std::span<int> sp(v);  // window over v's elements
```

**std::expected&lt;T,E&gt;**

Holds either a T or an E, never both: check `has_value()` before `*e` or `e.value()`. The value-or-why-not alternative to exceptions for expected failures.

```cpp
std::expected<int, Err> e = parse(s);
```

**std::unexpected(E)**

The wrapper that puts an expected into its error state carrying E; returning `std::unexpected(err)` is how a function signals failure.

```cpp
return std::unexpected(err::syntax);
```

**std::atomic&lt;T&gt;**

An indivisible object whose operations are race-free without a mutex. The memory-order argument decides what neighboring threads are guaranteed to see.

```cpp
std::atomic<int> f{0}; f.store(1, std::memory_order_release);
```

**std::scoped_lock**

RAII lock over one or more mutexes, acquired deadlock-free (lock-then-back-off). The default choice whenever you lock more than one mutex.

```cpp
std::scoped_lock lock(m1, m2);
```

**std::lock_guard**

The simplest RAII mutex guard: locks on construction, unlocks on destruction. Not movable, no early unlock.

```cpp
std::lock_guard<std::mutex> g(m);
```

**std::unique_lock**

Deferrable RAII guard: movable, supports early `unlock()` and re-lock(). It is the mutex type `condition_variable::wait` requires.

```cpp
std::unique_lock<std::mutex> u(m); u.unlock();
```

**std::condition_variable**

Blocks a thread on a mutex until another notifies. Always wait WITH a predicate: spurious wakeups exist and a predicate-less wait can miss a notify.

```cpp
cv.wait(u, [&]{ return ready; });  // predicate, not if
```

**std::jthread**

A joining thread: its destructor requests stop and joins, so it can't be left running. Carries a `std::stop_token` for cooperative cancellation.

```cpp
std::jthread t(worker);  // dtor: request_stop + join
```

**std::function**

Type erasure for callables: stores any copyable callable of a matching signature behind an indirect call. May allocate and never inlines; a template parameter keeps inlining.

```cpp
std::function<int()> f = []{ return 1; };
```

**std::any / any_cast&lt;T&gt;**

One type-erased value of any copy-constructible type; `any_cast<T>` recovers the T or throws `std::bad_any_cast` when the stored type differs.

```cpp
std::any a = 3.14; int i = std::any_cast<int>(a); // throws if wrong
```

**std::generator&lt;T&gt;**

C++23 pull-based coroutine generator: `co_yield` hands out values lazily; the range-for driver resumes it one value at a time.

```cpp
std::generator<int> g(){ for(;;) co_yield i++; }
```

## Memory orders

**relaxed / acquire / release / seq_cst**

relaxed: only this atomic's own order. release+acquire: a release store publishes all prior writes to whoever acquire-loads the same atomic. seq_cst: one global order — the safe default, at fence cost.

```cpp
data.store(42, release); // ... flag.store(1, release); load acquire sees 42
```

---

*Back to the [primer](README.md).*
