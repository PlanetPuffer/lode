include(FetchContent)

FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.15.2
    GIT_SHALLOW    TRUE)

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(lode_tests
    property/test_bitio_roundtrip.cpp
    property/test_timestamp_roundtrip.cpp
    property/test_value_roundtrip.cpp
    unit/test_bitio.cpp
    unit/test_status.cpp
    unit/test_timestamp_codec.cpp
    unit/test_value_codec.cpp
    unit/test_version.cpp)

# Codecs and bit I/O are internal: tests reach them through src/, which is not installed.
target_include_directories(lode_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)

target_link_libraries(lode_tests
    PRIVATE lode::lode lode_warnings GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(lode_tests)
