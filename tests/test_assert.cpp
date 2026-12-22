// Each violated precondition must reach CBRIDGE_ASSERT. Run with a case number; the
// process exits with status 42 if the assertion fired. Without arguments, prints the count.
#include <cstdio>
#include <cstdlib>
#define CBRIDGE_ASSERT(cond) ((cond) ? static_cast<void>(0) : std::_Exit(42))
#include <cbridge/callback/registration.hpp>
#include <cbridge/callback/transfer.hpp>
#include <cbridge/core/buffer_view.hpp>
#include <cbridge/core/result.hpp>
#include <cbridge/data/argv.hpp>
#include <cbridge/data/string.hpp>
#include <cbridge/resource/pinned.hpp>
#include <cbridge/resource/unique_resource.hpp>

using namespace cbridge;
struct traits {
    using handle_type = int;
    static int invalid() noexcept { return -1; }
    static bool is_valid(int h) noexcept { return h >= 0; }
    static void close(int) noexcept {}
};
static void end_int(int*) noexcept {}

using test = void (*)();
static const test tests[] = {
    [] { (void)result<int, int>(failure{1}).value(); },
    [] { (void)result<int, int>(1).error(); },
    [] { result<void, int>(failure{1}).value(); },
    [] { (void)result<void, int>().error(); },
    [] { unique_resource<traits>().close(); },
    [] {
        pinned<int, end_int> p;
        p.init([](int*) {});
        p.init([](int*) {});
    },
    [] { pinned<int, end_int>().end(); },
    [] {
        const char* null = nullptr;
        zstring_view v(null);
        (void)v;
    },
    [] {
        const char* args[] = {"a", nullptr};
        (void)argv::make(args);
    },
    [] { (void)make_buffer_view(static_cast<int*>(nullptr), 0)[0]; },
    [] { (void)state_box<int>::from_context(nullptr); },
    [] {
        auto box = transfer_callback<void(void*), 0>([] {}, []() noexcept {});
        box.function()(nullptr);
    },
    [] {
        auto r = register_callback<void(void*), 0>(
            [] {}, []() noexcept {},
            [](void (*)(void*), void*) -> result<int, int> { return 1; },
            [](int) noexcept { return true; });
        r.value().close();
        (void)r.value().token();
    },
};

int main(int argc, char** argv_) {
    constexpr int count = static_cast<int>(sizeof tests / sizeof *tests);
    if (argc < 2) {
        std::printf("%d\n", count);
        return 0;
    }
    const int i = std::atoi(argv_[1]);
    if (i < 0 || i >= count) return 2;
    tests[i]();
    return 1;  // the assertion did not fire
}
