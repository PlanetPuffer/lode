// Invariant I6 for the timestamp decoder: for any byte sequence and any point
// count, decoding yields timestamps or returns an error. It never reads out of
// bounds and never aborts.
//
// Whatever does decode must survive a second trip: re-encoding the decoded
// timestamps and decoding them again yields the same values. This catches an
// encoder and decoder that disagree on some input only the fuzzer finds.
//
// Input layout: bytes 0-1 are the point count (little-endian), the rest is
// the stream. A count is never used to size an allocation by the decoder;
// the vector below grows only with points actually decoded.

#include "bitio/bit_reader.hpp"
#include "bitio/bit_writer.hpp"
#include "codec/timestamp_codec.hpp"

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
    lode::codec::TimestampDecoder dec(r, count);
    std::vector<std::int64_t> decoded;
    while (!dec.done()) {
        const auto t = dec.next();
        if (!t) {
            if (t.status().code() != lode::Code::kCorruption) {
                std::abort();
            }
            break;
        }
        decoded.push_back(*t);
    }

    lode::bitio::BitWriter w;
    lode::codec::TimestampEncoder enc(w);
    for (const std::int64_t t : decoded) {
        enc.push(t);
    }
    lode::bitio::BitReader again(w.bytes());
    lode::codec::TimestampDecoder dec_again(again, decoded.size());
    for (const std::int64_t expected : decoded) {
        const auto t = dec_again.next();
        if (!t || *t != expected) {
            std::abort();
        }
    }
    return 0;
}
