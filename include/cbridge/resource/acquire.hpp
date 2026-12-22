// acquire<Owner>(call): adopts a C output handle whatever the status says.
#ifndef CBRIDGE_RESOURCE_ACQUIRE_HPP
#define CBRIDGE_RESOURCE_ACQUIRE_HPP

#include <cbridge/config.hpp>
#include <cbridge/resource/ref_ptr.hpp>
#include <cbridge/resource/unique_resource.hpp>

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

// Specialize for other owners. Members:
//   handle_type                                    what C writes
//   static handle_type empty() noexcept            initial value of the output
//   static Owner adopt(handle_type) noexcept       takes ownership; empty() gives an empty owner
template<class Owner>
struct owner_traits;

template<class T, class D>
struct owner_traits<std::unique_ptr<T, D>> {
    using handle_type = typename std::unique_ptr<T, D>::pointer;
    static handle_type empty() noexcept { return handle_type{}; }
    static std::unique_ptr<T, D> adopt(handle_type h) noexcept {
        static_assert(std::is_nothrow_default_constructible_v<D>,
                      "acquire: the deleter must be nothrow default constructible");
        return std::unique_ptr<T, D>(h);
    }
};

template<class Traits>
struct owner_traits<unique_resource<Traits>> {
    using handle_type = typename Traits::handle_type;
    static handle_type empty() noexcept { return Traits::invalid(); }
    static unique_resource<Traits> adopt(handle_type h) noexcept {
        return unique_resource<Traits>(h);
    }
};

template<class T, class Policy>
struct owner_traits<ref_ptr<T, Policy>> {
    using handle_type = T*;
    static handle_type empty() noexcept { return nullptr; }
    static ref_ptr<T, Policy> adopt(handle_type h) noexcept {
        return ref_ptr<T, Policy>(cbridge::adopt, h);
    }
};

template<class Status, class Owner>
struct acquired {
    Status status;
    Owner handle;
};

// call(handle_type*) -> status. It must not throw after producing a handle, and a failed
// call must leave the output untouched or write a handle that needs releasing.
template<class Owner, class Call>
[[nodiscard]] auto acquire(Call&& call) {
    using traits = owner_traits<Owner>;
    using handle_type = typename traits::handle_type;
    static_assert(std::is_invocable_v<Call, handle_type*>,
                  "acquire: call must accept a pointer to the owner's handle type");
    using status = std::decay_t<std::invoke_result_t<Call, handle_type*>>;
    static_assert(!std::is_void_v<status>, "acquire: call must return the C status");
    static_assert(noexcept(traits::adopt(std::declval<handle_type>())),
                  "acquire: owner_traits::adopt must be noexcept");

    handle_type out = traits::empty();
    // Braced initialization is evaluated left to right, so nothing runs between the C call
    // and the adoption.
    return acquired<status, Owner>{std::invoke(std::forward<Call>(call), std::addressof(out)),
                                   traits::adopt(out)};
}

}  // namespace v0
}  // namespace cbridge

#endif
