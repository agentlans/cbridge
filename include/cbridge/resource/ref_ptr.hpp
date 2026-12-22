// ref_ptr<T, Policy>: an owner for objects reference-counted by their C library.
//
// Policy: noexcept static retain(T*) and release(T*). Neither is called with null.
#ifndef CBRIDGE_RESOURCE_REF_PTR_HPP
#define CBRIDGE_RESOURCE_REF_PTR_HPP

#include <cbridge/config.hpp>

#include <cstddef>
#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

struct adopt_t {
    explicit adopt_t() = default;
};
struct retain_t {
    explicit retain_t() = default;
};
inline constexpr adopt_t adopt{};    // take over a reference the caller already holds
inline constexpr retain_t retain{};  // add a reference to a borrowed pointer

namespace detail {
template<class P, class T, class = void>
struct is_ref_policy : std::false_type {};
template<class P, class T>
struct is_ref_policy<P, T, std::void_t<decltype(P::retain(std::declval<T*>())),
                                       decltype(P::release(std::declval<T*>()))>>
    : std::bool_constant<noexcept(P::retain(std::declval<T*>())) &&
                         noexcept(P::release(std::declval<T*>()))> {};
}  // namespace detail

#if CBRIDGE_HAS_CONCEPTS
template<class P, class T>
concept ref_policy = requires(T* p) {
    { P::retain(p) } noexcept;
    { P::release(p) } noexcept;
};
template<class T, ref_policy<T> Policy>
#else
template<class T, class Policy>
#endif
class ref_ptr {
    static_assert(detail::is_ref_policy<Policy, T>::value,
                  "ref_ptr: Policy needs noexcept static retain(T*) and release(T*)");

public:
    using element_type = T;
    using pointer = T*;

    constexpr ref_ptr() noexcept = default;
    constexpr ref_ptr(std::nullptr_t) noexcept {}
    ref_ptr(adopt_t, T* p) noexcept : p_(p) {}
    ref_ptr(retain_t, T* p) noexcept : p_(p) { add(); }
    ref_ptr(const ref_ptr& other) noexcept : p_(other.p_) { add(); }
    ref_ptr(ref_ptr&& other) noexcept : p_(other.release()) {}
    ref_ptr& operator=(const ref_ptr& other) noexcept {
        ref_ptr(other).swap(*this);
        return *this;
    }
    ref_ptr& operator=(ref_ptr&& other) noexcept {
        ref_ptr(std::move(other)).swap(*this);
        return *this;
    }
    ~ref_ptr() {
        if (p_) static_cast<void>(Policy::release(p_));
    }

    [[nodiscard]] T* get() const noexcept { return p_; }
    explicit operator bool() const noexcept { return p_ != nullptr; }

    // Gives up the reference without dropping it.
    [[nodiscard]] T* release() noexcept { return std::exchange(p_, nullptr); }

    void reset() noexcept { ref_ptr().swap(*this); }
    void reset(adopt_t, T* p) noexcept { ref_ptr(adopt, p).swap(*this); }
    void reset(retain_t, T* p) noexcept { ref_ptr(retain, p).swap(*this); }
    // Argument order used by std::out_ptr(ref, cbridge::adopt).
    void reset(T* p, adopt_t) noexcept { reset(adopt, p); }

    void swap(ref_ptr& other) noexcept { std::swap(p_, other.p_); }
    friend void swap(ref_ptr& a, ref_ptr& b) noexcept { a.swap(b); }

    friend bool operator==(const ref_ptr& a, const ref_ptr& b) noexcept { return a.p_ == b.p_; }
    friend bool operator!=(const ref_ptr& a, const ref_ptr& b) noexcept { return a.p_ != b.p_; }

private:
    void add() noexcept {
        if (p_) static_cast<void>(Policy::retain(p_));
    }
    T* p_ = nullptr;
};

}  // namespace v0
}  // namespace cbridge

#endif
