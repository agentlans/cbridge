find_package(Threads REQUIRED)

add_library(cbridge_test_flags INTERFACE)
target_link_libraries(cbridge_test_flags INTERFACE cbridge Threads::Threads)
if(MSVC)
  target_compile_options(cbridge_test_flags INTERFACE /W4 /WX)
else()
  target_compile_options(cbridge_test_flags INTERFACE -Wall -Wextra -Wpedantic -Werror)
  if(NOT CBRIDGE_TEST_EXCEPTIONS)
    target_compile_options(cbridge_test_flags INTERFACE $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>)
  endif()
  if(CBRIDGE_SANITIZE)
    target_compile_options(cbridge_test_flags INTERFACE
      -fsanitize=${CBRIDGE_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer)
    target_link_options(cbridge_test_flags INTERFACE -fsanitize=${CBRIDGE_SANITIZE})
  endif()
endif()

if(CBRIDGE_BUILD_FUZZER)
  add_executable(fuzz_fill fuzz_fill.cpp)
  target_compile_options(fuzz_fill PRIVATE -fsanitize=fuzzer,address,undefined
    -fno-sanitize-recover=all)
  target_link_options(fuzz_fill PRIVATE -fsanitize=fuzzer,address,undefined)
  target_link_libraries(fuzz_fill PRIVATE cbridge)
  add_test(NAME fuzz_fill COMMAND fuzz_fill -max_total_time=20)
endif()
if(NOT CBRIDGE_BUILD_TESTS)
  return()
endif()

add_library(fake STATIC fake/fake.c)
target_link_libraries(fake PRIVATE cbridge_test_flags)
set_target_properties(fake PROPERTIES C_STANDARD 11)
add_library(harness OBJECT main.cpp alloc.cpp)
target_link_libraries(harness PRIVATE cbridge_test_flags)

function(cbridge_test name)
  add_executable(test_${name} test_${name}.cpp $<TARGET_OBJECTS:harness>)
  target_link_libraries(test_${name} PRIVATE cbridge_test_flags fake ${ARGN})
  add_test(NAME ${name} COMMAND test_${name})
endfunction()

cbridge_test(resource)
cbridge_test(outputs)
if(CBRIDGE_SANITIZE MATCHES "memory")
  # The rest calls into the standard library binary, which is not instrumented.
  return()
endif()
foreach(name core error data callback ext)
  cbridge_test(${name})
endforeach()

# Real libraries, where available.
if(UNIX)
  cbridge_test(posix)
endif()
find_package(SQLite3)
if(SQLite3_FOUND)
  cbridge_test(sqlite SQLite::SQLite3)
endif()
find_package(ZLIB)
if(ZLIB_FOUND)
  cbridge_test(zlib ZLIB::ZLIB)
endif()

# The example from the specification.
add_executable(example_kv ../examples/kv/main.cpp ../examples/kv/kv.c)
target_link_libraries(example_kv PRIVATE cbridge_test_flags)
add_test(NAME example_kv COMMAND example_kv)

# Preconditions.
add_executable(test_assert test_assert.cpp)
target_link_libraries(test_assert PRIVATE cbridge_test_flags)
foreach(i RANGE 12)
  add_test(NAME assert_${i} COMMAND ${CMAKE_COMMAND}
    -DPROGRAM=$<TARGET_FILE:test_assert> -DCASE=${i} -P ${PROJECT_SOURCE_DIR}/cmake/expect_assert.cmake)
endforeach()

# Every header compiles on its own, twice, and all of them link together.
file(GLOB_RECURSE headers RELATIVE ${PROJECT_SOURCE_DIR}/include CONFIGURE_DEPENDS
  ${PROJECT_SOURCE_DIR}/include/*.hpp)
set(units)
foreach(header ${headers})
  if(header MATCHES "error/throw" AND NOT CBRIDGE_TEST_EXCEPTIONS)
    continue()
  endif()
  string(REPLACE "/" "_" unit ${header})
  set(unit ${CMAKE_CURRENT_BINARY_DIR}/headers/${unit}.cpp)
  file(GENERATE OUTPUT ${unit} CONTENT "#include <${header}>\n#include <${header}>\n")
  list(APPEND units ${unit})
endforeach()
add_executable(test_odr odr_a.cpp odr_b.cpp macros.cpp ${units})
target_link_libraries(test_odr PRIVATE cbridge_test_flags)
add_test(NAME odr COMMAND test_odr)

# An installed copy is found by find_package and usable from a separate project.
if(PROJECT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  add_test(NAME package COMMAND ${CMAKE_COMMAND}
    -DBUILD=${PROJECT_BINARY_DIR} -DCONFIG=$<CONFIG> -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/package
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/package -DGENERATOR=${CMAKE_GENERATOR}
    -DVERSION=${PROJECT_VERSION} -DCXX=${CMAKE_CXX_COMPILER} "-DCXX_FLAGS=${CMAKE_CXX_FLAGS}"
    -P ${PROJECT_SOURCE_DIR}/cmake/package_test.cmake)
endif()

# Programs that must not compile.
if(NOT MSVC)
  set(compile ${CMAKE_CXX_COMPILER})
  separate_arguments(flags UNIX_COMMAND "${CMAKE_CXX_FLAGS}")
  list(APPEND compile ${flags} -std=c++${CMAKE_CXX_STANDARD} -fsyntax-only -Werror=unused-result
    -I${PROJECT_SOURCE_DIR}/include)
  set(patterns
    "baseline"
    "Fn must be a noexcept function"
    "constraints? not satisfied|unique_resource: Traits needs"
    "deleted"
    "deleted"
    "constraints? not satisfied|constraint failure|ref_ptr: Policy needs"
    "deleted"
    "deleted"
    "fail must be noexcept"
    "Ud must be the index of a void"
    "the callable must accept Sig's parameters"
    "deleted"
    "checked_cast: both types must be integers"
    "checked_cast: both types must be integers"
    "specialize cbridge::enable_flags"
    "E must be a scoped enum"
    "deleted"
    "does not fit in the size member"
    "T must be the promoted argument type"
    "T must be the promoted argument type"
    "E must be a nothrow move constructible"
    "constraints? not satisfied|no matching function|check: Policy needs"
    "adapter must return probe<Status>"
    "call must return the C status"
    "unreg must be noexcept"
    "deleted"
    "Sig must be a non-variadic function type"
    "nodiscard"
    "cannot convert|no viable conversion")
  set(i 0)
  foreach(pattern IN LISTS patterns)
    add_test(NAME compile_fail_${i} COMMAND ${CMAKE_COMMAND} -DCASE=${i} "-DPATTERN=${pattern}"
      "-DCOMMAND=${compile}" -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/compile_fail.cpp
      -P ${PROJECT_SOURCE_DIR}/cmake/compile_fail.cmake)
    math(EXPR i "${i} + 1")
  endforeach()
endif()
