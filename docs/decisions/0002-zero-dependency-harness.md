# ADR 0002: Zero-Dependency Test and Benchmark Harness

**Status:** accepted · 2026-12-22

## Context

GoogleTest and Google Benchmark are idiomatic choices, but this environment is offline and
vendoring large third-party trees into a research repository adds noise. The test surface is
small: assertions, test registration, filtering, exit codes. The benchmark surface is smaller:
warm-up, repetitions, median, CSV output.

## Decision

Write a minimal test harness (`tests/test_framework.hpp/.cpp`) and a minimal benchmark harness
(`benchmarks/bench_common.hpp`) on top of the C++ standard library. Build with CMake + Ninja,
register tests with CTest. Emit benchmark data as CSV and analyze it with Python's standard
library.

## Rationale

- No network dependency; reproducible builds anywhere CMake and a C++20 compiler exist.
- Full control of output format (needed for the analysis pipeline).
- The harness is part of the artifact and is itself tested by use.

## Consequences

- We own the harness code; it stays intentionally small.
- If the project later needs richer benchmarking (statistical tests, more metrics), migrating to
  Google Benchmark is isolated in `bench_common.hpp`.
