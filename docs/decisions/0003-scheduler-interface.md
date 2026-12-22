# ADR 0003: Scheduler Interface and First Strategy

**Status:** accepted · 2026-12-22

## Context

The runtime must support several scheduling strategies as experiments: centralized queue,
per-worker queues, work stealing, static partitioning. The task runtime should not know which
one is active, and benchmarks must compare them through one API.

## Decision

Define a narrow `Scheduler` interface (`submit`, `acquire`, `request_stop`, `stats`) owned by the
runtime. The worker loop only calls `acquire`. Implement the **centralized priority queue** first
as the reference strategy; add the others behind the same interface in later milestones.

## Rationale

- The interface is small enough to audit for race freedom.
- A centralized queue is the simplest correct baseline; it exposes mutex contention and gives
  the comparison points a meaning.
- `acquire` blocking in the scheduler keeps the worker loop trivial.
- `request_stop` + drain semantics preserve invariant I7 (accepted work is never dropped).

## Consequences

- Adding work stealing later will not touch the runtime or benchmarks.
- The scheduler owns queued tasks; the runtime owns outstanding-task accounting.
- Per-priority FIFO in v0 means strict priority (possible low-priority starvation), documented.
