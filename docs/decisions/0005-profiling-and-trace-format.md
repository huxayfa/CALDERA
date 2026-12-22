# ADR 0005: Profiling and Trace Format

**Status:** accepted · 2026-12-22

## Context

The runtime needs per-task measurements (duration, queue wait, worker) with low overhead and a
format that supports statistical analysis and timeline inspection.

## Decision

- Per-worker in-memory logs (one writer per log), no locking on the record path.
- Timestamps from `std::chrono::steady_clock`, stored as nanosecond offsets from a profiler epoch.
- Aggregate summaries expose count, mean, P50/P95/P99, min/max for task duration and queue wait,
  per-worker busy time and utilization.
- Export a Chrome trace JSON (`ph: "X"` complete events), openable in Perfetto/Chrome tracing,
  plus a machine-readable summary JSON.
- Profiling can be disabled per runtime; its overhead is measured in the scheduling benchmark.

## Rationale

- One writer per log removes the classic instrumentation lock (and the distortion it causes)
  while keeping the memory-ordering argument simple: logs are read only after task completion is
  synchronized.
- Chrome trace JSON is an open, widely supported timeline format; no custom viewer is needed.
- Percentiles matter more than averages for task runtimes (tail effects).

## Consequences

- Records are kept in memory for the whole run; long-running services would need sampling or
  streaming (documented limitation).
- Reading summaries concurrently with running workers is a documented data race by contract;
  call after `wait_idle()`/`shutdown()`.
