// The headers must tolerate the min and max macros that <windows.h> defines. The standard
// headers come first: they are not required to tolerate them.
#include <atomic>
#include <cassert>
#include <cerrno>
#include <cstddef>
#include <exception>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>
#if defined(__has_include)
#  if __has_include(<version>)
#    include <version>
#  endif
#endif
#if defined(__cpp_lib_span)
#  include <span>
#endif
#if defined(__cpp_lib_expected)
#  include <expected>
#endif

#undef min
#undef max
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#include "odr.inc"

// Instantiates the templates that need numeric limits.
int macros_unit();
int macros_unit() {
    const auto n = cbridge::checked_cast<int>(1L);
    const auto args = cbridge::argv::make({"a"});
    return n && args ? 0 : 1;
}
