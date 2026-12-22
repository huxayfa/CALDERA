# ADR 0004: Allocator Strategy

**Status:** accepted · 2026-12-22

## Context

The memory subsystem exists to study allocation cost, contention, fragmentation and locality.
A common failure mode in HPC projects is replacing the system allocator with a custom pool
without evidence and then claiming a speedup.

## Decision

- Keep `SystemAllocator` as the runtime default.
- Implement `PoolAllocator`, `ArenaAllocator` and `PerWorkerPools` behind the same interface.
- Measure first (`bench_allocator`), and adopt an allocator in a hot path only with a recorded
  before/after on a named metric.
- Do not claim NUMA-aware allocation on this host (single NUMA node).

## Rationale

Modern libc allocators are fast and thread-caching. Pools win in specific regimes (fixed-size
objects, per-thread hot paths); arenas win for bulk short-lived scratch. Only measurement can
say which applies to this runtime.

## Consequences

- v0 task objects still use the standard allocator; the pool experiment is a separate result.
- Any future integration must cite a stored raw CSV and an ADR update.
