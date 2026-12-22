// typed_option<Id, T>: gives an option of a variadic C setter its argument type.
//
//   using opt_timeout = cbridge::typed_option<CURLOPT_TIMEOUT, long>;
//   CURLcode rc = opt_timeout::set(curl_easy_setopt, handle, 30);  // passes a long
#ifndef CBRIDGE_EXT_TYPED_OPTION_HPP
#define CBRIDGE_EXT_TYPED_OPTION_HPP

#include <cbridge/config.hpp>

#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

namespace detail {
// T survives the default argument promotions unchanged.
template<class T, bool = std::is_arithmetic_v<T> || std::is_pointer_v<T>>
struct is_promoted : std::false_type {};
template<class T>
struct is_promoted<T, true> : std::bool_constant<std::is_same_v<T, decltype(+std::declval<T>())> &&
                                                 !std::is_same_v<T, float>> {};
}  // namespace detail

template<auto Id, class T>
struct typed_option {
    static_assert(detail::is_promoted<T>::value,
                  "typed_option: T must be the promoted argument type: a pointer, double, or an "
                  "integer type at least as wide as int");
    using value_type = T;
    static constexpr auto id = Id;

    // Calls setter(prefix, Id, value).
    template<class Setter, class Prefix>
    static auto set(Setter&& setter, Prefix&& prefix, T value)
        -> decltype(std::forward<Setter>(setter)(std::forward<Prefix>(prefix), Id, value)) {
        return std::forward<Setter>(setter)(std::forward<Prefix>(prefix), Id, value);
    }

    // For other argument orders and function-like macros: calls call(Id, value).
    template<class Call>
    static auto apply(Call&& call, T value) -> decltype(std::forward<Call>(call)(Id, value)) {
        return std::forward<Call>(call)(Id, value);
    }
};

}  // namespace v0
}  // namespace cbridge

#endif
