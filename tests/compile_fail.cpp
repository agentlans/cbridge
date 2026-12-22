// CASE 0 must compile; every other case must not, with a message matching the pattern in
// tests/CMakeLists.txt.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "odr.inc"
using namespace cbridge;

struct handle;
void throwing_close(handle*);
struct good_traits {
    using handle_type = int;
    static int invalid() noexcept { return -1; }
    static bool is_valid(int h) noexcept { return h >= 0; }
    static void close(int) noexcept {}
};
struct throwing_traits : good_traits {
    static void close(int) {}
};
struct refs {
    static void retain(int*) noexcept {}
    static void release(int*) noexcept {}
};
struct throwing_refs : refs {
    static void retain(int*) {}
};
struct throwing_error {
    throwing_error(throwing_error&&) {}
};
inline void end_int(int*) noexcept {}
enum unscoped { u_a = 1 };
enum class plain : int { a = 1 };
enum class opted : int { a = 1 };
template<>
inline constexpr bool cbridge::enable_flags<opted> = true;
template<>
inline constexpr bool cbridge::enable_flags<unscoped> = true;
struct sized {
    std::uint8_t cb;
    char body[300];
};
struct bad_policy {
    using status_type = int;
    using error_type = int;
    static bool ok(int) { return true; }  // not noexcept
    static int capture(int rc) noexcept { return rc; }
};
using sig = int(void*, int);
constexpr auto one = []() noexcept { return 1; };
constexpr auto loud = [] { return 1; };

void test() {
    auto f = [](int) { return 0; };
    static_cast<void>(f);
    unique_resource<good_traits> h;
#if CASE == 0
    ref_ptr<int, refs> r;
    auto cb = make_callback_ref<sig, 0>(f, one);
    static_cast<void>(cb.function());
    static_cast<void>(flags(opted::a) | opted::a);
#elif CASE == 1
    owned<handle, throwing_close> p;
#elif CASE == 2
    unique_resource<throwing_traits> r;
#elif CASE == 3
    auto copy = h;
#elif CASE == 4
    borrowed_handle<good_traits> b = unique_resource<good_traits>();
#elif CASE == 5
    ref_ptr<int, throwing_refs> r;
#elif CASE == 6
    pinned<int, end_int> a;
    auto b = std::move(a);
#elif CASE == 7
    auto cb = make_callback_ref<sig, 0>([](int) { return 0; }, one);
#elif CASE == 8
    auto cb = make_callback_ref<sig, 0>(f, loud);
#elif CASE == 9
    auto cb = make_callback_ref<sig, 1>(f, one);
#elif CASE == 10
    auto g = [](std::string) { return 0; };
    auto cb = make_callback_ref<sig, 0>(g, one);
#elif CASE == 11
    zstring_view z = std::string_view("a");
#elif CASE == 12
    checked_cast<char>(1);
#elif CASE == 13
    checked_cast<int>(true);
#elif CASE == 14
    flags<plain> x;
#elif CASE == 15
    flags<unscoped> x;
#elif CASE == 16
    auto x = ~flags(opted::a);
#elif CASE == 17
    init_sized<sized, &sized::cb>();
#elif CASE == 18
    using option = typed_option<1, short>;
    option::apply([](int, short) {}, 1);
#elif CASE == 19
    using option = typed_option<1, float>;
    option::apply([](int, float) {}, 1);
#elif CASE == 20
    result<int, throwing_error>* p = nullptr;
    p->has_value();
#elif CASE == 21
    static_cast<void>(check<bad_policy>(0));
#elif CASE == 22
    static_cast<void>(fill<std::string, int>([](buffer_view<char>) { return 0; }));
#elif CASE == 23
    static_cast<void>(acquire<unique_resource<good_traits>>([](int*) {}));
#elif CASE == 24
    auto r = register_callback<sig, 0>(
        f, one, [](sig*, void*) -> result<int, int> { return 1; }, [](int) { return true; });
#elif CASE == 25
    make_buffer_view(std::vector<int>{1});
#elif CASE == 26
    make_callback_ref<int(void*, ...), 0>(f, one);
#elif CASE == 27
    make_zstring("a");  // discarded result, with warnings as errors
#elif CASE == 28
    bool b = result<int, int>(1);  // the conversion is explicit
#endif
}
