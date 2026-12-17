#include "codec/timestamp_codec.hpp"

#include "codec/zigzag.hpp"

#include <array>
#include <bit>

namespace lode::codec {

namespace {

struct Bucket {
    std::uint64_t prefix;
    unsigned prefix_bits;
    unsigned payload_bits;
};

// Rescaled from the Gorilla paper's second-granularity buckets to microseconds:
// a millisecond of poll jitter is a delta-of-delta near +-1000, which the
// paper's 7- and 9-bit buckets cannot hold.
constexpr std::array<Bucket, 3> kBuckets{{
    {.prefix = 0b10, .prefix_bits = 2, .payload_bits = 7},
    {.prefix = 0b110, .prefix_bits = 3, .payload_bits = 14},
    {.prefix = 0b1110, .prefix_bits = 4, .payload_bits = 20},
}};

constexpr Bucket kEscape{.prefix = 0b1111, .prefix_bits = 4, .payload_bits = 64};

// Largest varint of a uint64: ceil(64 / 7) groups.
constexpr unsigned kMaxVarintGroups = 10;

void write_varint(bitio::BitWriter& out, std::uint64_t v) {
    while (v >= 0x80U) {
        out.write((v & 0x7FU) | 0x80U, 8);
        v >>= 7U;
    }
    out.write(v, 8);
}

Result<std::uint64_t> read_varint(bitio::BitReader& in) {
    std::uint64_t v = 0;
    // Terminates by the tenth group: there, any byte with its continuation
    // bit set also fails the overflow check.
    for (unsigned group = 0;; ++group) {
        const std::uint64_t byte = in.read(8);
        if (in.overrun()) {
            return Status::error(Code::kCorruption, "timestamp stream truncated in first delta");
        }
        // The tenth group holds only bit 63; anything more overflows 64 bits.
        if (group == kMaxVarintGroups - 1 && byte > 1) {
            return Status::error(Code::kCorruption, "first delta varint overflows 64 bits");
        }
        v |= (byte & 0x7FU) << (7U * group);
        if ((byte & 0x80U) == 0) {
            return v;
        }
    }
}

void write_delta_of_delta(bitio::BitWriter& out, std::uint64_t zz) {
    if (zz == 0) {
        out.write_bit(false);
        return;
    }
    for (const Bucket& b : kBuckets) {
        if (zz < (std::uint64_t{1} << b.payload_bits)) {
            out.write(b.prefix, b.prefix_bits);
            out.write(zz, b.payload_bits);
            return;
        }
    }
    out.write(kEscape.prefix, kEscape.prefix_bits);
    out.write(zz, kEscape.payload_bits);
}

// Returns the zigzagged delta-of-delta. On overrun returns 0; the caller
// checks the reader.
std::uint64_t read_delta_of_delta(bitio::BitReader& in) {
    if (!in.read_bit()) {
        return 0;
    }
    // The leading 1 is consumed; each further 1 moves one bucket wider.
    for (const Bucket& b : kBuckets) {
        if (!in.read_bit()) {
            return in.read(b.payload_bits);
        }
    }
    return in.read(kEscape.payload_bits);
}

}  // namespace

void TimestampEncoder::push(std::int64_t timestamp_us) {
    const auto t = std::bit_cast<std::uint64_t>(timestamp_us);
    if (count_ == 0) {
        out_->write(t, 64);
    } else {
        const std::uint64_t delta = t - prev_;
        if (count_ == 1) {
            write_varint(*out_, zigzag_encode(delta));
        } else {
            write_delta_of_delta(*out_, zigzag_encode(delta - prev_delta_));
        }
        prev_delta_ = delta;
    }
    prev_ = t;
    ++count_;
}

Result<std::int64_t> TimestampDecoder::next() {
    if (done()) {
        return Status::error(Code::kInvalidArgument, "read past the last timestamp in the block");
    }
    std::uint64_t t = 0;
    if (decoded_ == 0) {
        t = in_->read(64);
    } else {
        std::uint64_t delta = 0;
        if (decoded_ == 1) {
            Result<std::uint64_t> zz = read_varint(*in_);
            if (!zz) {
                return zz.status();
            }
            delta = zigzag_decode(*zz);
        } else {
            delta = prev_delta_ + zigzag_decode(read_delta_of_delta(*in_));
        }
        t = prev_ + delta;
        prev_delta_ = delta;
    }
    if (in_->overrun()) {
        return Status::error(Code::kCorruption, "timestamp stream truncated");
    }
    prev_ = t;
    ++decoded_;
    return std::bit_cast<std::int64_t>(t);
}

}  // namespace lode::codec
