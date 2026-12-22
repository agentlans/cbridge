// registration: a callback that C keeps until it is removed.
//
//   auto r = register_callback<void(int, void*), 1>(
//       on_event, []() noexcept {},
//       [&](auto* fn, void* ctx) -> result<int, int> {
//           int id = lib_add(h, fn, ctx);
//           if (id < 0) return failure{id};
//           return id;
//       },
//       [h](int id) noexcept { return lib_remove(h, id) == 0; });
#ifndef CBRIDGE_CALLBACK_REGISTRATION_HPP
#define CBRIDGE_CALLBACK_REGISTRATION_HPP

#include <cbridge/callback/detail/trampoline.hpp>
#include <cbridge/config.hpp>
#include <cbridge/core/result.hpp>

#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

namespace cbridge {
inline namespace v0 {

namespace detail {

template<class Unreg, class Token>
struct is_unregister : std::is_nothrow_invocable_r<bool, Unreg&, Token&> {};
template<class Unreg>
struct is_unregister<Unreg, void> : std::is_nothrow_invocable_r<bool, Unreg&> {};

template<class Sig, std::size_t Ud, class F, class Fail, class Token, class Unreg>
struct registration_state {
    using stored_token = std::conditional_t<std::is_void_v<Token>, std::monostate, Token>;

    registration_state(F f, Fail fail, Unreg u)
        : core(std::move(f), std::move(fail)), unreg(std::move(u)) {}

    bool unregister() noexcept {
        if constexpr (std::is_void_v<Token>)
            return std::invoke(unreg);
        else
            return std::invoke(unreg, *token);
    }

    callback_core<Sig, Ud, F, Fail, true> core;
    Unreg unreg;
    std::optional<stored_token> token;
};

}  // namespace detail

// Create with register_callback. Movable; the callable stays at one heap address.
//
// The author must ensure that a true result from `unreg` means no call is running and none
// will start. A registration must not be destroyed or closed from inside its own callback.
// In a single-slot API, close the old registration before creating the new one.
template<class Sig, std::size_t Ud, class F, class Fail, class Token, class Unreg>
class [[nodiscard]] registration {
    using state = detail::registration_state<Sig, Ud, F, Fail, Token, Unreg>;

public:
    using token_type = Token;

    registration(registration&&) noexcept = default;
    // Unregisters the current callback first.
    registration& operator=(registration&& other) noexcept {
        if (this != &other) {
            close();
            state_ = std::move(other.state_);
            failure_ = std::exchange(other.failure_, nullptr);
        }
        return *this;
    }
    ~registration() { close(); }

    explicit operator bool() const noexcept { return state_ != nullptr; }

    // Unregisters, then destroys the callable. Returns what `unreg` returned; on false the
    // callable is deliberately leaked, because C may still call it. The object is empty
    // afterwards either way. Returns true if it already was.
    bool close() noexcept {
        if (!state_) return true;
        const bool quiescent = state_->unregister();
        if (std::exception_ptr e = state_->core.slot.take()) failure_ = std::move(e);
        if (quiescent)
            state_.reset();
        else
            static_cast<void>(state_.release());
        return quiescent;
    }

    // Returns and clears the first exception the callable threw since the last call, or
    // null. Still available after close().
    [[nodiscard]] std::exception_ptr take_failure() noexcept {
        if (state_) {
            if (std::exception_ptr e = state_->core.slot.take()) return e;
        }
        return std::exchange(failure_, nullptr);
    }

    // What `reg` returned. Precondition: not empty.
    template<class T = Token, std::enable_if_t<!std::is_void_v<T>, int> = 0>
    [[nodiscard]] const T& token() const noexcept {
        CBRIDGE_ASSERT(state_ && "registration: token() on an empty registration");
        return *state_->token;
    }

private:
    template<class S, std::size_t U, class F2, class Fail2, class Reg, class Unreg2>
    friend auto register_callback(F2 f, Fail2 fail, Reg reg, Unreg2 unreg);

    explicit registration(std::unique_ptr<state> s) noexcept : state_(std::move(s)) {}

    std::unique_ptr<state> state_;
    std::exception_ptr failure_;
};

// Allocates one object, before `reg` runs.
//   reg(Sig*, void*) -> result<Token, E>   an error means C did not keep the callback
//   unreg(Token&) -> bool, noexcept        or unreg() if Token is void
// Returns result<registration<...>, E>.
template<class Sig, std::size_t Ud, class F, class Fail, class Reg, class Unreg>
[[nodiscard]] auto register_callback(F f, Fail fail, Reg reg, Unreg unreg) {
    static_assert(std::is_invocable_v<Reg&, Sig*, void*>,
                  "register_callback: reg must accept (Sig*, void*)");
    using reg_result = std::decay_t<std::invoke_result_t<Reg&, Sig*, void*>>;
    static_assert(detail::is_result<reg_result>::value,
                  "register_callback: reg must return a cbridge::result<Token, E>");
    using token = typename reg_result::value_type;
    using error = typename reg_result::error_type;
    static_assert(std::is_void_v<token> || std::is_nothrow_move_constructible_v<token>,
                  "register_callback: the token must be nothrow move constructible");
    static_assert(detail::is_unregister<Unreg, token>::value,
                  "register_callback: unreg must be noexcept, accept the token and return bool");
    using handle = registration<Sig, Ud, F, Fail, token, Unreg>;
    using state = typename handle::state;
    using core = decltype(state::core);

    auto box = std::make_unique<state>(std::move(f), std::move(fail), std::move(unreg));
    Sig* function =
        &detail::signature<Sig>::template entry<detail::persistent_handler<core>, Ud>;
    reg_result registered = std::invoke(reg, function, box->core.context());
    if (!registered)
        return result<handle, error>(failure<error>{std::move(registered).error()});
    // Nothing below can throw, so deregistration is armed from here on.
    if constexpr (std::is_void_v<token>)
        box->token.emplace();
    else
        box->token.emplace(std::move(registered).value());
    return result<handle, error>(handle(std::move(box)));
}

}  // namespace v0
}  // namespace cbridge

#endif
