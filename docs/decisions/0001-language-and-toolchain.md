# ADR 0001: Primary Implementation Language

**Status:** accepted · 2026-12-22

## Context

CALDERA is a low-level HPC runtime: it needs explicit atomics and memory ordering, OS-level
affinity, precise control of allocation, templates for zero-cost generic algorithms, and
first-class tooling (sanitizers, perf, debuggers) on Linux. The project is also an educational
research artifact where manual synchronization must be visible and analyzable.

Options: C, C++, Rust.

## Decision

Use **C++20** for the runtime, tests and benchmarks. Use **Python 3** only for experiment
analysis, and shell for orchestration.

## Rationale

- C++20 gives RAII, `std::atomic` with explicit memory orders, `std::thread`,
  `std::condition_variable`, templates and concepts without a runtime tax.
- The HPC ecosystem (OpenMP, MPI, hwloc, perf integration) is C/C++-first; future optional
  backends integrate naturally.
- Manual synchronization is central to the research questions; Rust's borrow checker would be a
  different, also interesting study, but it would reshape the experiments rather than measure
  the runtime designs.
- C would force re-inventing generic containers and type-safe task payloads without a benefit
  for this project.

## Consequences

- The developer is responsible for lifetime and data-race discipline; the invariant list and
  sanitizer runs are mandatory, not optional.
- Python is used only outside the measured path.
