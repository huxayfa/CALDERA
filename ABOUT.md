# CALDERA — High-Performance Computing Runtime

> A low-level runtime for parallel workloads on multicore and distributed machines.

**Domain:** High-performance computing  
**Status:** Proposed research project  
**Project number:** 02 of 10

## About

CALDERA investigates the systems layer between applications and compute hardware: how work is partitioned, scheduled, moved, measured, and recovered. The project emphasizes reproducible benchmarks and transparent resource accounting rather than a graphical management interface.

## Core subsystems

- A parallel task runtime with worker pools, work queues, and work-stealing experiments.
- A memory subsystem that measures allocation cost, locality, and contention.
- A topology-aware scheduler model for cores, NUMA nodes, and accelerators.
- A communication layer for message passing between processes or nodes.
- A profiling subsystem for task duration, synchronization overhead, bandwidth, and utilization.
- A benchmark suite covering compute-bound, memory-bound, and communication-bound workloads.

## Engineering approach

Build the system incrementally from explicit interfaces and testable components. Keep the first version runnable in a simulator or emulator where practical. Document the target architecture, assumptions, invariants, failure modes, and known limitations. Prefer small measurable milestones over broad feature claims.

## Validation goals

- Strong and weak scaling across worker counts.
- Scheduling overhead and task throughput.
- Cache and NUMA locality effects.
- Communication overhead and tail latency.
- Reproducibility of benchmark results.

## Initial implementation direction

Use C or Rust for low-level components where appropriate, with Python or shell scripts only for test harnesses, tooling, and reproducible experiments. Keep hardware-specific code behind narrow interfaces. Add unit tests, integration tests, fault-injection tests, and benchmark scripts alongside each subsystem. Select the exact language, target, and build system after writing the first architecture note.

## Scope and limitations

Not a claim of outperforming established HPC runtimes. Comparisons must use documented workloads, hardware, compiler settings, and repeatable measurements.

## Suggested repository structure

```text
caldera/
├── ABOUT.md
├── docs/          # architecture, design decisions, threat/failure models
├── src/           # implementation
├── tests/         # unit, integration, and fault-injection tests
├── tools/         # build, debug, and experiment tooling
├── benchmarks/    # reproducible performance experiments
└── experiments/  # dated results and research notes
```

## First milestone

1. Write a one-page architecture note that defines the target, interfaces, invariants, and non-goals.
2. Build the smallest end-to-end vertical slice in a simulator or emulator.
3. Add automated tests for normal operation and at least one failure mode.
4. Publish reproducible build and test instructions with measured baseline results.

---

This document describes a project proposal. Capabilities should only be added to the resume after they have been implemented, tested, and supported by evidence.
