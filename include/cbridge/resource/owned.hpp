// owned<T, Fn>: std::unique_ptr with a stateless deleter calling Fn.
//
//   inline void close_file(std::FILE* f) noexcept { std::fclose(f); }
//   using file_ptr = cbridge::owned<std::FILE, close_file>;
#ifndef CBRIDGE_RESOURCE_OWNED_HPP
#define CBRIDGE_RESOURCE_OWNED_HPP

#include <cbridge/config.hpp>

#include <memory>
#include <type_traits>

namespace cbridge {
inline namespace v0 {

// Any result of Fn is discarded. T may be incomplete.
template<auto Fn>
struct deleter {
    template<class T>
    void operator()(T* p) const noexcept {
        static_assert(std::is_nothrow_invocable_v<decltype(Fn), T*>,
                      "deleter<Fn>: Fn must be a noexcept function accepting T*; "
                      "wrap the C release function in a noexcept function of your own");
        static_cast<void>(Fn(p));
    }
};

template<class T, auto Fn>
using owned = std::unique_ptr<T, deleter<Fn>>;

}  // namespace v0
}  // namespace cbridge

#endif
