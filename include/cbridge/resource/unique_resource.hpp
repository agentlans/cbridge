// unique_resource<Traits> and borrowed_handle<Traits>: value handles such as descriptors.
//
// Traits: handle_type (trivially copyable) and noexcept static functions
//   invalid() -> handle_type, is_valid(handle_type) -> bool, close(handle_type) -> any
#ifndef CBRIDGE_RESOURCE_UNIQUE_RESOURCE_HPP
#define CBRIDGE_RESOURCE_UNIQUE_RESOURCE_HPP

#include <cbridge/config.hpp>

#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

namespace detail {
template<class Tr, class = void>
struct is_handle_traits : std::false_type {};
template<class Tr>
struct is_handle_traits<
    Tr, std::void_t<typename Tr::handle_type, decltype(Tr::invalid()),
                    decltype(Tr::is_valid(Tr::invalid())), decltype(Tr::close(Tr::invalid()))>>
    : std::bool_constant<
          std::is_trivially_copyable_v<typename Tr::handle_type> &&
          std::is_convertible_v<decltype(Tr::invalid()), typename Tr::handle_type> &&
          std::is_convertible_v<decltype(Tr::is_valid(Tr::invalid())), bool> &&
          noexcept(Tr::invalid()) && noexcept(Tr::is_valid(std::declval<typename Tr::handle_type>())) &&
          noexcept(Tr::close(std::declval<typename Tr::handle_type>()))> {};
}  // namespace detail

#if CBRIDGE_HAS_CONCEPTS
template<class Tr>
concept handle_traits =
    std::is_trivially_copyable_v<typename Tr::handle_type> && requires(typename Tr::handle_type h) {
        { Tr::invalid() } noexcept;
        { Tr::is_valid(h) } noexcept;
        { Tr::close(h) } noexcept;
        requires std::is_convertible_v<decltype(Tr::invalid()), typename Tr::handle_type>;
        requires std::is_convertible_v<decltype(Tr::is_valid(h)), bool>;
    };
#endif

template<CBRIDGE_DETAIL_CONSTRAINED(handle_traits) Traits>
class unique_resource {
    static_assert(detail::is_handle_traits<Traits>::value,
                  "unique_resource: Traits needs a trivially copyable handle_type and noexcept "
                  "static invalid(), is_valid() and close()");

public:
    using traits_type = Traits;
    using handle_type = typename Traits::handle_type;

    unique_resource() noexcept : handle_(Traits::invalid()) {}
    explicit unique_resource(handle_type adopted) noexcept : handle_(adopted) {}
    unique_resource(unique_resource&& other) noexcept : handle_(other.release()) {}
    unique_resource& operator=(unique_resource&& other) noexcept {
        reset(other.release());
        return *this;
    }
    unique_resource(const unique_resource&) = delete;
    unique_resource& operator=(const unique_resource&) = delete;
    ~unique_resource() { reset(); }

    [[nodiscard]] handle_type get() const noexcept { return handle_; }
    explicit operator bool() const noexcept { return Traits::is_valid(handle_); }

    [[nodiscard]] handle_type release() noexcept {
        return std::exchange(handle_, static_cast<handle_type>(Traits::invalid()));
    }

    // Closes the current handle, if any, then adopts `next`.
    void reset(handle_type next = Traits::invalid()) noexcept {
        const handle_type old = std::exchange(handle_, next);
        if (Traits::is_valid(old)) static_cast<void>(Traits::close(old));
    }

    // Closes now and returns what Traits::close returns. The object is empty before the C
    // function runs, and the call is never retried. Precondition: owns a handle.
    auto close() noexcept {
        CBRIDGE_ASSERT(Traits::is_valid(handle_) && "unique_resource: close() without a handle");
        return Traits::close(release());
    }

    void swap(unique_resource& other) noexcept { std::swap(handle_, other.handle_); }
    friend void swap(unique_resource& a, unique_resource& b) noexcept { a.swap(b); }

private:
    handle_type handle_;
};

// Non-owning and copyable. Must not outlive the owner's hold on the handle.
template<CBRIDGE_DETAIL_CONSTRAINED(handle_traits) Traits>
class borrowed_handle {
public:
    using handle_type = typename Traits::handle_type;

    borrowed_handle() noexcept : handle_(Traits::invalid()) {}
    explicit borrowed_handle(handle_type raw) noexcept : handle_(raw) {}
    borrowed_handle(const unique_resource<Traits>& owner) noexcept : handle_(owner.get()) {}
    borrowed_handle(const unique_resource<Traits>&&) = delete;  // would dangle

    [[nodiscard]] handle_type get() const noexcept { return handle_; }
    explicit operator bool() const noexcept { return Traits::is_valid(handle_); }

private:
    handle_type handle_;
};

}  // namespace v0
}  // namespace cbridge

#endif
