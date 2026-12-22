#if defined(__x86_64__) && defined(__GNUC__) && !defined(_WIN32)
// The Microsoft x64 convention stands in for __stdcall, so the forwarder can be tested here.
#  define CBRIDGE_STDCALL __attribute__((ms_abi))
#endif
#include <cbridge/callback/callback_ref.hpp>
#include <cbridge/ext/calling_convention.hpp>
#include <cbridge/ext/global_init.hpp>
#include <cbridge/ext/synchronized.hpp>
#include <cbridge/ext/typed_option.hpp>
#include <cbridge/resource/owned.hpp>

#include <cstring>
#include <thread>
#include <vector>

#include "harness.hpp"
using namespace cbridge;

static void close_db(fk_db* db) noexcept { fk_close(db); }

TEST(typed_options) {
    fk_db* raw = nullptr;
    fk_open("x", &raw);
    owned<fk_db, close_db> db(raw);
    using timeout = typed_option<FK_OPT_TIMEOUT, long>;
    using name = typed_option<FK_OPT_NAME, const char*>;
    using ratio = typed_option<FK_OPT_RATIO, double>;
    CHECK(timeout::set(fk_setopt, raw, -30) == FK_OK && fk_timeout(raw) == -30);
    CHECK(name::set(fk_setopt, raw, "n") == FK_OK && std::strcmp(fk_name(raw), "n") == 0);
    CHECK(ratio::set(fk_setopt, raw, 1) == FK_OK && fk_ratio(raw) == 1.0);
    CHECK(timeout::apply([&](auto id, long v) { return fk_setopt(raw, id, v); }, 4) == FK_OK);
    CHECK(fk_timeout(raw) == 4);
}

struct fk_global {
    using status_type = int;
    static int init() noexcept { return fk_global_init(); }
    static bool ok(int rc) noexcept { return rc == FK_OK; }
    static void shutdown() noexcept { fk_global_cleanup(); }
};
using global = global_init<fk_global>;

TEST(global_init_is_shared) {
    fk_fail_at(1);
    CHECK(global::acquire().error() == FK_ERR);
    CHECK(!fk_global_state());
    {
        auto a = global::acquire();
        auto b = global::acquire();
        CHECK(a && b && fk_global_state());
        global c = std::move(a).value();
        CHECK(c && !a.value());
        c = std::move(b).value();
        CHECK(c && fk_global_state());
    }
    CHECK(!fk_global_state());
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([] {
            for (int i = 0; i < 100; ++i) CHECK(global::acquire());
        });
    for (auto& t : threads) t.join();
    CHECK(!fk_global_state());
}

TEST(synchronized_serializes) {
    synchronized<int> n(0);
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&] {
            for (int i = 0; i < 1000; ++i) n.with([](int& v) { ++v; });
        });
    for (auto& t : threads) t.join();
    CHECK(std::as_const(n).with([](const int& v) { return v; }) == 4000);
    auto leak = [](int& v) -> int& { return v; };
    static_assert(std::is_same_v<decltype(n.with(leak)), int>);
}

using std_fn = int(CBRIDGE_STDCALL*)(int, void*, double, int);
static int call_std(std_fn fn, void* ud) { return fn(1, ud, 2.0, 3); }
TEST(stdcall_forwarder) {
    auto f = [](int a, double b, int c) { return a * 100 + static_cast<int>(b) * 10 + c; };
    auto cb = make_callback_ref<int(int, void*, double, int), 1>(f, []() noexcept { return -1; });
    CHECK(call_std(stdcall_entry<decltype(cb)::function()>::call, cb.context()) == 123);
}
