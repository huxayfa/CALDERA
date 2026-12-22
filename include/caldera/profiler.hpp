#pragma once

#include "caldera/common.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace caldera {

struct LatencyStats {
  std::uint64_t count = 0;
  double min_ns = 0;
  double mean_ns = 0;
  double p50_ns = 0;
  double p95_ns = 0;
  double p99_ns = 0;
  double max_ns = 0;

  // Sorts the provided samples in place.
  static LatencyStats from_samples(std::vector<double> samples);
};

struct WorkerProfile {
  WorkerId id = 0;
  std::uint64_t tasks = 0;
  double busy_ns = 0;
  double idle_ns = 0;
  double utilization = 0;
};

struct ProfileSummary {
  bool enabled = false;
  std::uint64_t tasks = 0;
  double makespan_ns = 0;
  double throughput_tasks_per_sec = 0;
  LatencyStats task_duration;
  LatencyStats queue_wait;
  std::vector<WorkerProfile> workers;
  double average_utilization = 0;
};

// Lock-free-on-the-record-path profiler: one log per worker, one writer each.
// Reading summaries/traces while workers are still writing is a data race by
// contract: call after wait_idle()/shutdown() (docs/runtime-design.md §9).
class Profiler {
public:
  Profiler(std::size_t worker_count, bool enabled);
  ~Profiler();

  Profiler(const Profiler&) = delete;
  Profiler& operator=(const Profiler&) = delete;

  bool enabled() const noexcept { return enabled_; }

  // Interns a task name. Thread-safe. Returns 0 for unnamed tasks.
  std::uint32_t intern(std::string_view name);

  // Called by exactly one worker for its own records.
  void record(WorkerId worker, TaskId task_id, std::uint32_t name_id,
              Clock::time_point enqueue, Clock::time_point start, Clock::time_point end);

  ProfileSummary summary() const;
  void write_trace_json(const std::string& path) const;
  void write_summary_json(const std::string& path) const;
  std::string report() const;

  std::size_t record_count() const;

private:
  struct Record {
    TaskId task_id = 0;
    WorkerId worker = 0;
    std::uint32_t name_id = 0;
    std::int64_t start_ns = 0;  // offset from epoch
    std::int64_t end_ns = 0;
    std::int64_t wait_ns = 0;
  };

  struct ThreadLog {
    std::vector<Record> records;
  };

  void for_each_record(const std::function<void(const Record&)>& fn) const;

  bool enabled_;
  Clock::time_point epoch_;
  std::vector<std::unique_ptr<ThreadLog>> logs_;
  mutable std::mutex names_mutex_;
  std::vector<std::string> names_;
};

}  // namespace caldera
