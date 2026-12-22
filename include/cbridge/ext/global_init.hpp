// global_init<Traits>: shared, reference-counted, process-wide initialization.
//
// Traits: status_type, and noexcept static functions
//   init() -> status_type, ok(status_type) -> bool, shutdown()
//
// The count is per program image: a shared library and the executable each have their own
// if both instantiate this template and the symbol is not shared between them.
#ifndef CBRIDGE_EXT_GLOBAL_INIT_HPP
#define CBRIDGE_EXT_GLOBAL_INIT_HPP

#include <cbridge/config.hpp>
#include <cbridge/core/result.hpp>

#include <cstddef>
#include <mutex>
#include <utility>

namespace cbridge {
inline namespace v0 {

template<class Traits>
class [[nodiscard]] global_init {
    static_assert(noexcept(Traits::init()) && noexcept(Traits::shutdown()) &&
                      noexcept(Traits::ok(std::declval<typename Traits::status_type>())),
                  "global_init: Traits functions must be noexcept");

public:
    using status_type = typename Traits::status_type;

    // Runs Traits::init if there is no other live instance. A failure counts nothing, so a
    // later acquire tries again.
    [[nodiscard]] static result<global_init, status_type> acquire() {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (count_ == 0) {
            status_type s = Traits::init();
            if (!Traits::ok(s)) return failure<status_type>{std::move(s)};
        }
        ++count_;
        return global_init(true);
    }

    global_init(global_init&& other) noexcept : held_(std::exchange(other.held_, false)) {}
    global_init& operator=(global_init&& other) noexcept {
        global_init taken(std::move(other));
        std::swap(held_, taken.held_);
        return *this;
    }
    // Runs Traits::shutdown when the last live instance goes away.
    ~global_init() {
        if (!held_) return;
        const std::lock_guard<std::mutex> lock(mutex_);
        if (--count_ == 0) Traits::shutdown();
    }

    explicit operator bool() const noexcept { return held_; }

private:
    explicit global_init(bool held) noexcept : held_(held) {}

    static inline std::mutex mutex_;
    static inline std::size_t count_ = 0;
    bool held_;
};

}  // namespace v0
}  // namespace cbridge

#endif
