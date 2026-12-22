cmake_minimum_required(VERSION 3.16)

# config.hpp is the only place the version is written.
file(READ include/cbridge/config.hpp config)
foreach(part MAJOR MINOR PATCH)
  if(NOT config MATCHES "#define CBRIDGE_VERSION_${part} ([0-9]+)")
    message(FATAL_ERROR "CBRIDGE_VERSION_${part} not found in config.hpp")
  endif()
  set(version_${part} ${CMAKE_MATCH_1})
endforeach()
project(CBridge VERSION ${version_MAJOR}.${version_MINOR}.${version_PATCH} LANGUAGES CXX)
include(GNUInstallDirs)

add_library(cbridge INTERFACE)
add_library(cbridge::cbridge ALIAS cbridge)
target_compile_features(cbridge INTERFACE cxx_std_17)
target_include_directories(cbridge INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(CBRIDGE_TOP_LEVEL ON)
else()
  set(CBRIDGE_TOP_LEVEL OFF)
endif()
option(CBRIDGE_BUILD_TESTS "Build the tests and the example" ${CBRIDGE_TOP_LEVEL})
option(CBRIDGE_BUILD_BENCH "Build the benchmark" OFF)
option(CBRIDGE_BUILD_FUZZER "Build the libFuzzer target (Clang only)" OFF)
option(CBRIDGE_TEST_EXCEPTIONS "Build the tests with exceptions enabled" ON)
set(CBRIDGE_SANITIZE "" CACHE STRING "Sanitizers for the tests, e.g. address,undefined")

if(CBRIDGE_BUILD_TESTS OR CBRIDGE_BUILD_BENCH OR CBRIDGE_BUILD_FUZZER)
  enable_language(C)  # the C libraries under test; users of the headers do not need it
  if(NOT CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 17)
  endif()
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
endif()
if(CBRIDGE_BUILD_TESTS OR CBRIDGE_BUILD_FUZZER)
  enable_testing()
  add_subdirectory(tests)
endif()
if(CBRIDGE_BUILD_BENCH)
  add_executable(cbridge_bench bench/bench.cpp bench/bench_c.c)
  target_link_libraries(cbridge_bench PRIVATE cbridge)
  string(TOUPPER "${CMAKE_BUILD_TYPE}" build_type)
  target_compile_definitions(cbridge_bench PRIVATE
    "BENCH_FLAGS=\"${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${build_type}} C++${CMAKE_CXX_STANDARD}\"")
endif()

include(CMakePackageConfigHelpers)
install(DIRECTORY include/cbridge DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS cbridge EXPORT cbridge-targets)
install(EXPORT cbridge-targets NAMESPACE cbridge::
  DESTINATION ${CMAKE_INSTALL_DATADIR}/cmake/cbridge)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/cbridge-config-version.cmake
  COMPATIBILITY SameMinorVersion ARCH_INDEPENDENT)
install(FILES cmake/cbridge-config.cmake ${CMAKE_CURRENT_BINARY_DIR}/cbridge-config-version.cmake
  DESTINATION ${CMAKE_INSTALL_DATADIR}/cmake/cbridge)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/cbridge)
