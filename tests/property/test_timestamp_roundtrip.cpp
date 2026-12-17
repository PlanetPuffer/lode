#include "bitio/bit_reader.hpp"
#include "bitio/bit_writer.hpp"
#include "codec/timestamp_codec.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

#include <gtest/gtest.h>

namespace {

using lode::bitio::BitReader;
using lode::bitio::BitWriter;
using lode::codec::TimestampDecoder;
using lode::codec::TimestampEncoder;

enum class Shape { kRegular, kJittered, kGappy, kOutOfOrder, kUniform, kExtremes, kCount };

// Sequence lengths include the codec's own boundaries (0, 1, 2, 3) and the
// segment's 4096-point block size.
std::size_t pick_length(std::mt19937_64& rng) {
    static constexpr std::size_t kSpecial[] = {0, 1, 2, 3, 4095, 4096};
    if (std::uniform_int_distribution<int>(0, 999)(rng) == 0) {
        return kSpecial[std::uniform_int_distribution<std::size_t>(0, 5)(rng)];
    }
    return std::uniform_int_distribution<std::size_t>(0, 40)(rng);
}

std::vector<std::int64_t> generate(std::mt19937_64& rng, Shape shape, std::size_t n) {
    std::vector<std::int64_t> ts(n);
    std::int64_t t = std::uniform_int_distribution<std::int64_t>(-(std::int64_t{1} << 52),
                                                                 std::int64_t{1} << 52)(rng);
    const std::int64_t interval = std::uniform_int_distribution<std::int64_t>(1, 60'000'000)(rng);
    std::normal_distribution<double> jitter(0.0, 2000.0);
    std::uniform_int_distribution<int> percent(0, 99);
    std::uniform_int_distribution<std::int64_t> any(std::numeric_limits<std::int64_t>::min(),
                                                    std::numeric_limits<std::int64_t>::max());
    std::uniform_int_distribution<std::int64_t> near_edge(0, 1000);

    for (std::size_t i = 0; i < n; ++i) {
        switch (shape) {
            case Shape::kRegular:
                t += interval;
                break;
            case Shape::kJittered:
                t += interval + static_cast<std::int64_t>(jitter(rng));
                break;
            case Shape::kGappy:
                t += percent(rng) < 5 ? interval * 1000 : interval;
                break;
            case Shape::kOutOfOrder:
                t += percent(rng) < 10 ? -interval * 50 : interval;
                break;
            case Shape::kUniform:
                t = any(rng);
                break;
            case Shape::kExtremes:
                t = percent(rng) < 50 ? std::numeric_limits<std::int64_t>::min() + near_edge(rng)
                                      : std::numeric_limits<std::int64_t>::max() - near_edge(rng);
                break;
            case Shape::kCount:
                break;
        }
        ts[i] = t;
    }
    return ts;
}

// decode(encode(ts)) == ts for every generated sequence; encoding is
// deterministic; and decoding a prefix of k points from the full stream yields
// the first k points.
TEST(TimestampProperty, MillionSequencesRoundTrip) {
    std::mt19937_64 rng(0x7155'7A3F);
    std::uniform_int_distribution<int> shape_dist(0, static_cast<int>(Shape::kCount) - 1);

    for (int trial = 0; trial < 1'000'000; ++trial) {
        const auto shape = static_cast<Shape>(shape_dist(rng));
        const std::vector<std::int64_t> ts = generate(rng, shape, pick_length(rng));

        BitWriter w;
        TimestampEncoder enc(w);
        for (const std::int64_t t : ts) {
            enc.push(t);
        }

        BitWriter again;
        TimestampEncoder enc_again(again);
        for (const std::int64_t t : ts) {
            enc_again.push(t);
        }
        ASSERT_TRUE(std::ranges::equal(w.bytes(), again.bytes())) << "trial " << trial;

        const std::size_t prefix =
            ts.empty() ? 0 : std::uniform_int_distribution<std::size_t>(0, ts.size())(rng);
        for (const std::size_t count : {ts.size(), prefix}) {
            BitReader r(w.bytes());
            TimestampDecoder dec(r, count);
            for (std::size_t i = 0; i < count; ++i) {
                const auto t = dec.next();
                ASSERT_TRUE(t.ok())
                    << "trial " << trial << " point " << i << ": " << t.status().detail();
                ASSERT_EQ(*t, ts[i]) << "trial " << trial << " point " << i;
            }
            ASSERT_TRUE(dec.done());
        }
    }
}

}  // namespace
