#pragma once

#include "caldera/common.hpp"
#include "caldera/profiler.hpp"
#include "caldera/scheduler.hpp"
#include "caldera/task.hpp"
#include "caldera/topology.hpp"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

namespace caldera {

// True on threads owned by a CALDERA worker pool.
extern thread_local bool t_worker_thread;

struct TaskOptions {
  TaskPriority priority = TaskPriority::normal;
  std::string name;
  // If set, the runtime adds one count at submission and the task releases it
  // exactly once at completion (invariant I3).
  std::shared_ptr<TaskGroup> group;
};

class Runtime {
public:
  explicit Runtime(Config config = {});
  ~Runtime();

  Runtime(const Runtime&) = delete;
  Runtime& operator=(const Runtime&) = delete;

  const Config& config() const noexcept { return config_; }
  std::uint32_t worker_count() const noexcept { return config_.worker_count; }
  const Topology& topology() const noexcept { return topology_; }
  Profiler& profiler() noexcept { return profiler_; }
  const Profiler& profiler() const noexcept { return profiler_; }

  // Enqueues a task. Throws CalderaError if the runtime is shutting down.
  TaskHandle submit(std::function<void()> fn, TaskOptions options = {});

  template <typename T>
  Future<T> submit_value(std::function<T()> fn, TaskOptions options = {}) {
    static_assert(!std::is_void_v<T>, "use submit() for void tasks");
    auto promise = std::make_shared<Promise<T>>();
    auto future = promise->get_future();
    submit(
        [fn = std::move(fn), promise]() mutable {
          try {
            promise->set_value(fn());
          } catch (...) {
            promise->set_exception(std::current_exception());
          }
        },
        std::move(options));
    return future;
  }

  SchedulerStats scheduler_stats() const;
  void wait_idle();
  void shutdown();

private:
  void worker_loop(WorkerId id);
  int placement_cpu(WorkerId id) const noexcept;
  void start_workers();
  void notify_idle_if_last();

  Config config_;
  Topology topology_;
  std::unique_ptr<Scheduler> scheduler_;
  Profiler profiler_;
  std::vector<std::thread> workers_;
  std::vector<int> placement_cpus_;
  std::atomic<TaskId> next_task_id_{1};
  std::atomic<std::uint64_t> outstanding_{0};
  bool accepting_ = true;  // guarded by admission_mutex_
  mutable std::shared_mutex admission_mutex_;
  mutable std::mutex idle_mutex_;
  std::condition_variable idle_cv_;
  mutable std::mutex lifecycle_mutex_;
  bool shutdown_complete_ = false;
};

}  // namespace caldera
