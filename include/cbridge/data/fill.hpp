// fill: one bounded loop for C functions that write into a caller-sized buffer.
//
//   auto r = fill<std::string, int>([&](buffer_view<char> out) {
//       std::size_t len = out.size;
//       int rc = c_get(h, out.data, &len);
//       return probe<int>{rc == C_OK    ? probe_state::done
//                       : rc == C_SMALL ? probe_state::grow
//                                       : probe_state::failed, len, rc};
//   });
#ifndef CBRIDGE_DATA_FILL_HPP
#define CBRIDGE_DATA_FILL_HPP

#include <cbridge/config.hpp>
#include <cbridge/core/buffer_view.hpp>
#include <cbridge/core/result.hpp>

#include <cstddef>
#include <exception>
#include <functional>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

namespace cbridge {
inline namespace v0 {

enum class probe_state { done, grow, failed };

template<class S>
struct probe {
    probe_state state;
    std::size_t size;  // done: elements written; grow: elements required, or 0 if unknown
    S status;
};

struct fill_limits {
    std::size_t initial = 0;       // size of the first buffer, in elements
    std::size_t max = 1u << 24;    // largest buffer ever offered, in elements
    unsigned attempts = 8;         // most adapter calls; at least one is always made
};

enum class fill_failure {
    c_error,      // the adapter reported failed
    size_limit,   // more than fill_limits::max is needed
    retry_limit,  // still growing after fill_limits::attempts calls
    bad_size,     // the adapter claimed to have written more than the buffer holds
};

template<class S>
struct fill_error {
    fill_failure reason;
    S status;  // from the last adapter call
};

namespace detail {

template<class>
struct is_basic_string : std::false_type {};
template<class C, class T, class A>
struct is_basic_string<std::basic_string<C, T, A>> : std::true_type {};

// The next buffer size, or 0 if the limit rules out growing.
constexpr std::size_t next_fill_size(std::size_t current, std::size_t required,
                                     std::size_t max) noexcept {
    if (required > max || current >= max) return 0;
    if (required > current) return required;
    // Unknown, or a claimed requirement that was already met: grow geometrically.
    constexpr std::size_t first = 64;
    const std::size_t doubled = current > max / 2 ? max : current * 2;
    const std::size_t next = doubled < first ? first : doubled;
    return next < max ? next : max;
}

// Offers `buffer`, resized to n elements, to the adapter. Once it reports done with a
// valid size, the buffer holds exactly the elements written.
template<class Status, class Buffer, class Adapter>
probe<Status> probe_with(Buffer& buffer, std::size_t n, Adapter& adapter) {
    using element = typename Buffer::value_type;
    buffer.clear();  // spares copying stale contents when growing
    if (n == 0) return std::invoke(adapter, buffer_view<element>{nullptr, 0});

#if CBRIDGE_HAS_RESIZE_AND_OVERWRITE
    if constexpr (is_basic_string<Buffer>::value) {
        // The operation must not throw, so an exception is carried past the call.
        std::optional<probe<Status>> p;
#  if CBRIDGE_HAS_EXCEPTIONS
        std::exception_ptr thrown;
#  endif
        buffer.resize_and_overwrite(n, [&](element* data, std::size_t) noexcept -> std::size_t {
#  if CBRIDGE_HAS_EXCEPTIONS
            try {
                p.emplace(std::invoke(adapter, buffer_view<element>{data, n}));
            } catch (...) {
                thrown = std::current_exception();
                return 0;
            }
#  else
            p.emplace(std::invoke(adapter, buffer_view<element>{data, n}));
#  endif
            return p->state == probe_state::done && p->size <= n ? p->size : 0;
        });
#  if CBRIDGE_HAS_EXCEPTIONS
        if (thrown) std::rethrow_exception(std::move(thrown));
#  endif
        return *std::move(p);
    } else
#endif
    {
        buffer.resize(n);
        probe<Status> p = std::invoke(adapter, buffer_view<element>{buffer.data(), n});
        if (p.state == probe_state::done && p.size <= n) buffer.resize(p.size);
        return p;
    }
}

}  // namespace detail

// Allocates, and may call the adapter up to limits.attempts times.
//
// Buffer is a resizable contiguous container such as std::string or std::vector<T>.
// adapter(buffer_view<value_type>) returns probe<Status>. It must accept an empty view,
// whose data is null, and decides whether sizes count a terminator. Not for streaming APIs:
// each call must describe the whole value again.
template<class Buffer, class Status, class Adapter>
[[nodiscard]] result<Buffer, fill_error<Status>> fill(Adapter&& adapter, fill_limits limits = {}) {
    using element = typename Buffer::value_type;
    static_assert(std::is_trivially_copyable_v<element>,
                  "fill: the buffer's elements must be trivially copyable");
    static_assert(std::is_invocable_v<Adapter&, buffer_view<element>>,
                  "fill: adapter must accept buffer_view<typename Buffer::value_type>");
    static_assert(std::is_same_v<std::invoke_result_t<Adapter&, buffer_view<element>>, probe<Status>>,
                  "fill: adapter must return probe<Status>");
    using error = fill_error<Status>;

    Buffer buffer;
    std::size_t size = limits.initial < limits.max ? limits.initial : limits.max;
    for (unsigned attempt = 1;; ++attempt) {
        probe<Status> p = detail::probe_with<Status>(buffer, size, adapter);
        switch (p.state) {
        case probe_state::done:
            if (p.size > size)
                return failure<error>{error{fill_failure::bad_size, std::move(p.status)}};
            return {std::move(buffer)};
        case probe_state::grow:
            break;
        case probe_state::failed:
        default:
            return failure<error>{error{fill_failure::c_error, std::move(p.status)}};
        }
        const std::size_t next = detail::next_fill_size(size, p.size, limits.max);
        if (next == 0) return failure<error>{error{fill_failure::size_limit, std::move(p.status)}};
        if (attempt >= limits.attempts)
            return failure<error>{error{fill_failure::retry_limit, std::move(p.status)}};
        size = next;
    }
}

}  // namespace v0
}  // namespace cbridge

#endif
