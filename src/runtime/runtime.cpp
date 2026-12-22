#include "caldera/runtime.hpp"

#include <algorithm>
#include <exception>
#include <shared_mutex>
#include <utility>

namespace caldera {

thread_local bool t_worker_thread = false;

namespace {

std::uint32_t resolve_worker_count(const Config& config) {
  if (config.worker_count != 0) {
    return config.worker_count;
  }
  const auto fallback = default_worker_count();
  return fallback == 0 ? 1 : fallback;
}

}  // namespace

Runtime::Runtime(Config config)
    : config_(config),
      topology_(Topology::discover()),
      profiler_(resolve_worker_count(config), config.profiling) {
  config_.worker_count = resolve_worker_count(config_);
  scheduler_ = make_scheduler(config_.scheduler);
  placement_cpus_ = topology_.distinct_physical_cpus();
  start_workers();
}

Runtime::~Runtime() {
  try {
    shutdown();
  } catch (...) {
    // Destructors must not throw; shutdown is best effort here.
  }
}

void Runtime::start_workers() {
  workers_.reserve(config_.worker_count);
  try {
    for (std::uint32_t i = 0; i < config_.worker_count; ++i) {
      workers_.emplace_back([this, i] { worker_loop(i); });
    }
  } catch (...) {
    scheduler_->request_stop();
    for (auto& worker : workers_) {
      if (worker.joinable()) {
        worker.join();
      }
    }
    workers_.clear();
    throw;
  }
}

int Runtime::placement_cpu(WorkerId id) const noexcept {
  if (placement_cpus_.empty()) {
    return -1;
  }
  return placement_cpus_[id % placement_cpus_.size()];
}

void Runtime::notify_idle_if_last() {
  if (outstanding_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    std::lock_guard<std::mutex> lock(idle_mutex_);
    idle_cv_.notify_all();
  }
}

void Runtime::worker_loop(WorkerId id) {
  t_worker_thread = true;

  if (config_.pin_workers) {
    const int cpu = placement_cpu(id);
    if (cpu >= 0) {
      (void)pin_current_thread_to_cpu(cpu);  // best effort
    }
  }

  for (;;) {
    TaskPtr task = scheduler_->acquire(id);
    if (!task) {
      break;  // stop requested and queue drained
    }

    const auto start = Clock::now();
    task->run();
    const auto end = Clock::now();

    if (profiler_.enabled()) {
      profiler_.record(id, task->id(), task->name_id(), task->enqueue_time(), start, end);
    }
    task.reset();
    notify_idle_if_last();
  }

  t_worker_thread = false;
}

TaskHandle Runtime::submit(std::function<void()> fn, TaskOptions options) {
  if (!fn) {
    throw CalderaError("submit: empty task function");
  }

  // Shared admission: shutdown takes this exclusively, so no task can be
  // enqueued after the shutdown drain begins (docs/runtime-design.md §6).
  std::shared_lock<std::shared_mutex> admission(admission_mutex_);
  if (!accepting_) {
    throw CalderaError("submit: runtime is shutting down");
  }

  const std::uint32_t name_id = profiler_.intern(options.name);
  auto control = std::make_shared<TaskControl>();
  auto completion = std::make_shared<CompletionState>();
  auto group = options.group;
  TaskHandle handle(completion, control);

  if (group) {
    group->add(1);
  }
  outstanding_.fetch_add(1, std::memory_order_relaxed);
  try {
    auto task = std::make_unique<Task>(
        next_task_id_.fetch_add(1, std::memory_order_relaxed), std::move(fn), options.priority,
        std::move(options.group), std::move(control), std::move(completion), name_id, Clock::now());
    scheduler_->submit(std::move(task));
  } catch (...) {
    if (group) {
      group->done();
    }
    notify_idle_if_last();
    throw;
  }
  return handle;
}

SchedulerStats Runtime::scheduler_stats() const { return scheduler_->stats(); }

void Runtime::wait_idle() {
  std::unique_lock<std::mutex> lock(idle_mutex_);
  idle_cv_.wait(lock, [this] { return outstanding_.load(std::memory_order_acquire) == 0; });
}

void Runtime::shutdown() {
  std::lock_guard<std::mutex> lifecycle(lifecycle_mutex_);
  if (shutdown_complete_) {
    return;
  }

  {
    std::unique_lock<std::shared_mutex> admission(admission_mutex_);
    accepting_ = false;
  }

  wait_idle();
  scheduler_->request_stop();
  for (auto& worker : workers_) {
    if (worker.joinable()) {
      worker.join();
    }
  }
  workers_.clear();
  shutdown_complete_ = true;
}

}  // namespace caldera
