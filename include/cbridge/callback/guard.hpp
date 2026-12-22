// guard: runs a callable inside a function called from C and stops any exception there.
//
//   extern "C" int on_key(void* ud, const char* key) noexcept {
//       return cbridge::guard([&] { static_cast<sink*>(ud)->add(key); return 0; },
//                             []() noexcept { return 1; });
//   }
#ifndef CBRIDGE_CALLBACK_GUARD_HPP
#define CBRIDGE_CALLBACK_GUARD_HPP

#include <cbridge/config.hpp>

#include <exception>
#include <functional>
#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

namespace detail {

template<class R, class Fail>
inline constexpr bool fail_takes_exception_v =
    std::is_nothrow_invocable_r_v<R, Fail&, std::exception_ptr>;
template<class R, class Fail>
inline constexpr bool is_fail_v =
    fail_takes_exception_v<R, Fail> || std::is_nothrow_invocable_r_v<R, Fail&>;

template<class R, class F, class... Args>
constexpr R invoke_r(F&& f, Args&&... args) {
    if constexpr (std::is_void_v<R>)
        static_cast<void>(std::invoke(std::forward<F>(f), std::forward<Args>(args)...));
    else
        return std::invoke(std::forward<F>(f), std::forward<Args>(args)...);
}

// Call only while an exception is being handled.
template<class R, class Fail>
R invoke_fail(Fail& fail) noexcept {
    if constexpr (fail_takes_exception_v<R, Fail>)
        return detail::invoke_r<R>(fail, std::current_exception());
    else
        return detail::invoke_r<R>(fail);
}

}  // namespace detail

// Returns f(), or what `fail` returns if f throws. `fail` must be noexcept and take either
// nothing or a std::exception_ptr. With exceptions disabled f must not fail by throwing.
template<class F, class Fail>
auto guard(F&& f, [[maybe_unused]] Fail&& fail) noexcept -> std::invoke_result_t<F> {
    using R = std::invoke_result_t<F>;
    static_assert(detail::is_fail_v<R, std::remove_reference_t<Fail>>,
                  "guard: fail must be noexcept, take nothing or a std::exception_ptr, and "
                  "return a value convertible to the callable's result");
#if CBRIDGE_HAS_EXCEPTIONS
    if constexpr (!std::is_nothrow_invocable_v<F>) {
        try {
            return std::invoke(std::forward<F>(f));
        } catch (...) {
            return detail::invoke_fail<R>(fail);
        }
    } else
#endif
    {
        return std::invoke(std::forward<F>(f));
    }
}

}  // namespace v0
}  // namespace cbridge

#endif
