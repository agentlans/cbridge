// pinned<T, End>: caller-allocated C state that must stay at one address.
#ifndef CBRIDGE_RESOURCE_PINNED_HPP
#define CBRIDGE_RESOURCE_PINNED_HPP

#include <cbridge/config.hpp>

#include <functional>
#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

template<class T, auto End>
class pinned {
    static_assert(std::is_nothrow_invocable_v<decltype(End), T*>,
                  "pinned<T, End>: End must be a noexcept function accepting T*");

public:
    pinned() = default;  // value-initializes the state
    pinned(const pinned&) = delete;
    pinned& operator=(const pinned&) = delete;
    ~pinned() {
        if (engaged_) static_cast<void>(End(&state_));
    }

    // Runs call(T*) and returns its status. The object becomes engaged, so End will run,
    // only if ok(status) is true. If not, the state is left as C wrote it, for diagnosis.
    // Fields set through get() beforehand are preserved. Precondition: not engaged.
    template<class Call, class Ok>
    [[nodiscard]] auto init(Call&& call, Ok&& ok) {
        using status = std::invoke_result_t<Call, T*>;
        static_assert(!std::is_void_v<status>, "pinned::init: use init(call) for a void function");
        static_assert(std::is_nothrow_invocable_r_v<bool, Ok, const std::decay_t<status>&>,
                      "pinned::init: ok must be noexcept and return bool");
        CBRIDGE_ASSERT(!engaged_ && "pinned: init() on an engaged object");
        std::decay_t<status> s = std::invoke(std::forward<Call>(call), &state_);
        engaged_ = std::invoke(std::forward<Ok>(ok), std::as_const(s));
        return s;
    }

    // For C initializers that return void and cannot fail.
    template<class Call>
    void init(Call&& call) {
        static_assert(std::is_void_v<std::invoke_result_t<Call, T*>>,
                      "pinned::init: a status is returned; pass a predicate that interprets it");
        CBRIDGE_ASSERT(!engaged_ && "pinned: init() on an engaged object");
        std::invoke(std::forward<Call>(call), &state_);
        engaged_ = true;
    }

    // Runs End now. init() may be called again afterwards. Precondition: engaged.
    void end() noexcept {
        CBRIDGE_ASSERT(engaged_ && "pinned: end() on a disengaged object");
        engaged_ = false;
        static_cast<void>(End(&state_));
    }

    // Gives up the duty to run End, for C functions that finish the state themselves.
    [[nodiscard]] T* release() noexcept {
        engaged_ = false;
        return &state_;
    }

    [[nodiscard]] T* get() noexcept { return &state_; }
    [[nodiscard]] const T* get() const noexcept { return &state_; }
    T* operator->() noexcept { return &state_; }
    const T* operator->() const noexcept { return &state_; }
    explicit operator bool() const noexcept { return engaged_; }

private:
    T state_{};
    bool engaged_ = false;
};

}  // namespace v0
}  // namespace cbridge

#endif
