#include "bitio/bit_reader.hpp"
#include "bitio/bit_writer.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

namespace {

using lode::bitio::BitReader;
using lode::bitio::BitWriter;

std::vector<std::uint8_t> to_vector(const BitWriter& w) {
    const auto b = w.bytes();
    return {b.begin(), b.end()};
}

TEST(BitWriter, EmptyWriterHasNoBytes) {
    const BitWriter w;
    EXPECT_TRUE(w.bytes().empty());
    EXPECT_EQ(w.bit_size(), 0U);
}

TEST(BitWriter, PacksMostSignificantBitFirst) {
    BitWriter w;
    w.write_bit(true);
    w.write(0b01, 2);
    EXPECT_EQ(to_vector(w), std::vector<std::uint8_t>{0b1010'0000});
    EXPECT_EQ(w.bit_size(), 3U);
}

TEST(BitWriter, FieldStraddlingBytesKeepsBitOrder) {
    BitWriter w;
    w.write(0b101, 3);
    w.write(0xABC, 12);  // 1010 1011 1100
    // 101 | 1010 1011 1100 | 0 (pad)
    EXPECT_EQ(to_vector(w), (std::vector<std::uint8_t>{0b1011'0101, 0b0111'1000}));
    EXPECT_EQ(w.bit_size(), 15U);
}

TEST(BitWriter, IgnoresBitsAboveWidth) {
    BitWriter w;
    w.write(0xFF, 4);
    EXPECT_EQ(to_vector(w), std::vector<std::uint8_t>{0xF0});
}

TEST(BitWriter, ZeroWidthWriteIsNoOp) {
    BitWriter w;
    w.write(0xFFFF, 0);
    EXPECT_TRUE(w.bytes().empty());
}

TEST(BitWriter, FullWidthWriteAtUnalignedOffset) {
    BitWriter w;
    w.write_bit(false);
    w.write(std::numeric_limits<std::uint64_t>::max(), 64);
    EXPECT_EQ(w.bit_size(), 65U);
    const std::vector<std::uint8_t> expected = {
        0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x80};
    EXPECT_EQ(to_vector(w), expected);
}

TEST(BitReader, ReadsMostSignificantBitFirst) {
    const std::array<std::uint8_t, 1> bytes = {0b1010'0000};
    BitReader r(bytes);
    EXPECT_TRUE(r.read_bit());
    EXPECT_EQ(r.read(2), 0b01U);
    EXPECT_FALSE(r.overrun());
}

TEST(BitReader, EmptyBufferOverrunsOnFirstRead) {
    BitReader r(std::span<const std::uint8_t>{});
    EXPECT_EQ(r.read(0), 0U);
    EXPECT_FALSE(r.overrun()) << "a zero-width read needs no bits";
    EXPECT_EQ(r.read(1), 0U);
    EXPECT_TRUE(r.overrun());
}

TEST(BitReader, ExactlyExhaustingIsNotAnOverrun) {
    const std::array<std::uint8_t, 2> bytes = {0xAB, 0xCD};
    BitReader r(bytes);
    EXPECT_EQ(r.read(16), 0xABCDU);
    EXPECT_FALSE(r.overrun());
    EXPECT_EQ(r.remaining_bits(), 0U);
}

TEST(BitReader, OverrunReturnsZeroAndLatches) {
    const std::array<std::uint8_t, 1> bytes = {0xFF};
    BitReader r(bytes);
    EXPECT_EQ(r.read(5), 0b11111U);
    EXPECT_EQ(r.read(4), 0U) << "4 bits requested, 3 remain";
    EXPECT_TRUE(r.overrun());
    EXPECT_EQ(r.read(1), 0U) << "later reads stay failed even though bits remain";
    EXPECT_TRUE(r.overrun());
}

// Every possible split point of a buffer: reading up to the end succeeds, and
// one more bit reports exhaustion.
TEST(BitReader, ReportsExhaustionAtEveryBoundary) {
    const std::array<std::uint8_t, 3> bytes = {0x12, 0x34, 0x56};
    constexpr unsigned kTotal = 24;
    for (unsigned first = 0; first <= kTotal; ++first) {
        BitReader r(bytes);
        (void)r.read(first);
        (void)r.read(kTotal - first);
        EXPECT_FALSE(r.overrun()) << "first=" << first;
        (void)r.read(1);
        EXPECT_TRUE(r.overrun()) << "first=" << first;
    }
}

TEST(BitReader, FullWidthReadAtUnalignedOffset) {
    const std::vector<std::uint8_t> bytes = {0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x80};
    BitReader r(bytes);
    EXPECT_FALSE(r.read_bit());
    EXPECT_EQ(r.read(64), std::numeric_limits<std::uint64_t>::max());
    EXPECT_FALSE(r.overrun());
}

}  // namespace
