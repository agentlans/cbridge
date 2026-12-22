#include <cbridge/data/argv.hpp>
#include <cbridge/data/fill.hpp>
#include <cbridge/data/string.hpp>
#include <cbridge/data/struct.hpp>
#include <cbridge/resource/owned.hpp>

#include <cstring>
#include <string>
#include <vector>

#include "harness.hpp"
using namespace cbridge;
using namespace std::string_literals;
using namespace std::string_view_literals;

static void close_db(fk_db* db) noexcept { fk_close(db); }
using db_ptr = owned<fk_db, close_db>;
static db_ptr open_db() {
    fk_db* db = nullptr;
    fk_open("x", &db);
    return db_ptr(db);
}

static_assert(!std::is_convertible_v<std::string_view, zstring_view>);
static_assert(!std::is_constructible_v<zstring_view, std::nullptr_t>);
static std::size_t length(zstring_view s) { return std::strlen(s.c_str()); }

TEST(zstring_views) {
    CHECK(length("abc") == 3 && length("abcd"s) == 4);
    CHECK(!zstring_view::from_nullable(nullptr));
    CHECK(zstring_view::from_nullable("a")->view() == "a");
    CHECK(make_zstring("abcdef"sv.substr(0, 3)).value() == "abc");
    CHECK(make_zstring("").value().empty());
    CHECK(make_zstring("a\0b"sv).error() == string_error::embedded_nul);
}

static_assert(!std::is_copy_constructible_v<argv>);
TEST(argv_owns_and_moves) {
    auto made = argv::make({"tool", "", "--long-enough-to-avoid-any-small-buffer"});
    CHECK(made);
    argv a = std::move(made).value();
    CHECK(a.argc() == 3 && a.data()[3] == nullptr);
    char* first = a.data()[0];
    argv b = std::move(a);
    CHECK(b.data()[0] == first && std::strcmp(b.data()[2], "--long-enough-to-avoid-any-small-buffer") == 0);
    CHECK(a.argc() == 0 && a.data()[0] == nullptr);
    argv c;
    CHECK(fk_main(c.argc(), c.data()) == 0);
    c = std::move(b);
    CHECK(fk_main(c.argc(), c.data()) == 43);
    c.data()[0][0] = 'T';  // C may write
    CHECK(std::strcmp(first, "Tool") == 0);

    std::vector<std::string> args{"a", "b"};
    CHECK(argv::make(args).value().argc() == 2);
    const char* raw[] = {"a", "b", "c"};
    CHECK(argv::make(raw).value().argc() == 3);
    CHECK(argv::make({"ok", "a\0b"sv}).error() == string_error::embedded_nul);
    CHECK(argv::make(std::vector<std::string>()).value().data()[0] == nullptr);
}

TEST(init_sized_structs) {
    auto info = init_sized<fk_info, &fk_info::cb>();
    CHECK(info.cb == sizeof(fk_info) && info.value == 0 && info.reserved == nullptr);
    CHECK(fk_get_info(&info) == FK_OK && info.value == 42);
    fk_info plain{};
    CHECK(fk_get_info(&plain) == FK_ERR);
    CHECK(fk_sizeof_info() == sizeof(fk_info));
    CHECK(fk_offsetof_info_value() == offsetof(fk_info, value));
}

static auto getter(fk_db* db, int* calls = nullptr) {
    return [=](buffer_view<char> out) {
        if (calls) ++*calls;
        std::size_t len = out.size;
        const int rc = fk_get(db, out.data, &len);
        return probe<int>{rc == FK_OK      ? probe_state::done
                          : rc == FK_SMALL ? probe_state::grow
                                           : probe_state::failed,
                          len, rc};
    };
}

TEST(fill_two_call_sizing) {
    db_ptr db = open_db();
    int calls = 0;
    fk_set_value(db.get(), "", 0);
    CHECK((fill<std::string, int>(getter(db.get(), &calls)).value().empty() && calls == 1));
    const std::string text(1000, 'q');
    fk_set_value(db.get(), text.data(), text.size());
    calls = 0;
    CHECK((fill<std::string, int>(getter(db.get(), &calls)).value() == text && calls == 2));
    calls = 0;
    CHECK((fill<std::vector<char>, int>(getter(db.get(), &calls), {4096}).value().size() == 1000));
    CHECK(calls == 1);
}

TEST(fill_retries_growth_race) {
    db_ptr db = open_db();
    fk_set_value(db.get(), "abc", 3);
    fk_set_growth(db.get(), 3);
    CHECK((fill<std::string, int>(getter(db.get())).value() == "abc+++"));
    fk_set_growth(db.get(), 1000);
    auto r = fill<std::string, int>(getter(db.get()));
    CHECK(!r && r.error().reason == fill_failure::retry_limit && r.error().status == FK_SMALL);
    fk_set_growth(db.get(), 0);
}

TEST(fill_failures) {
    db_ptr db = open_db();
    fk_set_value(db.get(), "abcdef", 6);
    fk_fail_at(2);
    auto r = fill<std::string, int>(getter(db.get()));
    CHECK(r.error().reason == fill_failure::c_error && r.error().status == FK_ERR);
    fill_limits small;
    small.max = 5;
    CHECK((fill<std::string, int>(getter(db.get()), small).error().reason == fill_failure::size_limit));
    small.max = 6;
    CHECK((fill<std::string, int>(getter(db.get()), small).value() == "abcdef"));

    auto liar = [](buffer_view<char> out) { return probe<int>{probe_state::done, out.size + 1, 9}; };
    CHECK((fill<std::string, int>(liar).error().reason == fill_failure::bad_size));
    CHECK((fill<std::string, int>(liar, {10}).error().reason == fill_failure::bad_size));
}

TEST(fill_unknown_size_always_grows) {
    std::vector<std::size_t> sizes;
    auto adapter = [&](buffer_view<int> out) {
        sizes.push_back(out.size);
        CHECK((out.data == nullptr) == (out.size == 0));
        for (int& x : out) x = 7;
        if (out.size < 1000) return probe<int>{probe_state::grow, 0, 0};
        return probe<int>{probe_state::done, 1000, 0};
    };
    auto r = fill<std::vector<int>, int>(adapter);
    CHECK(r && r.value().size() == 1000 && r.value()[999] == 7);
    for (std::size_t i = 1; i < sizes.size(); ++i) CHECK(sizes[i] > sizes[i - 1]);

    // A requirement no larger than what was offered must still grow.
    sizes.clear();
    auto stuck = [&](buffer_view<char> out) {
        sizes.push_back(out.size);
        return probe<int>{probe_state::grow, 1, 0};
    };
    fill_limits limits;
    limits.max = 100;
    CHECK((fill<std::string, int>(stuck, limits).error().reason == fill_failure::size_limit));
    CHECK((sizes == std::vector<std::size_t>{0, 1, 64, 100}));
    limits.attempts = 0;
    sizes.clear();
    CHECK((fill<std::string, int>(stuck, limits).error().reason == fill_failure::retry_limit));
    CHECK(sizes.size() == 1);
}

// The same body as the libFuzzer target, driven by a fixed generator.
#include "fuzz_fill_body.hpp"
TEST(fill_random_probe_sequences) {
    std::uint32_t x = 2463534242u;
    unsigned char bytes[64];
    for (int i = 0; i < 20000; ++i) {
        for (auto& b : bytes) {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            b = static_cast<unsigned char>(x);
        }
        CHECK(fuzz_fill(bytes, sizeof bytes));
    }
}

#if CBRIDGE_HAS_EXCEPTIONS
TEST(fill_propagates_exceptions) {
    auto thrower = [](buffer_view<char> out) -> probe<int> {
        if (out.size) throw 5;
        return {probe_state::grow, 100, 0};
    };
    int caught = 0;
    try {
        (void)fill<std::string, int>(thrower);
    } catch (int e) {
        caught = e;
    }
    CHECK(caught == 5);
    if (!harness::controls_allocation()) return;
    db_ptr db = open_db();
    const std::string text(1000, 'q');
    fk_set_value(db.get(), text.data(), text.size());
    harness::fail_allocation(1);
    try {
        (void)fill<std::string, int>(getter(db.get()));
    } catch (const std::bad_alloc&) {
        caught = 6;
    }
    harness::fail_allocation(0);
    CHECK(caught == 6);
}
#endif
