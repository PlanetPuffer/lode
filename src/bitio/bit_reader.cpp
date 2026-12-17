#include "bitio/bit_reader.hpp"

#include <algorithm>
#include <cassert>

namespace lode::bitio {

std::uint64_t BitReader::read(unsigned width) noexcept {
    assert(width <= 64);
    if (overrun_ || width > remaining_bits()) {
        overrun_ = true;
        return 0;
    }
    std::uint64_t value = 0;
    while (width > 0) {
        const unsigned offset = static_cast<unsigned>(position_ % 8);
        const unsigned available = 8 - offset;
        const unsigned take = std::min(available, width);
        const unsigned byte = bytes_[position_ / 8];
        const unsigned chunk = (byte >> (available - take)) & ((1U << take) - 1U);
        // `take` < 64 always (at most 8), so this shift is defined.
        value = (value << take) | chunk;
        position_ += take;
        width -= take;
    }
    return value;
}

}  // namespace lode::bitio
