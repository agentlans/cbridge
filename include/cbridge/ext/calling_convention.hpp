// stdcall_entry<Fn>: a __stdcall function that forwards to Fn.
//
//   auto cb = make_callback_ref<BOOL(HWND, void*), 1>(visit, stop);
//   EnumThings(cbridge::stdcall_entry<decltype(cb)::function()>::call, cb.context());
//
// Only 32-bit x86 distinguishes __stdcall; elsewhere this is a plain forwarder. Define
// CBRIDGE_STDCALL before inclusion to select another convention, spelled as it appears
// between a return type and a function name.
#ifndef CBRIDGE_EXT_CALLING_CONVENTION_HPP
#define CBRIDGE_EXT_CALLING_CONVENTION_HPP

#include <cbridge/config.hpp>

#ifndef CBRIDGE_STDCALL
#  if defined(_WIN32)
#    define CBRIDGE_STDCALL __stdcall
#  elif defined(__i386__) && (defined(__GNUC__) || defined(__clang__))
#    define CBRIDGE_STDCALL __attribute__((stdcall))
#  else
#    define CBRIDGE_STDCALL
#  endif
#endif

namespace cbridge {
inline namespace v0 {

namespace detail {
template<auto Fn, class Type>
struct stdcall_entry_impl;
template<auto Fn, class R, class... A>
struct stdcall_entry_impl<Fn, R (*)(A...)> {
    static R CBRIDGE_STDCALL call(A... a) noexcept { return Fn(static_cast<A&&>(a)...); }
};
template<auto Fn, class R, class... A>
struct stdcall_entry_impl<Fn, R (*)(A...) noexcept> : stdcall_entry_impl<Fn, R (*)(A...)> {};
}  // namespace detail

// Fn must not let exceptions escape; the functions of CBridge callback types do not.
template<auto Fn>
struct stdcall_entry : detail::stdcall_entry_impl<Fn, decltype(Fn)> {};

}  // namespace v0
}  // namespace cbridge

#endif
