# CBridge: Unified C/C++ Interoperability Library Specification

Draft 1.0 · December 22, 2026 · Merged from five source drafts (ChatGPT, Claude, DeepSeek, Gemini, Qwen)

## 1. Overview and goals

CBridge is a header-only C++ template library for building safe, idiomatic wrappers over existing C APIs without modifying their headers or implementations. CBridge supplies the mechanics that recur across wrappers. The wrapper author supplies the facts about each C API: who owns what, what counts as failure, how long a pointer lives and what is thread-safe.

**Intended users:** authors of C++ bindings, application developers integrating vendor or legacy C libraries, and teams that need consistent ownership and error conventions across wrappers.

**Goals**

- Encode ownership, borrowing and failure in types.
- Cost no more than careful hand-written code on common paths.
- Keep every raw handle reachable, so unwrapped C functions remain usable.
- Work with or without exceptions.
- Depend only on the C++ standard library.

**Non-goals:** generating bindings, parsing headers, inferring contracts from signatures, transcoding between encodings, loading symbols dynamically, replacing the standard library, adding thread safety the C library lacks, or wrapping a specific C library in the core.

**Requirement words:** MUST is normative, SHOULD is a default that needs a documented reason to override, MAY is optional.

## 2. C/C++ interoperability problems

**U** marks a problem inherent in C/C++ interoperation. **A** marks one that depends on a particular API’s conventions.

| ID | Problem | Scope | Consequence | CBridge response |
| --- | --- | --- | --- | --- |
| P1 | Opaque and incomplete types | A | No value semantics or default deletion | `owned` |
| P2 | Manual acquisition and release | U | Leaks, double release | `owned`, `unique_resource` |
| P3 | Ownership, transfer, reference counts | A | Use-after-free, double free | `ref_ptr`, transfer rules |
| P4 | Borrowed data and parent lifetimes | A | Dangling views | Borrow rules; partly unenforceable |
| P5 | Caller-allocated state that must not move | A | A C++ move corrupts state | `pinned` |
| P6 | Null means absent, failed or default | A | Errors mistaken for empty data | Null rules (6.2) |
| P7 | Status codes and sentinels | A | Ignored or misread failures | `result`, error policy |
| P8 | Ambient error state (`errno`, last-error) | A | Diagnosis overwritten | Immediate capture |
| P9 | Output parameters, partial failure | U | Handles leaked on failure | `acquire` |
| P10 | Sized buffers and two-call sizing | A | Truncation, overflow, races | `fill` |
| P11 | String termination and encoding | U / A | Over-reads, silent truncation | `zstring_view`, `make_zstring` |
| P12 | Pointer-length pairs, `char**` | U | Mismatched or narrowed lengths | `buffer_view`, `argv`, `checked_cast` |
| P13 | Function pointers with `void*` context | A | Bad casts, dead context | Callback components |
| P14 | Callback deregistration | A | Late or concurrent invocation | `registration` |
| P15 | Exceptions crossing C frames | U | Undefined behavior, corrupted state | `guard` |
| P16 | Language linkage, calling conventions | U | Crashes on some platforms | `extern "C"` path |
| P17 | Variadic functions and macros | A | Type-unsafe calls | `typed_option`, inline wrappers |
| P18 | Versioned or sized structs, ABI layout | A | Rejected calls, garbage reads | `init_sized` |
| P19 | Integer enums and flags | U | Mixed domains, lost values | `flags` |
| P20 | Weak const-correctness | A | Unsafe `const_cast` | Wrapper decision |
| P21 | Thread safety, global initialization | A | Races, teardown failures | Optional guards |
| P22 | Header and binary version skew | A | Missing features or symbols | Wrapper decision |
| P23 | Customization and discoverability | U | Divergent wrappers, unreadable errors | Small explicit policies |

The common hand-written answers each fall short somewhere. A class per C type repeats move logic. `std::unique_ptr` alone does not fit integer handles. `std::function` cannot be passed to C. A single global rule that zero means success is wrong for many APIs.

## 3. Design principles

1. **Explicit over inferred.** The author names ownership, error meaning and callback lifetime.
2. **Raw access is permanent.** Wrappers expose `get()`; giving up ownership is a visible `release()`.
3. **Standard library first.** Add a type only where no standard one expresses the contract.
4. **No hidden cost.** No implicit allocation, copy, lock or type erasure. Allocating functions say so.
5. **Exceptions are opt-in.** Status reporting never requires them.
6. **Nothing throws into C.** Every C-callable function the library provides is `noexcept`.
7. **Compose, do not inherit.** Small headers and policies, no framework base class.
8. **The C ABI is authoritative.** No CBridge or standard-library type crosses it.
9. **No false safety claims.** Whatever templates cannot enforce is documented as the author’s duty.

## 4. Architecture

```text
include/cbridge/
  config.hpp   feature detection, assertions, version namespace
  core/        result.hpp, buffer_view.hpp, checked_cast.hpp, flags.hpp
  resource/    owned.hpp, unique_resource.hpp, ref_ptr.hpp, pinned.hpp, acquire.hpp
  error/       error.hpp, check.hpp, errno.hpp, throw.hpp
  data/        string.hpp, argv.hpp, fill.hpp, struct.hpp
  callback/    guard.hpp, callback_ref.hpp, registration.hpp, transfer.hpp
  ext/         typed_option.hpp, global_init.hpp, synchronized.hpp
```

| Module | May depend on | Tier |
| --- | --- | --- |
| `config`, `core` | Standard library | Foundational |
| `resource` | `core` | Foundational |
| `error` | `core` | Foundational |
| `data` | `core` | Independently includable |
| `callback` | `core` | Independently includable |
| `ext` | `core`, `resource` | Optional |

There are no cycles. `result` lives in `core`, so `data` and `callback` can return it without depending on `error`. `resource` and `error` are independent: `acquire` returns the raw status and the caller applies a policy.

**Conventions.** Public names live in `cbridge`, private ones in `cbridge::detail`, inside a version inline namespace. Names are `snake_case`. Wrappers use their own namespace. Status-bearing returns are `[[nodiscard]]`. Customization is by explicit template arguments and callables, not ADL or CRTP. The only public macros are `CBRIDGE_*` configuration switches. No umbrella header is required.

## 5. Core components

Signatures are normative in shape and omit some `constexpr`, `noexcept` and constraint detail. C++20 builds SHOULD express constraints as concepts; C++17 builds use `static_assert` and SFINAE.

### 5.1 `result<T, E>`

A value or an error, for P6 to P8. It is a CBridge type on every standard, so its identity does not change with compiler flags.

```cpp
template<class E> struct failure { E error; };
template<class E> failure(E) -> failure<E>;

template<class T, class E> class [[nodiscard]] result {
public:
    result(T value);
    result(failure<E> f);
    bool has_value() const noexcept;
    explicit operator bool() const noexcept;
    T& value() &;   E& error() &;    // plus const& and && overloads
};
template<class E> class [[nodiscard]] result<void, E>;
```

- It owns exactly one alternative. Move-only types are supported.
- Accessing the wrong alternative is a precondition violation checked by `CBRIDGE_ASSERT`. It does not throw.
- A raw pointer stored as `T` is not owned.
- C++23 builds add explicit `to_expected` and `from_expected` conversions. `and_then` and `transform` MAY be added.

### 5.2 `owned<T, Fn>`

Unique ownership of pointer handles, including incomplete types (P1, P2). It is exactly `std::unique_ptr`.

```cpp
template<auto Fn> struct deleter {
    template<class T> void operator()(T* p) const noexcept;  // Fn must be nothrow
};
template<class T, auto Fn> using owned = std::unique_ptr<T, deleter<Fn>>;

inline void close_file(std::FILE* f) noexcept { std::fclose(f); }
using file_ptr = owned<std::FILE, close_file>;
```

Always wrap the C release function in a `noexcept` function of your own: C declarations are usually not `noexcept`, and taking the address of a standard library function is unspecified. Where an imported DLL symbol cannot be a template argument, use a named deleter class. Release results are discarded.

### 5.3 `unique_resource<Traits>`

Move-only ownership of integer or value handles (P2).

```cpp
struct fd_traits {
    using handle_type = int;
    static int  invalid() noexcept { return -1; }
    static bool is_valid(int fd) noexcept { return fd >= 0; }
    static int  close(int fd) noexcept { return ::close(fd); }
};

template<class Traits> class unique_resource {
public:
    using handle_type = typename Traits::handle_type;  // trivially copyable
    unique_resource() noexcept;
    explicit unique_resource(handle_type adopted) noexcept;
    // move construct and assign; copying deleted; destructor closes if valid
    handle_type get() const noexcept;
    explicit operator bool() const noexcept;
    [[nodiscard]] handle_type release() noexcept;
    void reset(handle_type next = Traits::invalid()) noexcept;
    auto close() noexcept;  // precondition: owns a handle; returns Traits::close
};
```

`close()` empties the object before calling the C function and never retries. This assumes the C function consumes the handle even when it fails. If it does not, write a dedicated owner with an explicit state machine.

`borrowed_handle<Traits>` is the matching non-owning, copyable type. It converts implicitly from an lvalue `unique_resource` and rejects rvalues.

### 5.4 `ref_ptr<T, Policy>`

For C libraries with their own reference counts (P3). `Policy` provides `noexcept` static `retain(T*)` and `release(T*)`.

```cpp
ref_ptr<node, node_refs> a{adopt, node_create()};         // takes an existing reference
ref_ptr<node, node_refs> b{retain, node_child(a.get())};  // adds one
```

Copy retains, move transfers, destruction releases. It offers `get`, `release`, `reset` and `swap`. A retain that can fail is unsupported. There are no weak references or cycle detection, and counting is only as thread-safe as the C library.

### 5.5 `pinned<T, End>`

Owns caller-allocated C state that must stay at one address (P5). It is neither copyable nor movable.

```cpp
inline void end_deflate(z_stream* s) noexcept { deflateEnd(s); }
pinned<z_stream, end_deflate> zs;   // value-initialized
int rc = zs.init([](z_stream* s) { return deflateInit(s, 6); },
                 [](int r) noexcept { return r == Z_OK; });
```

`End` runs only if initialization succeeded. Calling `init` on an engaged object is a precondition violation. For movability, hold it in a `std::unique_ptr`.

### 5.6 `acquire`

Adopts a C output handle immediately, whatever the status says (P9).

```cpp
template<class Status, class Owner> struct acquired { Status status; Owner handle; };
template<class Owner, class Call> [[nodiscard]] auto acquire(Call&& call);

auto [rc, db] = acquire<db_ptr>(
    [&](sqlite3** out) { return sqlite3_open(path, out); });
```

`owner_traits<Owner>` gives the handle type and empty value, with specializations for `unique_ptr`, `unique_resource` and `ref_ptr`. The owner must be nothrow-constructible from the handle, and `call` must not throw after producing one. Do not use `acquire` where a failed call writes a borrowed or indeterminate value. Multiple outputs are written as ordinary wrapper code returning a named struct.

### 5.7 Error policy and capture

One policy per API or per status family (P7, P8). Policies are passed explicitly, not specialized on the code type, because many unrelated APIs use `int`.

```cpp
struct sqlite_policy {
    using status_type = int;
    using error_type  = cbridge::error<int>;
    static bool ok(int rc) noexcept { return rc == SQLITE_OK; }
    static error_type capture(int rc, sqlite3* db) noexcept {
        return make_error(rc, db ? sqlite3_errmsg(db) : sqlite3_errstr(rc));
    }
};

template<class Code>
struct error { Code code; const char* operation; std::string message; };

template<class Policy, class... Ctx>
[[nodiscard]] result<void, typename Policy::error_type>
check(typename Policy::status_type s, Ctx&&... ctx) noexcept;
```

- The native code is always preserved. The message is an owned copy; if copying cannot allocate, it is left empty.
- Store the status in a variable before calling `check`. A C call and its context query in one argument list have unspecified order.
- A policy MAY also map codes to `std::error_code`.
- `errno_call(fn, failed)` reads `errno` immediately when `failed(value)` is true and returns `result<value, std::error_code>`. `errno_probe` additionally clears `errno` first, for functions such as `strtol`.
- Multi-state returns (row, done, again) become a wrapper enum inside `result<state, E>`, not `check`.
- `error/throw.hpp` provides `value_or_throw`. It must not be used in destructors or C-callable functions.

### 5.8 Strings and arrays

```cpp
class zstring_view {                        // borrowed, NUL-terminated
public:
    zstring_view(const char* s) noexcept;   // precondition: non-null
    zstring_view(const std::string& s) noexcept;
    zstring_view(std::string_view) = delete;
    static std::optional<zstring_view> from_nullable(const char* s) noexcept;
    const char* c_str() const noexcept;
};

result<std::string, string_error> make_zstring(std::string_view in);  // allocates
```

`make_zstring` rejects embedded NULs. `buffer_view<T>` is a non-owning `{data, size}` aggregate that stands in for `std::span` in C++17 and converts to and from it in C++20. `argv` owns string copies and a null-terminated `char*` array; moving it keeps the pointers valid. CBridge never converts encodings; wrappers state the encoding they expect.

### 5.9 `fill`

One bounded loop for every size-dependent buffer protocol (P10). **It allocates.**

```cpp
enum class probe_state { done, grow, failed };
template<class S> struct probe {
    probe_state state;
    std::size_t size;   // done: elements written; grow: required, or 0 if unknown
    S status;
};
struct fill_limits { std::size_t initial = 0, max = 1u << 24; unsigned attempts = 8; };
enum class fill_failure { c_error, size_limit, retry_limit, bad_size };
template<class S> struct fill_error { fill_failure reason; S status; };

template<class Buffer, class Status, class Adapter>
[[nodiscard]] result<Buffer, fill_error<Status>>
fill(Adapter&& adapter, fill_limits limits = {});
// adapter: probe<Status>(buffer_view<typename Buffer::value_type>)
```

The adapter translates the C convention, including whether sizes count the terminator, and must accept an empty view. The loop retries if the size changes between calls, always grows on `grow`, and rejects a reported size larger than the buffer. It is not for streaming APIs.

### 5.10 Numbers, flags and structs

- `checked_cast<To>(from)` returns `std::optional<To>` for integer types, excluding `bool` and character types.
- `flags<E>` is opt-in through `enable_flags<E>` and requires a scoped enum with a fixed underlying type. It provides `|`, `&`, `^`, `contains`, `without`, `bits` and `from_bits`, and preserves unknown bits. There is no `~`, since the set of valid bits belongs to the API.
- Enum values that are not flags use explicit `to_c` and `from_c` functions. Keep the raw integer where unknown values must round-trip.
- `init_sized<T, &T::size_member>()` value-initializes a C struct and sets its size field. Plain structs use `T{}`. Prefer the library’s own init function or macro where one exists. Padding bytes are not guaranteed.

### 5.11 `guard` and `callback_ref`

For callbacks used only during one C call (P13, P15, P16). No allocation.

```cpp
template<class F, class Fail>
auto guard(F&& f, Fail&& fail) noexcept;

template<class Sig, std::size_t Ud, class F, class Fail>
class callback_ref {                 // neither copyable nor movable
public:
    static Sig* function() noexcept;
    void* context() noexcept;
    void rethrow_if_failed();        // call after C returns
};
template<class Sig, std::size_t Ud, class F, class Fail>
auto make_callback_ref(F& f, Fail fail);   // temporaries are rejected
```

`Ud` is the index of the `void*` parameter, at any position. `fail` is `noexcept`, takes either nothing or a `std::exception_ptr`, and returns the value C receives when `f` throws. There is no default, because zero means success in some APIs and stop in others. The first exception is kept, and storing it must be race-free.

### 5.12 `registration`

For callbacks C keeps until they are removed (P14).

```cpp
template<class Sig, std::size_t Ud, class F, class Fail, class Reg, class Unreg>
[[nodiscard]] auto register_callback(F f, Fail fail, Reg reg, Unreg unreg);
// reg(Sig*, void*)  -> result<Token, E>
// unreg(Token)      -> bool, noexcept; true means no running or future calls
// returns result<registration<...>, E>
```

- The callable lives in a heap box with a stable address, so the `registration` itself is movable.
- The box exists before `reg` runs, so invocation during registration is safe.
- Deregistration is armed only after `reg` succeeds.
- The destructor unregisters, then destroys the box. `close()` does the same and reports the outcome.
- If `unreg` returns false, the box is deliberately leaked. A leak is preferable to use-after-free.
- `take_failure()` returns the captured `exception_ptr`, if any.

The author MUST ensure that success from `unreg` really means quiescence, adding a gate or lock if the C library does not guarantee it. A registration must not be destroyed from inside its own callback. In a single-slot API, reset the old registration before creating a new one, or the old one may later remove the new callback.

### 5.13 `transfer_callback` and `one_shot`

For contexts that C owns.

```cpp
template<class Sig, std::size_t Ud, class F, class Fail>
auto transfer_callback(F f, Fail fail);   // returns a move-only callback_box
// box.function(), box.context(), box.destroy_function(), box.release()
```

The box owns the context until `release()`. The author MUST state whether C takes ownership on every call or only on success. `make_state_box(f)` is the lower-level form for C APIs that fetch context through an accessor. `one_shot` deletes its box after the single invocation and MUST provide a cancel path in case the callback never fires. Here `fail` is the only error channel, since no C++ caller can receive a rethrow.

### 5.14 Optional extensions

- `typed_option<Id, T>` pairs a variadic setter’s option with its exact promoted argument type. Other variadic functions and function-like macros get hand-written `inline` overloads (P17).
- `global_init<Traits>` shares reference-counted process-wide initialization. Counting is per program image (P21).
- `synchronized<T, Mutex>` gives access to a value only inside `with(f)`, which returns by value. Code using the raw handle is not protected.

## 6. Ownership, lifetime and resource management

### 6.1 Vocabulary

| Intent | Type | Can be empty | Copy | Move |
| --- | --- | --- | --- | --- |
| Unique pointer owner | `owned<T, Fn>` | Yes | No | Yes |
| Unique value owner | `unique_resource<Tr>` | Yes | No | Yes |
| C-counted shared owner | `ref_ptr<T, P>` | Yes | Retains | Yes |
| Address-stable state | `pinned<T, End>` | Disengaged | No | No |
| Required borrow | `T&`, `const T&` | No | n/a | n/a |
| Nullable borrow | `T*` | Yes | Yes | Yes |
| Borrowed value handle | `borrowed_handle<Tr>` | Per traits | Yes | Yes |

Borrowed pointers use plain references and pointers. In a CBridge-based API a raw pointer is non-owning.

### 6.2 Null and absence

| C meaning of null or sentinel | C++ form |
| --- | --- |
| Failure | `result<Owner, E>` |
| Legitimate absence of a value | `std::optional<T>` or an empty owner |
| Either, distinguishable by another signal | `result<std::optional<T>, E>` |
| Optional borrowed argument | `T*` |
| Required argument | `T&` or `zstring_view` |

### 6.3 Rules for wrapper authors

1. Every acquisition MUST enter an owner in the same expression or helper that obtains it.
2. Pass `get()` to borrow. Use `release()` to transfer into C. If C consumes only on success, pass `get()` and release after success. If C consumes on every call, release as part of the call.
3. Every borrowed result MUST document its source and what invalidates it: parent destruction, mutation, the next call, or the end of a callback. Accessors returning borrows SHOULD be deleted on rvalues.
4. Dependent objects MUST be destroyed before their parent. Declare the parent member first. Check move assignment, which assigns in declaration order.
5. Members and locals that hold resources MUST be owners, so partial failure unwinds automatically.
6. Release with the matching allocator, such as `sqlite3_free` rather than `std::free`.
7. Destructors are `noexcept`. Where release can fail meaningfully (flush, commit, `fclose`), offer an explicit `close()` and treat the destructor as the fallback.

## 7. Error handling and exception safety

The core reports failures as `result<T, E>`. Exceptions are an opt-in adapter. Programmer errors, such as a null required argument or a second `init`, are preconditions checked by `CBRIDGE_ASSERT`. Allocation failure follows standard C++ behavior and is documented on each allocating function.

| C convention | Handling |
| --- | --- |
| Zero is success | Policy `ok` |
| Negative is error, otherwise a count | Per-family policy that keeps the value |
| Null is failure | Check the owner, capture context immediately |
| `-1` plus `errno` | `errno_call` |
| Error visible only in `errno` | `errno_probe` |
| Thread-local or queued errors | Custom capture; drain queues fully |
| Success, row, done, again | Wrapper enum in `result<state, E>` |

**Guarantees**

- Owners release during stack unwinding.
- Moves, destruction, `release`, `check` and all C-callable functions do not throw.
- A failed CBridge operation leaks nothing that CBridge owns. Effects already made inside the C library are not rolled back.
- With exceptions disabled, `resource`, `callback` and `check` remain usable. Trampolines omit `try`/`catch`, callables must not throw, and `throw.hpp` is unavailable.

## 8. Callback and function adaptation

| C lifetime model | Component | Context owner | Allocates |
| --- | --- | --- | --- |
| Only during the call | `callback_ref` | Caller | No |
| Until explicit removal | `registration` | CBridge box | Yes |
| Until C calls a destroy notifier | `transfer_callback` | C | Yes |
| Fires exactly once | `one_shot` | C | Yes |
| No user-data parameter | Hand-written, stateless | None | No |

- The context MUST be cast back to exactly the type it was created from.
- Callables invoked from several threads MUST be thread-safe.
- `longjmp` out of a callback is unsupported.

**Linkage and calling conventions.** The built-in trampoline is a static member function with C++ language linkage. Mainstream compilers accept it where C expects a function pointer, but the standard does not guarantee this. Strict projects write an `extern "C"` thunk and call `guard` inside it. Non-default conventions such as `__stdcall` need hand-written thunks or a platform header. Never cast between incompatible function pointer types.

```cpp
extern "C" int collect_key(void* ud, const char* key) noexcept {
    return cbridge::guard(
        [&] {
            static_cast<std::vector<std::string>*>(ud)->emplace_back(key);
            return 0;
        },
        []() noexcept { return 1; });
}
```

**Function adaptation.** There is deliberately no generic function binder. A forwarder cannot know which pointer is an output, which length belongs to which buffer, or who owns the result. Wrappers are ordinary functions composed from `acquire`, `check`, `fill` and `checked_cast`.

## 9. Type conversion and data adaptation

| From C++ | To C | Mechanism | Allocates |
| --- | --- | --- | --- |
| `std::string` | `const char*` | `zstring_view` | No |
| `std::string_view` | pointer and length | `data()`, `checked_cast` | No |
| `std::string_view` | terminated string | `make_zstring` | Possibly |
| Contiguous range | pointer and count | `buffer_view` or `std::span` | No |
| Argument list | `int, char**` | `argv` | Yes |
| Flags | integer mask | `flags::bits()` | No |
| Owner | raw handle | `get()` | No |

- A null `char*` MUST NOT reach `std::string` or `std::string_view`.
- Never pass a C++ type in place of a C struct because the layouts look alike. Use the C type, or copy through `to_c` and `from_c`.
- Mirror the C function’s constness. Use `const_cast` only when the callee is documented not to write.
- Constants become `constexpr` values. Pointer-valued sentinel macros that involve casts are used directly or wrapped in an inline function.

## 10. Extensibility and customization

| Point | Form |
| --- | --- |
| Pointer release | `Fn` template argument or named deleter |
| Value handle lifecycle | `Traits` for `unique_resource` |
| Reference counting | `ref_ptr` policy |
| Error meaning | Error policy |
| Buffer convention | `fill` adapter |
| Flag opt-in | `enable_flags<E>` specialization |
| Owner integration | `owner_traits<Owner>` specialization |
| Callback failure | `fail` callable |
| Linkage or convention | Hand-written thunk using `guard` |

New C conventions are supported without changing CBridge. Factories, transfer functions, version selection, synchronization and encoding conversion belong in the wrapper.

## 11. Safety guarantees and limitations

| Enforced at compile time | Enforced at run time | Wrapper author’s duty |
| --- | --- | --- |
| Unique owners cannot be copied | One release per owner | Correct release function |
| Release functions are `noexcept` | Empty handles are not released | Ownership of each parameter and result |
| Pinned state cannot move | Narrowing is checked | Borrow invalidation |
| Temporaries rejected by `callback_ref` | Buffer sizes and retries bounded | Callback quiescence |
| Policies have the required shape | Exceptions stopped at trampolines | Meaning of status codes |
| `string_view` not accepted as terminated | Precondition assertions | Thread safety and reentrancy |

**Limitations**

- Adopting one raw handle into two owners still double-frees.
- Raw access can bypass every invariant. That is the price of interoperability.
- `[[nodiscard]]` warns. It is an error only if warnings are errors.
- Templates infer nothing about ownership, lifetime or thread safety.
- CBridge types have no binary stability. A shared library SHOULD NOT expose them across its boundary.

**Thread safety.** CBridge has no mutable global state outside `global_init`. Distinct objects may be used on distinct threads only if the underlying handles may. Concurrent mutation of one object needs external synchronization.

**Versioning.** Preprocessor checks cover headers only. Where the loaded binary can differ, the wrapper checks the library’s runtime version.

## 12. C++ standard and portability

**The baseline is C++17.** Later features are optional and detected by feature-test macros.

| Standard | Used for |
| --- | --- |
| C++17 (required) | `auto` template parameters, `std::variant`, `std::optional`, `std::string_view`, `std::invoke`, guaranteed copy elision, `[[nodiscard]]` |
| C++20 (optional) | Concepts, `std::span` conversions |
| C++23 (optional) | `std::expected` conversions, `std::out_ptr` interoperation, `resize_and_overwrite` in `fill` |

`std::out_ptr` adopts only at the end of the full expression, so do not read the owner inside that expression. GCC, Clang and MSVC on Linux, Windows and macOS are the intended targets. Minimum compiler versions are to be set by CI results. Platform headers stay out of core headers.

## 13. Usage example

A hypothetical C library:

```c
typedef struct kv kv;
enum { KV_OK = 0, KV_TOO_SMALL = 1, KV_ERR = -1 };
typedef int (*kv_visit_fn)(void* ud, const char* key); /* nonzero stops */

int  kv_open(const char* path, kv** out);   /* may write a handle on failure */
void kv_close(kv* db);
const char* kv_errmsg(const kv* db);
/* len: capacity in; required size (KV_TOO_SMALL) or bytes written out */
int  kv_get(kv* db, const char* key, char* buf, size_t* len);
/* returns KV_ERR if the visitor stops early */
int  kv_foreach(kv* db, kv_visit_fn fn, void* ud);
```

Its wrapper:

```cpp
namespace kvpp {
inline void close_kv(kv* p) noexcept { kv_close(p); }
using handle = cbridge::owned<kv, close_kv>;
using error  = cbridge::error<int>;

struct status_policy {
    using status_type = int;
    using error_type  = kvpp::error;
    static bool ok(int rc) noexcept { return rc == KV_OK; }
    static error_type capture(int rc, const kv* db) noexcept {
        return cbridge::make_error(rc, db ? kv_errmsg(db) : "open failed");
    }
};

class store {
public:
    static cbridge::result<store, error> open(const std::string& path) {
        // The handle is owned even when kv_open reports failure.
        auto [rc, db] = cbridge::acquire<handle>(
            [&](kv** out) { return kv_open(path.c_str(), out); });
        auto ok = cbridge::check<status_policy>(rc, db.get());
        if (!ok) return cbridge::failure{std::move(ok).error()};
        return store{std::move(db)};
    }

    cbridge::result<std::string, cbridge::fill_error<int>>
    get(const std::string& key) {
        return cbridge::fill<std::string, int>(
            [&](cbridge::buffer_view<char> out) {
                std::size_t len = out.size;
                int rc = kv_get(db_.get(), key.c_str(), out.data, &len);
                auto state = rc == KV_OK        ? cbridge::probe_state::done
                           : rc == KV_TOO_SMALL ? cbridge::probe_state::grow
                                                : cbridge::probe_state::failed;
                return cbridge::probe<int>{state, len, rc};
            });
    }

    // visit(const char* key) returns nonzero to stop.
    template<class F>
    cbridge::result<void, error> for_each(F& visit) {
        auto stop = []() noexcept { return 1; };
        auto cb = cbridge::make_callback_ref<int(void*, const char*), 0>(visit, stop);
        int rc = kv_foreach(db_.get(), cb.function(), cb.context());
        cb.rethrow_if_failed();  // before interpreting rc
        return cbridge::check<status_policy>(rc, db_.get());
    }

    kv* native_handle() const noexcept { return db_.get(); }

private:
    explicit store(handle db) noexcept : db_(std::move(db)) {}
    handle db_;
};
}  // namespace kvpp
```

This code was compiled and run with g++ in C++17 mode under AddressSanitizer and UndefinedBehaviorSanitizer, against a stub C library and a throwaway prototype of only the components it uses. That checks the example’s shape, not a CBridge implementation. Other compilers were not tried.

## 14. Testing and validation

A **fake C library**, compiled as C, is required. It implements each convention in section 2, counts acquisitions and releases, and can inject failure at any call, including after writing an output handle.

| Area | Required tests | Success criterion |
| --- | --- | --- |
| Constraints | `static_assert` and compile-fail cases | Exactly the intended programs compile |
| Ownership | Move, self-move, swap, reset, release, adopt, retain | Release counts match |
| Cleanup | Fault injection at every acquisition | No live handles afterwards |
| Exceptions | Throws from callbacks, adapters, allocation | Nothing crosses C; guarantees hold |
| Callbacks | Invoke during registration, failed register and unregister, one-shot, reentrant, concurrent | No use-after-free; intended leaks accounted |
| Errors | Each convention; overwrite ambient state after capture | Code and message preserved |
| Invalid input | Null, empty, oversized, embedded NUL, bad reported size | Documented result, no out-of-bounds access |
| Integration | SQLite, zlib, stdio, POSIX or Win32 handles | Pass on each platform |
| Configurations | C++17, 20, 23; exceptions on and off; debug and release | All pass |
| ABI | C translation unit exercises thunk signatures; layout asserts | Links and behaves correctly |
| Headers | Each compiled alone; two translation units linked | No missing includes or duplicate symbols |

Run AddressSanitizer, UndefinedBehaviorSanitizer, LeakSanitizer and ThreadSanitizer where supported, plus MemorySanitizer for output parameters where available. Fuzz `fill` with arbitrary probe sequences; it must terminate within its limits.

## 15. Performance

These are design targets, not measurements.

| Component | Expected cost | Verify |
| --- | --- | --- |
| Owners | Same as a manual handle and release | `sizeof`, generated code |
| `check` success | One branch | Failure path does not bloat callers |
| Error path | Possible string allocation | Allocation count |
| `result` | Active alternative plus discriminator | Size and moves |
| `callback_ref` | One indirect call, no allocation | Call overhead |
| Persistent callbacks | One allocation each | Allocation count |
| `fill` | Allocation, possibly repeated C calls | Calls per typical size |

Benchmarks compare against hand-written equivalents and record compiler and flags. To limit compile time, keep headers narrow and move non-dependent code into non-template helpers.

## 16. Reconciliation of the source drafts

Where the drafts disagreed, one answer was chosen. These are the choices to review first.

| Topic | Positions in the drafts | Decision and reason |
| --- | --- | --- |
| Name | CBridge (ChatGPT), cbridge (Qwen), Seam (Claude), cxx\_capi (DeepSeek), cwrapxx (Gemini) | CBridge, used by two drafts. Easy to change |
| Baseline | C++17 in four; C++20 in Claude | C++17 for reach. Costs concepts and `std::span` in the core |
| Result type | Own type (ChatGPT, Gemini); `std::expected` alias (Claude, Qwen); `expected` only, plus `status<Code>` (DeepSeek) | Own type with conversions, avoiding a type that changes with compiler flags |
| Error meaning | Traits keyed on the code type, or per-API policy | Explicit policy, since `int` collides |
| Pointer owners | `unique_ptr`, or one universal handle class | `unique_ptr`, plus `unique_resource` for values |
| Borrowed pointers | A wrapper type in four drafts; `T&` and `T*` in Claude | `T&` and `T*`. A wrapper adds a name but no lifetime check |
| Output parameters | `out_param`, `out_handle`, `acquire` | `acquire`, which also covers partial failure |
| Callback exceptions | Terminate, return `Ret{}`, or capture | Capture with a required fallback |
| Callback storage | Inline and immovable, or boxed | Chosen by C lifetime model (section 8) |
| Deregistration | Separate guard, or owning registration | Owning registration, armed after success |
| `string_view` to C | Implicit small-buffer fallback, or explicit | Explicit and rejects embedded NULs. A small-buffer form may come later |
| Flag complement | `~` offered or withheld | Withheld; `without` covers clearing bits |

### Source patterns deliberately not carried over

| Draft | Problem | Replacement |
| --- | --- | --- |
| Gemini `sink_transfer` | Destroys the resource if not committed, although its comment says ownership returns to the owner | Transfer rule 6.3.2 |
| Gemini trampoline | Swallows exceptions and returns `Ret{}`, which may mean success | Required `fail` |
| Gemini `out_handle` | `into_unique` uses an undeclared type name | `acquire` |
| Qwen wrapper example | The handle outlives the callback context during destruction, and re-registration frees the old context before C drops it | `registration` and reset rules (5.12) |
| Qwen wrapper example | A `std::function` context member cannot hold the differently typed context it is assigned | Typed boxes |
| DeepSeek `resource<T, Traits>` | Signature treats `T` as the handle, but examples pass the incomplete pointee type | `owned<T, Fn>` |
| DeepSeek partial-initialization example | Releases both parts before knowing the factory accepted them | Transfer rule 6.3.2 |

## 17. Implementation roadmap

Each phase ends only when its tests in section 14 pass.

1. **Foundation:** `config`, `core` including `result`, fake C library, CI matrix, compile-fail harness.
2. **Resources:** `owned`, `unique_resource`, `borrowed_handle`, `acquire`, `pinned`, `ref_ptr`.
3. **Errors:** `error`, `check`, `errno` helpers, throwing adapter.
4. **Data:** `zstring_view`, `argv`, `init_sized`, `fill`.
5. **Callbacks:** `guard` and `callback_ref`, then `transfer_callback` and `one_shot`, then `registration`.
6. **Validation:** wrap SQLite, zlib and OS APIs; revise awkward interfaces before 1.0.
7. **Extensions:** `typed_option`, `global_init`, `synchronized`, calling-convention header.

**Release criteria:** all section 14 tests pass, every API-specific assumption is documented, original C declarations are unchanged, and performance claims are backed by published measurements.

**Open items:** `owner_traits` and `make_state_box` signatures; the `one_shot` cancellation API; a non-allocating error message option; a small-buffer string adapter; minimum compiler versions.
