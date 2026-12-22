// CBridge: configuration, feature detection, version.
//
// Configuration switches. Define them identically in every translation unit of a program:
//   CBRIDGE_ASSERT(cond)   precondition check; defaults to assert()
//   CBRIDGE_STDCALL        see ext/calling_convention.hpp
//
// Translation units linked together must also agree on whether exceptions are enabled,
// because the trampolines are inline functions whose bodies depend on it.
#ifndef CBRIDGE_CONFIG_HPP
#define CBRIDGE_CONFIG_HPP

#if defined(_MSVC_LANG)
#  define CBRIDGE_CPLUSPLUS _MSVC_LANG
#else
#  define CBRIDGE_CPLUSPLUS __cplusplus
#endif

#if CBRIDGE_CPLUSPLUS < 201703L
#  error "CBridge requires C++17 or later"
#endif

#if defined(__has_include)
#  if __has_include(<version>)
#    include <version>
#  endif
#endif

#include <type_traits>

#define CBRIDGE_VERSION_MAJOR 0
#define CBRIDGE_VERSION_MINOR 1
#define CBRIDGE_VERSION_PATCH 0

#ifndef CBRIDGE_ASSERT
#  include <cassert>
#  define CBRIDGE_ASSERT(cond) assert(cond)
#endif

#if defined(__cpp_exceptions) || defined(__EXCEPTIONS) || defined(_CPPUNWIND)
#  define CBRIDGE_HAS_EXCEPTIONS 1
#else
#  define CBRIDGE_HAS_EXCEPTIONS 0
#endif

#if defined(__cpp_concepts) && __cpp_concepts >= 201907L
#  define CBRIDGE_HAS_CONCEPTS 1
#else
#  define CBRIDGE_HAS_CONCEPTS 0
#endif

#if defined(__cpp_lib_span)
#  define CBRIDGE_HAS_SPAN 1
#else
#  define CBRIDGE_HAS_SPAN 0
#endif

#if defined(__cpp_lib_expected)
#  define CBRIDGE_HAS_EXPECTED 1
#else
#  define CBRIDGE_HAS_EXPECTED 0
#endif

#if defined(__cpp_lib_string_resize_and_overwrite)
#  define CBRIDGE_HAS_RESIZE_AND_OVERWRITE 1
#else
#  define CBRIDGE_HAS_RESIZE_AND_OVERWRITE 0
#endif

// Internal: a template-head constraint in C++20, plain `class` in C++17, where the
// same requirement is reported by static_assert.
#if CBRIDGE_HAS_CONCEPTS
#  define CBRIDGE_DETAIL_CONSTRAINED(concept_name) concept_name
#else
#  define CBRIDGE_DETAIL_CONSTRAINED(concept_name) class
#endif

// Internal: keeps failure paths out of line.
#if defined(__GNUC__) || defined(__clang__)
#  define CBRIDGE_DETAIL_COLD __attribute__((cold, noinline))
#elif defined(_MSC_VER)
#  define CBRIDGE_DETAIL_COLD __declspec(noinline)
#else
#  define CBRIDGE_DETAIL_COLD
#endif

namespace cbridge {
inline namespace v0 {

struct version_info {
    int major_number;
    int minor_number;
    int patch_number;
};
inline constexpr version_info version{CBRIDGE_VERSION_MAJOR, CBRIDGE_VERSION_MINOR,
                                      CBRIDGE_VERSION_PATCH};

namespace detail {
template<class T>
using remove_cvref_t = std::remove_cv_t<std::remove_reference_t<T>>;
template<class>
inline constexpr bool always_false = false;
}  // namespace detail

}  // namespace v0
}  // namespace cbridge

#endif
