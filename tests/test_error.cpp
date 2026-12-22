#include <cbridge/error/check.hpp>
#include <cbridge/error/errno.hpp>
#include <cbridge/error/error.hpp>
#include <cbridge/resource/owned.hpp>
#if CBRIDGE_HAS_EXCEPTIONS
#  include <cbridge/error/throw.hpp>
#endif

#include <climits>
#include <cstring>
#include <memory>
#include <string>

#include "harness.hpp"
using namespace cbridge;

static void close_db(fk_db* db) noexcept { fk_close(db); }
using db_ptr = owned<fk_db, close_db>;
static db_ptr open_db() {
    fk_db* db = nullptr;
    fk_open("x", &db);
    return db_ptr(db);
}

struct fk_policy {
    using status_type = int;
    using error_type = cbridge::error<int>;
    static bool ok(int rc) noexcept { return rc == FK_OK; }
    static error_type capture(int rc, const fk_db* db) noexcept {
        return make_error(rc, fk_errmsg(db), "fk");
    }
};
struct count_policy : fk_policy {
    static bool ok(int rc) noexcept { return rc >= 0; }
};
static_assert(noexcept(check<fk_policy>(0, std::declval<const fk_db*>())));

TEST(check_captures_code_and_message) {
    db_ptr db = open_db();
    int rc = fk_poke(db.get());
    CHECK(check<fk_policy>(rc, db.get()));
    fk_fail_at(1);
    rc = fk_poke(db.get());
    auto r = check<fk_policy>(rc, db.get());
    fk_poke(db.get());  // overwrites the message in the library
    CHECK(std::strcmp(fk_errmsg(db.get()), "not an error") == 0);
    CHECK(!r && r.error().code == FK_ERR && r.error().message == "poke failed");
    CHECK(std::strcmp(r.error().operation, "fk") == 0);
}

TEST(check_value_keeps_counts) {
    db_ptr db = open_db();
    int n = fk_count(db.get(), 17);
    CHECK(check_value<count_policy>(n, db.get()).value() == 17);
    fk_fail_at(1);
    n = fk_count(db.get(), 17);
    CHECK(check_value<count_policy>(n, db.get()).error().code == -7);
}

TEST(check_success_does_not_allocate) {
    db_ptr db = open_db();
    const long before = harness::allocations();
    CHECK(check<fk_policy>(FK_OK, db.get()));
    CHECK(harness::allocations() == before);
}

TEST(make_error_messages) {
    const char* null = nullptr;
    CHECK(make_error(1, null).message.empty());
    CHECK(make_error(1, std::string_view("abcdef", 3)).message == "abc");
    CHECK(make_error(1, "m").operation == nullptr);
#if CBRIDGE_HAS_EXCEPTIONS
    harness::fail_allocation(1);
    auto e = make_error(3, "a message much too long for the small string buffer of any library");
    harness::fail_allocation(0);
    CHECK(e.code == 3 && e.message.empty() == harness::controls_allocation());
#endif
}

TEST(errno_call_captures) {
    auto negative = [](int r) noexcept { return r < 0; };
    auto ok = errno_call([] { return fk_fd_open(); }, negative);
    CHECK(ok && ok.value() >= 0);
    fk_fd_close(ok.value());
    fk_fail_at(1);
    auto bad = errno_call(fk_fd_open, negative);
    errno = 0;
    CHECK(!bad && bad.error() == std::errc::too_many_files_open);
    auto owner = errno_call([] { return std::make_unique<int>(3); },
                            [](const std::unique_ptr<int>& p) { return !p; });
    CHECK(*owner.value() == 3);
}

TEST(errno_probe_distinguishes_limits) {
    auto parse = [](const std::string& text) {
        return errno_probe([&] { return fk_parse(text.c_str()); },
                           [](long v) { return v == LONG_MAX || v == LONG_MIN; });
    };
    errno = ERANGE;  // stale
    CHECK(parse("12").value() == 12);
    CHECK(parse(std::to_string(LONG_MAX)).value() == LONG_MAX);
    CHECK(parse("99999999999999999999999").error() == std::errc::result_out_of_range);

    CHECK(errno_probe([] { errno = EINVAL; }).error() == std::errc::invalid_argument);
    CHECK(errno_probe([] {}));
    CHECK(errno_probe([] { return 4; }).value() == 4);
}

// Several non-error outcomes: a wrapper enum inside result, not check().
enum class step { row, done };
static result<step, int> to_step(int rc) {
    switch (rc) {
    case 100: return step::row;
    case 101: return step::done;
    default: return failure{rc};
    }
}
TEST(multi_state_returns) {
    CHECK(to_step(100).value() == step::row);
    CHECK(to_step(101).value() == step::done);
    CHECK(to_step(1).error() == 1);
}

#if CBRIDGE_HAS_EXCEPTIONS
TEST(value_or_throw_adapts) {
    CHECK(value_or_throw(result<int, int>(3)) == 3);
    value_or_throw(result<void, int>());
    CHECK(*value_or_throw(result<std::unique_ptr<int>, int>(std::make_unique<int>(2))) == 2);
    try {
        value_or_throw(result<int, error<int>>(failure{make_error(5, "boom", "fk_poke")}));
        CHECK(false);
    } catch (const result_error<error<int>>& e) {
        CHECK(e.error().code == 5);
        CHECK(std::string(e.what()) == "fk_poke failed: boom (code 5)");
    }
    try {
        value_or_throw(result<int, std::error_code>(
            failure{std::make_error_code(std::errc::io_error)}));
        CHECK(false);
    } catch (const std::system_error& e) {
        CHECK(e.code() == std::errc::io_error);
    }
    try {
        value_or_throw(result<void, int>(failure{8}), [](int c) { return c + 1; });
        CHECK(false);
    } catch (int c) {
        CHECK(c == 9);
    }
}
#endif
