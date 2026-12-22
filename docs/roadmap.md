# Implementation Roadmap

Status legend: **done** · **in progress** · **planned**

| Phase | Scope | Status |
|---|---|---|
| 1 | Architecture, technology evaluation, invariants, ADRs | done (this milestone) |
| 2 | Core runtime: worker pool, centralized queue, task lifecycle, tests | done (vertical slice) |
| 3 | Scheduling research: static, per-worker queues, work stealing, scheduling benchmarks | in progress (benchmark harness + centralized baseline done) |
| 4 | Memory engineering: pools, arena, per-worker pools, contention measurements | partially done (allocators + benchmark); integration pending measurement |
| 5 | Topology: sysfs discovery, affinity, NUMA model, placement experiments | partially done (discovery, model, affinity); experiments pending |
| 6 | Synchronization and dependencies: barriers, RW locks, DAG tasks, sanitizer runs | planned |
| 7 | Communication: process messaging, framing, optional MPI backend | planned |
| 8 | Profiling: structured instrumentation, traces, resource metrics | done for v0 (per-task records, summary, Chrome trace) |
| 9 | Performance research: strong/weak scaling, scheduler/memory comparisons | in progress (strong-scaling compute + memory + scheduling benchmarks) |
| 10 | Portfolio release: docs, reproducible configs, published results, demo | in progress (docs + reproducible runner) |

## Vertical slice (Milestone 1)

The first end-to-end slice is the acceptance gate for the runtime core:

```text
application submits tasks → runtime accepts → worker pool executes
→ results collected (handle/group/future) → profiler records
→ benchmark report (sequential baseline vs parallel)
```

Delivered with: centralized scheduler, task priorities, cancellation, task groups,
`parallel_for`, `parallel_reduce`, futures, profiler with P50/P95/P99 and utilization, Chrome
trace export, topology discovery, allocator experiments, unit/integration/concurrency/stress
tests, CSV benchmark harness and a Python analysis step.

## Next milestones (ordered)

1. **M2 – Scheduling research:** per-worker queues, work stealing, static partitioning; compare
   under uniform and skewed workloads; document contention and balance.
2. **M3 – Dependencies:** task graph with readiness tracking, cycle validation, completion
   propagation, and tests.
3. **M4 – Communication:** in-process message channel, then Unix-domain/TCP framed messaging with
   backpressure; measure latency/throughput and tail latency.
4. **M5 – NUMA/placement:** topology-aware worker placement on simulated topologies; document
   what cannot be measured on this host.
5. **M6 – Weak scaling + regression tracking:** per-worker constant problem sizes, stored
   baselines, regression thresholds.
6. **M7 – Sanitizer and fault-injection hardening:** TSan/ASan/UBSan runs in CI, failure-mode
   tests (submission during shutdown, cancellation races, allocator exhaustion).

## Definition of done per milestone

1. Interfaces documented. 2. Implementation compiles warning-clean. 3. Tests pass. 4. Relevant
experiment run and raw data stored. 5. Documentation and status updated. 6. Claims supported by
evidence only.

## Final acceptance criteria mapping

| Criterion | Status |
|---|---|
| Builds from a clean environment | yes (CMake + Ninja, no external deps) |
| Executes parallel workloads | yes |
| Configurable worker pools | yes |
| Multiple scheduling strategies | interface + centralized; others planned |
| Working work-stealing experiment | planned (M2) |
| Tested memory subsystem | allocators tested; integration pending |
| Models or discovers hardware topology | discovers sysfs + simulated model |
| Profiling instrumentation | yes |
| Compute, memory and communication benchmarks | compute + memory + scheduling; communication planned |
| Reproducible strong/weak scaling | strong scaling harness; weak scaling planned |
| Concurrency and integration tests | yes |
| Architecture and trade-offs documented | yes |
