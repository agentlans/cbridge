// A minimal test harness: no dependencies, works without exceptions.
#ifndef CBRIDGE_TESTS_HARNESS_HPP
#define CBRIDGE_TESTS_HARNESS_HPP
#include <cbridge/config.hpp>

#include <atomic>
#include <cstdio>
#include <vector>

#include "fake/fake.h"

namespace harness {
struct test_case {
    const char* name;
    void (*run)();
};
inline std::vector<test_case>& cases() {
    static std::vector<test_case> all;
    return all;
}
inline std::atomic<int> failures{0};
struct adder {
    adder(const char* name, void (*run)()) { cases().push_back({name, run}); }
};

// Defined in alloc.cpp, which replaces global operator new.
bool controls_allocation();  // if false, the next two do nothing
long allocations();
void fail_allocation(long nth);  // 1 = the next one; 0 = never

inline int run_all() {
    for (const auto& c : cases()) {
        const int before = failures;
        const int live = fk_live();
        const int misuse = fk_errors();
        fk_fail_at(0);
        c.run();
        if (fk_live() != live) {
            std::printf("  %s: %+d live C objects\n", c.name, fk_live() - live);
            ++failures;
        }
        if (fk_errors() != misuse) {
            std::printf("  %s: the C library was misused\n", c.name);
            ++failures;
        }
        std::printf("%s %s\n", failures == before ? "ok  " : "FAIL", c.name);
    }
    std::printf("%d cases, %d failures\n", static_cast<int>(cases().size()), failures.load());
    return failures == 0 ? 0 : 1;
}
}  // namespace harness

#define TEST(name)                                      \
    static void name();                                 \
    static const harness::adder name##_adder(#name, name); \
    static void name()
#define CHECK(...)                                                             \
    do {                                                                       \
        if (!(__VA_ARGS__)) {                                                  \
            std::printf("  %s:%d: %s\n", __FILE__, __LINE__, #__VA_ARGS__);    \
            ++harness::failures;                                               \
        }                                                                      \
    } while (0)
#endif
