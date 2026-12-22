# Runtime Design: Task Lifecycle, Concurrency Model and Invariants

This document specifies the concurrency contract of the CALDERA task runtime. Any change to
`task.hpp`, `runtime.hpp` or `scheduler.hpp` must update this document.

## 1. Object ownership

| Object | Owner | Shared with | Lifetime rule |
|---|---|---|---|
| `Runtime` | application | – | outlives workers and scheduler; not copyable |
| `Scheduler` | `Runtime` | – | destroyed after all workers joined |
| `Task` | scheduler queue, then worker | – | destroyed by the worker after execution |
| `CompletionState` | shared | `TaskHandle` | shared_ptr; last owner releases |
| `TaskControl` | shared | `TaskHandle`, `Task` | shared_ptr; carries the cancel flag |
| `TaskGroup` | caller | tasks | caller creates; each submitted task releases one count |
| `Future<T>::SharedState` | shared | `Promise<T>`, `Future<T>` | shared_ptr |
| `Profiler` | `Runtime` | – | one log per worker; worker `w` writes only log `w` |

Rule: a thread never writes another thread's profiler log. The main thread never writes worker logs.

## 2. Task lifecycle

```text
                 submit()                       acquire()                run() returns
  created ──────────────────▶ queued ──────────────────▶ running ──────────────────▶ completed
                                │                          │
                                │ cancel flag set          │ body throws
                                ▼                          ▼
                         acquired after cancel      completed (exception captured
                         → completed (cancelled)     in CompletionState, group released)
```

- The sole terminal transition is guarded by `Task::executed_`, a CAS on `std::atomic<bool>`.
  Even a bug that calls `run()` twice cannot execute the body twice.
- A cancelled task is still "executed" in the lifecycle sense: its body is skipped, its
  `CompletionState` is completed, and its group is released. Cancellation is not an error and does
  not make the handle throw.
- An exception from the body is stored in the `CompletionState` and rethrown by
  `TaskHandle::wait()`. The group is released in all cases. `TaskGroup::wait()` itself does not
  propagate task exceptions; `parallel_for`/`parallel_reduce` install their own error slot.

## 3. Invariants

The test suite (`tests/concurrency`, `tests/stress`) targets these:

- **I1 Terminal state.** Every accepted task reaches exactly one terminal state.
- **I2 At-most-once body.** A task body runs at most once (`executed_` CAS).
- **I3 Group release.** If a group is attached at submission, `done()` is called exactly once for
  that task: after normal completion, cancellation, or a body exception.
- **I4 Handle readiness.** A handle is ready exactly when its task is terminal.
- **I5 Shutdown.** After `shutdown()` begins, new submissions are rejected; work accepted before
  that point is executed before workers exit; the drain is observable in the counters.
- **I6 Profiler ownership.** Worker `w` writes only log `w`; logs are read only after the
  synchronization described in §6.
- **I7 Acquire contract.** `Scheduler::acquire` returns `nullptr` only after stop was requested
  *and* the queue is empty.
- **I8 Submission accounting.** If submission fails, outstanding-task accounting and the attached
  group are rolled back; nothing is lost and nothing waits forever.
- **I9 Idle.** `wait_idle()` returns only when the outstanding count is zero.
- **I10 Loop completion.** `parallel_for`/`parallel_reduce` return only after every submitted
  chunk has finished, including on error paths.

## 4. Memory-ordering model

The runtime uses C++ atomics with explicit orders. The table is the contract; "documented" means a
reviewer can check the code against it.

| Object | Operation | Order | Why |
|---|---|---|---|
| `TaskGroup::remaining_` | `fetch_add` | relaxed | only counts; no data published by adding |
| `TaskGroup::remaining_` | `fetch_sub` | acq_rel | release publishes the task's side effects; acquire lets the last finisher see all |
| `TaskGroup::remaining_` | wait predicate load | acquire | synchronizes with the release sequence of decrements |
| `Runtime::outstanding_` | `fetch_add` | relaxed | accounting only |
| `Runtime::outstanding_` | `fetch_sub` | acq_rel | same release-sequence argument as above |
| `Runtime::outstanding_` | wait predicate load | acquire | pairs with the final `fetch_sub` |
| `Task::executed_` | CAS | acq_rel / acquire load | single-execution guard and publication of body effects |
| `TaskControl::cancelled_` | store / load | relaxed | advisory flag; see §5 |
| Queue state | mutex | – | all queue mutation is under the scheduler mutex |
| Worker sleep/wake | condition variable | – | predicate checked under the mutex; no lost wakeups |
| `Profiler::enabled_` | immutable after construction | – | no atomic needed |

Condition-variable rule used throughout: the predicate is checked under the mutex, and the
notifier takes the mutex before `notify_all()` when the predicate is an atomic that it just
changed. This closes the check-then-sleep window.

## 5. Cancellation semantics

`TaskHandle::cancel()` sets an advisory flag. The worker observes it once, at the start of
`Task::run`. Guarantees:

- If the flag is observed, the body does not start.
- If the body has already started, cancellation does nothing; the body runs to completion.
- Cancellation is inherently racy with acquisition; a cancelled task may still have run if it was
  acquired first. Callers must not use cancellation as a data-visibility mechanism.
- The handle always becomes ready and any attached group is always released.

## 6. Shutdown protocol

```text
shutdown()
  1. take lifecycle mutex (idempotent, serialized)
  2. take admission mutex exclusively; set accepting = false; release
  3. wait until outstanding tasks == 0
  4. scheduler.request_stop()  → acquire drains remaining tasks, then returns nullptr
  5. join every worker
  6. clear workers, mark shutdown complete
```

Submission holds the admission mutex in shared mode across the check-and-enqueue, so no task can
be enqueued after step 2 starts. Steps 3–5 guarantee accepted work is never silently dropped.
The destructor calls `shutdown()` and must not throw.

`shutdown()` must not be called from a worker task; joining itself would deadlock.

## 7. Exception policy

- `Task::run` never lets an exception escape into the worker loop.
- Body exceptions are captured (`std::exception_ptr`) and rethrown by the owning handle.
- `parallel_for`/`parallel_reduce` capture the first chunk exception under a mutex, wait for all
  chunks, then rethrow. This keeps the group accounting intact.
- Construction and configuration errors throw `caldera::CalderaError`.

## 8. Blocking and nested parallelism

v0 policy:

- The submitting thread blocks while workers execute. It is not a worker, so it cannot make
  progress on its own tasks.
- `parallel_for`/`parallel_reduce` called *from a worker thread* execute inline on that thread.
  This prevents the classic nested-loop deadlock, at the cost of temporarily occupying a worker.
- Arbitrary blocking waits inside task bodies (for example waiting on a handle whose tasks cannot
  run because all workers are blocked) can deadlock. Unsupported in v0; a future milestone adds
  caller participation and dependency-aware waiting.

## 9. Profiling and its overhead

- Submission records one timestamp per task (queue-wait measurement).
- Workers record start/end timestamps per task into their private log.
- Name interning takes a mutex once per named submission when profiling is enabled.
- Profiling can be disabled per runtime (`Config::profiling`), and the scheduling benchmark
  measures the on/off difference rather than assuming it is negligible.
- Summaries and traces must be produced after `wait_idle()`/`shutdown()` (or at least after all
  tasks are known complete); reading while workers write is a data race by contract.
