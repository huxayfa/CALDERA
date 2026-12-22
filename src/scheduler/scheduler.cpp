#include "caldera/scheduler.hpp"

#include <string>

namespace caldera {

std::unique_ptr<Scheduler> make_scheduler(SchedulerKind kind) {
  switch (kind) {
    case SchedulerKind::centralized:
      return make_centralized_scheduler();
    case SchedulerKind::per_worker:
    case SchedulerKind::work_stealing:
    case SchedulerKind::static_partition:
      break;
  }
  throw CalderaError(std::string("scheduler not implemented yet: ") + to_string(kind));
}

}  // namespace caldera
