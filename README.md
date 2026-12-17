# lode

An embedded time-series storage engine in C++20, built for industrial sensor
telemetry.

[![CI](https://github.com/PlanetPuffer/lode/actions/workflows/ci.yml/badge.svg)](https://github.com/PlanetPuffer/lode/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

> **Status: in development.** Phases 0–1 of 8 complete — build and CI, then the
> bit I/O layer and both codecs with property tests, fuzzers, and a measured
> microbenchmark. The write path is next. Roadmap and current state are below;
> this README is kept honest about what does and does not exist yet.

---

## What it is

`lode` stores `(timestamp, value)` points and reads them back over time ranges.
It is a **library**, not a server: no network layer, no query language, no
clustering.

It targets the shape of industrial telemetry specifically:

- **Thousands of narrow series.** One float per sensor per interval. Row-oriented
  storage pays per-row overhead thousands of times a second for eight bytes of data.
- **Slow-moving values.** A stack temperature at 1 Hz differs from its predecessor
  in a handful of mantissa bits. That redundancy is worth exploiting directly.
- **Near-regular timestamps.** Fixed intervals with jitter — neither free to infer
  nor expensive to store.
- **Outages and backfill.** A comms dropout produces a burst of out-of-order, late
  points. Rejecting them is not an option when the data is a regulatory record.

## Design

```
append() ──▶ WAL ──▶ MemTable ──┐
                                 ├─ flush ─▶ Segment (immutable, columnar)
                                 │                │
                                 │                ├─ compaction ─▶ larger Segment
                                 │                │
query()  ◀── Snapshot ◀── merge iterator ◀────────┘
```

An LSM-shaped write path with immutable columnar segments. Three decisions carry
most of the design:

**Columnar blocks with domain codecs.** Timestamps use delta-of-delta encoding;
values use Gorilla XOR (Pelkonen et al., VLDB 2015). Both are implemented directly
rather than deferring to a general-purpose compressor — blocks stay independently
decodable, which is what makes block-level pruning work.

**Immutable segments.** A segment is written once in a single forward pass and
never modified. This makes the concurrency model small enough to reason about:
readers pin a set of files and never coordinate with the writer.

**Atomic manifest publication.** What a reader can see is defined by one small
file, replaced by `rename()`. Crash safety reduces to getting that one sequence
right — write, fsync file, fsync directory, rename, fsync directory — in that
order.

### Deliberately out of scope

Stated plainly, because an unbounded project is an unfinished one: no network
server, no query language, no replication, no deletes or TTL in v1, no tag-based
lookup. The caller owns the mapping from names to series ids.

## Building

No package manager, nothing to install. CMake fetches the test dependencies
itself.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cd build && ctest --output-on-failure
```

Requires CMake ≥ 3.24 and a C++20 compiler (gcc 13+, clang 16+, Apple clang 15+).
Linux and macOS. Windows is not targeted.

Fuzzers need clang with libFuzzer, which Apple clang lacks; on macOS use Homebrew
LLVM (`CC=$(brew --prefix llvm)/bin/clang CXX=$(brew --prefix llvm)/bin/clang++`).

```bash
cmake -B build-fuzz -DCMAKE_BUILD_TYPE=Debug -DLODE_ASAN=ON -DLODE_BUILD_FUZZ=ON
cmake --build build-fuzz -j
build-fuzz/tests/fuzz/lode_fuzz_value_decoder -max_total_time=60 new/ tests/fuzz/corpus/value_decoder
```

The codec microbenchmark builds in Release with sanitizers off:

```bash
cmake -B build-bench -DCMAKE_BUILD_TYPE=Release -DLODE_BUILD_BENCH=ON
cmake --build build-bench -j && build-bench/bench/lode_bench_codec
```

## Benchmarks

### Codec microbenchmark (Phase 1)

Synthetic series, one 4,096-point block per run (the segment block size), Release
build, Apple M2 Pro, macOS 15.6. Throughput is the median of 7 repetitions; the
coefficient of variation was under 4% on every row. Bits per point depends only on
the data and the codec, so it does not vary between runs. Raw storage is 64 bits
for each column.

**Timestamps** — delta-of-delta

| Series | bits / timestamp | encode (M points/s) | decode (M points/s) |
|---|---:|---:|---:|
| 1 Hz, perfectly regular | **1.02** | 274 | 227 |
| 1 Hz, 1 ms (σ) jitter | 16.86 | 103 | 59 |
| 1 Hz, 1 ms jitter, 1% chance of a 1–600 s outage | 18.00 | 100 | 58 |

**Values** — Gorilla XOR

| Series | bits / value | encode (M points/s) | decode (M points/s) |
|---|---:|---:|---:|
| Constant | **1.02** | 274 | 243 |
| Setpoint held 1–300 s, then stepped | **1.09** | 271 | 236 |
| Linear ramp, +0.25 per point | 11.33 | 87 | 82 |
| Random walk at 0.1 resolution | 40.38 | 55 | 53 |
| Same walk, 5% of readings NaN | 42.90 | 48 | 47 |
| Sine at full double precision | 49.62 | 45 | 45 |
| Gaussian noise | 56.71 | 45 | 44 |
| Alternating `DBL_MAX` / `-denorm_min` (worst case) | 65.00 | 42 | 44 |

What the numbers say, the unfavourable parts included:

- **The best cases are as designed.** A regular clock and a held value each cost
  about one bit per point.
- **Jitter costs about 17 bits per timestamp.** With 1 ms of jitter on every
  sample, almost every delta-of-delta lands in the 14-bit bucket. That is 3.8×
  smaller than raw, and the rescaled buckets avoid the 32-bit escape the paper's
  widths would hit, but it is far from one bit. A source that stamps readings at
  scan time pays this.
- **Decimal readings are Gorilla's weak spot.** 75.3 has no exact binary form, so
  two readings 0.1 apart differ across most of the mantissa: 40 bits each.
- **A NaN costs its own two transitions, not the rest of the block.** A NaN
  differs from a reading in almost every bit, so the change into it and back out
  each open a window of about 62 bits. The paper's encoder then reuses that wide
  window for every later value it fits, which cost this series 52.44 bits per
  value. This encoder reuses a window only when that costs no more than opening
  one fitted to the change (11 header bits plus its width), so after a NaN the
  window narrows again. The NaN series now costs 2.5 bits more than the clean
  walk, against 10 before. The rule also takes 4.5 bits off the sine series and
  1.8 off the walk. It is decided in the encoder alone: the stream format and
  the decoder are unchanged.
- **Noise does not compress**, and the alternating worst case comes out larger
  than raw, as the spec predicted.

The ~1.4 bytes/point hypothesis below holds only for held or stepped values on a
regular clock. Whether real telemetry looks like that is Phase 8's question.

### Full benchmark (Phase 8)

*Not yet measured.* This section fills in at Phase 8 with results on the UCI
"Individual household electric power consumption" dataset — 2,075,259 real
one-minute meter readings — against SQLite, raw binary, and gzip baselines.

It will report bytes/point, ingest throughput at all three durability settings,
and query latency percentiles. **It will also report where `lode` loses**: noisy
high-entropy series where XOR finds nothing, point lookups, and small databases
where SQLite's maturity wins outright. A benchmark table with no unfavourable rows
means the author either did not look or did not say.

The hypothesis under test is ~1.4 bytes/point against 16 bytes raw. Published
numbers will be measured, not predicted.

## Roadmap

**Part I — the engine.**

| Phase | Scope | Status |
|---|---|---|
| 0 | Build, CI, tooling | ✅ Complete |
| 1 | Bit I/O, timestamp + value codecs, fuzzing | ✅ Complete |
| 2 | WAL, memtable, crash recovery | ⬜ Next |
| 3 | Segment format, block index, parser fuzzing | ⬜ |
| 4 | Manifest, snapshots, merge iterator, public API | ⬜ |
| 5 | Compaction | ⬜ |
| 6 | Retention and deletes (tombstones) | ⬜ |
| 7 | Differential testing + filesystem fault injection | ⬜ |
| 8 | Benchmarks and measurement | ⬜ |

**Part II — surface.** CLI inspection tool, a demo surface, and a long-form
writeup. Begins only once Part I closes.

Every phase boundary is a coherent stopping point: `main` is always green, and the
project at any phase is a finished thing with smaller scope rather than a fragment.

## Testing

Correctness for a storage engine is not established by example-based tests. The
suite is built around the failures that actually occur:

| Layer | What it establishes |
|---|---|
| Property | Bit-exact round-trips, including NaN, ±0.0, denormals, compared as bit patterns rather than as `double` |
| Golden file | The on-disk format cannot change silently |
| Fuzz | No parser crashes, hangs, or allocates from an unvalidated length |
| Crash injection | `SIGKILL` swept across the write path; acknowledged points always recovered, unacknowledged ones never invented |
| Thread sanitizer | Snapshot isolation holds under real races |

## License

MIT — see [LICENSE](LICENSE).
