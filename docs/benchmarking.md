# Benchmarking Methodology

## 1. Principles

1. **Measurement before optimization.** Every optimization starts from a recorded baseline.
2. **Raw data is preserved.** Benchmarks emit CSV rows; analysis is a separate, rerunnable step.
3. **Machine context travels with results.** Each experiment directory contains `machine.txt`
   (CPU, kernel, compiler, governor, memory) next to the raw CSVs.
4. **No cherry-picking.** The runner records the full configuration matrix it executed.
5. **Medians, not bests.** The harness warms up, repeats and reports the median; per-run values
   remain in the raw file when emitted by the benchmark.
6. **Claims are bounded.** One 4-core laptop cannot demonstrate datacenter scaling or NUMA gains.

## 2. Harness

Each benchmark binary:

- accepts `--workers 1,2,4,8` (parallel worker counts), `--reps`, `--warmup`, `--pin`,
  `--size`, `--out FILE`;
- always measures a **sequential baseline** (recorded as `workers=0`);
- creates a fresh `Runtime` per worker count, warms up the kernel, then times `--reps`
  repetitions and reports the median;
- emits rows with the schema
  `benchmark,workers,param,metric,value,unit` (parameters use `;` instead of `,` to stay CSV-safe).

Warm-up covers page faults, first-touch allocation and scheduler start-up. Timed regions exclude
runtime construction and teardown unless the benchmark explicitly measures them.

## 3. Metrics

- **Speedup:** `S(p) = T(p=0) / T(p)` where `T(p=0)` is the sequential baseline.
- **Parallel efficiency:** `E(p) = S(p) / p`.
- **Throughput:** tasks per second, or GB/s for memory kernels, GFLOP/s for compute kernels
  (counted operations, not hardware counters).
- **Latency distributions:** P50/P95/P99 from the profiler's per-task records (task duration,
  queue wait).
- **Utilization:** per worker `busy / makespan`; the mean is reported.
- **Load imbalance:** `max(worker busy) / mean(worker busy)`.
- **Scheduling overhead:** measured no-op task cost (ns/task) and the profiling on/off delta.

Strong vs weak scaling:

- **Strong scaling:** fixed total problem size, increasing workers.
- **Weak scaling:** problem size per worker held constant. The v1 benchmark set covers strong
  scaling; weak scaling is added with the scaling-curve experiment runner in Phase 9 of the
  roadmap.

## 4. Benchmark inventory (v0)

| Category | Binary | Kernel | Notes |
|---|---|---|---|
| Compute | `bench_matmul` | dense double matrix multiply, i-k-j loop | N=384 by default, 3 matrices fit L3 |
| Memory | `bench_stream` | triad `a = b + 1.5 c` over large arrays | reports effective GB/s |
| Memory | `bench_allocator` | alloc/free latency, multithreaded contention | system vs pool vs arena |
| Scheduling | `bench_scheduling` | no-op task throughput, profiling on/off, grain sweep | exposes per-task overhead |

## 5. Protocol

```bash
scripts/run_experiments.sh
```

This builds Release, creates `experiments/raw/<timestamp>/`, writes `machine.txt`, runs every
benchmark with the standard matrix, and generates `report.md` via
`experiments/analysis/analyze.py`.

## 6. Threats to validity

- **Frequency scaling / turbo:** the laptop governor is `powersave`; absolute numbers vary with
  thermals. Relative comparisons use the same session and medians.
- **SMT:** beyond 4 workers, SMT siblings share execution units; speedup saturates and can
  regress. This is a finding, not a failure.
- **Background load:** shared desktops are noisy; worker pinning is available and recorded.
- **Small problem sizes:** task overhead dominates; the grain sweep makes this explicit.
- **Single NUMA node:** no NUMA claims will be made from this host.

## 7. Reporting rules

Every table in `README.md` or an experiment report is generated from a raw CSV stored under
`experiments/raw/`. Theoretical estimates (e.g. Amdahl's law curves) are clearly labeled and kept
separate from measured values.
