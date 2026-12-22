#include "caldera/task.hpp"
#include "test_framework.hpp"

#include <atomic>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

using namespace caldera;

namespace {

std::shared_ptr<Task> make_task(TaskId id, Task::Fn fn,
                                std::shared_ptr<TaskGroup> group = nullptr,
                                std::shared_ptr<TaskControl> control = nullptr,
                                std::shared_ptr<CompletionState> completion = nullptr) {
  return std::make_shared<Task>(id, std::move(fn), TaskPriority::normal, std::move(group),
                                std::move(control), std::move(completion), 0, Clock::now());
}

}  // namespace

CALDERA_TEST(task_runs_body_once) {
  std::atomic<int> runs{0};
  auto task = make_task(1, [&] { runs.fetch_add(1); });
  task->run();
  task->run();  // defensive second call must not execute the body
  CHECK_EQ(runs.load(), 1);
  CHECK(task->executed());
}

CALDERA_TEST(cancelled_task_skips_body_but_completes) {
  auto control = std::make_shared<TaskControl>();
  auto group = std::make_shared<TaskGroup>(0);
  auto completion = std::make_shared<CompletionState>();
  std::atomic<int> runs{0};

  control->cancel();
  auto task = make_task(2, [&] { runs.fetch_add(1); }, group, control, completion);
  group->add(1);
  task->run();

  CHECK_EQ(runs.load(), 0);
  CHECK(group->ready());
  CHECK(completion->ready());
}

CALDERA_TEST(task_exception_reaches_waiter_and_group) {
  auto group = std::make_shared<TaskGroup>(0);
  auto completion = std::make_shared<CompletionState>();
  auto task = make_task(3, [] { throw std::runtime_error("boom"); }, group, nullptr, completion);
  group->add(1);
  task->run();

  CHECK(group->ready());
  bool threw = false;
  try {
    completion->wait();
  } catch (const std::runtime_error& error) {
    threw = std::string(error.what()) == "boom";
  }
  CHECK(threw);
}

CALDERA_TEST(task_group_waits_for_all_counts) {
  TaskGroup group(3);
  std::atomic<int> finished{0};
  std::thread t1([&] {
    group.done();
    finished.fetch_add(1);
  });
  std::thread t2([&] {
    group.done();
    finished.fetch_add(1);
  });
  group.done();
  t1.join();
  t2.join();
  group.wait();
  CHECK(group.ready());
  CHECK_EQ(finished.load(), 2);
}

CALDERA_TEST(future_value_and_exception) {
  Promise<int> promise;
  auto future = promise.get_future();
  std::thread producer([&] { promise.set_value(42); });
  CHECK_EQ(future.get(), 42);
  producer.join();

  Promise<int> failing;
  auto failed = failing.get_future();
  std::thread thrower([&] {
    failing.set_exception(std::make_exception_ptr(std::runtime_error("nope")));
  });
  bool threw = false;
  try {
    (void)failed.get();
  } catch (const std::runtime_error&) {
    threw = true;
  }
  thrower.join();
  CHECK(threw);
}
