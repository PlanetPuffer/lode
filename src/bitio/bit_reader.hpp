#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace lode::bitio {

/// Reads bit fields from a byte buffer written by `BitWriter`, MSB-first.
///
/// Reading past the end never touches memory outside the buffer. Instead the
/// reader latches an overrun: the failed read and every read after it return
/// zero, and `overrun()` becomes true. A decoder checks `overrun()` once per
/// decoded item rather than after every field, which keeps the hot path free
/// of per-field error plumbing while still never acting on out-of-bounds data.
class BitReader {
  public:
    explicit BitReader(std::span<const std::uint8_t> bytes) noexcept : bytes_(bytes) {}

    /// Read `width` bits, `width` in [0, 64]. Returns 0 and latches an overrun
    /// if fewer than `width` bits remain.
    [[nodiscard]] std::uint64_t read(unsigned width) noexcept;

    [[nodiscard]] bool read_bit() noexcept { return read(1) != 0; }

    /// True once any read has asked for more bits than remained.
    [[nodiscard]] bool overrun() const noexcept { return overrun_; }

    /// Bits not yet consumed, including any trailing padding.
    [[nodiscard]] std::size_t remaining_bits() const noexcept {
        return (bytes_.size() * 8) - position_;
    }

  private:
    std::span<const std::uint8_t> bytes_;
    std::size_t position_ = 0;  // absolute bit offset of the next bit to read
    bool overrun_ = false;
};

}  // namespace lode::bitio
