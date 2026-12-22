# Wrapping a C Library with CBridge

This guide walks through wrapping a small C library step by step, then lists the invariants that CBridge cannot enforce at compile time. For design rationale and exact contracts, see the [specification](../CBridge.md); each header also summarizes its own API.

Complete the [checklist](checklist.md) before wrapping your own library.

## Target C Library

```c
typedef struct dev dev;
typedef void (*dev_event_fn)(int event, void* ud);
typedef int (*dev_visit_fn)(void* ud, const char* name); /* nonzero stops */

int  dev_open(const char* path, dev** out); /* 0, or a negative code; may write a handle on failure */
void dev_close(dev* d);
const char* dev_errmsg(const dev* d);       /* valid until the next call on d */
int  dev_name(dev* d, char* buf, size_t* len); /* len: capacity in, size out; 1 = too small */
int  dev_each(dev* d, dev_visit_fn fn, void* ud);
int  dev_listen(dev* d, dev_event_fn fn, void* ud); /* an id, or a negative code */
int  dev_unlisten(dev* d, int id);          /* waits for running callbacks; 0 on success */
int  dev_on_exit(dev* d, dev_event_fn fn, void* ud, void (*destroy)(void*)); /* owns ud if 0 */
int  dev_channel(dev* d);                   /* a channel number, or -1 */
int  dev_channel_close(int channel);
```

## 1. Own the Handle

Wrap the cleanup function in a `noexcept` function, then define the owner type:

```cpp
#include <cbridge/resource/owned.hpp>

inline void close_dev(dev* d) noexcept { dev_close(d); }
using dev_ptr = cbridge::owned<dev, close_dev>;  // std::unique_ptr alias
```

For non-pointer handles (such as integer descriptors), define a traits struct and use `unique_resource`:

```cpp
#include <cbridge/resource/unique_resource.hpp>

struct channel_traits {
    using handle_type = int;
    static int invalid() noexcept { return -1; }
    static bool is_valid(int c) noexcept { return c >= 0; }
    static int close(int c) noexcept { return dev_channel_close(c); }
};
using channel = cbridge::unique_resource<channel_traits>;

inline channel open_channel(dev& d) { return channel(dev_channel(&d)); }
```

Other ownership helpers:
* `ref_ptr` for reference-counted objects managed by the C library.
* `pinned` for structs you allocate that must not move in memory (such as `z_stream`).

## 2. Define Failure and Adopt Output Handles

An error policy maps a C status code to an error type. Pass it to `check` to inspect results:

```cpp
#include <cbridge/error/check.hpp>
#include <cbridge/error/error.hpp>

using dev_error = cbridge::error<int>;  // status code plus an owned message copy

struct dev_policy {
    using status_type = int;
    using error_type = dev_error;
    static bool ok(int rc) noexcept { return rc >= 0; }
    static error_type capture(int rc, const dev* d) noexcept {
        return cbridge::make_error(rc, d ? dev_errmsg(d) : "no device");
    }
};
```

`acquire` adopts any output handle written by the C function—even if the call fails—so partial handles still get cleaned up:

```cpp
#include <cbridge/resource/acquire.hpp>

inline cbridge::result<dev_ptr, dev_error> open_dev(const char* path) {
    auto [rc, d] = cbridge::acquire<dev_ptr>([&](dev** out) { return dev_open(path, out); });
    auto ok = cbridge::check<dev_policy>(rc, d.get());
    if (!ok) return cbridge::failure{std::move(ok).error()};
    return std::move(d);
}
```

> **Evaluation order:** Store the C return status in a local variable before passing it to `check`. In `check<P>(c_call(d), d)`, argument evaluation order is unspecified.

Related helpers:
* `check_value` preserves a non-negative status that also carries a value (such as a count or ID).
* `errno_call` and `errno_probe` wrap functions that report errors via `errno`.
* `value_or_throw` converts a `result` into a thrown exception.

## 3. Read Into a Sized Buffer

`fill` implements the "query size, allocate, retry" loop. Your callback adapts a single C call and returns a `probe` describing what happened:

```cpp
#include <cbridge/data/fill.hpp>

#include <string>

inline cbridge::result<std::string, cbridge::fill_error<int>> name_of(dev& d) {
    return cbridge::fill<std::string, int>([&](cbridge::buffer_view<char> out) {
        std::size_t len = out.size;
        const int rc = dev_name(&d, out.data, &len);
        const auto state = rc == 0   ? cbridge::probe_state::done
                           : rc == 1 ? cbridge::probe_state::grow
                                     : cbridge::probe_state::failed;
        return cbridge::probe<int>{state, len, rc};
    });
}
```

Buffer sizing notes:
* **NUL terminator:** If C includes the trailing NUL byte in its reported size, subtract 1 before returning `done`.
* **Unknown size:** If C cannot report the required size, return `grow` with size `0`. `fill` starts at 64 elements and doubles each retry for up to 8 attempts (4,096 elements by default). Increase `fill_limits::initial` or `fill_limits::attempts` if you need larger buffers.

## 4. Pass Callbacks

Pick the callback helper based on how long C retains the function pointer:

| C Retains Callback | Helper | Callable Lifetime Owner |
| --- | --- | --- |
| During a single call | `callback_ref` | Caller; no heap allocation |
| Until explicitly unregistered | `register_callback` | The `registration` object |
| Until C calls a destroy callback | `transfer_callback` | C, after `release()` |
| Until it fires once | `one_shot` | C, after `release()` |

Pass the C function type and the index of its `void*` user-data parameter as template arguments. Your callable receives the remaining parameters. Provide a `noexcept` `fail` callable to specify what C receives if your callback throws (there is no default because only your wrapper knows what value signals failure or stop).

### Scoped to One Call (`callback_ref`)

```cpp
#include <cbridge/callback/callback_ref.hpp>

template<class F>
cbridge::result<void, dev_error> each(dev& d, F& visit) {
    auto cb = cbridge::make_callback_ref<int(void*, const char*), 0>(
        visit, []() noexcept { return 1; });
    const int rc = dev_each(&d, cb.function(), cb.context());
    cb.rethrow_if_failed();  // inspect before checking rc
    return cbridge::check<dev_policy>(rc, &d);
}
```

### Managed Registration (`register_callback`)

```cpp
#include <cbridge/callback/registration.hpp>

template<class F>
auto listen(dev& d, F on_event) {
    return cbridge::register_callback<void(int, void*), 1>(
        std::move(on_event), []() noexcept {},
        [&d](dev_event_fn fn, void* ud) {
            const int id = dev_listen(&d, fn, ud);
            return cbridge::check_value<dev_policy>(id, &d);
        },
        [&d](int id) noexcept { return dev_unlisten(&d, id) == 0; });
}
```

### Transferred Ownership (`transfer_callback`)

```cpp
#include <cbridge/callback/transfer.hpp>

template<class F>
cbridge::result<void, dev_error> on_exit(dev& d, F f) {
    auto box = cbridge::transfer_callback<void(int, void*), 1>(std::move(f), []() noexcept {});
    const int rc = dev_on_exit(&d, box.function(), box.context(), box.destroy_function());
    if (rc >= 0) box.release();  // C takes ownership only when registration succeeds
    return cbridge::check<dev_policy>(rc, &d);
}
```

> **Linkage:** Generated function pointers have C++ linkage, which all mainstream compilers accept. For strict `extern "C"` conformance, write an `extern "C"` wrapper function and invoke `guard` inside it.

## Invariants You Must Maintain

Violating any of these rules causes undefined behaviour because CBridge cannot verify them statically:

* **Matching deallocators:** Pair every acquired resource with the release function matching how it was allocated.
* **Borrowed lifetimes:** Document what operations invalidate any returned pointer or view.
* **Destruction order:** Declare parent objects before dependents so members destroy in reverse order. In particular, destroy a `registration` before the handle it is attached to.
* **Safe unregistration:** Your unregister function (`unreg`) may return `true` only after no callback is running and no new callback can start. If the C API does not guarantee synchronization, add a mutex or gate.
* **No self-destruction in callbacks:** Never destroy or close a `registration` from inside its own callback.
* **Rollback on registration failure:** Your registration function (`reg`) may return an error or throw only if C did not retain the callback.
* **Thread safety:** Ensure any callable invoked concurrently from multiple threads is synchronized.
* **Consistent build flags:** Compile all translation units with identical `CBRIDGE_ASSERT` and exception settings. Precondition violations (such as reading a failed `result`) trigger `CBRIDGE_ASSERT`, which defaults to `assert` and compiles out under `NDEBUG`. When exceptions are disabled, callbacks must not throw and `error/throw.hpp` cannot be used.
