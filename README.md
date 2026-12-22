# CALDERA

[![CI](https://github.com/huxayfa/CALDERA/actions/workflows/ci.yml/badge.svg)](https://github.com/huxayfa/CALDERA/actions/workflows/ci.yml)
![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)
![CMake](https://img.shields.io/badge/build-CMake%20%2B%20Ninja-informational.svg)
![Sanitizers](https://img.shields.io/badge/sanitizers-ASan%20%7C%20UBSan%20%7C%20TSan-brightgreen.svg)
[![License: MIT](https://img.shields.io/badge/license-MIT-yellow.svg)](LICENSE)
![Platform](https://img.shields.io/badge/platform-Linux-lightgrey.svg)

**A research-oriented HPC runtime for parallel workloads: task scheduling, work partitioning,
memory, topology awareness, profiling and reproducible measurement.**

CALDERA is an educational/research implementation. It is not a replacement for OpenMP, TBB,
Cilk or MPI, and it makes no performance claims without stored experimental evidence.

**Status:** v0 vertical slice complete and measured (see [Roadmap status](#roadmap-status)).
Built and tested on a 4-core / 8-thread Intel laptop; every result in this repository is labeled
with the machine that produced it.

---

## Highlights

- **Task-based multicore runtime** with priorities, cancellation, task groups, completion
  handles and value futures.
- **Measured, not assumed:** every performance statement is backed by raw CSV stored in
  `experiments/raw/` and a report generated from it.
- **Documented concurrency contract:** ownership model, invariants I1–I10 and a memory-ordering
  table in `docs/runtime-design.md`.
- **Deterministic reductions:** `parallel_reduce` combines chunk partials in a fixed order, so
  results are bit-identical across runs for a given chunking.
- **Sanitizer-clean:** ASan, UBSan and TSan pass in addition to the Release test suite (CI matrix).
- **Hardware-aware:** CPU topology discovery from sysfs, simulated topologies for NUMA logic
  tests, best-effort worker affinity.
- **Observability:** per-worker profiler with P50/P95/P99 latencies, utilization and
  Chrome/Perfetto trace export.
- **Zero dependencies:** reproducible offline with a C++20 compiler, CMake and Python 3.

## Quick start

Requirements: Linux, CMake ≥ 3.24, Ninja (or Make), a C++20 compiler, Python 3 for analysis.

```bash
# Build and test
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure

# Run the standard benchmark matrix and generate a report
./scripts/run_experiments.sh

# Sanitizers (ASan, UBSan, TSan)
./scripts/run_sanitizers.sh
# On hosts where GCC's sanitizer runtimes are incomplete:
CALDERA_SAN_CXX=clang++ ./scripts/run_sanitizers.sh
```

Raw results land in `experiments/raw/<run>/` with the machine description, one CSV per
benchmark, and a generated `report.md`.

## Using the runtime

```cpp
#include <caldera/runtime.hpp>
#include <caldera/parallel.hpp>

caldera::Runtime rt(caldera::Config{.worker_count = 8});

// Task submission with completion handle and cancellation.
auto handle = rt.submit([] { /* work */ });
handle.wait();

// Structured parallel loops with dynamic chunking.
caldera::parallel_for(rt, 1024, [](std::size_t i) { /* element i */ });

// Deterministic reduction: chunk partials are combined in a fixed order.
double sum = caldera::parallel_reduce(rt, n, 0.0,
    [](std::size_t i) -> double { return f(i); },
    [](double a, double b) { return a + b; });

// Value future.
auto future = rt.submit_value<int>([] { return 42; });
int answer = future.get();

// Measurement.
auto prof = rt.profiler().summary();     // P50/P95/P99, utilization, throughput
rt.profiler().write_trace_json("trace.json");  // Chrome/Perfetto timeline
```

## Architecture

Layered design; applications only ever see the public API:

```text
L7 benchmarks / applications
L6 profiling  (per-task records, summaries, Chrome trace)
L5 synchronization & communication (v0: C++ standard primitives)
L4 task runtime (tasks, groups, handles, futures, cancellation, parallel algorithms)
L3 workers & scheduling (Scheduler interface, centralized queue implemented)
L2 memory (system / pool / arena / per-worker pools)
L1 hardware abstraction (topology discovery, simulated topologies, affinity)
```

Key documents:

| Document | Contents |
|---|---|
| `docs/architecture.md` | layers, dependency graph, API, technology comparison |
| `docs/runtime-design.md` | ownership, task lifecycle, invariants I1–I10, memory-ordering table |
| `docs/scheduler-design.md` | scheduler interface, centralized queue, planned strategies |
| `docs/memory-model.md` | allocator contracts, adoption policy |
| `docs/topology.md` | topology model, sysfs discovery, simulation |
| `docs/benchmarking.md` | methodology, metrics, threats to validity |
| `docs/roadmap.md` | phase status and next milestones |
| `docs/risks.md` | technical risk assessment |
| `docs/decisions/` | ADRs (language, harness, scheduler, allocators, profiling) |
| `docs/results-vertical-slice.md` | interpreted results of the first experiment run |

## Measured results (v0 vertical slice)

Host: Intel i5-8350U, 4 physical cores / 8 threads, 1 NUMA node, 6 MiB L3, Fedora, GCC 16.2.1,
`powersave` governor. Full raw data: `experiments/raw/vertical-slice-2026-12-22/`.

**Compute-bound (matrix multiply, n = 384, median of 5):**

| workers | time (ms) | GFLOP/s | speedup | efficiency |
|---|---|---|---|---|
| 0 (seq) | 28.49 | 3.97 | 1.00x | – |
| 1 | 29.67 | 3.82 | 0.96x | 0.96 |
| 2 | 14.67 | 7.72 | 1.94x | 0.97 |
| 4 | 9.36 | 12.10 | 3.04x | 0.76 |
| 8 | 8.34 | 13.58 | 3.42x | 0.43 |

Near-linear to 2 workers, ~3x on 4 physical cores, diminishing returns on SMT siblings.

**Memory-bound (triad stream, 128 MB arrays):** ~9.5 GB/s sequential, flat (9.5–10.4 GB/s)
across worker counts. The kernel is bandwidth-limited; extra workers add contention but no
bandwidth. This is reported as a finding, not a failure: it is exactly what a memory-bound
workload should show.

**Scheduling (no-op tasks, 200k per configuration):** per-task cost *rises* from 2.16 µs at
1 worker to 4.73 µs at 8 workers. The measured queue high-water mark collapses from ~82k tasks
(1 worker) to ~105 (8 workers) while worker wait episodes grow to ~1.19M: with many workers the
central queue is almost always empty, so nearly every submission pays a sleep/wakeup handoff.
This is direct evidence for the next milestone (per-worker queues and work stealing), not a
guess.

**Task granularity (`parallel_for`, 262144 elements):** at grain 1, throughput *regresses*
below one worker (0.89x at 2 workers); at grain 16384 it reaches 1.83x at 2 workers. Small tasks
are dominated by per-task overhead.

**Allocators:** steady-state churn is ~8 ns/op for the fixed-size pool vs ~64 ns/op for the
system allocator single-threaded. Under 4-thread churn, however, glibc's thread cache wins
(~166 M ops/s vs ~102 M ops/s for per-worker pools). This is why the runtime keeps the system
allocator by default: measured, not assumed (ADR-0004).

## Engineering properties

- **Documented concurrency contract:** ownership model, task lifecycle, invariants I1–I10 and a
  memory-ordering table (`docs/runtime-design.md`).
- **Exactly-once execution guard:** a CAS on the task state makes double execution impossible
  even if the lifecycle is misused.
- **Shutdown semantics:** submissions are rejected after shutdown starts and accepted work is
  drained before workers exit; the admission lock closes the submit/shutdown race.
- **Deterministic reductions:** chunk-local order plus fixed chunk-combination order makes
  `parallel_reduce` bit-identical across runs for a given chunking.
- **Honest instrumentation:** profiling can be disabled and its overhead is measured, not
  assumed; summaries expose P50/P95/P99 and per-worker utilization.
- **Sanitizers:** the suite passes ASan, UBSan and TSan (Clang runtimes) in addition to Release.
- **No third-party dependencies:** reproduce offline with just a C++20 toolchain and CMake.

## Repository layout

```text
CALDERA/
├── ABOUT.md                 project brief
├── README.md
├── LICENSE
├── CMakeLists.txt
├── include/caldera/         public API headers
├── src/
│   ├── runtime/             runtime facade, task lifecycle, common definitions
│   ├── scheduler/           scheduler interface + centralized queue
│   ├── memory/              allocator implementations
│   ├── topology/            sysfs discovery, simulated topologies, affinity
│   └── profiler/            per-task instrumentation and exports
├── tests/
│   ├── unit/                tasks, queue, allocators, topology, profiler
│   ├── integration/         parallel algorithms, runtime trace export
│   ├── concurrency/         exactly-once, cancellation, shutdown, randomized properties
│   └── stress/              million-task and repeated-lifecycle stress
├── benchmarks/              compute, memory and scheduling benchmarks (CSV output)
├── experiments/
│   ├── configurations/      experiment matrices
│   ├── raw/                 dated raw results + generated reports
│   └── analysis/            Python analysis (stdlib only)
├── scripts/                 experiment and sanitizer runners
├── docs/                    architecture, design, benchmarking, roadmap, ADRs
└── .github/workflows/ci.yml  build + tests + sanitizer jobs
```

## Roadmap status

| Phase | Status |
|---|---|
| 1 Architecture & ADRs | done |
| 2 Core runtime (worker pool, central queue, tasks, tests) | done |
| 3 Scheduling research (per-worker, stealing, static) | next |
| 4 Memory engineering | allocators + measurements done; integration pending evidence |
| 5 Topology | discovery/model/affinity done; placement experiments pending |
| 6 Synchronization & DAG dependencies | planned |
| 7 Communication (IPC, optional MPI) | planned |
| 8 Profiling | v0 done (records, summary, trace) |
| 9 Performance research | strong-scaling compute/memory/scheduling done; weak scaling next |
| 10 Portfolio release | docs + reproducible runner done; demo pending |

See `docs/roadmap.md` for the full plan and acceptance-criteria mapping.

## Limitations

- Single machine, single NUMA node: no NUMA or distributed-scaling claims. Simulated
  topologies exist for logic testing only.
- 4 physical cores: scaling beyond 4 workers enters SMT and then oversubscription.
- Laptop frequency/power management adds variance; benchmarks use warm-up + medians and record
  the governor with every run.
- The submitting thread blocks while workers execute; nested parallel loops run inline.
  Arbitrary blocking inside tasks is unsupported in v0.
- The profiler keeps all records in memory; intended for research runs, not services.
- Only the centralized scheduler exists today; its measured contention is the motivation for
  the next milestone.

## Citation

If you reference this project, see `CITATION.cff` (GitHub's *Cite this repository* button).

## License

MIT — see `LICENSE`.
