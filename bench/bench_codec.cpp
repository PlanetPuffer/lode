// Codec microbenchmark: bits per point and encode/decode throughput for each
// codec over synthetic series shapes, one 4096-point block per iteration (the
// segment's block size).
//
// Bits per point is a property of the data and the codec, so it is identical
// across repetitions. Throughput is reported as the median of repetitions with
// its dispersion. Run in Release with sanitizers off:
//
//   cmake -B build-bench -DCMAKE_BUILD_TYPE=Release -DLODE_BUILD_BENCH=ON
//   cmake --build build-bench -j && build-bench/bench/lode_bench_codec

#include "bitio/bit_reader.hpp"
#include "bitio/bit_writer.hpp"
#include "codec/timestamp_codec.hpp"
#include "codec/value_codec.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include <benchmark/benchmark.h>

namespace {

using lode::bitio::BitReader;
using lode::bitio::BitWriter;
using lode::codec::TimestampDecoder;
using lode::codec::TimestampEncoder;
using lode::codec::ValueDecoder;
using lode::codec::ValueEncoder;

constexpr std::size_t kBlockPoints = 4096;
constexpr int kRepetitions = 7;
constexpr std::int64_t kStartUs = 1'700'000'000'000'000;
constexpr std::int64_t kSecondUs = 1'000'000;

// --- series shapes -------------------------------------------------------

struct TimestampShape {
    const char* name;
    std::function<std::vector<std::int64_t>(std::mt19937_64&)> make;
};

struct ValueShape {
    const char* name;
    std::function<std::vector<double>(std::mt19937_64&)> make;
};

std::vector<std::int64_t> regular_1hz(std::mt19937_64& /*rng*/) {
    std::vector<std::int64_t> ts(kBlockPoints);
    for (std::size_t i = 0; i < ts.size(); ++i) {
        ts[i] = kStartUs + (static_cast<std::int64_t>(i) * kSecondUs);
    }
    return ts;
}

// 1 Hz polling with normally distributed jitter, sigma 1 ms.
std::vector<std::int64_t> jittered_1hz(std::mt19937_64& rng) {
    std::normal_distribution<double> jitter(0.0, 1000.0);
    std::vector<std::int64_t> ts(kBlockPoints);
    for (std::size_t i = 0; i < ts.size(); ++i) {
        ts[i] = kStartUs + (static_cast<std::int64_t>(i) * kSecondUs) +
                static_cast<std::int64_t>(std::llround(jitter(rng)));
    }
    return ts;
}

// Jittered 1 Hz with a 1% chance per point of a comms outage of 1 to 600 s.
std::vector<std::int64_t> gap_heavy(std::mt19937_64& rng) {
    std::normal_distribution<double> jitter(0.0, 1000.0);
    std::uniform_int_distribution<int> percent(0, 99);
    std::uniform_int_distribution<std::int64_t> outage(1, 600);
    std::vector<std::int64_t> ts(kBlockPoints);
    std::int64_t nominal = kStartUs;
    for (auto& t : ts) {
        nominal += kSecondUs;
        if (percent(rng) == 0) {
            nominal += outage(rng) * kSecondUs;
        }
        t = nominal + static_cast<std::int64_t>(std::llround(jitter(rng)));
    }
    return ts;
}

std::vector<double> generate_values(const std::function<double(std::size_t)>& f) {
    std::vector<double> v(kBlockPoints);
    for (std::size_t i = 0; i < v.size(); ++i) {
        v[i] = f(i);
    }
    return v;
}

// A slow random walk reported at 0.1 resolution, as a typical field sensor
// does, with `nan_percent` of readings replaced by a fault NaN. Both shapes
// draw the same random numbers, so with the same seed they differ only in
// the NaNs.
std::vector<double> quantised_walk(std::mt19937_64& rng, int nan_percent) {
    std::normal_distribution<double> step(0.0, 0.2);
    std::uniform_int_distribution<int> percent(0, 99);
    double v = 75.0;
    return generate_values([&](std::size_t) {
        v = std::round((v + step(rng)) * 10.0) / 10.0;
        return percent(rng) < nan_percent ? std::numeric_limits<double>::quiet_NaN() : v;
    });
}

double as_double(std::size_t i) {
    return static_cast<double>(i);
}

const std::vector<TimestampShape>& timestamp_shapes() {
    static const std::vector<TimestampShape> shapes = {
        {"regular_1hz", regular_1hz},
        {"jittered_1hz", jittered_1hz},
        {"gap_heavy", gap_heavy},
    };
    return shapes;
}

const std::vector<ValueShape>& value_shapes() {
    static const std::vector<ValueShape> shapes = {
        {"constant",
         [](std::mt19937_64&) { return generate_values([](std::size_t) { return 412.75; }); }},
        {"linear_ramp",
         [](std::mt19937_64&) {
             return generate_values([](std::size_t i) { return 100.0 + (0.25 * as_double(i)); });
         }},
        {"sine",
         [](std::mt19937_64&) {
             return generate_values([](std::size_t i) {
                 return 20.0 + (5.0 * std::sin(2.0 * std::numbers::pi * as_double(i) / 3600.0));
             });
         }},
        {"gaussian_noise",
         [](std::mt19937_64& rng) {
             std::normal_distribution<double> noise(50.0, 10.0);
             return generate_values([&](std::size_t) { return noise(rng); });
         }},
        {"step_changes",
         [](std::mt19937_64& rng) {
             // A setpoint held for a random 1 to 300 s, then stepped to a new level.
             std::uniform_int_distribution<int> hold(1, 300);
             std::uniform_real_distribution<double> level(0.0, 100.0);
             double current = level(rng);
             int left = hold(rng);
             return generate_values([&](std::size_t) {
                 if (--left == 0) {
                     current = std::round(level(rng));
                     left = hold(rng);
                 }
                 return current;
             });
         }},
        {"quantised_walk", [](std::mt19937_64& rng) { return quantised_walk(rng, 0); }},
        {"nan_5pct", [](std::mt19937_64& rng) { return quantised_walk(rng, 5); }},
        {"alternating_extremes",
         [](std::mt19937_64&) {
             return generate_values([](std::size_t i) {
                 return i % 2 == 0 ? std::numeric_limits<double>::max()
                                   : -std::numeric_limits<double>::denorm_min();
             });
         }},
    };
    return shapes;
}

// --- benchmarks ----------------------------------------------------------

BitWriter encode_timestamps(const std::vector<std::int64_t>& ts) {
    BitWriter w;
    TimestampEncoder enc(w);
    for (const std::int64_t t : ts) {
        enc.push(t);
    }
    return w;
}

BitWriter encode_values(const std::vector<double>& values) {
    BitWriter w;
    ValueEncoder enc(w);
    for (const double v : values) {
        enc.push(v);
    }
    return w;
}

void set_counters(benchmark::State& state, std::size_t bits) {
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(kBlockPoints));
    state.counters["bits_per_point"] =
        static_cast<double>(bits) / static_cast<double>(kBlockPoints);
}

void encode_timestamps_bench(benchmark::State& state, const TimestampShape& shape) {
    std::mt19937_64 rng(42);
    const auto ts = shape.make(rng);
    std::size_t bits = 0;
    for (auto _ : state) {
        const BitWriter w = encode_timestamps(ts);
        bits = w.bit_size();
        benchmark::DoNotOptimize(w.bytes().data());
    }
    set_counters(state, bits);
}

void decode_timestamps_bench(benchmark::State& state, const TimestampShape& shape) {
    std::mt19937_64 rng(42);
    const auto ts = shape.make(rng);
    const BitWriter w = encode_timestamps(ts);
    for (auto _ : state) {
        BitReader r(w.bytes());
        TimestampDecoder dec(r, ts.size());
        while (!dec.done()) {
            auto t = dec.next();
            if (!t) {
                state.SkipWithError("decode failed");
                return;
            }
            benchmark::DoNotOptimize(*t);
        }
    }
    set_counters(state, w.bit_size());
}

void encode_values_bench(benchmark::State& state, const ValueShape& shape) {
    std::mt19937_64 rng(42);
    const auto values = shape.make(rng);
    std::size_t bits = 0;
    for (auto _ : state) {
        const BitWriter w = encode_values(values);
        bits = w.bit_size();
        benchmark::DoNotOptimize(w.bytes().data());
    }
    set_counters(state, bits);
}

void decode_values_bench(benchmark::State& state, const ValueShape& shape) {
    std::mt19937_64 rng(42);
    const auto values = shape.make(rng);
    const BitWriter w = encode_values(values);
    for (auto _ : state) {
        BitReader r(w.bytes());
        ValueDecoder dec(r, values.size());
        while (!dec.done()) {
            auto v = dec.next();
            if (!v) {
                state.SkipWithError("decode failed");
                return;
            }
            benchmark::DoNotOptimize(*v);
        }
    }
    set_counters(state, w.bit_size());
}

template<typename Fn, typename Shape>
void register_bench(const std::string& name, Fn fn, const Shape& shape) {
    benchmark::RegisterBenchmark(name, fn, shape)
        ->Repetitions(kRepetitions)
        ->ReportAggregatesOnly(true)
        ->Unit(benchmark::kMicrosecond);
}

}  // namespace

int main(int argc, char** argv) {
    for (const auto& shape : timestamp_shapes()) {
        register_bench(
            std::string("timestamp/encode/") + shape.name, encode_timestamps_bench, shape);
        register_bench(
            std::string("timestamp/decode/") + shape.name, decode_timestamps_bench, shape);
    }
    for (const auto& shape : value_shapes()) {
        register_bench(std::string("value/encode/") + shape.name, encode_values_bench, shape);
        register_bench(std::string("value/decode/") + shape.name, decode_values_bench, shape);
    }
    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv)) {
        return EXIT_FAILURE;
    }
    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
    return EXIT_SUCCESS;
}
