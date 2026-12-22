// callback_ref: passes a callable to C for the duration of one C call. No allocation.
//
// The function pointer has C++ language linkage. Where that is not acceptable, write an
// extern "C" function and use guard().
#ifndef CBRIDGE_CALLBACK_CALLBACK_REF_HPP
#define CBRIDGE_CALLBACK_CALLBACK_REF_HPP

#include <cbridge/callback/detail/trampoline.hpp>
#include <cbridge/config.hpp>

#include <cstddef>
#include <exception>
#include <utility>

namespace cbridge {
inline namespace v0 {

// Sig: the C function type. Ud: index of its void* context parameter, which the callable
// does not receive. Holds a reference to F, which must outlive it.
template<class Sig, std::size_t Ud, class F, class Fail>
class callback_ref {
    using core = detail::callback_core<Sig, Ud, F&, Fail, true>;

public:
    callback_ref(F& f, Fail fail) : core_(f, std::move(fail)) {}
    callback_ref(const callback_ref&) = delete;
    callback_ref& operator=(const callback_ref&) = delete;

    [[nodiscard]] static constexpr Sig* function() noexcept {
        return &detail::signature<Sig>::template entry<detail::persistent_handler<core>, Ud>;
    }
    [[nodiscard]] void* context() noexcept { return core_.context(); }

    // Returns and clears the first exception the callable threw, or null.
    [[nodiscard]] std::exception_ptr take_failure() noexcept { return core_.slot.take(); }

    // Call after C returns and before interpreting its status.
    void rethrow_if_failed() {
#if CBRIDGE_HAS_EXCEPTIONS
        if (std::exception_ptr e = take_failure()) std::rethrow_exception(std::move(e));
#endif
    }

private:
    core core_;
};

// `fail` is noexcept, takes nothing or a std::exception_ptr, and returns the value C gets
// when f throws.
template<class Sig, std::size_t Ud, class F, class Fail>
[[nodiscard]] auto make_callback_ref(F& f, Fail fail) {
    return callback_ref<Sig, Ud, F, Fail>(f, std::move(fail));
}
template<class Sig, std::size_t Ud, class F, class Fail>
void make_callback_ref(const F&& f, Fail fail) = delete;  // would dangle

}  // namespace v0
}  // namespace cbridge

#endif
