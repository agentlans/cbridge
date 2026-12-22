# CBridge Cheatsheet

CBridge is a header-only C++17 library for wrapping C APIs safely. Everything lives in namespace `cbridge`. Add `include/` to your include path or link `cbridge::cbridge` in CMake. There is no umbrella header—include only the headers you use.

**Core workflow:** Own the handle, convert status codes into a `result`, and never let an exception cross into C.

## Verify Before Wrapping

Check the C library's documentation or source code first. Do not guess—CBridge cannot catch wrong assumptions, and guessing risks memory corruption. If an answer is unknown, stop and look it up.

1. Who owns each pointer, and which function releases it?
2. What invalidates a borrowed pointer?
3. Which return values indicate failure, and what state is in output parameters afterward?
4. Do buffer sizes count the terminating `NUL`? Is a null buffer with size `0` valid?
5. How long does C retain a callback? Can it still run after removal?
6. Which calls are safe from multiple threads?

Before wrapping a new library, fill out the full [checklist](checklist.md).

## Choose a Helper

| Category | C API Pattern | CBridge Tool | Header (`<cbridge/...>`) |
| --- | --- | --- | --- |
| **Resources** | `T* open()` / `close(T*)` | `owned<T, close_fn>` | `resource/owned.hpp` |
| **Resources** | `int open(T** out)` | `acquire<Owner>(call)` | `resource/acquire.hpp` |
| **Resources** | `ref(T*)` / `unref(T*)` | `ref_ptr<T, Policy>` | `resource/ref_ptr.hpp` |
| **Resources** | Struct you allocate that must not move | `pinned<T, end_fn>` | `resource/pinned.hpp` |
| **Resources** | Integer or non-pointer handle | `unique_resource<Traits>` | `resource/unique_resource.hpp` |
| **Errors** | Status codes | `check<Policy>(rc, ctx...)` | `error/check.hpp`, `error/error.hpp` |
| **Errors** | Status that also returns a count or ID | `check_value<Policy>(rc, ctx...)` | `error/check.hpp` |
| **Errors** | `-1` with `errno` | `errno_call(fn, failed)` | `error/errno.hpp` |
| **Errors** | Errors reported only via `errno` (such as `strtol`) | `errno_probe(fn, failed)` | `error/errno.hpp` |
| **Data** | `const char*` parameter | `zstring_view`, `make_zstring(sv)` | `data/string.hpp` |
| **Data** | `int argc, char** argv` | `argv::make({"a", "b"})` | `data/argv.hpp` |
| **Data** | Struct with a size field | `init_sized<T, &T::size>()` | `data/struct.hpp` |
| **Data** | "Buffer too small, retry" loop | `fill<Buffer, Status>(adapter)` | `data/fill.hpp` |
| **Core** | Bit flags | `flags<E>` | `core/flags.hpp` |
| **Core** | Narrowing integer conversion (`size_t` to `int`) | `checked_cast<int>(n)` (`std::optional`) | `core/checked_cast.hpp` |
| **Callbacks** | Callback used for one call | `make_callback_ref<Sig, Ud>(f, fail)` | `callback/callback_ref.hpp` |
| **Callbacks** | Callback kept until unregistered | `register_callback<Sig, Ud>(f, fail, reg, unreg)` | `callback/registration.hpp` |
| **Callbacks** | Callback with a destroy callback | `transfer_callback<Sig, Ud>(f, fail)` | `callback/transfer.hpp` |
| **Callbacks** | Single-fire callback | `one_shot<Sig, Ud>(f, fail)` | `callback/transfer.hpp` |
| **Callbacks** | Custom `extern "C"` callback wrapper | `guard(f, fail)` | `callback/guard.hpp` |

**Callback parameters:** `Sig` is the C function type (such as `int(void*, int)`). `Ud` is the index of its `void*` context parameter. Your callable receives the remaining parameters. `fail` must be `noexcept` and returns the value C receives if your callable throws.

## Complete Example

### Target C API

```c
typedef struct db db;
int  db_open(const char* path, db** out);         /* 0 = ok; may write a handle on failure */
void db_close(db* d);
const char* db_errmsg(const db* d);
int  db_get(db* d, char* buf, size_t* len);       /* 1 = too small, *len = size needed */
int  db_each(db* d, int (*fn)(void* ud, int row), void* ud);   /* nonzero from fn stops */
int  db_listen(db* d, void (*fn)(int ev, void* ud), void* ud); /* id, or negative */
int  db_unlisten(db* d, int id);                  /* 0 = ok, no more calls */
```

### C++ Wrapper

```cpp
#include <cbridge/callback/callback_ref.hpp>
#include <cbridge/callback/registration.hpp>
#include <cbridge/data/fill.hpp>
#include <cbridge/error/check.hpp>
#include <cbridge/error/error.hpp>
#include <cbridge/resource/acquire.hpp>
#include <cbridge/resource/owned.hpp>
#include <string>
#include <utility>
namespace cb = cbridge;

// Release functions passed to owned must be noexcept.
inline void close_db(db* d) noexcept { db_close(d); }
using db_ptr = cb::owned<db, close_db>;  // std::unique_ptr alias

// Define success and how to capture error details.
struct db_policy {
    using status_type = int;
    using error_type = cb::error<int>;  // exposes .code, .message, and .operation
    static bool ok(int rc) noexcept { return rc >= 0; }
    static error_type capture(int rc, const db* d) noexcept {
        return cb::make_error(rc, d ? db_errmsg(d) : "no handle");
    }
};

// Adopt output handle even if db_open returns an error.
inline cb::result<db_ptr, cb::error<int>> open_db(const char* path) {
    auto [rc, d] = cb::acquire<db_ptr>([&](db** out) { return db_open(path, out); });
    auto ok = cb::check<db_policy>(rc, d.get());
    if (!ok) return cb::failure{std::move(ok).error()};
    return std::move(d);
}

// Grow buffer via fill: report done (bytes written), grow (bytes needed, 0 = unknown), or failed.
inline cb::result<std::string, cb::fill_error<int>> get(db& d) {
    return cb::fill<std::string, int>([&](cb::buffer_view<char> out) {
        std::size_t len = out.size;
        const int rc = db_get(&d, out.data, &len);
        return cb::probe<int>{rc == 0   ? cb::probe_state::done
                              : rc == 1 ? cb::probe_state::grow
                                        : cb::probe_state::failed, len, rc};
    });
}

// Single-call callback: F takes (int row) and returns int.
template<class F>
cb::result<void, cb::error<int>> each(db& d, F& f) {
    auto cb_ref = cb::make_callback_ref<int(void*, int), 0>(f, []() noexcept { return 1; });
    const int rc = db_each(&d, cb_ref.function(), cb_ref.context());
    cb_ref.rethrow_if_failed();  // rethrow before reading rc
    return cb::check<db_policy>(rc, &d);
}

// Persistent callback until closed: F takes (int ev). Keep the returned registration alive.
template<class F>
auto listen(db& d, F f) {
    return cb::register_callback<void(int, void*), 1>(
        std::move(f), []() noexcept {},
        [&d](void (*fn)(int, void*), void* ud) {
            const int id = db_listen(&d, fn, ud);
            return cb::check_value<db_policy>(id, &d);  // result<int, error>
        },
        [&d](int id) noexcept { return db_unlisten(&d, id) == 0; });
}
```

### Usage

```cpp
inline int demo() {
    auto opened = open_db("demo");
    if (!opened) return opened.error().code;
    db_ptr d = std::move(opened).value();

    std::string text = get(*d).value();

    int sum = 0;
    auto add = [&](int row) { sum += row; return 0; };  // must be a named lvalue
    if (!each(*d, add)) return -1;

    auto listener = listen(*d, [&](int ev) { sum += ev; });
    if (!listener) return listener.error().code;
    listener.value().close();  // or let the destructor unregister
    return sum + static_cast<int>(text.size());
}
```

## Additional Snippets

```cpp
#include <cbridge/core/checked_cast.hpp>
#include <cbridge/core/flags.hpp>
#include <cbridge/data/string.hpp>
#include <cbridge/error/errno.hpp>
#include <cbridge/resource/unique_resource.hpp>
#include <fcntl.h>
#include <unistd.h>

struct fd_traits {  // non-pointer integer handle
    using handle_type = int;
    static int invalid() noexcept { return -1; }
    static bool is_valid(int fd) noexcept { return fd >= 0; }
    static int close(int fd) noexcept { return ::close(fd); }
};
using unique_fd = cb::unique_resource<fd_traits>;

inline cb::result<unique_fd, std::error_code> open_file(cb::zstring_view path) {
    return cb::errno_call([&] { return unique_fd(::open(path.c_str(), O_RDONLY)); },
                          [](const unique_fd& fd) { return !fd; });
}

enum class mode : int { read = 1, write = 2 };
template<> inline constexpr bool cbridge::enable_flags<mode> = true;  // at namespace scope
inline int raw_mode() { return (cb::flags{mode::read} | mode::write).bits(); }

inline int to_int(std::size_t n) { return cb::checked_cast<int>(n).value_or(-1); }
```

## `result<T, E>` Quick Reference

| Action | Syntax |
| --- | --- |
| Return success | `return value;` or `return {};` (for `result<void, E>`) |
| Return error | `return cbridge::failure{error};` |
| Check state | `if (r)` or `r.has_value()` |
| Read value or error | `r.value()`, `r.error()`; move out with `std::move(r).value()` |
| Transform or chain | `r.transform(f)`, `r.and_then(f)` |
| Throw on error | `value_or_throw(std::move(r))` (from `error/throw.hpp`) |

`value()` does not throw. Reading the inactive state triggers an assertion failure, or undefined behavior when `NDEBUG` is defined—always check first.

## Key Rules

1. Evaluate the C call into a local variable first, then pass it to `check`. Never nest the call inside `check(...)`.
2. `get()` borrows a handle for C; `release()` transfers ownership away.
3. `make_callback_ref` requires a named callable and is valid only while that callable stays alive.
4. Call `rethrow_if_failed()` after the C function returns and before inspecting its status code.
5. Destroy a `registration` before its underlying handle, and never from inside its own callback.
6. Return `true` from `unreg` only when no callback is running and none can start. If `unreg` returns `false`, CBridge intentionally leaks the callable to avoid use-after-free.
7. For `transfer_callback` and `one_shot`, call `release()` if and only if C takes ownership.
8. `fill` starts with an empty view, so the adapter must handle a null pointer and size `0`. When size is unknown, increase `fill_limits::initial` or `fill_limits::attempts` to exceed 4,096 elements.
9. Compile every translation unit with matching `CBRIDGE_ASSERT` and exception flags.

## Non-Existent APIs (Do Not Guess)

These names do not exist in CBridge—avoid guessing them from similar libraries:
`cbridge.hpp`, `result::value_or`, `result::unwrap`, `operator*` on `result`, `~flags`, `unique_resource::operator*`.

Further reading: [checklist](checklist.md), [guide](guide.md), [complete example](../examples/kv/kvpp.hpp), [specification](../CBridge.md).
