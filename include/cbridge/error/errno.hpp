// errno_call and errno_probe: capture errno before anything can overwrite it.
//
// Errors use std::generic_category(), the category of errno values on every platform.
#ifndef CBRIDGE_ERROR_ERRNO_HPP
#define CBRIDGE_ERROR_ERRNO_HPP

#include <cbridge/config.hpp>
#include <cbridge/core/result.hpp>

#include <cerrno>
#include <functional>
#include <system_error>
#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

namespace detail {
inline failure<std::error_code> errno_failure(int e) noexcept {
    return failure<std::error_code>{std::error_code(e, std::generic_category())};
}
}  // namespace detail

// For functions that signal failure through their return value and explain it in errno.
//   auto fd = errno_call([&] { return ::open(p, O_RDONLY); }, [](int r) { return r < 0; });
// `failed` must not modify errno.
template<class Fn, class Failed>
[[nodiscard]] auto errno_call(Fn&& fn, Failed&& failed)
    -> result<std::decay_t<std::invoke_result_t<Fn>>, std::error_code> {
    auto value = std::invoke(std::forward<Fn>(fn));
    if (std::invoke(std::forward<Failed>(failed), std::as_const(value)))
        return detail::errno_failure(errno);
    return {std::move(value)};
}

// For functions whose failure value is also a legitimate result, such as strtol returning
// LONG_MAX. Clears errno first; fails only if failed(value) is true and errno was set.
template<class Fn, class Failed>
[[nodiscard]] auto errno_probe(Fn&& fn, Failed&& failed)
    -> result<std::decay_t<std::invoke_result_t<Fn>>, std::error_code> {
    errno = 0;
    auto value = std::invoke(std::forward<Fn>(fn));
    if (std::invoke(std::forward<Failed>(failed), std::as_const(value))) {
        if (const int e = errno; e != 0) return detail::errno_failure(e);
    }
    return {std::move(value)};
}

// For functions whose errors are visible only in errno, including those returning void.
template<class Fn>
[[nodiscard]] auto errno_probe(Fn&& fn)
    -> result<std::decay_t<std::invoke_result_t<Fn>>, std::error_code> {
    errno = 0;
    if constexpr (std::is_void_v<std::invoke_result_t<Fn>>) {
        std::invoke(std::forward<Fn>(fn));
        if (const int e = errno; e != 0) return detail::errno_failure(e);
        return {};
    } else {
        auto value = std::invoke(std::forward<Fn>(fn));
        if (const int e = errno; e != 0) return detail::errno_failure(e);
        return {std::move(value)};
    }
}

}  // namespace v0
}  // namespace cbridge

#endif
