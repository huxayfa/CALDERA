#pragma once

#include "caldera/task.hpp"

#include <cstdint>
#include <memory>

namespace caldera {

struct SchedulerStats {
  std::uint64_t submitted = 0;
  std::uint64_t acquired = 0;
  std::uint64_t queue_length = 0;
  std::uint64_t max_queue_length = 0;
  std::uint64_t worker_waits = 0;
};

// Scheduling strategy interface. The Runtime owns one Scheduler; workers only
// call acquire(). submit() may be called from any thread.
class Scheduler {
public:
  virtual ~Scheduler() = default;

  virtual const char* name() const noexcept = 0;

  // Takes ownership of the task. Must remain safe under concurrent producers.
  virtual void submit(TaskPtr task) = 0;

  // Blocks until a task is available. Returns nullptr only after
  // request_stop() and after the queue has been drained (invariant I7).
  virtual TaskPtr acquire(WorkerId worker) = 0;

  // Stops accepting new work into the worker loop; queued work is still drained.
  virtual void request_stop() = 0;

  virtual SchedulerStats stats() const = 0;
};

std::unique_ptr<Scheduler> make_scheduler(SchedulerKind kind);
std::unique_ptr<Scheduler> make_centralized_scheduler();

}  // namespace caldera
