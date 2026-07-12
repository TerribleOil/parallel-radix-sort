# parallel-radix-sort

[![CI](https://github.com/TerribleOil/parallel-radix-sort/actions/workflows/ci.yml/badge.svg)](https://github.com/TerribleOil/parallel-radix-sort/actions/workflows/ci.yml) [![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

The same radix sort, built five ways, to measure what parallelism models and
IPC mechanisms cost when the algorithm is held fixed.

The task is fixed: sort an array of 32-bit signed integers. What varies is
everything around it — how the work is split across workers, and how those
workers exchange data. One MSD binary radix sort runs behind five
interchangeable backends: a sequential reference, a POSIX-threads version, and
three process backends that divide the recursion over shared memory, pipes, or
TCP loopback sockets. Holding the algorithm constant is the point: whatever
differs in speed, memory, or scaling comes from the parallelism model and the
IPC mechanism, not from a smarter sort. The question is concrete — with the sort
held constant, what do shared memory, pipes, and sockets each cost and buy?

**What I found, in one line:** shared memory is fastest but pays about 2x memory
and the most run-to-run variance; sockets reach nearly the same throughput in a
shape that would survive crossing machines; the threads backend is the
cautionary case, capped near 1.3x by a single over-used lock. Numbers in
[Results](#results), reasoning in [Design decisions](#design-decisions).

The library ships with a correctness suite, a benchmark harness, and profiling
scripts.

## Architecture

One core does the sorting. Each backend decides only how the recursion is split
across workers and how those workers move data; they all reach the same
`sort(data, n, cfg)` entry point through one registry.

```mermaid
flowchart TD
    CLI["CLI / tests / bench"]
    CLI -->|"sort(data, n, cfg)"| REG["backend registry"]
    REG --> S["serial"]
    REG --> T["threads"]
    REG --> SM["shared-memory"]
    REG --> P["pipes"]
    REG --> SO["sockets"]
    S --> CORE["libradixsort: MSD binary radix + sign bias"]
    T --> CORE
    SM --> CORE
    P --> CORE
    SO --> CORE
    P --> WIRE["length-framed wire I/O"]
    SO --> WIRE
```

The core is a static library linked into every backend and run in-process, not a
separate service: the boxes under `registry` are call paths, not processes. The
only IPC boundary is `pipes` and `sockets` framing data through the shared wire
layer; `serial`, `threads`, and `shared-memory` never cross it.

## Quick start

```
git clone git@github.com:TerribleOil/parallel-radix-sort.git
cd parallel-radix-sort
make            # static library + CLI  ->  build/radix_sort
make test       # correctness suite, 4521 checks

# sort 10M signed integers on the fastest backend; -c self-checks the output
./build/radix_sort -b shared-memory -n 10000000 -d 4 -c
```

The full throughput and scaling sweep behind the figures in [Results](#results)
lives in [Benchmarking](#benchmarking); it runs for a few minutes, so it is a
deliberate step rather than part of this quick path.

## Algorithm

The sort partitions keys one bit at a time, from the most significant differing
bit down to bit 0 (most-significant-digit radix, radix 2). Signed order comes
from an order-preserving bias: the code flips each key's sign bit before sorting
and flips it back afterward, which maps `INT_MIN..INT_MAX` monotonically onto
`0..UINT32_MAX`. Every backend shares this core and this bias and differs only in
how it divides the recursion across workers.

## Backends

| name | mechanism |
|------|-----------|
| `serial` | sequential reference sort |
| `threads` | POSIX threads with a mutex-guarded worker budget |
| `shared-memory` | `fork()` over an anonymous `MAP_SHARED` region |
| `pipes` | `fork()` with length-framed messages over unnamed pipes |
| `sockets` | the same framing over TCP loopback sockets on ephemeral ports |

Each backend exposes the same `sort(data, n, cfg)` signature and registers in one
table, so the CLI, the tests, and the benchmark drive them through a single
interface.

## Build

You need a C11 compiler (gcc or clang) and pthreads.

```
make            # static library + CLI  ->  build/radix_sort
make test       # build and run the correctness suite
make bench      # build the benchmark harness
make clean
```

`make test SANITIZE=1` rebuilds under AddressSanitizer and UndefinedBehaviorSanitizer.

## Running

The CLI generates input from a seed or reads it from a file. Timing goes to
stderr, sorted output to `--output`.

```
./build/radix_sort -b shared-memory -n 10000000 -d 4 --range -2147483648:2147483647
./build/radix_sort -b threads -n 10000000 -t 4 -c     # -c verifies against the reference
./build/radix_sort --list
./build/radix_sort --help
```

## Correctness

`make test` links every backend and compares its output against an independent
oracle, libc `qsort` with a plain integer comparator. The oracle shares no code
with the radix sort's sign-bias path, so a sign-handling bug cannot slip through
by corrupting both sides of the comparison. The suite covers empty and
single-element inputs, duplicates, sorted and reverse-sorted runs, all-negative
and mixed-sign data, and the `INT_MIN`/`INT_MAX` extremes, including a fixed
`{INT_MAX, INT_MIN, -1, 0, 1}` case that an unsigned-only comparison orders
wrongly. It sweeps each backend across its parallelism knob to reach both the
worker-spawning path and the degrade-to-sequential path, and it checks generator
reproducibility and cross-backend agreement. The suite runs 4521 checks and
reports no leaks or undefined behaviour under ASan and UBSan.

## Benchmarking

`bench/run_bench.sh` sweeps the backends and writes two CSVs under
`bench/results/`: wall time against N, and wall time against the parallelism knob
at a fixed N. `bench/plot_bench.py` renders them.

```
make bench
./bench/run_bench.sh
python3 bench/plot_bench.py
```

Every row is one timed run with the schema
`backend,n,threads,depth,seed,run,time_sec,peak_rss_kb`. The harness times the
sort alone and regenerates identical input from the seed on each run, so runs
differ by measurement noise rather than by workload.

## Results

Measured on the machine in [MACHINE.md](MACHINE.md): 8 physical cores, 16 logical,
under WSL2. Throughput is the median over five runs; speedup is against the
sequential sort at 50M elements.

![Sort time and throughput as N grows](docs/scaling_vs_n.png)

| backend | throughput | speedup |
|---------|-----------|---------|
| `shared-memory` | ~37 M/s | 5.6x |
| `sockets` | ~34 M/s | 5.0x |
| `pipes` | ~26 M/s | 4.2x |
| `threads` | ~9 M/s | 1.3x |
| `serial` | ~7 M/s | 1.0x |

Three findings carry the story.

**The fork backends scale with the physical cores and then flatten.** Splitting
the recursion over processes reaches about 5.6x at depth 5 and levels off. The
sort streams the whole array on every partition pass, so it saturates memory
bandwidth once the worker count approaches the eight physical cores, and the eight
extra SMT threads add little to a bandwidth-bound pass.

![Speedup vs worker count and vs recursion depth](docs/scaling_vs_parallelism.png)

**The threads backend gains little and then regresses.** It peaks near 1.3x at two
to four workers and falls below the sequential sort at sixteen (0.96x). Profiling
shows the cause. At N = 1,000,000 the threads backend locks a single shared mutex
close to one million times, about once per element, because it guards a global
worker-budget counter at every partition node. That one mutex cache line bounces
between cores, and adding threads deepens the contention. The shared-memory
backend takes no hot-path lock (1 lock call on the same input) and coordinates
through `fork`/`waitpid` calls whose count is `O(2^depth)` and independent of N.
Reproduce the counts with `./bench/profile.sh locks`.

**The process backends cost about twice the memory.** The serial and threads
backends hold one array, 383 MB at 100M elements. The shared-memory backend keeps
a second copy in its mmap region, and the pipe and socket backends allocate
transfer and reply buffers, so all three peak near 750 to 765 MB. Measure with
`./bench/measure_mem.sh`.

## Design decisions

The project exists to compare parallelism models on identical work, so most of
its decisions defend the fairness of that comparison.

- **One core, swappable backends.** Every backend calls the same sort core
  through a single `sort(data, n, cfg)` interface and registry, so a run differs
  only in how the recursion is divided, never in the algorithm. That is what
  makes "shared memory vs message passing" one comparison rather than two
  unrelated programs.
- **Signed keys by an order-preserving bias.** Radix on raw two's-complement
  orders negatives after positives. Flipping the sign bit before the sort and
  back after maps `INT_MIN..INT_MAX` monotonically onto `0..UINT32_MAX`, so one
  unsigned pass sorts signed input correctly. The `{INT_MIN, INT_MAX, -1, 0, 1}`
  case is the one that catches an unsigned-only shortcut.
- **An oracle that shares no code with what it checks.** Correctness is verified
  against libc `qsort`, not against the serial radix. Had I used the serial radix
  as reference, a bug in the shared sign-bias path would corrupt both sides the
  same way and the test would still pass. A plain integer comparator has no such
  path. I confirmed it with a negative control: zeroing the bias makes the suite
  fail on signed input.
- **Framing and reliable I/O for the process backends.** Pipes and sockets carry
  each chunk as a length prefix followed by its payload, and every transfer loops
  over short reads and writes, because a pipe or socket can move fewer bytes than
  asked in one call. This framing layer is shared by both backends and is the
  single place a real distributed version would swap the host-endian payload for
  a portable encoding.
- **Honest numbers over flattering ones.** WSL2 adds real jitter to the process
  backends, so every figure is a median of five runs with the min–max band drawn
  on the plots instead of hidden. Where the hardware counters `perf` needs are
  unavailable under WSL2, the lock analysis runs on callgrind, which needs none.

The comparison is the lesson. Shared memory is the fastest backend but pays for
it in memory, a second copy in its mapped region at roughly 2x peak RSS, and in
run-to-run variance. The socket backend reaches nearly the same throughput in a
shape that would extend across machines. That tension, speed against memory and
local against distributable, is why the project keeps all four backends instead
of picking one.

## Limitations and future work

- The threads backend is the known weak point, and I left it exposed so the
  profiling would show why. It guards a global worker-budget counter with one
  mutex taken at every partition node, about once per element, and that single
  cache line bouncing between cores is what caps it near 1.3x. The fix is to
  spawn by recursion depth the way the fork backends do: hand the top levels
  their own subranges, then let each thread finish its piece with no shared
  state. The tests and benchmark already measure this, so the change can be made
  and re-measured with no new scaffolding.
- The wire protocol sends host-endian payloads by design, since the contract is
  loopback on one machine. The single conversion point for full endianness
  portability is marked in `src/wire/wire.c`.
- Natural extensions: input drawn from different distributions (uniform,
  clustered, already sorted), 64-bit keys, and reading real data from a file.

## Profiling and memory

```
./bench/measure_mem.sh            # peak RSS per backend via /usr/bin/time -v
MASSIF=1 ./bench/measure_mem.sh   # add a massif allocation timeline
./bench/profile.sh locks          # count synchronization calls (callgrind)
./bench/profile.sh hotspots shared-memory   # perf record + report
./bench/profile.sh stat threads             # perf hardware counters
```

`locks` runs on callgrind and needs no hardware counters, so it works under WSL2
where the PMU is often unavailable. `hotspots` and `stat` need perf; the script
prints the package to install when a tool is missing.

## Reproducibility

The generator is splitmix64 seeded from `--seed`, so one seed fixes the input
across runs and across backends. [MACHINE.md](MACHINE.md) records the hardware,
the OS, the compiler, and the sweep parameters. Store the commit next to any CSV
you keep:

```
git rev-parse --short HEAD
```

## Layout

```
include/radixsort/   public headers (radix, backend, util)
src/core/            sort core and sign-bias mapping
src/backends/        the five backends and the registry
src/wire/            length-framed I/O shared by pipes and sockets
apps/                CLI runner
tests/               correctness suite, oracle, assertion harness
bench/               benchmark harness, sweep and plot scripts
docs/                figures used in this README
```

## License

MIT. See [LICENSE](LICENSE).
