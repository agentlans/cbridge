// Internal machinery shared by the callback components.
#ifndef CBRIDGE_CALLBACK_DETAIL_TRAMPOLINE_HPP
#define CBRIDGE_CALLBACK_DETAIL_TRAMPOLINE_HPP

#include <cbridge/callback/guard.hpp>
#include <cbridge/config.hpp>

#include <atomic>
#include <cstddef>
#include <exception>
#include <memory>
#include <tuple>
#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {
namespace detail {

// Holds the first exception. Any number of threads may store and take concurrently.
class failure_slot {
public:
    void store(std::exception_ptr e) noexcept {
        int expected = empty;
        if (state_.compare_exchange_strong(expected, busy, std::memory_order_acquire,
                                           std::memory_order_relaxed)) {
            error_ = std::move(e);
            state_.store(full, std::memory_order_release);
        }
    }
    // Empties the slot. Returns null if there is nothing to take.
    std::exception_ptr take() noexcept {
        // Usually nothing failed; a plain load then avoids a locked instruction.
        if (state_.load(std::memory_order_relaxed) != full) return nullptr;
        int expected = full;
        if (!state_.compare_exchange_strong(expected, busy, std::memory_order_acquire,
                                            std::memory_order_relaxed))
            return nullptr;
        std::exception_ptr e = std::exchange(error_, nullptr);
        state_.store(empty, std::memory_order_release);
        return e;
    }

private:
    enum : int { empty, busy, full };
    std::atomic<int> state_{empty};
    std::exception_ptr error_;
};

// Describes calling F with the arguments of a C signature minus the one at index Ud.
template<class R, class F, std::size_t Ud, class Args, class Seq>
struct dropped_call;
template<class R, class F, std::size_t Ud, class... A, std::size_t... I>
struct dropped_call<R, F, Ud, std::tuple<A...>, std::index_sequence<I...>> {
    static constexpr std::size_t source(std::size_t i) noexcept { return i < Ud ? i : i + 1; }
    template<std::size_t J>
    using arg = std::tuple_element_t<source(J), std::tuple<A...>>;

    static constexpr bool invocable = std::is_invocable_r_v<R, F&, arg<I>...>;
    static constexpr bool nothrow = std::is_nothrow_invocable_r_v<R, F&, arg<I>...>;

    static R call(F& f, [[maybe_unused]] std::tuple<A&&...>& args) noexcept(nothrow) {
        return detail::invoke_r<R>(f, std::forward<arg<I>>(std::get<source(I)>(args))...);
    }
};

template<class Sig>
struct signature {
    static_assert(always_false<Sig>,
                  "CBridge callback: Sig must be a non-variadic function type such as "
                  "int(void*, const char*)");
};
template<class R, class... A>
struct signature<R(A...)> {
    using result = R;
    using args = std::tuple<A...>;
    static constexpr std::size_t arity = sizeof...(A);

    // The function C calls. Handler::handle(void* context, std::tuple<A&&...>&) -> R.
    template<class Handler, std::size_t Ud>
    static R entry(A... a) noexcept {
        std::tuple<A&&...> packed(static_cast<A&&>(a)...);
        void* context = std::get<Ud>(packed);
        CBRIDGE_ASSERT(context != nullptr && "CBridge callback: C passed a null context");
        return Handler::handle(context, packed);
    }
};
template<class R, class... A>
struct signature<R(A...) noexcept> : signature<R(A...)> {};

template<class Args, std::size_t Ud, bool = (Ud < std::tuple_size_v<Args>)>
struct is_context_index : std::false_type {};
template<class Args, std::size_t Ud>
struct is_context_index<Args, Ud, true> : std::is_same<std::tuple_element_t<Ud, Args>, void*> {};

struct no_slot {
    std::exception_ptr take() noexcept { return nullptr; }
};

// The object behind the context pointer. F may be an lvalue reference.
template<class Sig, std::size_t Ud, class F, class Fail, bool Capture>
struct callback_core {
    using sig = signature<Sig>;
    using result = typename sig::result;
    using args = typename sig::args;
    static_assert(is_context_index<args, Ud>::value,
                  "CBridge callback: Ud must be the index of a void* parameter of Sig");
    using call = dropped_call<result, std::remove_reference_t<F>, Ud, args,
                              std::make_index_sequence<sig::arity - 1>>;
    static_assert(call::invocable,
                  "CBridge callback: the callable must accept Sig's parameters without the "
                  "void* one, and return something convertible to Sig's result");
    static_assert(is_fail_v<result, Fail>,
                  "CBridge callback: fail must be noexcept, take nothing or a "
                  "std::exception_ptr, and return Sig's result");

    template<class G>
    callback_core(G&& callable, Fail fallback) noexcept(
        std::is_nothrow_constructible_v<F, G> && std::is_nothrow_move_constructible_v<Fail>)
        : f(std::forward<G>(callable)), fail(std::move(fallback)) {}
    callback_core(const callback_core&) = delete;
    callback_core& operator=(const callback_core&) = delete;

    template<class Packed>
    result run(Packed& packed) noexcept {
        return cbridge::guard(
            [&]() noexcept(call::nothrow) -> result { return call::call(f, packed); },
            [this]([[maybe_unused]] std::exception_ptr e) noexcept -> result {
                if constexpr (Capture) slot.store(e);
                if constexpr (fail_takes_exception_v<result, Fail>)
                    return detail::invoke_r<result>(fail, std::move(e));
                else
                    return detail::invoke_r<result>(fail);
            });
    }

    void* context() noexcept { return this; }  // C hands back exactly this type

    F f;
    Fail fail;
    std::conditional_t<Capture, failure_slot, no_slot> slot;
};

// The context outlives the call.
template<class Core>
struct persistent_handler {
    template<class Packed>
    static typename Core::result handle(void* context, Packed& packed) noexcept {
        return static_cast<Core*>(context)->run(packed);
    }
};

// The context is deleted once the call is over.
template<class Core>
struct one_shot_handler {
    template<class Packed>
    static typename Core::result handle(void* context, Packed& packed) noexcept {
        const std::unique_ptr<Core> core(static_cast<Core*>(context));
        return core->run(packed);
    }
};

template<class T>
void destroy_context(void* context) noexcept {
    delete static_cast<T*>(context);
}

// A heap object whose address is handed to C; ownership ends at release().
template<class Core>
class context_box {
public:
    // The context to pass to C. Null after release().
    [[nodiscard]] void* context() const noexcept { return core_.get(); }
    // Call once C owns the context. Returns it.
    void* release() noexcept { return core_.release(); }
    explicit operator bool() const noexcept { return core_ != nullptr; }
    // Destroys a released context without invoking anything.
    [[nodiscard]] static constexpr auto destroy_function() noexcept -> void (*)(void*) {
        return &destroy_context<Core>;
    }

protected:
    explicit context_box(std::unique_ptr<Core> core) noexcept : core_(std::move(core)) {}
    std::unique_ptr<Core> core_;
};

}  // namespace detail
}  // namespace v0
}  // namespace cbridge

#endif
