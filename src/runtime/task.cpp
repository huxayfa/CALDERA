#include "caldera/task.hpp"

namespace caldera {

void Task::run() {
  bool expected = false;
  if (!executed_.compare_exchange_strong(expected, true, std::memory_order_acq_rel,
                                        std::memory_order_acquire)) {
    return;  // defensive: a task can never execute twice
  }

  std::exception_ptr error;
  if (!control_ || !control_->cancelled()) {
    try {
      fn_();
    } catch (...) {
      error = std::current_exception();
    }
  }

  fn_ = nullptr;  // release captures before waking waiters
  if (completion_) {
    completion_->complete(error);
  }
  if (group_) {
    group_->done();
  }
}

}  // namespace caldera
