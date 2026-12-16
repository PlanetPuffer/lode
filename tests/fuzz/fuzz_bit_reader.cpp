// Invariant I6 for the bit reader: any sequence of reads over any buffer stays
// in bounds, returns no more bits than asked for, and once it overruns keeps
// returning zero.
//
// Input layout: byte 0 is the number of width bytes that follow (n); the
// next n bytes are read widths (each taken modulo 65); the rest is the buffer.

#include "bitio/bit_reader.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    if (input.empty()) {
        return 0;
    }
    const std::size_t n = std::min<std::size_t>(input[0], input.size() - 1);
    const auto widths = input.subspan(1, n);
    const auto buffer = input.subspan(1 + n);

    lode::bitio::BitReader r(buffer);
    std::size_t consumed = 0;
    for (const std::uint8_t w : widths) {
        const unsigned width = w % 65U;
        const bool fits = !r.overrun() && width <= buffer.size() * 8 - consumed;
        const std::uint64_t v = r.read(width);
        if (fits) {
            consumed += width;
            if (width < 64 && (v >> width) != 0) {
                std::abort();  // returned more bits than requested
            }
        } else if (v != 0 || !r.overrun()) {
            std::abort();  // an overrun must return zero and latch
        }
        if (!r.overrun() && r.remaining_bits() != buffer.size() * 8 - consumed) {
            std::abort();
        }
    }
    return 0;
}
