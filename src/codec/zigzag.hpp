#pragma once

#include <cstdint>

namespace lode::codec {

// Zigzag maps signed integers to unsigned so that values of small magnitude,
// of either sign, become small: 0, -1, 1, -2, 2 ... -> 0, 1, 2, 3, 4 ...
//
// Both directions work on the two's-complement bit pattern in unsigned
// arithmetic, where every shift and wrap is defined for all 2^64 inputs.

[[nodiscard]] constexpr std::uint64_t zigzag_encode(std::uint64_t n) noexcept {
    return (n << 1U) ^ (0U - (n >> 63U));
}

[[nodiscard]] constexpr std::uint64_t zigzag_decode(std::uint64_t z) noexcept {
    return (z >> 1U) ^ (0U - (z & 1U));
}

}  // namespace lode::codec
