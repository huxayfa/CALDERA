# Technical Risk Assessment

| # | Risk | Likelihood | Impact | Mitigation | Status |
|---|---|---|---|---|---|
| R1 | Measurement noise from laptop power management, turbo and background load | high | high | medians over repetitions, warm-up, optional worker pinning, machine context recorded with every run, relative comparisons within one session | active |
| R2 | SMT and 4-core limit distort scaling curves | certain | medium | document physical vs logical workers; treat >4 workers as SMT/oversubscription experiments | active |
| R3 | Single NUMA node makes NUMA work unmeasurable | certain | medium | simulated topology for logic tests; label all NUMA results; do not claim gains | active |
| R4 | Concurrency bugs in the task lifecycle (lost wakeups, double execution, leaked groups) | medium | high | invariant list (I1–I10), exactly-once counters in tests, TSan/ASan builds, stress tests | mitigated by tests |
| R5 | Work-stealing memory-ordering subtleties if implemented naively | high (when added) | high | do not call it lock-free without proof; start with a mutex-based stealer, then an audited Chase–Lev experiment | planned |
| R6 | Profiling overhead biases results | medium | medium | profiling on/off measured in the scheduling benchmark; overhead documented, not assumed | mitigated |
| R7 | Scope creep: too many subsystems, shallow results | high | high | phased roadmap, one vertical slice first, acceptance criteria per milestone | active |
| R8 | Benchmark flakiness in CI | high | low | CI runs correctness tests; performance numbers are recorded from dedicated runs, not gated in CI | active |
| R9 | Overclaiming in documentation | medium | high | reporting rules in `docs/benchmarking.md`; simulated vs measured labels; no hardware counters unless read | active |
| R10 | Platform-specific code (sysfs, affinity, POSIX) | medium | low | guarded by `#if defined(__linux__)` with fallbacks; documented target is Linux first | active |
| R11 | Memory growth of profiler records for long runs | medium | medium | per-worker logs, profiling can be disabled, bounded research runs, future sampling mode | active |
| R12 | Deadlock from blocking calls inside tasks | medium | high | nested parallel loops run inline; blocking-in-task documented unsupported; future caller participation | active |
