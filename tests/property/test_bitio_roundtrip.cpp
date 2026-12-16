#include "bitio/bit_reader.hpp"
#include "bitio/bit_writer.hpp"

#include <cstdint>
#include <random>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

namespace {

using lode::bitio::BitReader;
using lode::bitio::BitWriter;

std::uint64_t low_bits(std::uint64_t v, unsigned width) {
    return width == 64 ? v : v & ((std::uint64_t{1} << width) - 1);
}

// Any sequence of (value, width) fields reads back identically, and the
// reader neither overruns inside the stream nor finds more than padding after it.
TEST(BitioProperty, ArbitraryFieldSequencesRoundTrip) {
    std::mt19937_64 rng(0x10DE'B171);
    std::uniform_int_distribution<unsigned> width_dist(0, 64);
    std::uniform_int_distribution<std::size_t> length_dist(0, 200);

    for (int trial = 0; trial < 20'000; ++trial) {
        std::vector<std::pair<std::uint64_t, unsigned>> fields(length_dist(rng));
        BitWriter w;
        std::size_t total_bits = 0;
        for (auto& [value, width] : fields) {
            width = width_dist(rng);
            value = low_bits(rng(), width);
            w.write(value, width);
            total_bits += width;
        }
        ASSERT_EQ(w.bit_size(), total_bits);
        ASSERT_EQ(w.bytes().size(), (total_bits + 7) / 8);

        BitReader r(w.bytes());
        for (const auto& [value, width] : fields) {
            ASSERT_EQ(r.read(width), value) << "trial " << trial;
        }
        ASSERT_FALSE(r.overrun()) << "trial " << trial;
        ASSERT_LT(r.remaining_bits(), 8U) << "only padding may remain";
        ASSERT_EQ(r.read(static_cast<unsigned>(r.remaining_bits())), 0U) << "padding is zero";
    }
}

}  // namespace
