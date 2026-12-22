# CALDERA Architecture

**Status:** living document · v0 vertical slice implemented
**Date:** 2026-12-22
**Scope:** host-based multicore runtime. Accelerator and distributed backends are interfaces only in v0.

## 1. Mission

CALDERA is a research-oriented, low-level runtime for parallel workloads. It sits between
applications and hardware and owns work partitioning, scheduling, execution, memory, topology
awareness, communication, synchronization and measurement.

The project values, in order: correctness, reproducibility, transparent accounting, then
performance. No performance claim is made without a controlled experiment that another person
can repeat (`docs/benchmarking.md`).

## 2. Non-goals

- Not a product and not a replacement for OpenMP, TBB, Cilk or MPI.
- No distributed-scalability claims derived from single-machine threads.
- No hardware counters that were not actually read.
- No "lock-free" labels unless the implementation satisfies the algorithm's proof obligations.

## 3. Host baseline (discovered, not assumed)

CALDERA discovers topology at runtime. This development machine reports:

| Property | Value |
|---|---|
| CPU | Intel Core i5-8350U (Kaby Lake-R) |
| Cores / threads | 4 physical cores, SMT-2, 8 logical CPUs |
| Packages / NUMA | 1 package, 1 NUMA node |
| Caches | L1d 32 KiB/core, L1i 32 KiB/core, L2 256 KiB/core, L3 6 MiB shared |
| Memory | ~7.6 GiB RAM, single NUMA domain |
| OS | Fedora Linux, kernel 7.3.8 |
| Toolchain | GCC 16.2.1, Clang, CMake 4.3, Ninja |
| Optional | OpenMP present; MPI and hwloc absent |

Consequences for the research plan:

- **NUMA:** remote-memory effects cannot be measured on this host. The topology model has a
  simulated multi-node mode so placement logic can be tested, but simulated results will be
  labeled as such and never presented as measured NUMA gains.
- **Core count:** scaling beyond 4 workers crosses from physical cores into SMT siblings and then
  oversubscription. The scaling curves must be read with that in mind.
- **Laptop effects:** the `powersave` governor, turbo limits and shared background load add
  variance. Benchmarks take medians over repeated runs, optionally pin workers, and record the
  machine description with every result.

## 4. Layered architecture

| Layer | Contents | v0 status |
|---|---|---|
| L1 Hardware abstraction | `topology.hpp`: CPU/package/core/cache/NUMA model, affinity | sysfs discovery + simulated topologies |
| L2 Memory | `memory.hpp`: system, pool, arena, per-worker pools | implemented, benchmarked |
| L3 Workers & scheduling | `scheduler.hpp`: scheduler interface and centralized queue | centralized queue; per-worker, work stealing and static partition planned |
| L4 Task runtime | `task.hpp`, `runtime.hpp`: tasks, groups, handles, futures, cancellation | implemented |
| L5 Communication & sync | IPC, message framing, synchronization primitives | planned; v0 uses C++ standard primitives |
| L6 Profiling | `profiler.hpp`: per-task records, summaries, Chrome trace export | implemented |
| L7 Applications | benchmarks for compute, memory and scheduling | implemented |

Dependency rule: a layer may use lower layers, never higher ones. Benchmark workloads include
only the public API (`caldera/parallel.hpp`, `caldera/runtime.hpp`) and never scheduler internals.

## 5. Component dependency graph

```text
 L7  benchmarks / applications
          │
          ▼
 L4  parallel_for / parallel_reduce        (caldera/parallel.hpp)
          │
          ▼
 L4  Runtime  ────────────────┬───────────────────┐
          │                   │                   │
          ▼                   ▼                   ▼
 L3  Scheduler interface   L6 Profiler      L1 Topology
          │                   ▲                   │
          ▼                   │                   ▼
     Centralized queue   Task records       affinity, NUMA model
          │
          ▼
     Worker threads (std::thread)
          │
          ▼
     Task::run  ──►  TaskGroup / CompletionState / TaskHandle
```

Data flow of one submitted task:

```text
app → Runtime::submit → Task queued → worker acquires → Task::run
    → body executes → CompletionState + TaskGroup released
    → Profiler record → handle ready / group wait returns
```

## 6. Public API (v0)

```cpp
#include <caldera/runtime.hpp>
#include <caldera/parallel.hpp>

caldera::Runtime rt(caldera::Config{
    .worker_count = 8,
    .scheduler = caldera::SchedulerKind::centralized,
    .pin_workers = false,
    .profiling = true,
});

// Fire-and-forget with a completion handle.
auto handle = rt.submit([] { /* work */ });
handle.wait();

// Structured parallel loops (dynamic chunking through the scheduler).
caldera::parallel_for(rt, 1024, [](std::size_t i) { /* element i */ });

// Deterministic reduction: fixed chunk order regardless of execution timing.
double sum = caldera::parallel_reduce(rt, n, 0.0,
    [](std::size_t i) -> double { return f(i); },
    [](double a, double b) { return a + b; });

// Value future.
auto future = rt.submit_value<int>([] { return 42; });
int answer = future.get();

// Measurement.
caldera::SchedulerStats sched = rt.scheduler_stats();
caldera::ProfileSummary prof = rt.profiler().summary();
```

Applications never see the scheduler. The runtime facade is the only owner of worker threads.

## 7. Technology evaluation

| Concern | Option | Assessment | Decision |
|---|---|---|---|
| Language | **C++20** | Zero-cost abstractions, explicit memory ordering, templates for generic algorithms, HPC tooling | **selected** |
| | Rust | Excellent safety; but this project is explicitly about studying manual synchronization, memory ordering and measurement, and the HPC ecosystem here is C++ | not selected |
| | C | Minimal, but generic algorithms and RAII would be re-invented | not selected |
| Build | **CMake + Ninja + CTest** | Installed, standard, reproducible | **selected** |
| Test framework | GoogleTest | Not available offline; vendoring adds noise to a research repo | not selected |
| | **Minimal header-only harness** | Full control, no dependency | **selected** |
| Benchmark harness | Google Benchmark | Not available offline | not selected |
| | **Minimal CSV-emitting harness** | Reproducible raw data, analyzed in Python | **selected** |
| Threads | **std::thread** | Sufficient, portable; custom worker runtime built on top | **selected** |
| OpenMP | Installed | Useful later as an *external comparison baseline*, not as the runtime | deferred |
| MPI | Not installed | Optional communication backend in a later phase; socket IPC first | deferred |
| hwloc | Not installed | sysfs discovery now; optional hwloc backend later behind the same interface | deferred |
| Tracing | **Chrome trace JSON** | Open format, Perfetto-compatible | **selected** |
| Counters | perf | Available, permissions vary; used manually, never fabricated | deferred |

Rationale is recorded in `docs/decisions/`.

## 8. Core invariants

Detailed in `docs/runtime-design.md`. Summary:

- Every accepted task reaches exactly one terminal state.
- A task body executes at most once.
- A task's group is released exactly once, including cancellation and exceptions.
- Shutdown rejects new work and drains accepted work before workers exit.
- A worker writes only its own profiler log; logs are read only after synchronization.
- `parallel_for` returns only after every chunk has finished.

## 9. Known limitations (v0)

- Only the centralized scheduler exists; per-worker queues, work stealing and static partitioning
  are on the roadmap (`docs/roadmap.md`).
- No task dependency graph (DAG) yet.
- No caller participation: the submitting thread blocks while workers execute. Nested
  `parallel_for` inside a worker runs inline to avoid deadlock; general blocking inside tasks can
  still deadlock and is documented as unsupported.
- No inter-process or distributed communication backend.
- One NUMA node on this host; NUMA placement is only testable with the simulated topology.
- Profiling keeps every task record in memory; appropriate for research runs, not services.
