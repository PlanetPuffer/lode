# One libFuzzer target per parser. Built only with LODE_BUILD_FUZZ, which the
# top-level CMakeLists restricts to clang. Combine with LODE_ASAN=ON so that an
# out-of-bounds read or undefined behaviour is a crash the fuzzer reports.
#
#   build/tests/fuzz/lode_fuzz_value_decoder -max_total_time=60 \
#       new-units/ tests/fuzz/corpus/value_decoder

foreach(target bit_reader timestamp_decoder value_decoder)
    add_executable(lode_fuzz_${target} fuzz_${target}.cpp)
    target_include_directories(lode_fuzz_${target} PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_link_libraries(lode_fuzz_${target} PRIVATE lode::lode lode_warnings)
    target_compile_options(lode_fuzz_${target} PRIVATE -fsanitize=fuzzer)
    target_link_options(lode_fuzz_${target} PRIVATE -fsanitize=fuzzer)
endforeach()
