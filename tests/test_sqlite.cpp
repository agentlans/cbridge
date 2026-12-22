#include <cbridge/callback/callback_ref.hpp>
#include <cbridge/callback/transfer.hpp>
#include <cbridge/callback/registration.hpp>
#include <cbridge/core/checked_cast.hpp>
#include <cbridge/error/check.hpp>
#include <cbridge/error/error.hpp>
#include <cbridge/resource/acquire.hpp>
#include <cbridge/resource/owned.hpp>

#include <sqlite3.h>

#include <memory>
#include <string>
#include <vector>

#include "harness.hpp"
using namespace cbridge;

// API facts: sqlite3_open writes a handle even on failure; sqlite3_errmsg is borrowed until
// the next call on the connection; strings are UTF-8.
static void close_db(sqlite3* db) noexcept { sqlite3_close(db); }
static void finalize(sqlite3_stmt* s) noexcept { sqlite3_finalize(s); }
using db_ptr = owned<sqlite3, close_db>;
using stmt_ptr = owned<sqlite3_stmt, finalize>;

struct policy {
    using status_type = int;
    using error_type = cbridge::error<int>;
    static bool ok(int rc) noexcept { return rc == SQLITE_OK; }
    static error_type capture(int rc, sqlite3* db) noexcept {
        return make_error(rc, db ? sqlite3_errmsg(db) : sqlite3_errstr(rc));
    }
};
using db_error = policy::error_type;

static result<db_ptr, db_error> open(const char* path, int flags) {
    auto [rc, db] = acquire<db_ptr>(
        [&](sqlite3** out) { return sqlite3_open_v2(path, out, flags, nullptr); });
    auto ok = check<policy>(rc, db.get());
    if (!ok) return failure{std::move(ok).error()};
    return {std::move(db)};
}
static db_ptr memory_db() {
    return open(":memory:", SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE).value();
}
static result<void, db_error> exec(sqlite3* db, const char* sql) {
    const int rc = sqlite3_exec(db, sql, nullptr, nullptr, nullptr);
    return check<policy>(rc, db);
}
static result<stmt_ptr, db_error> prepare(sqlite3* db, std::string_view sql) {
    const auto len = checked_cast<int>(sql.size());
    if (!len) return failure{make_error(SQLITE_TOOBIG, "statement too long")};
    auto [rc, stmt] = acquire<stmt_ptr>([&](sqlite3_stmt** out) {
        return sqlite3_prepare_v2(db, sql.data(), *len, out, nullptr);
    });
    auto ok = check<policy>(rc, db);
    if (!ok) return failure{std::move(ok).error()};
    return {std::move(stmt)};
}

TEST(sqlite_errors) {
    auto missing = open("/no/such/dir/db", SQLITE_OPEN_READONLY);
    CHECK(!missing && missing.error().code == SQLITE_CANTOPEN && !missing.error().message.empty());
    db_ptr db = memory_db();
    auto bad = exec(db.get(), "select * from nowhere");
    CHECK(exec(db.get(), "select 1"));
    CHECK(bad.error().message == "no such table: nowhere");
    CHECK(prepare(db.get(), "selec").error().code == SQLITE_ERROR);
}

TEST(sqlite_rows_through_callback) {
    db_ptr db = memory_db();
    CHECK(exec(db.get(), "create table t(x); insert into t values (1), (2), (3)"));
    std::vector<std::string> rows;
    auto on_row = [&](int, char** values, char**) {
        rows.emplace_back(values[0]);
        return 0;
    };
    auto cb = make_callback_ref<int(void*, int, char**, char**), 0>(on_row, []() noexcept { return 1; });
    CHECK(sqlite3_exec(db.get(), "select x from t", cb.function(), cb.context(), nullptr) == SQLITE_OK);
    CHECK((rows == std::vector<std::string>{"1", "2", "3"}));

    auto stmt = prepare(db.get(), "select sum(x) from t").value();
    CHECK(sqlite3_step(stmt.get()) == SQLITE_ROW && sqlite3_column_int(stmt.get(), 0) == 6);
}

// sqlite3_create_function_v2 destroys the context even when it fails.
TEST(sqlite_function_owns_context) {
    auto alive = std::make_shared<int>(2);
    auto state = [&] { return make_state_box(alive); };
    using box = decltype(state());
    struct thunk {
        static void call(sqlite3_context* ctx, int, sqlite3_value** args) noexcept {
            auto& factor = box::from_context(sqlite3_user_data(ctx));
            sqlite3_result_int(ctx, *factor * sqlite3_value_int(args[0]));
        }
    };
    {
        db_ptr db = memory_db();
        box b = state();
        CHECK(sqlite3_create_function_v2(db.get(), "scale", 1, SQLITE_UTF8, b.release(), thunk::call,
                                         nullptr, nullptr, b.destroy_function()) == SQLITE_OK);
        auto stmt = prepare(db.get(), "select scale(21)").value();
        CHECK(sqlite3_step(stmt.get()) == SQLITE_ROW && sqlite3_column_int(stmt.get(), 0) == 42);
        CHECK(alive.use_count() == 2);
        box bad = state();
        CHECK(sqlite3_create_function_v2(db.get(), "scale", 1000, SQLITE_UTF8, bad.release(),
                                         thunk::call, nullptr, nullptr,
                                         bad.destroy_function()) != SQLITE_OK);
        CHECK(alive.use_count() == 2);
    }
    CHECK(alive.use_count() == 1);
}

// A single-slot hook: registration cannot fail, and has no token.
TEST(sqlite_update_hook) {
    db_ptr db = memory_db();
    CHECK(exec(db.get(), "create table t(x)"));
    int updates = 0;
    using hook = void(void*, int, const char*, const char*, sqlite3_int64);
    auto r = register_callback<hook, 0>(
        [&](int, const char*, const char*, sqlite3_int64) { ++updates; }, []() noexcept {},
        [&](hook* fn, void* ud) -> result<void, int> {
            sqlite3_update_hook(db.get(), fn, ud);
            return {};
        },
        [&]() noexcept {
            sqlite3_update_hook(db.get(), nullptr, nullptr);
            return true;
        });
    CHECK(exec(db.get(), "insert into t values (1), (2)") && updates == 2);
    CHECK(r.value().close());
    CHECK(exec(db.get(), "insert into t values (3)") && updates == 2);
}
