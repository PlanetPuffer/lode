#include "bitio/bit_writer.hpp"

#include <algorithm>
#include <cassert>

namespace lode::bitio {

void BitWriter::write(std::uint64_t value, unsigned width) {
    assert(width <= 64);
    while (width > 0) {
        if (used_in_last_ == 0) {
            bytes_.push_back(0);
        }
        const unsigned free = 8 - used_in_last_;
        const unsigned take = std::min(free, width);
        // The next `take` bits of the field, counted from its most significant end.
        const auto chunk = static_cast<unsigned>((value >> (width - take)) & ((1U << take) - 1U));
        bytes_.back() = static_cast<std::uint8_t>(static_cast<unsigned>(bytes_.back()) |
                                                  (chunk << (free - take)));
        width -= take;
        used_in_last_ = (used_in_last_ + take) % 8;
    }
}

std::size_t BitWriter::bit_size() const noexcept {
    if (used_in_last_ == 0) {
        return bytes_.size() * 8;
    }
    return ((bytes_.size() - 1) * 8) + used_in_last_;
}

}  // namespace lode::bitio
