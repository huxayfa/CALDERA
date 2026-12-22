#include "caldera/common.hpp"

#include <thread>

namespace caldera {

const char* to_string(TaskPriority priority) noexcept {
  switch (priority) {
    case TaskPriority::low:
      return "low";
    case TaskPriority::normal:
      return "normal";
    case TaskPriority::high:
      return "high";
  }
  return "unknown";
}

const char* to_string(SchedulerKind kind) noexcept {
  switch (kind) {
    case SchedulerKind::centralized:
      return "centralized";
    case SchedulerKind::per_worker:
      return "per_worker";
    case SchedulerKind::work_stealing:
      return "work_stealing";
    case SchedulerKind::static_partition:
      return "static_partition";
  }
  return "unknown";
}

std::uint32_t default_worker_count() noexcept {
  const auto count = std::thread::hardware_concurrency();
  return count == 0 ? 1 : count;
}

std::string version_string() { return "0.1.0"; }

}  // namespace caldera
