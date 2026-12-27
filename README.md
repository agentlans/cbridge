# CBridge

A header-only C++17 library for writing safe wrappers over existing C APIs. You state the facts about a C API—such as ownership rules and failure codes—and CBridge supplies the mechanics: resource ownership, error results, buffer sizing, and callbacks that prevent exceptions from crossing into C. It depends only on the standard library and works with or without exceptions.

```cpp
// Custom deleter function used to automatically close a SQLite database handle when it goes out of scope.
// `noexcept` promises this cleanup function will not throw exceptions.
inline void close_db(sqlite3* db) noexcept { sqlite3_close(db); }

// RAII smart-pointer alias for a SQLite handle (`sqlite3*`) that automatically calls `close_db` on destruction.
// Behaves like a `std::unique_ptr<sqlite3, decltype(&close_db)>`, ensuring no connection leak.
using db_ptr = cbridge::owned<sqlite3, close_db>;

// Error-handling policy defining how SQLite return codes are evaluated and turned into error objects.
struct policy {
    using status_type = int;               // Type of raw status/return codes returned by SQLite (e.g., `rc`).
    using error_type = cbridge::error<int>; // Structured error type storing the error code and message.

    // Returns true if SQLite return code `rc` indicates success (`SQLITE_OK`).
    static bool ok(int rc) noexcept { return rc == SQLITE_OK; }

    // Builds a `cbridge::error<int>` from return code `rc` and the last error message on database handle `db`.
    static error_type capture(int rc, sqlite3* db) noexcept {
        return cbridge::make_error(rc, sqlite3_errmsg(db));
    }
};

// Opens the SQLite database at `path` (file path or ":memory:").
// Returns either an owned `db_ptr` on success or a `cbridge::error<int>` on failure.
cbridge::result<db_ptr, cbridge::error<int>> open(const char* path) {
    // Runs `sqlite3_open(path, out)` to initialize a handle into `out`.
    // `rc` is SQLite's integer status code; `db` is the smart-pointer (`db_ptr`) wrapping the `sqlite3*` handle.
    // The handle is owned even if opening fails, so `close_db` still cleans it up when `db` goes out of scope.
    auto [rc, db] = cbridge::acquire<db_ptr>(
        [&](sqlite3** out) { return sqlite3_open(path, out); });

    // Checks `rc` using `policy::ok(rc)`; if failed, uses `policy::capture(rc, db.get())` to record the error.
    // `db.get()` extracts the raw `sqlite3*` pointer without giving up ownership.
    auto ok = cbridge::check<policy>(rc, db.get());

    // If `ok` is false (opening failed), extract and return the captured error (`db` is automatically closed here).
    if (!ok) return cbridge::failure{std::move(ok).error()};

    // Transfer ownership of the open `db_ptr` to the caller without copying the smart pointer.
    return std::move(db);
}
```

- [Cheatsheet](docs/cheatsheet.md) — every tool on one page, with a complete wrapper
- [Checklist](docs/checklist.md) — facts to gather about a C library before wrapping it
- [Guide](docs/guide.md) — wrap a C library step by step, and rules you must get right yourself
- [examples/kv](examples/kv/kvpp.hpp) — a complete wrapper
- [Specification](CBridge.md) — contracts and design rationale
- [Contributing](CONTRIBUTING.md) and [Changelog](CHANGELOG.md)

**Status:** `0.1.0` (early release). Well tested on x86-64 Linux, and untested on Windows and macOS; see [Testing](#testing). Public interfaces may still change before `1.0`.

---

## Use

```cmake
add_subdirectory(CBridge)            # or: find_package(cbridge 0.1 REQUIRED)
target_link_libraries(app PRIVATE cbridge::cbridge)
```

To install for `find_package`:

```sh
cmake -S . -B build -DCBRIDGE_BUILD_TESTS=OFF && cmake --install build --prefix <dir>
```

Without CMake, add `include/` to your include path. Include only the headers you need; there is no umbrella header.

| Need | Header(s) under `cbridge/` |
| --- | --- |
| Value or error | `core/result.hpp` |
| Pointer and length, integer narrowing, bit flags | `core/buffer_view.hpp`, `core/checked_cast.hpp`, `core/flags.hpp` |
| Own a pointer, value handle, counted reference, or in-place state | `resource/owned.hpp`, `unique_resource.hpp`, `ref_ptr.hpp`, `pinned.hpp` |
| Adopt an output handle | `resource/acquire.hpp` |
| Status codes, `errno`, exceptions | `error/check.hpp`, `error.hpp`, `errno.hpp`, `throw.hpp` |
| Strings, argument lists, sized buffers, and structs | `data/string.hpp`, `argv.hpp`, `fill.hpp`, `struct.hpp` |
| Callbacks: during a call, until removed, or owned by C | `callback/callback_ref.hpp`, `registration.hpp`, `transfer.hpp` |
| Write a custom `extern "C"` callback | `callback/guard.hpp` |
| Variadic setters, global init, locking, `__stdcall` | `ext/` |

Every translation unit in a program must agree on `CBRIDGE_ASSERT` (default: `assert`) and on whether exceptions are enabled.

---

## Specification choices and additions

Where the specification left room for design choices, CBridge settles on:

- **`owner_traits<Owner>`**: defines `handle_type`, `empty()`, and `adopt(handle)`.
- **`make_state_box(f)`**: returns a `state_box<F>`; callbacks recover the instance with `state_box<F>::from_context(void*)`.
- **`one_shot` cancellation**: passes the context to `cancel_function()`. For each released context, either the callback or the cancel function runs, never both.
- **`result`**: requires a nothrow-movable `E`, and disables assignment if moving `T` may throw, preserving single-active-alternative guarantees.
- **`buffer_view`**: an aggregate, so it does not convert implicitly *from* `std::span` (use `make_buffer_view(span)`). Conversion *to* `std::span` is implicit.
- **`fill`**: passes null data with an empty view regardless of buffer type. `attempts` counts adapter calls, and the buffer doubles when a required size is unknown or not larger than the current buffer.
- **`checked_cast`**: includes `signed char` and `unsigned char` alongside `int8_t` and `uint8_t`.
- **`errno` errors**: use `std::generic_category()`. `errno_probe(fn, failed)` reports failure only when `failed` is true and `errno` was set.
- **`registration`**: supports void tokens, and `take_failure()` remains usable after `close()`.
- **Additions**: `check_value` (for status codes that also carry counts), `and_then`, `transform`, `pinned::end`, `pinned::release`, and `stdcall_entry`.

Not yet provided: a non-allocating error message and a small-buffer string adapter, both listed in the specification as future options.

---

## Testing

```sh
cmake -S . -B build && cmake --build build -j && ctest --test-dir build
tests/matrix.sh          # compilers x standards x exceptions x sanitizers
```

If Clang cannot locate a C++ standard library automatically, `tests/matrix.sh` falls back to `g++`'s library. Set `CLANG_FLAGS` to select a different one.

### Tested

Measured on a single x86-64 Linux machine using libstdc++ in December 2026:

| Compiler | Configurations |
| --- | --- |
| GCC 13.3, Clang 18.1 | C++17, 20, and 23 in Debug and Release, with and without exceptions |
| GCC 13.3, Clang 18.1 | AddressSanitizer (with leak checks) and UndefinedBehaviorSanitizer in C++17, 20, and 23; ThreadSanitizer in C++17 |
| GCC 11, GCC 12, Clang 16 | C++17 and C++20, Debug only |
| Clang 22 | C++17 and C++23, Debug only |

The test suite covers:

- All C conventions in the specification via a fault-injecting mock C library
- Small wrappers over SQLite, zlib, stdio, and POSIX functions
- Compile-fail tests and `CBRIDGE_ASSERT` precondition checks
- Standalone header inclusion and `find_package` consumption of an installed build
- `fill` with randomized inputs and a 20-second fuzz run

### Partly tested

- **MemorySanitizer**: runs only two test programs because the system C++ library lacks MSan instrumentation.
- **`<windows.h>` compatibility**: checked on Linux by defining `min` and `max` macros rather than compiling on Windows.
- **`__stdcall`**: tested using the Microsoft x64 calling convention as a stand-in.
- **Thread safety**: covered by a small set of scenarios; ThreadSanitizer only detects races triggered during execution.
- **Documentation samples**: snippets in this README, the guide, and the cheatsheet were compiled manually (and cheatsheet examples executed), but are not verified automatically and may drift. `examples/kv` is part of the test suite.

### Untested

- **Windows, MSVC, and macOS**: no builds run on these platforms, and compile-fail tests are disabled for MSVC.
- **CI workflow**: has not been executed, including its Linux jobs.
- **Other targets**: libc++, 32-bit builds, and ARM or other non-x86 architectures.
- **`std::out_ptr`**: test is skipped because the test environment's standard library does not provide it.
- **Production use and code coverage**: coverage metrics have not been collected.

### What cannot be automated

Compilers and tests cannot verify your assumptions about a C API—such as pointer ownership, failure codes, callback lifetimes, or thread-safety guarantees. CBridge relies on those inputs, and inaccuracies can cause leaks, crashes, or silent corruption. Complete the [checklist](docs/checklist.md) from the library's documentation or source before writing a wrapper.

Running your wrapper's tests under sanitizers catches many mistakes, though not all; see the [guide](docs/guide.md#what-you-must-get-right) for the rules you must uphold.

Benchmarks also require manual attention: they are not run as part of `ctest`, timings depend on hardware, and nothing flags regressions automatically.

---

## Measurements

`bench/bench.cpp` on x86-64 Linux (`-O3 -DNDEBUG`, C++17). Values show median nanoseconds per operation across three runs on one machine; differences of a few percent are within run-to-run noise:

| Operation | GCC 13.3 by hand | CBridge | Clang 18.1 by hand | CBridge |
| --- | --- | --- | --- | --- |
| Open and close a handle | 1.30 | 1.31 | 1.30 | 1.31 |
| Check a successful status | 0.39 | 0.39 | 0.41 | 0.41 |
| Call back 100 times | 88.4 | 88.4 | 118.3 | 117.5 |
| Register, fire once, unregister | 10.1 | 10.5 | 10.6 | 14.9 |
| Two-call sizing into a string | 18.0 | 20.2 | 17.3 | 19.3 |

Reproduce with `-DCMAKE_BUILD_TYPE=Release -DCBRIDGE_BUILD_BENCH=ON`.

---

## Licence

[MIT](LICENSE)
