# Contributing

Build and test:

```sh
cmake -S . -B build && cmake --build build -j && ctest --test-dir build --output-on-failure
```

Before proposing a change, run `tests/matrix.sh`. It covers every installed combination of
compiler, standard, exceptions setting and sanitizer. To run part of it, pass a build directory
and a regular expression: `tests/matrix.sh build/matrix '^g.*17'`.

- **Behavior** is defined by [CBridge.md](CBridge.md). Update it, or the list of choices in the
  README, when behavior changes.
- **Compatibility**: headers need only C++17 and the standard library, work without exceptions,
  and compile on their own. Guard newer features with the macros in `config.hpp`, and write
  `(std::numeric_limits<T>::max)()`, because `<windows.h>` defines `min` and `max`.
- **Tests**: `tests/fake` is a C library with fault injection; use it for new C conventions. A
  program that must not compile is a new case in `tests/compile_fail.cpp` plus its pattern in
  `tests/CMakeLists.txt`. A new header must be added to `tests/odr.inc`.
- **Performance claims** need numbers from `bench/`.
- **Version**: set it in `include/cbridge/config.hpp`; CMake reads it from there.
