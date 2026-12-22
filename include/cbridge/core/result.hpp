// result<T, E>: a value or an error. Never throws on its own account.
#ifndef CBRIDGE_CORE_RESULT_HPP
#define CBRIDGE_CORE_RESULT_HPP

#include <cbridge/config.hpp>

#include <cstddef>
#include <functional>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>
#if CBRIDGE_HAS_EXPECTED
#  include <expected>
#endif

namespace cbridge {
inline namespace v0 {

template<class E>
struct failure {
    E error;
};
template<class E>
failure(E) -> failure<E>;

template<class T, class E>
class result;

namespace detail {

template<class>
struct is_result : std::false_type {};
template<class T, class E>
struct is_result<result<T, E>> : std::true_type {};

template<class>
struct is_failure : std::false_type {};
template<class E>
struct is_failure<failure<E>> : std::true_type {};

// Deletes assignment, keeps construction.
template<bool Assignable>
struct assign_gate {};
template<>
struct assign_gate<false> {
    assign_gate() = default;
    assign_gate(const assign_gate&) = default;
    assign_gate(assign_gate&&) = default;
    assign_gate& operator=(const assign_gate&) = delete;
    assign_gate& operator=(assign_gate&&) = delete;
};

template<class R, class E, class F, class... Args>
constexpr R transform_into(F&& f, Args&&... args) {
    if constexpr (std::is_void_v<typename R::value_type>) {
        std::invoke(std::forward<F>(f), std::forward<Args>(args)...);
        return R{};
    } else {
        return R(std::invoke(std::forward<F>(f), std::forward<Args>(args)...));
    }
}

}  // namespace detail

// Always holds exactly one alternative. To keep that true, E must be nothrow move
// constructible, and assignment is unavailable when T's move constructor may throw.
// A raw pointer stored as T is not owned.
template<class T, class E>
class [[nodiscard]] result : private detail::assign_gate<std::is_nothrow_move_constructible_v<T>> {
    static_assert(std::is_object_v<T> && !std::is_array_v<T>,
                  "result<T, E>: T must be a non-array object type or void");
    static_assert(!detail::is_failure<std::remove_cv_t<T>>::value,
                  "result<T, E>: T must not be a failure<>");
    static_assert(std::is_object_v<E> && std::is_nothrow_move_constructible_v<E>,
                  "result<T, E>: E must be a nothrow move constructible object type");

public:
    using value_type = T;
    using error_type = E;

    constexpr result(T value) noexcept(std::is_nothrow_move_constructible_v<T>)
        : state_(std::in_place_index<0>, std::move(value)) {}
    constexpr result(failure<E> f) noexcept
        : state_(std::in_place_index<1>, std::move(f.error)) {}
    template<class G, std::enable_if_t<!std::is_same_v<G, E> && std::is_convertible_v<G, E>, int> = 0>
    constexpr result(failure<G> f) noexcept(std::is_nothrow_constructible_v<E, G>)
        : state_(std::in_place_index<1>, std::move(f.error)) {}

    [[nodiscard]] constexpr bool has_value() const noexcept { return state_.index() == 0; }
    constexpr explicit operator bool() const noexcept { return has_value(); }

    // Precondition: has_value().
    constexpr T& value() & noexcept { return get<0>(state_); }
    constexpr const T& value() const& noexcept { return get<0>(state_); }
    constexpr T&& value() && noexcept { return std::move(get<0>(state_)); }
    constexpr const T&& value() const&& noexcept { return std::move(get<0>(state_)); }

    // Precondition: !has_value().
    constexpr E& error() & noexcept { return get<1>(state_); }
    constexpr const E& error() const& noexcept { return get<1>(state_); }
    constexpr E&& error() && noexcept { return std::move(get<1>(state_)); }
    constexpr const E&& error() const&& noexcept { return std::move(get<1>(state_)); }

    // f(value) must return a result with the same error type.
    template<class F>
    constexpr auto and_then(F&& f) const& {
        return and_then_impl(*this, std::forward<F>(f));
    }
    template<class F>
    constexpr auto and_then(F&& f) && {
        return and_then_impl(std::move(*this), std::forward<F>(f));
    }

    // f(value) returns the new value, or void.
    template<class F>
    constexpr auto transform(F&& f) const& {
        return transform_impl(*this, std::forward<F>(f));
    }
    template<class F>
    constexpr auto transform(F&& f) && {
        return transform_impl(std::move(*this), std::forward<F>(f));
    }

private:
    template<std::size_t I, class State>
    static constexpr auto& get(State& state) noexcept {
        auto* p = std::get_if<I>(&state);
        CBRIDGE_ASSERT(p != nullptr && "result: accessed the inactive alternative");
        return *p;
    }

    template<class Self, class F>
    static constexpr auto and_then_impl(Self&& self, F&& f) {
        using R = detail::remove_cvref_t<
            std::invoke_result_t<F, decltype(std::forward<Self>(self).value())>>;
        static_assert(detail::is_result<R>::value, "and_then: the callable must return a result");
        static_assert(std::is_same_v<typename R::error_type, E>,
                      "and_then: the callable must keep the error type");
        if (self.has_value())
            return R(std::invoke(std::forward<F>(f), std::forward<Self>(self).value()));
        return R(failure<E>{std::forward<Self>(self).error()});
    }

    template<class Self, class F>
    static constexpr auto transform_impl(Self&& self, F&& f) {
        using R = result<detail::remove_cvref_t<std::invoke_result_t<
                             F, decltype(std::forward<Self>(self).value())>>, E>;
        if (self.has_value())
            return detail::transform_into<R, E>(std::forward<F>(f),
                                                std::forward<Self>(self).value());
        return R(failure<E>{std::forward<Self>(self).error()});
    }

    std::variant<T, E> state_;
};

template<class E>
class [[nodiscard]] result<void, E> {
    static_assert(std::is_object_v<E> && std::is_nothrow_move_constructible_v<E>,
                  "result<void, E>: E must be a nothrow move constructible object type");

public:
    using value_type = void;
    using error_type = E;

    constexpr result() noexcept = default;
    constexpr result(failure<E> f) noexcept : error_(std::in_place, std::move(f.error)) {}
    template<class G, std::enable_if_t<!std::is_same_v<G, E> && std::is_convertible_v<G, E>, int> = 0>
    constexpr result(failure<G> f) noexcept(std::is_nothrow_constructible_v<E, G>)
        : error_(std::in_place, std::move(f.error)) {}

    [[nodiscard]] constexpr bool has_value() const noexcept { return !error_.has_value(); }
    constexpr explicit operator bool() const noexcept { return has_value(); }

    constexpr void value() const noexcept {
        CBRIDGE_ASSERT(has_value() && "result: accessed the inactive alternative");
    }

    constexpr E& error() & noexcept { return get(error_); }
    constexpr const E& error() const& noexcept { return get(error_); }
    constexpr E&& error() && noexcept { return std::move(get(error_)); }
    constexpr const E&& error() const&& noexcept { return std::move(get(error_)); }

    template<class F>
    constexpr auto and_then(F&& f) const& {
        return and_then_impl(*this, std::forward<F>(f));
    }
    template<class F>
    constexpr auto and_then(F&& f) && {
        return and_then_impl(std::move(*this), std::forward<F>(f));
    }
    template<class F>
    constexpr auto transform(F&& f) const& {
        return transform_impl(*this, std::forward<F>(f));
    }
    template<class F>
    constexpr auto transform(F&& f) && {
        return transform_impl(std::move(*this), std::forward<F>(f));
    }

private:
    template<class Opt>
    static constexpr auto& get(Opt& error) noexcept {
        CBRIDGE_ASSERT(error.has_value() && "result: accessed the inactive alternative");
        return *error;
    }

    template<class Self, class F>
    static constexpr auto and_then_impl(Self&& self, F&& f) {
        using R = detail::remove_cvref_t<std::invoke_result_t<F>>;
        static_assert(detail::is_result<R>::value, "and_then: the callable must return a result");
        static_assert(std::is_same_v<typename R::error_type, E>,
                      "and_then: the callable must keep the error type");
        if (self.has_value()) return R(std::invoke(std::forward<F>(f)));
        return R(failure<E>{std::forward<Self>(self).error()});
    }

    template<class Self, class F>
    static constexpr auto transform_impl(Self&& self, F&& f) {
        using R = result<detail::remove_cvref_t<std::invoke_result_t<F>>, E>;
        if (self.has_value()) return detail::transform_into<R, E>(std::forward<F>(f));
        return R(failure<E>{std::forward<Self>(self).error()});
    }

    std::optional<E> error_;
};

#if CBRIDGE_HAS_EXPECTED
template<class T, class E>
[[nodiscard]] constexpr std::expected<T, E> to_expected(result<T, E> r) {
    if (!r) return std::unexpected<E>(std::move(r).error());
    if constexpr (std::is_void_v<T>)
        return {};
    else
        return std::expected<T, E>(std::in_place, std::move(r).value());
}

template<class T, class E>
[[nodiscard]] constexpr result<T, E> from_expected(std::expected<T, E> e) {
    if (!e) return failure<E>{std::move(e).error()};
    if constexpr (std::is_void_v<T>)
        return {};
    else
        return result<T, E>(*std::move(e));
}
#endif

}  // namespace v0
}  // namespace cbridge

#endif
