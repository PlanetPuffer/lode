#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace lode::bitio {

/// Appends bit fields to a growing byte buffer, MSB-first within each byte.
///
/// MSB-first keeps an encoded stream readable in a hex dump: the first bit
/// written is the top bit of byte 0. The final byte is zero-padded, so
/// `bytes()` is always a complete, decodable buffer.
class BitWriter {
  public:
    /// Append the low `width` bits of `value`, most significant first.
    /// `width` must be in [0, 64]; bits of `value` above `width` are ignored.
    void write(std::uint64_t value, unsigned width);

    void write_bit(bool bit) { write(bit ? 1U : 0U, 1); }

    /// Encoded bytes so far. The last byte is zero-padded if `bit_size()` is
    /// not a multiple of 8.
    [[nodiscard]] std::span<const std::uint8_t> bytes() const noexcept { return bytes_; }

    /// Number of meaningful bits written, excluding trailing padding.
    [[nodiscard]] std::size_t bit_size() const noexcept;

  private:
    std::vector<std::uint8_t> bytes_;
    unsigned used_in_last_ = 0;  // bits occupied in bytes_.back(); 0 means none started
};

}  // namespace lode::bitio
