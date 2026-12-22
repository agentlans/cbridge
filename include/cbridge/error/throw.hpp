// value_or_throw: the opt-in exception adapter.
// Do not use it in destructors or in functions called from C.
#ifndef CBRIDGE_ERROR_THROW_HPP
#define CBRIDGE_ERROR_THROW_HPP

#include <cbridge/config.hpp>
#include <cbridge/core/result.hpp>
#include <cbridge/error/error.hpp>

#if !CBRIDGE_HAS_EXCEPTIONS
#  error "cbridge/error/throw.hpp requires exceptions"
#endif

#include <functional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

namespace detail {
template<class E>
std::string describe(const E&) {
    return "cbridge: C operation failed";
}
template<class Code>
std::string describe(const error<Code>& e) {
    std::string text = e.operation ? e.operation : "C operation";
    text += " failed";
    if (!e.message.empty()) text += ": " + e.message;
    if constexpr (std::is_arithmetic_v<Code>) text += " (code " + std::to_string(e.code) + ")";
    return text;
}
}  // namespace detail

// Thrown for every error type except std::error_code, which becomes std::system_error.
template<class E>
class result_error : public std::runtime_error {
public:
    explicit result_error(E error)
        : std::runtime_error(detail::describe(error)), error_(std::move(error)) {}
    const E& error() const noexcept { return error_; }

private:
    E error_;
};

// Returns the value, or throws make_exception(error).
template<class T, class E, class MakeException>
T value_or_throw(result<T, E> r, MakeException&& make_exception) {
    if (!r) throw std::invoke(std::forward<MakeException>(make_exception), std::move(r).error());
    if constexpr (!std::is_void_v<T>) return std::move(r).value();
}

template<class T, class E>
T value_or_throw(result<T, E> r) {
    return cbridge::value_or_throw(std::move(r), [](E&& e) {
        if constexpr (std::is_same_v<E, std::error_code>)
            return std::system_error(e);
        else
            return result_error<E>(std::move(e));
    });
}

}  // namespace v0
}  // namespace cbridge

#endif
