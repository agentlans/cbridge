// error<Code>: a native status code plus an owned copy of its message.
#ifndef CBRIDGE_ERROR_ERROR_HPP
#define CBRIDGE_ERROR_ERROR_HPP

#include <cbridge/config.hpp>

#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

template<class Code>
struct error {
    Code code;
    const char* operation;  // null, or a string with static storage duration
    std::string message;
};

// Copies `message`, or leaves it empty if the copy cannot be allocated. With exceptions
// disabled the standard library ends the program on allocation failure instead.
template<class Code>
[[nodiscard]] error<Code> make_error(Code code, std::string_view message,
                                     const char* operation = nullptr) noexcept {
    static_assert(std::is_nothrow_move_constructible_v<Code>,
                  "make_error: the code must be nothrow move constructible");
    error<Code> e{std::move(code), operation, {}};
#if CBRIDGE_HAS_EXCEPTIONS
    try {
        e.message.assign(message.data(), message.size());
    } catch (...) {
        e.message.clear();
    }
#else
    e.message.assign(message.data(), message.size());
#endif
    return e;
}

// A null message is treated as empty.
template<class Code>
[[nodiscard]] error<Code> make_error(Code code, const char* message,
                                     const char* operation = nullptr) noexcept {
    return make_error(std::move(code), message ? std::string_view(message) : std::string_view(),
                      operation);
}

}  // namespace v0
}  // namespace cbridge

#endif
