# Scheduler Design

## 1. Interface

```cpp
struct SchedulerStats {
  std::uint64_t submitted, acquired, queue_length, max_queue_length, worker_waits;
};

class Scheduler {
public:
  virtual ~Scheduler() = default;
  virtual const char* name() const noexcept = 0;
  virtual void submit(TaskPtr task) = 0;       // takes ownership
  virtual TaskPtr acquire(WorkerId worker) = 0; // blocks; nullptr after drain+stop
  virtual void request_stop() = 0;
  virtual SchedulerStats stats() const = 0;
};
```

The runtime owns the scheduler; workers only call `acquire`. `submit` may be called from any
thread. `acquire` may be called from worker threads only (in tests, from any thread acting as an
acquirer).

## 2. Centralized queue (v0, implemented)

Design:

- One mutex, one condition variable, three FIFO deques (one per priority: high, normal, low).
- `submit`: lock, push to the priority deque, update current/max queue length, unlock, notify one.
- `acquire`: lock; while no work and not stopping, count a wait episode and sleep; pop from the
  highest non-empty priority deque (FIFO within a priority).
- `request_stop`: set the stopping flag under the lock, notify all. Acquire drains remaining
  tasks first, then returns `nullptr` (invariant I7).
- Priorities are strict: a low-priority task is delayed while higher-priority work exists. This
  can starve low priority under sustained load; documented, no aging in v0.

Properties:

- Simple, easy to reason about, one location for race checking.
- The single mutex is the contention point; the scheduling benchmark measures it.
- No fairness guarantee between priorities beyond FIFO within a level.

## 3. Planned strategies and hypotheses

Each strategy is an experiment, not a feature claim. Implemented only after the v0 slice is
green and measured.

| Strategy | Sketch | Hypothesis to test | Risk |
|---|---|---|---|
| Per-worker queues | Each worker owns a mutex-protected deque; submission round-robins or hashes | Less contention than one queue at high task rates; worse balance for non-uniform tasks | idle workers while others backlog |
| Work stealing | Per-worker deques; owner pushes/pops one end, idle workers steal from the other | Better balance than static/per-worker without central contention | subtle races; must be tested under TSan and stress |
| Static partition | Split the iteration space up front, one contiguous block per worker | Minimal scheduling overhead for uniform work | severe imbalance for non-uniform work |

Honesty rule: the v0 work-stealing milestone will not be described as lock-free unless the final
implementation actually satisfies the proof obligations (e.g. a Chase–Lev deque with a full
memory-ordering argument and reclamation story). A mutex-based stealer is a legitimate
experiment and will be labeled as such.

## 4. Metrics

- `submitted`, `acquired`: monotonic counters.
- `queue_length`: current tasks in the scheduler (sampled under lock for stats).
- `max_queue_length`: high-water mark; indicates backlog.
- `worker_waits`: number of times a worker had to sleep waiting for work. A proxy for idle
  episodes, not a full idle-time measurement (the profiler measures busy time per worker).
- Derived by benchmarks/analysis: throughput (tasks/s), per-task overhead (ns), utilization
  (profiler busy time / makespan), load imbalance (max worker busy / mean worker busy).

## 5. Testing strategy

- Deterministic unit tests with a single acquirer: priority order, FIFO within a priority, drain
  on stop, stats.
- Blocking acquire/wakeup with a producer thread.
- Integration: concurrent producers and workers; exactly-once execution counters; cancellation;
  shutdown drain.
- TSan build for the concurrency tests.
- Stress: high task counts with profiling disabled.
