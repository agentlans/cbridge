// stdio and POSIX descriptors.
#include <cbridge/core/checked_cast.hpp>
#include <cbridge/data/fill.hpp>
#include <cbridge/error/errno.hpp>
#include <cbridge/resource/owned.hpp>
#include <cbridge/resource/unique_resource.hpp>

#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "harness.hpp"
using namespace cbridge;

static void close_file(std::FILE* f) noexcept { std::fclose(f); }
using file_ptr = owned<std::FILE, close_file>;
struct fd_traits {
    using handle_type = int;
    static int invalid() noexcept { return -1; }
    static bool is_valid(int fd) noexcept { return fd >= 0; }
    static int close(int fd) noexcept { return ::close(fd); }
};
using fd = unique_resource<fd_traits>;
static constexpr auto negative = [](auto r) noexcept { return r < 0; };

TEST(stdio_file) {
    file_ptr f(std::tmpfile());
    CHECK(f && std::fputs("hello", f.get()) >= 0);
    std::rewind(f.get());
    char buf[8] = {};
    CHECK(std::fread(buf, 1, sizeof buf, f.get()) == 5);
}

TEST(posix_descriptors) {
    auto missing = errno_call([] { return ::open("/no/such/file", O_RDONLY); }, negative);
    CHECK(missing.error() == std::errc::no_such_file_or_directory);

    int ends[2];
    CHECK(errno_call([&] { return ::pipe(ends); }, negative));
    fd in(ends[0]), out(ends[1]);
    CHECK(errno_call([&] { return ::write(out.get(), "abc", 3); }, negative).value() == 3);
    CHECK(out.close() == 0);
    char buf[8];
    CHECK(errno_call([&] { return ::read(in.get(), buf, sizeof buf); }, negative).value() == 3);
    const int raw = in.get();
    in.reset();
    CHECK(::fcntl(raw, F_GETFD) == -1);
}

// getcwd reports ERANGE without saying how much is needed, and allocates if given null.
TEST(getcwd_fill) {
    fill_limits limits;
    limits.initial = 2;
    auto cwd = fill<std::string, int>(
        [](buffer_view<char> out) {
            if (::getcwd(out.data, out.size)) return probe<int>{probe_state::done, std::strlen(out.data), 0};
            const int e = errno;
            return probe<int>{e == ERANGE ? probe_state::grow : probe_state::failed, 0, e};
        },
        limits);
    char* expected = ::realpath(".", nullptr);
    CHECK(cwd && cwd.value() == expected);
    ::free(expected);
}

// snprintf returns the length without the terminator but needs room for it.
TEST(snprintf_fill) {
    auto text = fill<std::string, int>([](buffer_view<char> out) {
        const int n = std::snprintf(out.data, out.size, "%0100d", 7);
        const auto len = checked_cast<std::size_t>(n);
        if (!len) return probe<int>{probe_state::failed, 0, n};
        if (*len >= out.size) return probe<int>{probe_state::grow, *len + 1, n};
        return probe<int>{probe_state::done, *len, n};
    });
    CHECK(text && text.value().size() == 100 && text.value().back() == '7');
}
