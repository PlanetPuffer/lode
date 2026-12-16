#pragma once

#include <lode/status.hpp>

#include "bitio/bit_reader.hpp"
#include "bitio/bit_writer.hpp"

#include <cstddef>
#include <cstdint>

namespace lode::codec {

/// Delta-of-delta encoder for a block of int64 microsecond timestamps.
///
/// Stream layout:
///   first timestamp   raw, 64 bits
///   second            zigzag(t1 - t0) as a varint (8-bit groups, low first)
///   each later one    dd = (tn - tn-1) - (tn-1 - tn-2), zigzagged, under:
///
///     prefix   payload   zigzag(dd) range   dd range
///     0        -         0                  0
///     10       7 bits    < 2^7              [-64, 63]
///     110      14 bits   < 2^14             [-8192, 8191]
///     1110     20 bits   < 2^20             [-524288, 524287]
///     1111     64 bits   any                any
///
/// Differences are taken modulo 2^64, so any int64 sequence encodes, in any
/// order, without signed overflow. The stream does not record its own length:
/// the block that holds it stores the point count, and the decoder is bounded
/// by that count.
class TimestampEncoder {
  public:
    explicit TimestampEncoder(bitio::BitWriter& out) noexcept : out_(&out) {}

    void push(std::int64_t timestamp_us);

  private:
    bitio::BitWriter* out_;
    std::size_t count_ = 0;
    std::uint64_t prev_ = 0;        // previous timestamp, as its bit pattern
    std::uint64_t prev_delta_ = 0;  // previous delta, modulo 2^64
};

/// Decodes exactly `count` timestamps written by `TimestampEncoder`.
///
/// After any error the decoder's position in the stream is unspecified; stop
/// decoding the block.
class TimestampDecoder {
  public:
    TimestampDecoder(bitio::BitReader& in, std::size_t count) noexcept : in_(&in), count_(count) {}

    /// True once all `count` timestamps have been returned.
    [[nodiscard]] bool done() const noexcept { return decoded_ == count_; }

    /// The next timestamp. `Corruption` if the stream is truncated or
    /// malformed; `InvalidArgument` if called after `done()`.
    [[nodiscard]] Result<std::int64_t> next();

  private:
    bitio::BitReader* in_;
    std::size_t count_;
    std::size_t decoded_ = 0;
    std::uint64_t prev_ = 0;
    std::uint64_t prev_delta_ = 0;
};

}  // namespace lode::codec
