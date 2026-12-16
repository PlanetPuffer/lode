// Invariant I6 for the value decoder: for any byte sequence and any value
// count, decoding yields values or returns an error. It never reads out of
// bounds and never aborts.
//
// Whatever does decode must survive a second trip, compared as bit patterns:
// re-encoding the decoded values and decoding them again yields the same bits.
//
// Input layout: bytes 0-1 are the value count (little-endian), the rest is
// the stream.

#include "bitio/bit_reader.hpp"
#include "bitio/bit_writer.hpp"
#include "codec/value_codec.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    if (input.size() < 2) {
        return 0;
    }
    const std::size_t count = input[0] | (std::size_t{input[1]} << 8);

    lode::bitio::BitReader r(input.subspan(2));
    lode::codec::ValueDecoder dec(r, count);
    std::vector<double> decoded;
    while (!dec.done()) {
        const auto v = dec.next();
        if (!v) {
            if (v.status().code() != lode::Code::kCorruption) {
                std::abort();
            }
            break;
        }
        decoded.push_back(*v);
    }

    lode::bitio::BitWriter w;
    lode::codec::ValueEncoder enc(w);
    for (const double v : decoded) {
        enc.push(v);
    }
    lode::bitio::BitReader again(w.bytes());
    lode::codec::ValueDecoder dec_again(again, decoded.size());
    for (const double expected : decoded) {
        const auto v = dec_again.next();
        if (!v || std::bit_cast<std::uint64_t>(*v) != std::bit_cast<std::uint64_t>(expected)) {
            std::abort();
        }
    }
    return 0;
}
