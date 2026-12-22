// transfer_callback, one_shot, make_state_box: callback contexts that C owns.
//
// The wrapper author states when C takes ownership and calls release() at that point:
// after a successful call, or as part of the call if C consumes the context regardless.
#ifndef CBRIDGE_CALLBACK_TRANSFER_HPP
#define CBRIDGE_CALLBACK_TRANSFER_HPP

#include <cbridge/callback/detail/trampoline.hpp>
#include <cbridge/config.hpp>

#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

// For C APIs that call a destroy notifier when done with the context. Move-only.
template<class Sig, std::size_t Ud, class F, class Fail>
class [[nodiscard]] callback_box
    : public detail::context_box<detail::callback_core<Sig, Ud, F, Fail, false>> {
    using core = detail::callback_core<Sig, Ud, F, Fail, false>;

public:
    callback_box(F f, Fail fail)
        : detail::context_box<core>(std::make_unique<core>(std::move(f), std::move(fail))) {}

    [[nodiscard]] static constexpr Sig* function() noexcept {
        return &detail::signature<Sig>::template entry<detail::persistent_handler<core>, Ud>;
    }
};

// Allocates. `fail` is the only way to learn of an exception.
template<class Sig, std::size_t Ud, class F, class Fail>
[[nodiscard]] auto transfer_callback(F f, Fail fail) {
    return callback_box<Sig, Ud, F, Fail>(std::move(f), std::move(fail));
}

// For callbacks that fire exactly once. The function deletes the context after invoking the
// callable. If C reports that the callback will never fire, pass the context to
// cancel_function() instead. For each released context exactly one of the two must run.
template<class Sig, std::size_t Ud, class F, class Fail>
class [[nodiscard]] one_shot_box
    : public detail::context_box<detail::callback_core<Sig, Ud, F, Fail, false>> {
    using core = detail::callback_core<Sig, Ud, F, Fail, false>;

public:
    one_shot_box(F f, Fail fail)
        : detail::context_box<core>(std::make_unique<core>(std::move(f), std::move(fail))) {}

    [[nodiscard]] static constexpr Sig* function() noexcept {
        return &detail::signature<Sig>::template entry<detail::one_shot_handler<core>, Ud>;
    }
    [[nodiscard]] static constexpr auto cancel_function() noexcept -> void (*)(void*) {
        return one_shot_box::destroy_function();
    }
};

// Allocates.
template<class Sig, std::size_t Ud, class F, class Fail>
[[nodiscard]] auto one_shot(F f, Fail fail) {
    return one_shot_box<Sig, Ud, F, Fail>(std::move(f), std::move(fail));
}

namespace detail {
template<class F>
struct state_core {
    F value;
};
}  // namespace detail

// The lower-level form, for C APIs whose callbacks fetch their context through an accessor.
// Write the callback by hand, using guard(), and recover the object with from_context().
template<class F>
class [[nodiscard]] state_box : public detail::context_box<detail::state_core<F>> {
    using core = detail::state_core<F>;

public:
    explicit state_box(F f)
        : detail::context_box<core>(std::unique_ptr<core>(new core{std::move(f)})) {}

    // `context` must come from a state_box of exactly this type.
    [[nodiscard]] static F& from_context(void* context) noexcept {
        CBRIDGE_ASSERT(context != nullptr && "state_box: null context");
        return static_cast<core*>(context)->value;
    }
    // Precondition: not released.
    [[nodiscard]] F& get() const noexcept { return from_context(this->context()); }
};

// Allocates.
template<class F>
[[nodiscard]] auto make_state_box(F f) {
    return state_box<F>(std::move(f));
}

}  // namespace v0
}  // namespace cbridge

#endif
