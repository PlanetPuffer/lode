#include "bitio/bit_reader.hpp"
#include "bitio/bit_writer.hpp"
#include "codec/value_codec.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

namespace {

using lode::Code;
using lode::bitio::BitReader;
using lode::bitio::BitWriter;
using lode::codec::ValueDecoder;
using lode::codec::ValueEncoder;

using Limits = std::numeric_limits<double>;

double from_bits(std::uint64_t b) {
    return std::bit_cast<double>(b);
}

std::uint64_t to_bits(double v) {
    return std::bit_cast<std::uint64_t>(v);
}

BitWriter encode(const std::vector<double>& values) {
    BitWriter w;
    ValueEncoder enc(w);
    for (const double v : values) {
        enc.push(v);
    }
    return w;
}

// Compared as bit patterns: comparing as double would call +0.0 and -0.0
// equal and every NaN unequal, hiding exactly the defects worth catching.
void expect_bit_exact_round_trip(const std::vector<double>& values) {
    const BitWriter w = encode(values);
    BitReader r(w.bytes());
    ValueDecoder dec(r, values.size());
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto v = dec.next();
        ASSERT_TRUE(v.ok()) << "value " << i << ": " << v.status().detail();
        EXPECT_EQ(to_bits(*v), to_bits(values[i])) << "value " << i;
    }
    EXPECT_TRUE(dec.done());
}

// Bits spent on the second value of {a, b}, after the raw first value.
std::size_t bits_for_second(double a, double b) {
    return encode({a, b}).bit_size() - 64;
}

TEST(ValueCodec, EmptySequenceWritesNothing) {
    const BitWriter w = encode({});
    EXPECT_EQ(w.bit_size(), 0U);
}

TEST(ValueCodec, SingleValueIsRaw) {
    const BitWriter w = encode({21.5});
    EXPECT_EQ(w.bit_size(), 64U);
    BitReader r(w.bytes());
    ValueDecoder dec(r, 1);
    const auto v = dec.next();
    ASSERT_TRUE(v.ok());
    EXPECT_EQ(to_bits(*v), to_bits(21.5));
    EXPECT_EQ(r.remaining_bits(), 0U);
}

TEST(ValueCodec, RepeatedValueCostsOneBit) {
    EXPECT_EQ(bits_for_second(21.5, 21.5), 1U);
}

TEST(ValueCodec, ConstantSeriesEncodesAtAboutOneBitPerValue) {
    const std::vector<double> values(4096, 412.75);
    const BitWriter w = encode(values);
    EXPECT_EQ(w.bit_size(), 64U + 4095U);
    expect_bit_exact_round_trip(values);
}

// Defect 1: a full-width window. Length 64 does not fit in 6 bits and is
// stored as 0; writing it directly would store 0 bits of window.
TEST(ValueCodec, FullWidthWindowIsStoredAsLengthZero) {
    const double a = from_bits(0);
    const double b = from_bits(0x8000'0000'0000'0001);  // XOR sets bits 63 and 0
    EXPECT_EQ(bits_for_second(a, b), 2U + 5U + 6U + 64U);

    const BitWriter w = encode({a, b});
    BitReader r(w.bytes());
    (void)r.read(64);
    (void)r.read(2 + 5);
    EXPECT_EQ(r.read(6), 0U) << "stored window length for 64 must be 0";

    expect_bit_exact_round_trip({a, b, a, b, from_bits(~std::uint64_t{0})});
}

// Defect 2: more than 31 leading zeros. The count clamps to 31 and the
// window widens; the stream stays correct.
TEST(ValueCodec, LeadingZerosAbove31Clamp) {
    const double a = 1.0;
    const double b = std::nextafter(1.0, 2.0);  // XOR is 1: 63 leading zeros
    // Window: 31 leading (clamped), 0 trailing, 33 bits long.
    EXPECT_EQ(bits_for_second(a, b), 2U + 5U + 6U + 33U);

    const BitWriter w = encode({a, b});
    BitReader r(w.bytes());
    (void)r.read(64);
    (void)r.read(2);
    EXPECT_EQ(r.read(5), 31U);
    EXPECT_EQ(r.read(6), 33U);

    expect_bit_exact_round_trip({a, b, a, b, b, a});
}

// Defect 3: signed zero. +0.0 and -0.0 differ only in the sign bit.
TEST(ValueCodec, SignedZerosStayDistinct) {
    expect_bit_exact_round_trip({0.0, -0.0, 0.0, 0.0, -0.0, -0.0});
    EXPECT_EQ(bits_for_second(0.0, -0.0), 2U + 5U + 6U + 1U);
}

TEST(ValueCodec, SpecialValuesRoundTripBitExactly) {
    const double quiet_nan_with_payload = from_bits(0x7FF8'0000'0000'BEEF);
    const double signalling_nan = from_bits(0x7FF0'0000'0000'0001);
    const double negative_nan = from_bits(0xFFF8'0000'0000'0000);
    expect_bit_exact_round_trip({
        Limits::quiet_NaN(),
        quiet_nan_with_payload,
        signalling_nan,
        negative_nan,
        Limits::infinity(),
        -Limits::infinity(),
        0.0,
        -0.0,
        Limits::denorm_min(),
        -Limits::denorm_min(),
        from_bits(0x000F'FFFF'FFFF'FFFF),  // largest denormal
        Limits::min(),
        -Limits::min(),
        Limits::max(),
        -Limits::max(),
        Limits::lowest(),
        Limits::epsilon(),
        quiet_nan_with_payload,
    });
}

// An XOR whose set bits all lie inside the current window reuses it: a
// control pair and the window's bits, with no leading/length header.
TEST(ValueCodec, XorInsideTheCurrentWindowReusesIt) {
    const double a = from_bits(0);
    const double b = from_bits(0x00FF'0000'0000'0000);  // XOR: 8 leading, 48 trailing
    const double c = from_bits(0x00EF'0000'0000'0000);  // XOR: 11 leading, 52 trailing
    const BitWriter w = encode({a, b, c});
    EXPECT_EQ(w.bit_size(), 64U + (2U + 5U + 6U + 8U) + (2U + 8U));

    BitReader r(w.bytes());
    (void)r.read(64);
    (void)r.read(2 + 5 + 6 + 8);
    EXPECT_EQ(r.read(2), 0b10U) << "second XOR must take the reuse path";

    expect_bit_exact_round_trip({a, b, c});
}

// An XOR reaching outside the current window, on either side, opens a new one.
TEST(ValueCodec, XorOutsideTheCurrentWindowOpensANewOne) {
    const double a = from_bits(0);
    const double b = from_bits(0x00FF'0000'0000'0000);
    const double wider_left = from_bits(0x01FF'0000'0000'0000);   // XOR bit 56
    const double wider_right = from_bits(0x00FF'8000'0000'0000);  // XOR bit 47
    EXPECT_EQ(encode({a, b, wider_left}).bit_size(), 64U + 21U + (2U + 5U + 6U + 1U));
    EXPECT_EQ(encode({a, b, wider_right}).bit_size(), 64U + 21U + (2U + 5U + 6U + 1U));
    expect_bit_exact_round_trip({a, b, wider_left, wider_right});
}

// The control bits the encoder wrote for the third value of a stream whose
// second value cost `second_bits`.
std::uint64_t third_value_control(const BitWriter& w, unsigned second_bits) {
    BitReader r(w.bytes());
    (void)r.read(64);
    (void)r.read(second_bits);
    return r.read(2);
}

// Reusing a window costs 2 + its length; a new one costs 2 + 5 + 6 + the
// XOR's own length. Reuse wins a tie, so a 19-bit window still carries an
// 8-bit XOR: 21 bits either way.
TEST(ValueCodec, ReuseWinsATieWithANewWindow) {
    const double a = from_bits(0);
    const double b = from_bits(0x07FF'FF00'0000'0000);  // XOR: 5 leading, 40 trailing, 19 long
    const double c = from_bits(0x07FF'FF00'0000'0000 ^ 0x0000'FF00'0000'0000);  // 8 long
    const BitWriter w = encode({a, b, c});
    EXPECT_EQ(w.bit_size(), 64U + (2U + 5U + 6U + 19U) + (2U + 19U));
    EXPECT_EQ(third_value_control(w, 2 + 5 + 6 + 19), 0b10U);
    expect_bit_exact_round_trip({a, b, c});
}

// One bit wider and reuse is the dearer path, so the encoder opens a window
// fitted to the XOR even though the XOR lies inside the current one.
TEST(ValueCodec, WindowTooWideToBeWorthReusingIsReplaced) {
    const double a = from_bits(0);
    const double b = from_bits(0x0FFF'FF00'0000'0000);  // XOR: 4 leading, 40 trailing, 20 long
    const double c = from_bits(0x0FFF'FF00'0000'0000 ^ 0x0000'FF00'0000'0000);  // 8 long
    const BitWriter w = encode({a, b, c});
    EXPECT_EQ(w.bit_size(), 64U + (2U + 5U + 6U + 20U) + (2U + 5U + 6U + 8U));
    EXPECT_EQ(third_value_control(w, 2 + 5 + 6 + 20), 0b11U);
    expect_bit_exact_round_trip({a, b, c});
}

// A quiet NaN differs from a reading in nearly every bit and leaves a 63-bit
// window behind. A small change after it must not pay for that whole window.
TEST(ValueCodec, NanDoesNotLeaveAWideWindowForTheRestOfTheBlock) {
    const std::uint64_t nan = 0x7FF8'0000'0000'0001;  // XOR with 0: 1 leading, 63 long
    const double a = from_bits(0);
    const double b = from_bits(nan);
    const double c = from_bits(nan ^ 0x0000'FF00'0000'0000);  // XOR: 8 long
    ASSERT_TRUE(std::isnan(b));
    const BitWriter w = encode({a, b, c});
    EXPECT_EQ(w.bit_size(), 64U + (2U + 5U + 6U + 63U) + (2U + 5U + 6U + 8U));
    expect_bit_exact_round_trip({a, b, c});
}

TEST(ValueCodec, AlternatingExtremesRoundTrip) {
    std::vector<double> values;
    for (int i = 0; i < 64; ++i) {
        values.push_back(i % 2 == 0 ? Limits::max() : -Limits::denorm_min());
    }
    expect_bit_exact_round_trip(values);
}

TEST(ValueCodec, ReadingPastTheLastValueIsAnError) {
    const BitWriter w = encode({1.0});
    BitReader r(w.bytes());
    ValueDecoder dec(r, 1);
    ASSERT_TRUE(dec.next().ok());
    const auto extra = dec.next();
    ASSERT_FALSE(extra.ok());
    EXPECT_EQ(extra.status().code(), Code::kInvalidArgument);
}

TEST(ValueCodec, TruncatedStreamIsCorruption) {
    const BitWriter w = encode({1.0, 2.0, 2.5, -7.25});
    const auto full = w.bytes();
    for (std::size_t len = 0; len < full.size(); ++len) {
        BitReader r(full.first(len));
        ValueDecoder dec(r, 4);
        bool failed = false;
        while (!dec.done()) {
            const auto v = dec.next();
            if (!v) {
                EXPECT_EQ(v.status().code(), Code::kCorruption) << "len=" << len;
                failed = true;
                break;
            }
        }
        EXPECT_TRUE(failed) << "len=" << len << " decoded 4 values from a truncated stream";
    }
}

TEST(ValueCodec, WindowPastSixtyFourBitsIsCorruption) {
    BitWriter w;
    w.write(0, 64);
    w.write(0b11, 2);
    w.write(31, 5);  // 31 leading zeros
    w.write(40, 6);  // + 40 bits of window = 71 > 64
    w.write(0, 40);
    BitReader r(w.bytes());
    ValueDecoder dec(r, 2);
    ASSERT_TRUE(dec.next().ok());
    const auto v = dec.next();
    ASSERT_FALSE(v.ok());
    EXPECT_EQ(v.status().code(), Code::kCorruption);
}

TEST(ValueCodec, ReusingAWindowBeforeOneExistsIsCorruption) {
    BitWriter w;
    w.write(0, 64);
    w.write(0b10, 2);  // "fits the previous window", but there is none
    w.write(0, 64);
    BitReader r(w.bytes());
    ValueDecoder dec(r, 2);
    ASSERT_TRUE(dec.next().ok());
    const auto v = dec.next();
    ASSERT_FALSE(v.ok());
    EXPECT_EQ(v.status().code(), Code::kCorruption);
}

}  // namespace
