// checked_cast<To>(from): integer conversion that reports loss instead of truncating.
#ifndef CBRIDGE_CORE_CHECKED_CAST_HPP
#define CBRIDGE_CORE_CHECKED_CAST_HPP

#include <cbridge/config.hpp>

#include <limits>
#include <optional>
#include <type_traits>

namespace cbridge {
inline namespace v0 {

namespace detail {

template<class T>
inline constexpr bool is_character_v =
    std::is_same_v<T, char> || std::is_same_v<T, wchar_t> || std::is_same_v<T, char16_t> ||
    std::is_same_v<T, char32_t>
#if defined(__cpp_char8_t)
    || std::is_same_v<T, char8_t>
#endif
    ;

// signed char and unsigned char count as integers, since they are int8_t and uint8_t.
template<class T>
inline constexpr bool is_checked_integer_v = std::is_integral_v<T> && !std::is_same_v<T, bool> &&
                                             !is_character_v<T> && !std::is_const_v<T> &&
                                             !std::is_volatile_v<T>;

template<class To, class From>
constexpr bool in_range(From v) noexcept {
    // Parenthesized because <windows.h> defines min and max as macros.
    constexpr To lowest = (std::numeric_limits<To>::min)();
    constexpr To highest = (std::numeric_limits<To>::max)();
    if constexpr (std::is_signed_v<From> == std::is_signed_v<To>) {
        return v >= lowest && v <= highest;
    } else if constexpr (std::is_signed_v<From>) {
        return v >= 0 && static_cast<std::make_unsigned_t<From>>(v) <= highest;
    } else {
        return v <= static_cast<std::make_unsigned_t<To>>(highest);
    }
}

}  // namespace detail

template<class To, class From>
[[nodiscard]] constexpr std::optional<To> checked_cast(From from) noexcept {
    static_assert(detail::is_checked_integer_v<To> && detail::is_checked_integer_v<From>,
                  "checked_cast: both types must be integers other than bool and character types");
    if (!detail::in_range<To>(from)) return std::nullopt;
    return static_cast<To>(from);
}

}  // namespace v0
}  // namespace cbridge

#endif
