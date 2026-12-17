cmake_minimum_required(VERSION 3.24)

project(lode
    VERSION 0.1.0
    DESCRIPTION "An embedded time-series storage engine for industrial telemetry"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(LODE_BUILD_TESTS "Build the test suite"            ON)
option(LODE_ASAN        "Enable AddressSanitizer + UBSan" OFF)
option(LODE_TSAN        "Enable ThreadSanitizer"          OFF)
option(LODE_BUILD_FUZZ  "Build libFuzzer targets (clang)" OFF)
option(LODE_BUILD_BENCH "Build the codec microbenchmark"  OFF)

# --- warnings -----------------------------------------------------------------
# -Wconversion is deliberately on. This project is bit manipulation end to end,
# and an implicit narrowing inside shift arithmetic is exactly the defect class
# that produces silently corrupt encoded output rather than a crash.
add_library(lode_warnings INTERFACE)
target_compile_options(lode_warnings INTERFACE
    -Wall -Wextra -Wpedantic -Werror
    -Wconversion -Wsign-conversion
    -Wshadow -Wold-style-cast -Wcast-align
    -Wnon-virtual-dtor -Woverloaded-virtual
    -Wdouble-promotion -Wunused)

# --- sanitizers ---------------------------------------------------------------
add_library(lode_sanitizers INTERFACE)
if(LODE_ASAN AND LODE_TSAN)
    message(FATAL_ERROR "LODE_ASAN and LODE_TSAN are mutually exclusive")
endif()
if(LODE_ASAN)
    target_compile_options(lode_sanitizers INTERFACE
        -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    target_link_options(lode_sanitizers INTERFACE -fsanitize=address,undefined)
endif()
if(LODE_TSAN)
    target_compile_options(lode_sanitizers INTERFACE -fsanitize=thread -fno-omit-frame-pointer)
    target_link_options(lode_sanitizers INTERFACE -fsanitize=thread)
endif()

# --- fuzzing ------------------------------------------------------------------
# libFuzzer ships with clang only (and not with Apple clang: use Homebrew LLVM on
# macOS). The library is instrumented for coverage feedback; each fuzz target
# links the libFuzzer driver itself.
if(LODE_BUILD_FUZZ)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "LODE_BUILD_FUZZ requires clang")
    endif()
    target_compile_options(lode_sanitizers INTERFACE -fsanitize=fuzzer-no-link)
endif()

# --- library ------------------------------------------------------------------
add_library(lode
    src/bitio/bit_reader.cpp
    src/bitio/bit_writer.cpp
    src/codec/timestamp_codec.cpp
    src/codec/value_codec.cpp
    src/version.cpp)

add_library(lode::lode ALIAS lode)

target_include_directories(lode
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(lode PRIVATE lode_warnings PUBLIC lode_sanitizers)

# --- tests --------------------------------------------------------------------
if(LODE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(LODE_BUILD_FUZZ)
    add_subdirectory(tests/fuzz)
endif()

if(LODE_BUILD_BENCH)
    add_subdirectory(bench)
endif()
