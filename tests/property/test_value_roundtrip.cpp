#include "bitio/bit_reader.hpp"
#include "bitio/bit_writer.hpp"
#include "codec/value_codec.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

#include <gtest/gtest.h>

namespace {

using lode::bitio::BitReader;
using lode::bitio::BitWriter;
using lode::codec::ValueDecoder;
using lode::codec::ValueEncoder;

using Limits = std::numeric_limits<double>;

enum class Shape {
    kRandomBits,  // every pattern, including NaN payloads and denormals
    kRandomWalk,
    kQuantised,  // a sensor reporting to 0.1 resolution
    kConstant,
    kAlternatingExtremes,
    kSpecialMix,
    kSparseNaN,
    kCount
};

const std::array<double, 14> kSpecials = {
    Limits::quiet_NaN(),
    std::bit_cast<double>(std::uint64_t{0x7FF0'0000'0000'0001}),  // signalling NaN
    std::bit_cast<double>(std::uint64_t{0xFFF8'0000'0000'BEEF}),  // negative NaN, payload
    Limits::infinity(),
    -Limits::infinity(),
    0.0,
    -0.0,
    Limits::denorm_min(),
    -Limits::denorm_min(),
    Limits::min(),
    Limits::max(),
    Limits::lowest(),
    1.0,
    -1.0,
};

std::size_t pick_length(std::mt19937_64& rng) {
    static constexpr std::size_t kSpecial[] = {0, 1, 2, 3, 4095, 4096};
    if (std::uniform_int_distribution<int>(0, 999)(rng) == 0) {
        return kSpecial[std::uniform_int_distribution<std::size_t>(0, 5)(rng)];
    }
    return std::uniform_int_distribution<std::size_t>(0, 40)(rng);
}

std::vector<double> generate(std::mt19937_64& rng, Shape shape, std::size_t n) {
    std::vector<double> values(n);
    std::uniform_real_distribution<double> start(-1000.0, 1000.0);
    std::normal_distribution<double> step(0.0, 0.5);
    std::uniform_int_distribution<std::size_t> special(0, kSpecials.size() - 1);
    std::uniform_int_distribution<int> percent(0, 99);
    double v = start(rng);
    for (std::size_t i = 0; i < n; ++i) {
        switch (shape) {
            case Shape::kRandomBits:
                v = std::bit_cast<double>(rng());
                break;
            case Shape::kRandomWalk:
                v += step(rng);
                break;
            case Shape::kQuantised:
                v = std::round((v + step(rng)) * 10.0) / 10.0;
                break;
            case Shape::kConstant:
                break;
            case Shape::kAlternatingExtremes:
                v = i % 2 == 0 ? Limits::max() : -Limits::denorm_min();
                break;
            case Shape::kSpecialMix:
                v = kSpecials[special(rng)];
                break;
            case Shape::kSparseNaN:
                v += step(rng);
                values[i] = percent(rng) < 5 ? Limits::quiet_NaN() : v;
                continue;
            case Shape::kCount:
                break;
        }
        values[i] = v;
    }
    return values;
}

// decode(encode(v)) == v as bit patterns for over 10^6 generated values;
// encoding is deterministic; and decoding a prefix yields the first k values.
TEST(ValueProperty, MillionValuesRoundTripBitExactly) {
    std::mt19937_64 rng(0x6081'11A5);
    std::uniform_int_distribution<int> shape_dist(0, static_cast<int>(Shape::kCount) - 1);

    std::size_t total = 0;
    for (int trial = 0; total < 2'000'000; ++trial) {
        const auto shape = static_cast<Shape>(shape_dist(rng));
        const std::vector<double> values = generate(rng, shape, pick_length(rng));
        total += values.size();

        BitWriter w;
        ValueEncoder enc(w);
        for (const double v : values) {
            enc.push(v);
        }

        BitWriter again;
        ValueEncoder enc_again(again);
        for (const double v : values) {
            enc_again.push(v);
        }
        ASSERT_TRUE(std::ranges::equal(w.bytes(), again.bytes())) << "trial " << trial;

        const std::size_t prefix =
            values.empty() ? 0 : std::uniform_int_distribution<std::size_t>(0, values.size())(rng);
        for (const std::size_t count : {values.size(), prefix}) {
            BitReader r(w.bytes());
            ValueDecoder dec(r, count);
            for (std::size_t i = 0; i < count; ++i) {
                const auto v = dec.next();
                ASSERT_TRUE(v.ok())
                    << "trial " << trial << " value " << i << ": " << v.status().detail();
                ASSERT_EQ(std::bit_cast<std::uint64_t>(*v), std::bit_cast<std::uint64_t>(values[i]))
                    << "trial " << trial << " value " << i;
            }
            ASSERT_TRUE(dec.done());
        }
    }
}

}  // namespace
