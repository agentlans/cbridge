// argv: an owned argument list in the shape of main's argc and argv.
#ifndef CBRIDGE_DATA_ARGV_HPP
#define CBRIDGE_DATA_ARGV_HPP

#include <cbridge/config.hpp>
#include <cbridge/core/result.hpp>
#include <cbridge/data/string.hpp>

#include <cstddef>
#include <initializer_list>
#include <limits>
#include <string_view>
#include <utility>
#include <vector>

namespace cbridge {
inline namespace v0 {

// Owns copies of the strings and a null-terminated array of pointers to them. Moving an
// argv keeps those pointers valid. C may modify the strings and reorder the pointers.
class argv {
public:
    argv() noexcept = default;
    argv(argv&& other) noexcept
        : text_(std::exchange(other.text_, {})), pointers_(std::exchange(other.pointers_, {})) {}
    argv& operator=(argv&& other) noexcept {
        if (this != &other) {
            text_ = std::exchange(other.text_, {});
            pointers_ = std::exchange(other.pointers_, {});
        }
        return *this;
    }
    argv(const argv&) = delete;
    argv& operator=(const argv&) = delete;

    // Allocates. Args is a multi-pass range whose elements convert to std::string_view;
    // char pointers among them must not be null.
    template<class Args>
    [[nodiscard]] static result<argv, string_error> make(const Args& args) {
        std::size_t count = 0;
        std::size_t bytes = 0;
        for (const auto& arg : args) {
            const std::string_view s = to_view(arg);
            if (s.find('\0') != std::string_view::npos)
                return failure<string_error>{string_error::embedded_nul};
            ++count;
            bytes += s.size() + 1;
        }
        if (count > static_cast<std::size_t>((std::numeric_limits<int>::max)()))
            return failure<string_error>{string_error::too_many_arguments};

        argv out;
        out.text_.reserve(bytes);  // the pointers below rely on there being no reallocation
        out.pointers_.reserve(count + 1);
        for (const auto& arg : args) {
            const std::string_view s = to_view(arg);
            CBRIDGE_ASSERT(out.text_.capacity() - out.text_.size() > s.size() &&
                           "argv: the range changed between passes");
            out.pointers_.push_back(out.text_.data() + out.text_.size());
            out.text_.insert(out.text_.end(), s.begin(), s.end());
            out.text_.push_back('\0');
        }
        out.pointers_.push_back(nullptr);
        return {std::move(out)};
    }
    [[nodiscard]] static result<argv, string_error> make(std::initializer_list<std::string_view> args) {
        return make<std::initializer_list<std::string_view>>(args);
    }

    [[nodiscard]] int argc() const noexcept {
        return pointers_.empty() ? 0 : static_cast<int>(pointers_.size() - 1);
    }
    // Never null; the element at argc() is null.
    [[nodiscard]] char** data() noexcept { return pointers_.empty() ? &null_ : pointers_.data(); }
    [[nodiscard]] char* const* data() const noexcept {
        return pointers_.empty() ? &null_ : pointers_.data();
    }

private:
    static std::string_view to_view(std::string_view s) noexcept { return s; }
    static std::string_view to_view(const char* s) noexcept {
        CBRIDGE_ASSERT(s != nullptr && "argv: null argument");
        return s;
    }

    std::vector<char> text_;
    std::vector<char*> pointers_;
    char* null_ = nullptr;
};

}  // namespace v0
}  // namespace cbridge

#endif
