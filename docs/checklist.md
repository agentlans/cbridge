# Before You Wrap: Checklist

Make a copy of this checklist for each C library and fill it out before writing wrapper code. Compilers, CBridge, and sanitizers cannot verify these facts for you.

* Base answers on the C library's documentation or source code, and **record where you found each answer**. Do not infer behavior from a function's name or signature.
* Write `unknown` rather than guessing. Any `unknown` on a **[stop]** item blocks wrapping the affected functions—guessing wrong risks memory corruption or crashes.
* Skip sections that do not apply. AI assistants: ask the user about `unknown` items rather than guessing from similar libraries.

**Library and version:** ____ &nbsp; **Header(s):** ____ &nbsp; **Filled in by, date:** ____

## 1. Scope

* [ ] Which functions do we need? List them and wrap only those.
* [ ] Which library versions must be supported? Can the runtime library differ from the compile-time headers?
* [ ] Is global initialization or teardown required? Is it one-time or reference-counted? → `global_init`

## 2. Ownership (For Each Handle or Returned Pointer)

* [ ] **[stop]** Who owns the resource: us, the library, or a parent object?
* [ ] **[stop]** Which exact function releases it? (`free`, `x_free`, and `x_close` are not interchangeable.)
* [ ] **[stop]** If borrowed, what invalidates it: the next call, a state change, or closing the parent?
* [ ] **[stop]** When passing a handle to C, does C take ownership? Always, or only on success?
* [ ] Must resources be released in a specific order (such as children before parents)?
* [ ] Can release fail in a way that matters (such as flushing or committing)? Does the handle still become invalid if release fails? (`unique_resource` assumes it does.)
* [ ] Is the object reference-counted, and do getters increment the refcount? → `ref_ptr` with `adopt` or `retain`
* [ ] Is it a struct that must stay pinned in memory once initialized? → `pinned`

## 3. Errors (For Each Function Family)

* [ ] **[stop]** Which return values indicate success? List any non-error, non-success statuses (such as "row", "done", or "try again").
* [ ] **[stop]** After a failure, is an output parameter untouched, a valid handle to release, or garbage? (`acquire` is safe only for the first two.)
* [ ] Where is the error message stored, who owns it, and what operations overwrite it?
* [ ] Can `NULL` be an error, a valid "empty/none" result, or either?

## 4. Buffers and Strings (For Each Function Reading or Writing One)

* [ ] **[stop]** Are sizes measured in bytes or elements? Does the count include the terminating `NUL` on input and/or output?
* [ ] **[stop]** Can we pass a `NULL` buffer with size `0`? (`fill` does this first unless `fill_limits::initial` is set.)
* [ ] When the buffer is too small, how is that signaled, and is the required size returned?
* [ ] Can the call be repeated safely, or does each call advance or consume data? (`fill` requires repeatable calls.)
* [ ] Is output always `NUL`-terminated? Can strings contain embedded `NUL`s, and what character encoding is used?

## 5. Callbacks (For Each Callback)

* [ ] **[stop]** How long does C retain the function pointer and context: one call, until unregistered, until a destroy callback runs, or until a single firing?
* [ ] **[stop]** After unregistration returns, could a callback still be running or start later?
* [ ] **[stop]** If registration fails, did C keep or destroy the user-data context?
* [ ] **[stop]** For a single-fire callback: can it never fire, and how is that signaled?
* [ ] Which thread invokes the callback? Can calls run concurrently, and are library locks held during the call?
* [ ] Which library functions may the callback call? Can it unregister itself? (Never close or destroy a `registration` inside its own callback.)
* [ ] What does each return value mean to C, and what should C receive if our callable throws?
* [ ] Is there only a single callback slot where registering a new one replaces the previous one?

## 6. Threads

* [ ] **[stop]** Can one handle be used from multiple threads at once? Can distinct handles be used concurrently?
* [ ] Must a handle be used or released on the thread that created it?
* [ ] Is error state per thread, per handle, or global?

## 7. Wrapper Design Decisions

* [ ] Will wrapper functions return `result` or throw exceptions?
* [ ] How should destructors handle a release failure when they cannot return an error?
* [ ] What invariants must callers know that types alone cannot enforce? Document them in the wrapper's API docs.

## 8. Ready to Start?

* [ ] Every applicable **[stop]** item is answered and cites a source.
* [ ] Someone who did not complete the checklist has reviewed it.
* [ ] We have a test plan using the real library under sanitizers plus a way to trigger failure paths.

## Summary Record

| Function | Owner and Release | Failure Values | Output After Failure | Threads | Source |
| --- | --- | --- | --- | --- | --- |
| `sqlite3_open` | caller, `sqlite3_close` | anything except `SQLITE_OK` | usually a handle to close; `NULL` if out of memory | see threading mode | sqlite.org/c3ref/open.html |
| | | | | | |
