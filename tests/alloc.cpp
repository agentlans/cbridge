// Replaces global operator new to count allocations and make chosen ones fail.
#include <cstdlib>
#include <new>

#include "harness.hpp"

// Clang's thread and memory sanitizers define operator new themselves. The tests that need
// this replacement then skip those checks, which the other configurations perform.
#if defined(__has_feature)
#  if __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#    define KEEP_OPERATOR_NEW
#  endif
#endif

#ifdef KEEP_OPERATOR_NEW
bool harness::controls_allocation() { return false; }
long harness::allocations() { return 0; }
void harness::fail_allocation(long) {}
#else
bool harness::controls_allocation() { return true; }

static std::atomic<long> count{0};
static std::atomic<long> countdown{0};

long harness::allocations() { return count; }
void harness::fail_allocation(long nth) { countdown = nth; }

void* operator new(std::size_t n) {
    ++count;
#if CBRIDGE_HAS_EXCEPTIONS
    if (countdown > 0 && --countdown == 0) throw std::bad_alloc();
#endif
    if (void* p = std::malloc(n ? n : 1)) return p;
    std::abort();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
#endif
