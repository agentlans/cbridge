#include <cbridge/callback/callback_ref.hpp>
#include <cbridge/callback/guard.hpp>
#include <cbridge/callback/registration.hpp>
#include <cbridge/callback/transfer.hpp>
#include <cbridge/resource/owned.hpp>

#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "harness.hpp"
using namespace cbridge;

static void close_db(fk_db* db) noexcept { fk_close(db); }
using db_ptr = owned<fk_db, close_db>;
static db_ptr open_db() {
    fk_db* db = nullptr;
    fk_open("x", &db);
    return db_ptr(db);
}
using visit_sig = int(void*, const char*);
using event_sig = void(int, void*);
static constexpr auto stop = []() noexcept { return 1; };
static constexpr auto ignore = []() noexcept {};

// The strictly conforming path: an extern "C" thunk calling guard.
extern "C" {
static int collect_key(void* ud, const char* key) noexcept {
    return cbridge::guard(
        [&] {
            static_cast<std::vector<std::string>*>(ud)->emplace_back(key);
            return 0;
        },
        []() noexcept { return 1; });
}
}
TEST(guard_in_extern_c_thunk) {
    db_ptr db = open_db();
    std::vector<std::string> keys;
    CHECK(fk_foreach(db.get(), collect_key, &keys) == FK_OK && keys.size() == 3);
    auto nothing = [] {};
    static_assert(noexcept(guard(nothing, ignore)));
    static_assert(std::is_same_v<decltype(guard(nothing, ignore)), void>);
}

TEST(callback_ref_visits) {
    db_ptr db = open_db();
    std::string all;
    auto visit = [&](const char* key) {
        all += key[0];
        return key[0] == 'b';
    };
    const long before = harness::allocations();
    auto cb = make_callback_ref<visit_sig, 0>(visit, stop);
    static_assert(!std::is_move_constructible_v<decltype(cb)>);
    CHECK(fk_foreach(db.get(), cb.function(), cb.context()) == FK_ERR);
    CHECK(fk_call_visit(cb.function(), cb.context(), "zeta") == 0);
    CHECK(harness::allocations() == before);
    cb.rethrow_if_failed();
    CHECK(all == "abz");

    auto diff = [](int a, int b) { return a - b; };  // context in the middle
    auto mid = make_callback_ref<int(int, void*, int), 1>(diff, stop);
    CHECK(fk_mid(mid.function(), mid.context()) == 7);
}

static int plain_function(const char* key) { return key[0] == 'a'; }
TEST(callback_ref_accepts_functions_and_noexcept_signatures) {
    auto cb = make_callback_ref<int(void*, const char*) noexcept, 0>(plain_function, stop);
    CHECK(fk_call_visit(cb.function(), cb.context(), "a") == 1);
    const auto fixed = [](const char*) { return 6; };
    auto c = make_callback_ref<visit_sig, 0>(fixed, stop);
    CHECK(fk_call_visit(c.function(), c.context(), "a") == 6);
}

template<class Reg>
static auto listen(fk_db* db, Reg f) {
    return register_callback<event_sig, 1>(
        std::move(f), ignore,
        [db](event_sig* fn, void* ud) -> result<int, int> {
            const int id = fk_listen(db, fn, ud);
            if (id < 0) return failure{id};
            return id;
        },
        [db](int id) noexcept { return fk_unlisten(db, id) == FK_OK; });
}

TEST(registration_lifecycle) {
    db_ptr db = open_db();
    int total = 0;
    {
        const long before = harness::allocations();
        auto made = listen(db.get(), [&](int v) { total += v; });
        CHECK(harness::allocations() == before + (harness::controls_allocation() ? 1 : 0));
        CHECK(made && made.value().token() == 0);
        auto a = std::move(made).value();
        fk_emit(db.get(), 5);
        auto b = std::move(a);  // the callable does not move
        CHECK(!a && b);
        fk_emit(db.get(), 6);
        CHECK(total == 11);
        CHECK(b.close() && !b && b.close());
        fk_emit(db.get(), 100);
        CHECK(total == 11);
        auto c = listen(db.get(), [&](int) { ++total; });
        fk_emit(db.get(), 0);
        CHECK(total == 12);
    }
    fk_emit(db.get(), 100);
    CHECK(total == 12);
}

TEST(registration_move_assignment_unregisters) {
    db_ptr db = open_db();
    int hits[2] = {};
    struct count {
        int* n;
        void operator()(int) const { ++*n; }
    };
    auto a = listen(db.get(), count{&hits[0]}).value().token();
    CHECK(a == 0);  // the temporary registration is already gone
    auto first = listen(db.get(), count{&hits[0]});
    auto second = listen(db.get(), count{&hits[1]});
    first.value() = std::move(second).value();
    fk_emit(db.get(), 1);
    CHECK(hits[0] == 0 && hits[1] == 1);
}

TEST(registration_invoked_during_register) {
    db_ptr db = open_db();
    fk_set_eager(db.get(), 1);
    std::vector<int> seen;
    auto r = listen(db.get(), [&](int v) { seen.push_back(v); });
    CHECK(r && seen == std::vector<int>{-1});
}

TEST(registration_failed_register) {
    db_ptr db = open_db();
    fk_set_eager(db.get(), 1);
    auto alive = std::make_shared<int>(0);
    fk_fail_at(1);
    auto r = listen(db.get(), [alive](int) { ++*alive; });
    CHECK(!r && r.error() == -5);
    CHECK(alive.use_count() == 1 && *alive == 1);  // destroyed, never unregistered
}

TEST(registration_failed_unregister_leaks_on_purpose) {
    db_ptr db = open_db();
    auto alive = std::make_shared<int>(0);
    static void* leaked;  // keeps the intended leak reachable for LeakSanitizer
    auto r = register_callback<event_sig, 1>(
        [alive](int) { ++*alive; }, ignore,
        [&](event_sig* fn, void* ud) -> result<int, int> {
            leaked = ud;
            return fk_listen(db.get(), fn, ud);
        },
        [&](int id) noexcept { return fk_unlisten(db.get(), id) == FK_OK; });
    const int id = r.value().token();
    fk_fail_at(1);
    CHECK(!r.value().close() && !r.value());
    fk_emit(db.get(), 1);  // C still holds the callback, and it is still valid
    CHECK(*alive == 1 && alive.use_count() == 2);
    CHECK(leaked != nullptr && fk_unlisten(db.get(), id) == FK_OK);
}

TEST(registration_void_token_and_reentrancy) {
    static event_sig* slot = nullptr;
    static void* slot_ud = nullptr;
    int depth = 0;
    auto r = register_callback<event_sig, 1>(
        [&](int v) {
            ++depth;
            if (v > 0) slot(v - 1, slot_ud);
        },
        ignore,
        [](event_sig* fn, void* ud) -> result<void, int> {
            slot = fn;
            slot_ud = ud;
            return {};
        },
        []() noexcept {
            slot = nullptr;
            return true;
        });
    slot(3, slot_ud);
    CHECK(depth == 4);
    CHECK(r.value().close() && slot == nullptr);
}

// Emitting threads and unregistration share a gate, which makes unregistration quiescent.
TEST(registration_concurrent) {
    db_ptr db = open_db();
    std::mutex gate;
    std::atomic<int> hits{0};
    std::atomic<bool> done{false};
    auto r = register_callback<event_sig, 1>(
        [&](int) { ++hits; }, ignore,
        [&](event_sig* fn, void* ud) -> result<int, int> {
            const std::lock_guard<std::mutex> lock(gate);
            return fk_listen(db.get(), fn, ud);
        },
        [&](int id) noexcept {
            const std::lock_guard<std::mutex> lock(gate);
            return fk_unlisten(db.get(), id) == FK_OK;
        });
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&] {
            while (!done) {
                const std::lock_guard<std::mutex> lock(gate);
                fk_emit(db.get(), 1);
            }
        });
    while (hits < 100) std::this_thread::yield();
    CHECK(r.value().close());
    done = true;
    for (auto& t : threads) t.join();
}

TEST(transfer_success_only) {
    auto alive = std::make_shared<int>(0);
    {
        db_ptr db = open_db();
        for (int attempt = 0; attempt < 3; ++attempt) {
            auto box = transfer_callback<event_sig, 1>([alive](int v) { *alive += v; }, ignore);
            static_assert(!std::is_copy_constructible_v<decltype(box)>);
            fk_fail_at(attempt == 1 ? 1 : 0);
            const int rc = fk_set_hook(db.get(), box.function(), box.context(), box.destroy_function());
            if (rc == FK_OK) box.release();
            CHECK((rc == FK_OK) == !box);
        }
        CHECK(alive.use_count() == 2);  // the replaced and the rejected contexts are gone
        fk_run_hook(db.get(), 4);
        CHECK(*alive == 4);
    }
    CHECK(alive.use_count() == 1);
}

TEST(transfer_always) {
    auto alive = std::make_shared<int>(0);
    db_ptr db = open_db();
    auto box = transfer_callback<event_sig, 1>([alive](int) {}, ignore);
    fk_fail_at(1);
    CHECK(fk_set_hook_always(db.get(), box.function(), box.release(), box.destroy_function()) == FK_ERR);
    CHECK(alive.use_count() == 1);
}

TEST(one_shot_fires_or_cancels) {
    db_ptr db = open_db();
    auto alive = std::make_shared<int>(0);
    auto start = [&] {
        auto box = one_shot<event_sig, 1>([alive](int v) { *alive += v; }, ignore);
        if (fk_async(db.get(), box.function(), box.context()) == FK_OK) box.release();
        return box.cancel_function();
    };
    start();
    CHECK(alive.use_count() == 2);
    fk_async_run(db.get(), 9);
    CHECK(*alive == 9 && alive.use_count() == 1);
    auto cancel = start();
    fk_async_cancel(db.get(), cancel);
    CHECK(*alive == 9);
    fk_fail_at(1);
    start();
    CHECK(alive.use_count() == 1);
}

struct counter {
    int n;
    std::shared_ptr<int> alive;
};
extern "C" {
static void on_state(int v, void* ud) noexcept { state_box<counter>::from_context(ud).n += v; }
}
TEST(state_box_context) {
    auto alive = std::make_shared<int>(0);
    auto box = make_state_box(counter{1, alive});
    on_state(4, box.context());
    CHECK(box.get().n == 5);
    auto destroy = box.destroy_function();
    void* raw = box.release();
    CHECK(!box && alive.use_count() == 2);
    destroy(raw);
    CHECK(alive.use_count() == 1);
}

#if CBRIDGE_HAS_EXCEPTIONS
TEST(guard_stops_exceptions) {
    auto thrower = []() -> int { throw 3; };
    CHECK(guard(thrower, []() noexcept { return -1; }) == -1);
    int seen = 0;
    CHECK(guard(thrower, [&](std::exception_ptr e) noexcept {
              try {
                  std::rethrow_exception(e);
              } catch (int v) {
                  seen = v;
              }
              return -2;
          }) == -2);
    CHECK(seen == 3);
}

TEST(callback_ref_rethrows_first) {
    db_ptr db = open_db();
    int n = 0;
    auto visit = [&](const char*) -> int { throw ++n; };
    auto cb = make_callback_ref<visit_sig, 0>(visit, []() noexcept { return 0; });  // carry on
    CHECK(fk_foreach(db.get(), cb.function(), cb.context()) == FK_OK && n == 3);
    int caught = 0;
    try {
        cb.rethrow_if_failed();
    } catch (int e) {
        caught = e;
    }
    CHECK(caught == 1);
    cb.rethrow_if_failed();  // cleared
}

TEST(callback_ref_concurrent_failures) {
    std::atomic<int> calls{0};
    auto visit = [&](const char*) -> int { throw ++calls; };
    auto cb = make_callback_ref<visit_sig, 0>(visit, stop);
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t)
        threads.emplace_back([&] {
            for (int i = 0; i < 200; ++i) CHECK(cb.function()(cb.context(), "k") == 1);
        });
    int taken = 0;
    for (int i = 0; i < 200; ++i) taken += cb.take_failure() != nullptr;
    for (auto& t : threads) t.join();
    taken += cb.take_failure() != nullptr;
    CHECK(calls == 1600 && taken >= 1);
}

TEST(registration_keeps_failure_past_close) {
    db_ptr db = open_db();
    auto r = listen(db.get(), [](int v) { throw v; });
    auto& reg = r.value();
    CHECK(reg.take_failure() == nullptr);
    fk_emit(db.get(), 1);
    fk_emit(db.get(), 2);
    CHECK(reg.close());
    int caught = 0;
    try {
        std::rethrow_exception(reg.take_failure());
    } catch (int e) {
        caught = e;
    }
    CHECK(caught == 1 && reg.take_failure() == nullptr);
}

TEST(boxes_survive_throwing_callables) {
    db_ptr db = open_db();
    int failures = 0;
    auto count = [&](std::exception_ptr) noexcept { ++failures; };
    auto alive = std::make_shared<int>(0);
    auto one = one_shot<event_sig, 1>([alive](int) { throw 1; }, count);
    CHECK(fk_async(db.get(), one.function(), one.context()) == FK_OK);
    one.release();
    fk_async_run(db.get(), 0);
    CHECK(failures == 1 && alive.use_count() == 1);
    auto box = transfer_callback<event_sig, 1>([](int) { throw 1; }, count);
    box.function()(1, box.context());
    CHECK(failures == 2);
}

TEST(registration_allocation_failure) {
    if (!harness::controls_allocation()) return;
    db_ptr db = open_db();
    auto alive = std::make_shared<int>(0);
    bool caught = false;
    harness::fail_allocation(1);
    try {
        auto r = listen(db.get(), [alive](int) {});
        CHECK(false);
    } catch (const std::bad_alloc&) {
        caught = true;
    }
    harness::fail_allocation(0);
    CHECK(caught && alive.use_count() == 1);  // and fk_listen never ran: no live objects
}
#endif
