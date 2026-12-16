include(FetchContent)

set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
# Its own -Werror would fail our build on warnings in code we do not own.
set(BENCHMARK_ENABLE_WERROR OFF CACHE BOOL "" FORCE)

FetchContent_Declare(googlebenchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG        v1.9.1
    GIT_SHALLOW    TRUE)

FetchContent_MakeAvailable(googlebenchmark)

# Treat its headers as system headers, so our -Wconversion and friends judge
# only our code. (FetchContent's SYSTEM option needs CMake 3.25; the floor is 3.24.)
get_target_property(benchmark_includes benchmark INTERFACE_INCLUDE_DIRECTORIES)
set_target_properties(benchmark PROPERTIES
    INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${benchmark_includes}")

add_executable(lode_bench_codec bench_codec.cpp)

# Codecs are internal: the benchmark reaches them through src/, like the tests.
target_include_directories(lode_bench_codec PRIVATE ${PROJECT_SOURCE_DIR}/src)

target_link_libraries(lode_bench_codec
    PRIVATE lode::lode lode_warnings benchmark::benchmark)
