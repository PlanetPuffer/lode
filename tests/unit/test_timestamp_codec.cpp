#include "bitio/bit_reader.hpp"
#include "bitio/bit_writer.hpp"
#include "codec/timestamp_codec.hpp"
#include "codec/zigzag.hpp"

#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include <gtest/gtest.h>

namespace {

using lode::Code;
using lode::bitio::BitReader;
using lode::bitio::BitWriter;
using lode::codec::TimestampDecoder;
using lode::codec::TimestampEncoder;
using lode::codec::zigzag_decode;
using lode::codec::zigzag_encode;

constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();

BitWriter encode(const std::vector<std::int64_t>& ts) {
    BitWriter w;
    TimestampEncoder enc(w);
    for (const std::int64_t t : ts) {
        enc.push(t);
    }
    return w;
}

std::vector<std::int64_t> decode(std::span<const std::uint8_t> bytes, std::size_t count) {
    BitReader r(bytes);
    TimestampDecoder dec(r, count);
    std::vector<std::int64_t> out;
    while (!dec.done()) {
        auto t = dec.next();
        EXPECT_TRUE(t.ok()) << t.status().detail();
        if (!t) {
            break;
        }
        out.push_back(*t);
    }
    return out;
}

void expect_round_trip(const std::vector<std::int64_t>& ts) {
    const BitWriter w = encode(ts);
    EXPECT_EQ(decode(w.bytes(), ts.size()), ts);
}

// Bits spent on the third timestamp of {0, 1000, 2000 + dd}: everything after
// the raw first value (64 bits) and the varint first delta (16 bits for 1000).
std::size_t bits_for_delta_of_delta(std::int64_t dd) {
    const BitWriter w = encode({0, 1000, 2000 + dd});
    return w.bit_size() - 64 - 16;
}

TEST(Zigzag, InterleavesSigns) {
    EXPECT_EQ(zigzag_encode(0), 0U);
    EXPECT_EQ(zigzag_encode(static_cast<std::uint64_t>(-1)), 1U);
    EXPECT_EQ(zigzag_encode(1), 2U);
    EXPECT_EQ(zigzag_encode(static_cast<std::uint64_t>(-2)), 3U);
    EXPECT_EQ(zigzag_encode(static_cast<std::uint64_t>(kMax)), ~std::uint64_t{1});
    EXPECT_EQ(zigzag_encode(static_cast<std::uint64_t>(kMin)), ~std::uint64_t{0});
}

TEST(Zigzag, DecodeInvertsEncode) {
    for (const std::uint64_t v : {std::uint64_t{0},
                                  std::uint64_t{1},
                                  ~std::uint64_t{0},
                                  static_cast<std::uint64_t>(kMin),
                                  static_cast<std::uint64_t>(kMax),
                                  std::uint64_t{0x0123'4567'89AB'CDEF}}) {
        EXPECT_EQ(zigzag_decode(zigzag_encode(v)), v);
    }
}

TEST(TimestampCodec, EmptySequenceWritesNothing) {
    const BitWriter w = encode({});
    EXPECT_EQ(w.bit_size(), 0U);
    BitReader r(w.bytes());
    const TimestampDecoder dec(r, 0);
    EXPECT_TRUE(dec.done());
}

TEST(TimestampCodec, SinglePointIsRawAndDecoderStopsThere) {
    const BitWriter w = encode({1'700'000'000'000'000});
    EXPECT_EQ(w.bit_size(), 64U);
    BitReader r(w.bytes());
    TimestampDecoder dec(r, 1);
    auto t = dec.next();
    ASSERT_TRUE(t.ok());
    EXPECT_EQ(*t, 1'700'000'000'000'000);
    EXPECT_TRUE(dec.done());
    EXPECT_EQ(r.remaining_bits(), 0U) << "decoder must not read past the single point";
}

TEST(TimestampCodec, TwoPointsWriteDeltaButNoDeltaOfDelta) {
    // zigzag(1'000'000) = 2'000'000 needs 21 bits: three 7-bit varint groups.
    const BitWriter w = encode({0, 1'000'000});
    EXPECT_EQ(w.bit_size(), 64U + 24U);
    expect_round_trip({0, 1'000'000});
}

TEST(TimestampCodec, RegularSeriesCostsOneBitPerPointAfterTheSecond) {
    std::vector<std::int64_t> ts;
    for (std::int64_t i = 0; i < 4096; ++i) {
        ts.push_back(1'700'000'000'000'000 + (i * 1'000'000));
    }
    const BitWriter w = encode(ts);
    EXPECT_EQ(w.bit_size(), 64U + 24U + 4094U);
    const double bits_per_ts = static_cast<double>(w.bit_size()) / static_cast<double>(ts.size());
    EXPECT_LT(bits_per_ts, 1.5);
    EXPECT_EQ(decode(w.bytes(), ts.size()), ts);
}

// Each bucket holds zigzag values below 2^payload, i.e. dd in
// [-2^(payload-1), 2^(payload-1) - 1]. The edge value on each side must take
// the smaller bucket and the next value out must take the wider one.
TEST(TimestampCodec, BucketBoundariesChooseTheSmallerBucket) {
    struct Case {
        std::int64_t dd;
        std::size_t bits;
    };

    const Case cases[] = {
        {0, 1},
        {1, 2 + 7},
        {-1, 2 + 7},
        {63, 2 + 7},
        {-64, 2 + 7},
        {64, 3 + 14},
        {-65, 3 + 14},
        {8191, 3 + 14},
        {-8192, 3 + 14},
        {8192, 4 + 20},
        {-8193, 4 + 20},
        {524'287, 4 + 20},
        {-524'288, 4 + 20},
        {524'288, 4 + 64},
        {-524'289, 4 + 64},
    };
    for (const Case& c : cases) {
        EXPECT_EQ(bits_for_delta_of_delta(c.dd), c.bits) << "dd=" << c.dd;
        expect_round_trip({0, 1000, 2000 + c.dd});
    }
}

TEST(TimestampCodec, ExtremeValuesRoundTripWithoutOverflow) {
    expect_round_trip({kMin});
    expect_round_trip({kMax});
    expect_round_trip({kMin, kMax});
    expect_round_trip({kMax, kMin});
    expect_round_trip({kMin, kMax, kMin, kMax, kMin});
    expect_round_trip({0, kMax, kMin, 0, -1, kMax});
    expect_round_trip({kMax - 1, kMax, kMin, kMin + 1});
}

TEST(TimestampCodec, BackwardsJumpsRoundTrip) {
    expect_round_trip({5'000'000, 6'000'000, 1'000'000, 2'000'000, 3'000'000, -4'000'000});
}

TEST(TimestampCodec, ReadingPastTheLastPointIsAnError) {
    const BitWriter w = encode({10, 20});
    BitReader r(w.bytes());
    TimestampDecoder dec(r, 2);
    ASSERT_TRUE(dec.next().ok());
    ASSERT_TRUE(dec.next().ok());
    const auto extra = dec.next();
    ASSERT_FALSE(extra.ok());
    EXPECT_EQ(extra.status().code(), Code::kInvalidArgument);
}

TEST(TimestampCodec, TruncatedStreamIsCorruption) {
    const BitWriter w = encode({0, 1000, 2000, 3000 + 600'000});
    const auto full = w.bytes();
    for (std::size_t len = 0; len < full.size(); ++len) {
        BitReader r(full.first(len));
        TimestampDecoder dec(r, 4);
        bool failed = false;
        while (!dec.done()) {
            const auto t = dec.next();
            if (!t) {
                EXPECT_EQ(t.status().code(), Code::kCorruption) << "len=" << len;
                failed = true;
                break;
            }
        }
        EXPECT_TRUE(failed) << "len=" << len << " decoded 4 points from a truncated stream";
    }
}

TEST(TimestampCodec, OverlongFirstDeltaVarintIsCorruption) {
    BitWriter w;
    w.write(0, 64);
    for (int i = 0; i < 9; ++i) {
        w.write(0xFF, 8);
    }
    w.write(0x02, 8);  // tenth group may hold only bit 63
    BitReader r(w.bytes());
    TimestampDecoder dec(r, 2);
    ASSERT_TRUE(dec.next().ok());
    const auto t = dec.next();
    ASSERT_FALSE(t.ok());
    EXPECT_EQ(t.status().code(), Code::kCorruption);
}

TEST(TimestampCodec, LargestFirstDeltaVarintDecodes) {
    // A first delta of INT64_MIN zigzags to 2^64 - 1, which needs all ten
    // varint groups.
    expect_round_trip({0, kMin});
    const BitWriter w = encode({0, kMin});
    EXPECT_EQ(w.bit_size(), 64U + 80U);
}

}  // namespace
