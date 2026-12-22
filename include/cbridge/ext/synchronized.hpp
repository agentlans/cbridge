// synchronized<T, Mutex>: a value reachable only while its mutex is held.
#ifndef CBRIDGE_EXT_SYNCHRONIZED_HPP
#define CBRIDGE_EXT_SYNCHRONIZED_HPP

#include <cbridge/config.hpp>

#include <functional>
#include <mutex>
#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

// Does not protect code that uses the raw handle directly, nor a pointer or reference that
// f smuggles out.
template<class T, class Mutex = std::mutex>
class synchronized {
public:
    synchronized() = default;
    explicit synchronized(T value) : value_(std::move(value)) {}
    synchronized(const synchronized&) = delete;
    synchronized& operator=(const synchronized&) = delete;

    // Runs f(value) under the lock and returns its result by value.
    template<class F>
    auto with(F&& f) -> std::decay_t<std::invoke_result_t<F, T&>> {
        const std::lock_guard<Mutex> lock(mutex_);
        return std::invoke(std::forward<F>(f), value_);
    }
    template<class F>
    auto with(F&& f) const -> std::decay_t<std::invoke_result_t<F, const T&>> {
        const std::lock_guard<Mutex> lock(mutex_);
        return std::invoke(std::forward<F>(f), value_);
    }

private:
    mutable Mutex mutex_;
    T value_{};
};

}  // namespace v0
}  // namespace cbridge

#endif
