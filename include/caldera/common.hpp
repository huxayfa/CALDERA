#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace caldera {

using WorkerId = std::uint32_t;
using TaskId = std::uint64_t;
using Clock = std::chrono::steady_clock;

inline constexpr WorkerId kInvalidWorker = ~WorkerId{0};
inline constexpr std::size_t kCacheLineBytes = 64;

enum class TaskPriority : std::uint8_t { low = 0, normal = 1, high = 2 };
inline constexpr std::size_t kTaskPriorityLevels = 3;

constexpr std::size_t priority_index(TaskPriority priority) noexcept {
  return static_cast<std::size_t>(priority);
}

enum class SchedulerKind : std::uint8_t {
  centralized = 0,
  per_worker = 1,
  work_stealing = 2,
  static_partition = 3,
};

const char* to_string(TaskPriority priority) noexcept;
const char* to_string(SchedulerKind kind) noexcept;

struct Config {
  // Number of worker threads. 0 means "hardware concurrency".
  std::uint32_t worker_count = 0;
  SchedulerKind scheduler = SchedulerKind::centralized;
  bool pin_workers = false;
  bool profiling = true;
};

std::uint32_t default_worker_count() noexcept;
std::string version_string();

class CalderaError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

}  // namespace caldera
