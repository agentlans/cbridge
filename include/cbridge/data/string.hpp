// zstring_view and make_zstring: NUL-terminated strings for C.
// No encoding is assumed or converted; wrappers state what they expect.
#ifndef CBRIDGE_DATA_STRING_HPP
#define CBRIDGE_DATA_STRING_HPP

#include <cbridge/config.hpp>
#include <cbridge/core/result.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace cbridge {
inline namespace v0 {

enum class string_error {
    embedded_nul,        // the text contains a NUL, which C would read as its end
    too_many_arguments,  // argv only: the count does not fit in int
};

// Borrowed and non-null. A std::string with embedded NULs converts, but C sees only the
// part before the first one; use make_zstring where that matters.
class zstring_view {
public:
    constexpr zstring_view(const char* s) noexcept : s_(s) {
        CBRIDGE_ASSERT(s != nullptr && "zstring_view: null pointer; use from_nullable");
    }
    zstring_view(const std::string& s) noexcept : s_(s.c_str()) {}
    zstring_view(std::string_view) = delete;  // may be unterminated; use make_zstring
    zstring_view(std::nullptr_t) = delete;

    [[nodiscard]] static constexpr std::optional<zstring_view> from_nullable(const char* s) noexcept {
        if (s == nullptr) return std::nullopt;
        return zstring_view(s);
    }

    [[nodiscard]] constexpr const char* c_str() const noexcept { return s_; }
    [[nodiscard]] constexpr std::string_view view() const noexcept { return s_; }  // O(n)

private:
    const char* s_;
};

// Allocates. Fails with embedded_nul instead of letting C truncate the text.
[[nodiscard]] inline result<std::string, string_error> make_zstring(std::string_view in) {
    if (in.find('\0') != std::string_view::npos) return failure<string_error>{string_error::embedded_nul};
    return std::string(in);
}

}  // namespace v0
}  // namespace cbridge

#endif
