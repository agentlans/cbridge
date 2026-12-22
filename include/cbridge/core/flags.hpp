// flags<E>: a typed bit set over a scoped enum. Unknown bits are preserved.
//
//   enum class open_flag : int { read = 1, write = 2 };
//   template<> inline constexpr bool cbridge::enable_flags<open_flag> = true;
//   auto f = cbridge::flags{open_flag::read} | open_flag::write;
#ifndef CBRIDGE_CORE_FLAGS_HPP
#define CBRIDGE_CORE_FLAGS_HPP

#include <cbridge/config.hpp>

#include <type_traits>

namespace cbridge {
inline namespace v0 {

template<class E>
inline constexpr bool enable_flags = false;

namespace detail {
template<class E, bool = std::is_enum_v<E>>
struct is_scoped_enum : std::false_type {};
template<class E>
struct is_scoped_enum<E, true>
    : std::bool_constant<!std::is_convertible_v<E, std::underlying_type_t<E>>> {};
}  // namespace detail

template<class E>
class flags {
    static_assert(detail::is_scoped_enum<E>::value, "flags<E>: E must be a scoped enum");
    static_assert(enable_flags<E>, "flags<E>: specialize cbridge::enable_flags<E> to opt in");

public:
    using enum_type = E;
    using bits_type = std::underlying_type_t<E>;

    constexpr flags() noexcept = default;
    constexpr flags(E e) noexcept : bits_(static_cast<bits_type>(e)) {}

    [[nodiscard]] static constexpr flags from_bits(bits_type bits) noexcept {
        flags f;
        f.bits_ = bits;
        return f;
    }
    [[nodiscard]] constexpr bits_type bits() const noexcept { return bits_; }

    // True when every bit of `other` is set.
    [[nodiscard]] constexpr bool contains(flags other) const noexcept {
        return (*this & other) == other;
    }
    [[nodiscard]] constexpr flags without(flags other) const noexcept {
        return from_bits(static_cast<bits_type>(bits_ & static_cast<bits_type>(~other.bits_)));
    }
    constexpr explicit operator bool() const noexcept { return bits_ != 0; }

    friend constexpr flags operator|(flags a, flags b) noexcept {
        return from_bits(static_cast<bits_type>(a.bits_ | b.bits_));
    }
    friend constexpr flags operator&(flags a, flags b) noexcept {
        return from_bits(static_cast<bits_type>(a.bits_ & b.bits_));
    }
    friend constexpr flags operator^(flags a, flags b) noexcept {
        return from_bits(static_cast<bits_type>(a.bits_ ^ b.bits_));
    }
    constexpr flags& operator|=(flags o) noexcept { return *this = *this | o; }
    constexpr flags& operator&=(flags o) noexcept { return *this = *this & o; }
    constexpr flags& operator^=(flags o) noexcept { return *this = *this ^ o; }
    friend constexpr bool operator==(flags a, flags b) noexcept { return a.bits_ == b.bits_; }
    friend constexpr bool operator!=(flags a, flags b) noexcept { return a.bits_ != b.bits_; }

    // The set of valid bits belongs to the API; use without() to clear bits.
    flags operator~() const = delete;

private:
    bits_type bits_{};
};

}  // namespace v0
}  // namespace cbridge

#endif
