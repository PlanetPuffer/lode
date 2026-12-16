include(FetchContent)

FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.15.2
    GIT_SHALLOW    TRUE)

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(lode_tests
    unit/test_status.cpp
    unit/test_version.cpp)

target_link_libraries(lode_tests
    PRIVATE lode::lode lode_warnings GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(lode_tests)
