# lode

An embedded time-series storage engine in C++20, built for industrial sensor
telemetry.

[![CI](https://github.com/PlanetPuffer/lode/actions/workflows/ci.yml/badge.svg)](https://github.com/PlanetPuffer/lode/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

> **Status: in development.** Phase 0 of 8 complete — build, CI, and test
> infrastructure. The codecs are next. Roadmap and current state are below; this
> README is kept honest about what does and does not exist yet.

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

## Benchmarks

*Not yet measured.* This section fills in at Phase 5 with results on the UCI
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
| 1 | Bit I/O, timestamp + value codecs, fuzzing | ⬜ Next |
| 2 | WAL, memtable, crash recovery | ⬜ |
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
