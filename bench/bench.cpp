// Compares CBridge with hand-written code doing the same work. Prints a Markdown table.
#include <cbridge/callback/callback_ref.hpp>
#include <cbridge/callback/registration.hpp>
#include <cbridge/data/fill.hpp>
#include <cbridge/error/check.hpp>
#include <cbridge/error/error.hpp>
#include <cbridge/resource/acquire.hpp>
#include <cbridge/resource/unique_resource.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "bench_c.h"
using namespace cbridge;

static volatile long sink;

struct timing {
    double low, median;
};
template<class F>
static double once(F& f, long n) {
    const auto start = std::chrono::steady_clock::now();
    long total = 0;
    for (long i = 0; i < n; ++i) total += f(static_cast<int>(i));
    sink = total;
    return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() /
           static_cast<double>(n);
}
static timing summarize(std::vector<double>& t) {
    std::sort(t.begin(), t.end());
    return {t.front(), t[t.size() / 2]};
}
// Rounds alternate between the two, so drift affects both alike.
template<class A, class B>
static void compare(const char* name, long n, A by_hand, B with_cbridge) {
    std::vector<double> a, b;
    once(by_hand, n);
    once(with_cbridge, n);
    for (int round = 0; round < 31; ++round) {
        a.push_back(once(by_hand, n));
        b.push_back(once(with_cbridge, n));
    }
    const timing ta = summarize(a), tb = summarize(b);
    std::printf("| %s | %.2f (%.2f) | %.2f (%.2f) |\n", name, ta.median, ta.low, tb.median, tb.low);
}

struct traits {
    using handle_type = int;
    static int invalid() noexcept { return -1; }
    static bool is_valid(int h) noexcept { return h >= 0; }
    static int close(int h) noexcept { return bench_close(h); }
};
struct policy {
    using status_type = int;
    using error_type = error<int>;
    static bool ok(int rc) noexcept { return rc == 0; }
    static error_type capture(int rc) noexcept { return make_error(rc, "failed"); }
};

struct adder {
    int bias;
};
static int add_thunk(void* ud, int x) noexcept {
    try {
        return static_cast<adder*>(ud)->bias + x;
    } catch (...) {
        return -1;
    }
}

int main() {
#if defined(__clang__)
    std::printf("Compiler: Clang %s\n", __clang_version__);
#elif defined(__GNUC__)
    std::printf("Compiler: GCC %s\n", __VERSION__);
#endif
    std::printf("Flags: %s\n\n", BENCH_FLAGS);
    std::printf("| Operation, ns: median (minimum) | By hand | CBridge |\n| --- | --- | --- |\n");

    compare("open and close a handle", 2000000,
            [](int) {
                int h = -1;
                const int rc = bench_open(&h);
                if (h >= 0) bench_close(h);
                return rc;
            },
            [](int) {
                auto [rc, h] = acquire<unique_resource<traits>>(bench_open);
                return rc;
            });
    compare("check a successful status", 2000000,
            [](int i) { return bench_status(i) == 0 ? 1 : 0; },
            [](int i) {
                const int rc = bench_status(i);
                return check<policy>(rc) ? 1 : 0;
            });
    int bias = 3;
    compare("call back 100 times", 100000,
            [&](int) {
                adder a{bias};
                return bench_each(add_thunk, &a, 100);
            },
            [&](int) {
                auto f = [&](int x) { return bias + x; };
                auto cb = make_callback_ref<int(void*, int), 0>(f, []() noexcept { return -1; });
                const int r = bench_each(cb.function(), cb.context(), 100);
                cb.rethrow_if_failed();
                return r;
            });
    compare("register, fire once, unregister", 500000,
            [&](int i) {
                auto box = std::make_unique<adder>(adder{bias});
                bench_set(add_thunk, box.get());
                const int r = bench_fire(i);
                bench_set(nullptr, nullptr);
                return r;
            },
            [&](int i) {
                auto reg = register_callback<int(void*, int), 0>(
                    [&](int x) { return bias + x; }, []() noexcept { return -1; },
                    [](int (*fn)(void*, int), void* ud) -> result<void, int> {
                        bench_set(fn, ud);
                        return {};
                    },
                    []() noexcept { return bench_set(nullptr, nullptr) == 0; });
                return bench_fire(i);
            });
    compare("two-call sizing into a string", 500000,
            [](int) {
                std::size_t len = 0;
                std::string s;
                while (bench_get(s.data(), &len) == 1) s.resize(len);
                return static_cast<int>(s.size());
            },
            [](int) {
                auto r = fill<std::string, int>([](buffer_view<char> out) {
                    std::size_t len = out.size;
                    const int rc = bench_get(out.data, &len);
                    return probe<int>{rc == 0 ? probe_state::done : probe_state::grow, len, rc};
                });
                return static_cast<int>(r.value().size());
            });

    std::printf("\nsizeof: result<int, int> %zu, result<void, error<int>> %zu, error<int> %zu, "
                "unique_resource<int> %zu\n",
                sizeof(result<int, int>), sizeof(result<void, error<int>>), sizeof(error<int>),
                sizeof(unique_resource<traits>));
}
