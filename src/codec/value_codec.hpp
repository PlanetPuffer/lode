#pragma once

#include <lode/status.hpp>

#include "bitio/bit_reader.hpp"
#include "bitio/bit_writer.hpp"

#include <cstddef>
#include <cstdint>

namespace lode::codec {

/// Leading-zero count meaning "no window yet". A nonzero XOR has at most 63
/// leading zeros, clamped to 31, so no real window ever has this count and the
/// first nonzero XOR of a block always opens a new window.
inline constexpr unsigned kNoWindow = 64;

/// Gorilla XOR encoder for a block of doubles (Pelkonen et al., VLDB 2015).
///
/// The codec is defined on bit patterns, so NaN payloads, infinities, signed
/// zero and denormals round-trip exactly with no special cases.
///
/// Stream layout:
///   first value   raw bit pattern, 64 bits
///   each later    x = bits(vn) ^ bits(vn-1)
///     x == 0                        0
///     reuse the previous window     10 then the window's bits
///     otherwise                     11, leading zeros (5 bits), window
///                                   length (6 bits, 0 meaning 64), window
///
/// The encoder reuses the previous window when x fits inside it and the
/// window is no wider than x's own window plus the 11 header bits a new one
/// costs; a tie reuses. The decoder needs no rule: it follows the control
/// bits. The leading-zero count is clamped to 31, the most 5 bits hold; the
/// window widens to cover the difference. Like the timestamp stream, this one does
/// not record its own length: the decoder is bounded by the block's count.
class ValueEncoder {
  public:
    explicit ValueEncoder(bitio::BitWriter& out) noexcept : out_(&out) {}

    void push(double value);

  private:
    bitio::BitWriter* out_;
    std::size_t count_ = 0;
    std::uint64_t prev_ = 0;
    unsigned leading_ = kNoWindow;  // current window's leading and trailing zeros
    unsigned trailing_ = 0;
};

/// Decodes exactly `count` values written by `ValueEncoder`.
///
/// After any error the decoder's position in the stream is unspecified; stop
/// decoding the block.
class ValueDecoder {
  public:
    ValueDecoder(bitio::BitReader& in, std::size_t count) noexcept : in_(&in), count_(count) {}

    /// True once all `count` values have been returned.
    [[nodiscard]] bool done() const noexcept { return decoded_ == count_; }

    /// The next value. `Corruption` if the stream is truncated or malformed;
    /// `InvalidArgument` if called after `done()`.
    [[nodiscard]] Result<double> next();

  private:
    bitio::BitReader* in_;
    std::size_t count_;
    std::size_t decoded_ = 0;
    std::uint64_t prev_ = 0;
    unsigned leading_ = kNoWindow;
    unsigned trailing_ = 0;
};

}  // namespace lode::codec
