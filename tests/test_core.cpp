#include <cbridge/core/buffer_view.hpp>
#include <cbridge/core/checked_cast.hpp>
#include <cbridge/core/flags.hpp>
#include <cbridge/core/result.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "harness.hpp"
using namespace cbridge;

struct throwing_move {
    throwing_move() = default;
    throwing_move(throwing_move&&) noexcept(false) {}
    throwing_move& operator=(throwing_move&&) noexcept(false) { return *this; }
};
using move_only = result<std::unique_ptr<int>, int>;
static_assert(!std::is_copy_constructible_v<move_only>);
static_assert(std::is_nothrow_move_constructible_v<move_only>);
static_assert(std::is_nothrow_move_assignable_v<move_only>);
static_assert(std::is_copy_assignable_v<result<std::string, int>>);
static_assert(std::is_move_constructible_v<result<throwing_move, int>>);
static_assert(!std::is_move_assignable_v<result<throwing_move, int>>);
static_assert(!std::is_convertible_v<result<int, int>, bool>);
static_assert(sizeof(result<int, int>) <= 2 * sizeof(int));
static constexpr result<int, int> constant_value = 3;
static constexpr result<int, int> constant_error = failure{4};
static_assert(constant_value.value() == 3 && constant_error.error() == 4);
static_assert(result<void, int>().has_value());

TEST(result_holds_value_or_error) {
    result<int, std::string> ok = 5;
    CHECK(ok && ok.value() == 5);
    result<int, std::string> bad = failure{"why"};  // converts the error
    CHECK(!bad && bad.error() == "why");
    ok = bad;
    CHECK(!ok && ok.error() == "why");
    bad = result<int, std::string>(7);
    CHECK(bad.value() == 7);

    result<int, int> same = failure{1};  // T and E may be the same type
    CHECK(!same.has_value() && same.error() == 1);
}

TEST(result_moves) {
    move_only a = std::make_unique<int>(9);
    move_only b = std::move(a);
    CHECK(a.has_value() && a.value() == nullptr);  // still the same alternative
    std::unique_ptr<int> p = std::move(b).value();
    CHECK(*p == 9);
}

TEST(result_void) {
    result<void, std::string> r;
    CHECK(r);
    r.value();
    r = failure<std::string>{"x"};
    CHECK(!r && r.error() == "x");
}

TEST(result_combinators) {
    auto half = [](int v) -> result<int, std::string> {
        if (v % 2) return failure{"odd"};
        return v / 2;
    };
    result<int, std::string> r = 12;
    CHECK(r.and_then(half).and_then(half).value() == 3);
    CHECK(r.and_then(half).and_then(half).and_then(half).error() == "odd");
    CHECK(r.transform([](int v) { return std::to_string(v); }).value() == "12");
    int seen = 0;
    result<void, std::string> v = r.transform([&](int x) { seen = x; });
    CHECK(v && seen == 12);
    CHECK(v.transform([] { return 1; }).value() == 1);
    CHECK(v.and_then([&] { return half(3); }).error() == "odd");
    CHECK(move_only(std::make_unique<int>(4))
              .transform([](std::unique_ptr<int> p) { return *p; })
              .value() == 4);
}

#if CBRIDGE_HAS_EXPECTED
TEST(result_expected_conversions) {
    CHECK(*to_expected(result<int, int>(3)) == 3);
    CHECK(to_expected(result<int, int>(failure{4})).error() == 4);
    CHECK(from_expected(std::expected<std::string, int>("a")).value() == "a");
    CHECK(from_expected(std::expected<int, int>(std::unexpected(2))).error() == 2);
    CHECK(to_expected(result<void, int>()).has_value());
    CHECK(from_expected(std::expected<void, int>(std::unexpected(2))).error() == 2);
}
#endif

static int sum(buffer_view<const int> v) {
    int total = 0;
    for (int x : v) total += x;
    return total;
}
static_assert(std::is_aggregate_v<buffer_view<int>>);
static_assert(std::is_convertible_v<buffer_view<int>, buffer_view<const int>>);
static_assert(!std::is_convertible_v<buffer_view<const int>, buffer_view<int>>);

TEST(buffer_view_basics) {
    std::vector<int> v{1, 2, 3};
    CHECK(sum(make_buffer_view(v)) == 6);
    CHECK(sum(buffer_view<const int>{v.data(), 2}) == 3);
    int raw[] = {4, 5};
    make_buffer_view(raw)[0] = 1;
    CHECK(sum(make_buffer_view(raw)) == 6);
    CHECK(make_buffer_view(std::string_view("abc")).size == 3);
    CHECK(sum({nullptr, 0}) == 0);
}

#if CBRIDGE_HAS_SPAN
static std::size_t take_span(std::span<const int> s) { return s.size(); }
TEST(buffer_view_span) {
    std::vector<int> v{1, 2, 3};
    buffer_view<int> b = make_buffer_view(std::span<int>(v));
    std::span<int> s = b;
    CHECK(s.data() == v.data() && s.size() == 3);
    CHECK(take_span(b) == 3);
    CHECK(sum(make_buffer_view(std::span<const int>(v))) == 6);
}
#endif

static_assert(checked_cast<int>(5u) == 5);
static_assert(!checked_cast<int>(0xffffffffu));
static_assert(!checked_cast<unsigned>(-1));
static_assert(!checked_cast<std::size_t>(-1));
static_assert(checked_cast<std::uint8_t>(255) && !checked_cast<std::uint8_t>(256));
static_assert(checked_cast<std::int8_t>(-128LL) && !checked_cast<std::int8_t>(-129LL));
static_assert(checked_cast<std::int64_t>(std::uint64_t{INT64_MAX}));
static_assert(!checked_cast<std::int64_t>(std::uint64_t{INT64_MAX} + 1));
static_assert(checked_cast<unsigned long long>(INT64_MAX));
static_assert(!checked_cast<std::uint8_t>(std::int8_t{-1}));

// Agrees with arithmetic in a wider type for every 16-bit input.
TEST(checked_cast_exhaustive) {
    for (int i = -40000; i <= 70000; ++i) {
        CHECK(checked_cast<std::int16_t>(i).has_value() == (i >= -32768 && i <= 32767));
        CHECK(checked_cast<std::uint16_t>(i).has_value() == (i >= 0 && i <= 65535));
        CHECK(checked_cast<std::int8_t>(i).value_or(0) == (i >= -128 && i <= 127 ? i : 0));
    }
}

enum class mode : std::uint8_t { read = FK_READ, write = FK_WRITE, excl = FK_EXCL };
template<>
inline constexpr bool cbridge::enable_flags<mode> = true;

TEST(flags_operations) {
    constexpr auto rw = flags(mode::read) | mode::write;
    static_assert(rw.bits() == 3 && rw.contains(mode::read) && !rw.contains(mode::excl));
    static_assert(!rw.contains(rw | mode::excl));
    static_assert(rw.without(mode::read) == mode::write);
    static_assert((rw & mode::read) == mode::read && (rw ^ mode::read) == mode::write);
    static_assert(!flags<mode>());
    static_assert(sizeof(flags<mode>) == 1);
    CHECK(fk_flags_ok(rw.bits()));
    const auto unknown = flags<mode>::from_bits(0xF0) | mode::read;
    CHECK(unknown.without(mode::read).bits() == 0xF0);
    auto f = rw;
    f |= mode::excl;
    f &= mode::excl;
    f ^= mode::read;
    CHECK(f.bits() == 5);
}
