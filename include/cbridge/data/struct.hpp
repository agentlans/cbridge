// init_sized: initializes C structs that carry their own size.
#ifndef CBRIDGE_DATA_STRUCT_HPP
#define CBRIDGE_DATA_STRUCT_HPP

#include <cbridge/config.hpp>
#include <cbridge/core/checked_cast.hpp>

#include <type_traits>

namespace cbridge {
inline namespace v0 {

namespace detail {
template<class>
struct member_pointer;
template<class C, class M>
struct member_pointer<M C::*> {
    using class_type = C;
    using member_type = M;
};
}  // namespace detail

// Value-initializes T and stores sizeof(T) in the given member:
//   auto info = init_sized<STARTUPINFOW, &STARTUPINFOW::cb>();
// Prefer the library's own initializer where one exists. Padding bytes are unspecified.
template<class T, auto SizeMember>
[[nodiscard]] constexpr T init_sized() noexcept {
    static_assert(std::is_trivially_copyable_v<T> && std::is_standard_layout_v<T>,
                  "init_sized: T must be a C struct");
    static_assert(std::is_member_object_pointer_v<decltype(SizeMember)>,
                  "init_sized: SizeMember must point to a data member of T");
    using size_type = typename detail::member_pointer<decltype(SizeMember)>::member_type;
    static_assert(std::is_integral_v<size_type>, "init_sized: the size member must be an integer");
    static_assert(detail::in_range<size_type>(sizeof(T)),
                  "init_sized: sizeof(T) does not fit in the size member");
    T value{};
    value.*SizeMember = static_cast<size_type>(sizeof(T));
    return value;
}

}  // namespace v0
}  // namespace cbridge

#endif
