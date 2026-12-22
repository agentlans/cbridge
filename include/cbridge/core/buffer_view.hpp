// buffer_view<T>: a non-owning pointer and length.
#ifndef CBRIDGE_CORE_BUFFER_VIEW_HPP
#define CBRIDGE_CORE_BUFFER_VIEW_HPP

#include <cbridge/config.hpp>

#include <cstddef>
#include <iterator>
#include <string_view>
#include <type_traits>
#if CBRIDGE_HAS_SPAN
#  include <span>
#endif

namespace cbridge {
inline namespace v0 {

// An aggregate, so it has no constructors. In C++20 it converts implicitly to std::span
// (it is a borrowed contiguous range); use make_buffer_view(span) for the other direction.
template<class T>
struct buffer_view {
    using element_type = T;
    using value_type = std::remove_cv_t<T>;

    T* data;
    std::size_t size;

    constexpr T* begin() const noexcept { return data; }
    constexpr T* end() const noexcept { return data + size; }
    [[nodiscard]] constexpr bool empty() const noexcept { return size == 0; }
    constexpr T& operator[](std::size_t i) const noexcept {
        CBRIDGE_ASSERT(i < size && "buffer_view: index out of range");
        return data[i];
    }

    template<class U, std::enable_if_t<std::is_same_v<U, const T> && !std::is_const_v<T>, int> = 0>
    constexpr operator buffer_view<U>() const noexcept {
        return {data, size};
    }
};

template<class T>
[[nodiscard]] constexpr buffer_view<T> make_buffer_view(T* data, std::size_t size) noexcept {
    return {data, size};
}

// Any lvalue with std::data and std::size, including arrays. Note that the size of a
// string literal counts its terminator.
template<class C>
[[nodiscard]] constexpr auto make_buffer_view(C& c) noexcept
    -> buffer_view<std::remove_pointer_t<decltype(std::data(c))>> {
    return {std::data(c), std::size(c)};
}
template<class C>
void make_buffer_view(const C&&) = delete;  // would dangle

template<class Ch, class Tr>
[[nodiscard]] constexpr buffer_view<const Ch>
make_buffer_view(std::basic_string_view<Ch, Tr> s) noexcept {
    return {s.data(), s.size()};
}

#if CBRIDGE_HAS_SPAN
template<class T, std::size_t N>
[[nodiscard]] constexpr buffer_view<T> make_buffer_view(std::span<T, N> s) noexcept {
    return {s.data(), s.size()};
}
#endif

}  // namespace v0
}  // namespace cbridge

#if CBRIDGE_HAS_SPAN
template<class T>
inline constexpr bool std::ranges::enable_borrowed_range<cbridge::buffer_view<T>> = true;
#endif

#endif
