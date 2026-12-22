// check<Policy>(status, ctx...): turns a C status into a result.
//
// Policy: status_type, error_type, and noexcept static functions
//   ok(status_type) -> bool, capture(status_type, ctx...) -> error_type
//
// Store the status in a variable first. In check<P>(c_call(h), c_errmsg(h)) the C call and
// the context query are evaluated in an unspecified order.
#ifndef CBRIDGE_ERROR_CHECK_HPP
#define CBRIDGE_ERROR_CHECK_HPP

#include <cbridge/config.hpp>
#include <cbridge/core/result.hpp>

#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

namespace detail {
template<class P, class = void>
struct is_error_policy : std::false_type {};
template<class P>
struct is_error_policy<P, std::void_t<typename P::status_type, typename P::error_type,
                                      decltype(P::ok(std::declval<typename P::status_type>()))>>
    : std::bool_constant<
          std::is_convertible_v<decltype(P::ok(std::declval<typename P::status_type>())), bool> &&
          noexcept(P::ok(std::declval<typename P::status_type>()))> {};

template<class P, class... Ctx>
CBRIDGE_DETAIL_COLD typename P::error_type capture_error(typename P::status_type s,
                                                         Ctx&&... ctx) noexcept {
    static_assert(noexcept(P::capture(s, std::forward<Ctx>(ctx)...)),
                  "check: Policy::capture must be noexcept");
    return P::capture(s, std::forward<Ctx>(ctx)...);
}
}  // namespace detail

#if CBRIDGE_HAS_CONCEPTS
template<class P>
concept error_policy = requires(typename P::status_type s) {
    typename P::error_type;
    { P::ok(s) } noexcept;
    requires std::is_convertible_v<decltype(P::ok(s)), bool>;
};
#endif

template<CBRIDGE_DETAIL_CONSTRAINED(error_policy) Policy, class... Ctx>
[[nodiscard]] result<void, typename Policy::error_type> check(typename Policy::status_type s,
                                                              Ctx&&... ctx) noexcept {
    static_assert(detail::is_error_policy<Policy>::value,
                  "check: Policy needs status_type, error_type and a noexcept static ok()");
    if (Policy::ok(s)) return {};
    return failure<typename Policy::error_type>{
        detail::capture_error<Policy>(s, std::forward<Ctx>(ctx)...)};
}

// Like check, but keeps the status as the value. For families where a negative result is an
// error and anything else is a count.
template<CBRIDGE_DETAIL_CONSTRAINED(error_policy) Policy, class... Ctx>
[[nodiscard]] result<typename Policy::status_type, typename Policy::error_type>
check_value(typename Policy::status_type s, Ctx&&... ctx) noexcept {
    static_assert(detail::is_error_policy<Policy>::value,
                  "check_value: Policy needs status_type, error_type and a noexcept static ok()");
    if (Policy::ok(s)) return s;
    return failure<typename Policy::error_type>{
        detail::capture_error<Policy>(s, std::forward<Ctx>(ctx)...)};
}

}  // namespace v0
}  // namespace cbridge

#endif
