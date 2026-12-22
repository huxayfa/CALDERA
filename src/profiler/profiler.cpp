#include "caldera/profiler.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <limits>
#include <numeric>
#include <sstream>
#include <utility>

namespace caldera {
namespace {

double percentile_sorted(const std::vector<double>& sorted, double p) {
  if (sorted.empty()) {
    return 0.0;
  }
  if (sorted.size() == 1) {
    return sorted.front();
  }
  const double rank = p * static_cast<double>(sorted.size() - 1);
  const auto low = static_cast<std::size_t>(rank);
  const auto high = std::min(low + 1, sorted.size() - 1);
  const double fraction = rank - static_cast<double>(low);
  return sorted[low] * (1.0 - fraction) + sorted[high] * fraction;
}

std::string escape_json(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char c : text) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        out.push_back(c);
        break;
    }
  }
  return out;
}

}  // namespace

LatencyStats LatencyStats::from_samples(std::vector<double> samples) {
  LatencyStats stats;
  stats.count = samples.size();
  if (samples.empty()) {
    return stats;
  }
  std::sort(samples.begin(), samples.end());
  stats.min_ns = samples.front();
  stats.max_ns = samples.back();
  const double sum = std::accumulate(samples.begin(), samples.end(), 0.0);
  stats.mean_ns = sum / static_cast<double>(samples.size());
  stats.p50_ns = percentile_sorted(samples, 0.50);
  stats.p95_ns = percentile_sorted(samples, 0.95);
  stats.p99_ns = percentile_sorted(samples, 0.99);
  return stats;
}

Profiler::Profiler(std::size_t worker_count, bool enabled)
    : enabled_(enabled), epoch_(Clock::now()) {
  logs_.reserve(worker_count);
  for (std::size_t i = 0; i < worker_count; ++i) {
    auto log = std::make_unique<ThreadLog>();
    log->records.reserve(4096);
    logs_.push_back(std::move(log));
  }
  names_.emplace_back();  // id 0: unnamed
}

Profiler::~Profiler() = default;

std::uint32_t Profiler::intern(std::string_view name) {
  if (!enabled_ || name.empty()) {
    return 0;
  }
  std::lock_guard<std::mutex> lock(names_mutex_);
  for (std::size_t i = 0; i < names_.size(); ++i) {
    if (names_[i] == name) {
      return static_cast<std::uint32_t>(i);
    }
  }
  names_.emplace_back(name);
  return static_cast<std::uint32_t>(names_.size() - 1);
}

void Profiler::record(WorkerId worker, TaskId task_id, std::uint32_t name_id,
                      Clock::time_point enqueue, Clock::time_point start,
                      Clock::time_point end) {
  if (!enabled_ || worker >= logs_.size()) {
    return;
  }
  const auto start_ns =
      std::chrono::duration_cast<std::chrono::nanoseconds>(start - epoch_).count();
  const auto end_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(end - epoch_).count();
  const auto wait_ns =
      std::chrono::duration_cast<std::chrono::nanoseconds>(start - enqueue).count();
  logs_[worker]->records.push_back(Record{task_id, worker, name_id, start_ns, end_ns, wait_ns});
}

void Profiler::for_each_record(const std::function<void(const Record&)>& fn) const {
  for (const auto& log : logs_) {
    for (const auto& record : log->records) {
      fn(record);
    }
  }
}

ProfileSummary Profiler::summary() const {
  ProfileSummary result;
  result.enabled = enabled_;

  std::vector<double> durations;
  std::vector<double> waits;
  result.workers.resize(logs_.size());

  std::int64_t first_start = std::numeric_limits<std::int64_t>::max();
  std::int64_t last_end = std::numeric_limits<std::int64_t>::min();

  for (std::size_t w = 0; w < logs_.size(); ++w) {
    WorkerProfile& worker = result.workers[w];
    worker.id = static_cast<WorkerId>(w);
    for (const auto& record : logs_[w]->records) {
      const double duration = static_cast<double>(record.end_ns - record.start_ns);
      durations.push_back(duration);
      waits.push_back(static_cast<double>(record.wait_ns));
      worker.tasks += 1;
      worker.busy_ns += duration;
      first_start = std::min(first_start, record.start_ns);
      last_end = std::max(last_end, record.end_ns);
    }
  }

  result.tasks = durations.size();
  if (result.tasks > 0) {
    result.makespan_ns = static_cast<double>(last_end - first_start);
  }

  double utilization_sum = 0.0;
  for (auto& worker : result.workers) {
    worker.utilization =
        result.makespan_ns > 0.0 ? worker.busy_ns / result.makespan_ns : 0.0;
    worker.idle_ns = std::max(0.0, result.makespan_ns - worker.busy_ns);
    utilization_sum += worker.utilization;
  }
  if (!result.workers.empty()) {
    result.average_utilization = utilization_sum / static_cast<double>(result.workers.size());
  }

  result.task_duration = LatencyStats::from_samples(std::move(durations));
  result.queue_wait = LatencyStats::from_samples(std::move(waits));
  result.throughput_tasks_per_sec =
      result.makespan_ns > 0.0 ? static_cast<double>(result.tasks) / (result.makespan_ns / 1e9)
                              : 0.0;
  return result;
}

std::size_t Profiler::record_count() const {
  std::size_t count = 0;
  for (const auto& log : logs_) {
    count += log->records.size();
  }
  return count;
}

void Profiler::write_trace_json(const std::string& path) const {
  std::vector<Record> records;
  for_each_record([&records](const Record& record) { records.push_back(record); });
  std::sort(records.begin(), records.end(),
            [](const Record& a, const Record& b) { return a.start_ns < b.start_ns; });

  std::vector<std::string> names;
  {
    std::lock_guard<std::mutex> lock(names_mutex_);
    names = names_;
  }

  std::ofstream out(path);
  if (!out) {
    throw CalderaError("cannot open trace file: " + path);
  }
  out << "[\n";
  bool first = true;
  for (const auto& record : records) {
    if (!first) {
      out << ",\n";
    }
    first = false;
    const std::string name =
        record.name_id < names.size() && !names[record.name_id].empty() ? names[record.name_id]
                                                                       : "task";
    const double ts_us = static_cast<double>(record.start_ns) / 1000.0;
    const double dur_us = static_cast<double>(record.end_ns - record.start_ns) / 1000.0;
    out << "  {\"name\":\"" << escape_json(name)
        << "\",\"cat\":\"task\",\"ph\":\"X\",\"ts\":" << std::fixed << std::setprecision(3) << ts_us
        << ",\"dur\":" << dur_us << ",\"pid\":1,\"tid\":" << record.worker << "}";
  }
  out << "\n]\n";
}

void Profiler::write_summary_json(const std::string& path) const {
  const ProfileSummary s = summary();
  std::ofstream out(path);
  if (!out) {
    throw CalderaError("cannot open summary file: " + path);
  }
  out << std::fixed << std::setprecision(3);
  out << "{\n";
  out << "  \"enabled\": " << (s.enabled ? "true" : "false") << ",\n";
  out << "  \"tasks\": " << s.tasks << ",\n";
  out << "  \"makespan_ns\": " << s.makespan_ns << ",\n";
  out << "  \"throughput_tasks_per_sec\": " << s.throughput_tasks_per_sec << ",\n";
  out << "  \"average_utilization\": " << s.average_utilization << ",\n";
  out << "  \"task_duration_ns\": {\"count\": " << s.task_duration.count
      << ", \"mean\": " << s.task_duration.mean_ns << ", \"p50\": " << s.task_duration.p50_ns
      << ", \"p95\": " << s.task_duration.p95_ns << ", \"p99\": " << s.task_duration.p99_ns
      << ", \"min\": " << s.task_duration.min_ns << ", \"max\": " << s.task_duration.max_ns
      << "},\n";
  out << "  \"queue_wait_ns\": {\"count\": " << s.queue_wait.count
      << ", \"mean\": " << s.queue_wait.mean_ns << ", \"p50\": " << s.queue_wait.p50_ns
      << ", \"p95\": " << s.queue_wait.p95_ns << ", \"p99\": " << s.queue_wait.p99_ns
      << ", \"min\": " << s.queue_wait.min_ns << ", \"max\": " << s.queue_wait.max_ns << "},\n";
  out << "  \"workers\": [";
  for (std::size_t i = 0; i < s.workers.size(); ++i) {
    const auto& worker = s.workers[i];
    if (i != 0) {
      out << ", ";
    }
    out << "{\"id\": " << worker.id << ", \"tasks\": " << worker.tasks
        << ", \"busy_ns\": " << worker.busy_ns << ", \"idle_ns\": " << worker.idle_ns
        << ", \"utilization\": " << worker.utilization << "}";
  }
  out << "]\n}\n";
}

std::string Profiler::report() const {
  const ProfileSummary s = summary();
  std::ostringstream out;
  out << std::fixed << std::setprecision(3);
  out << "CALDERA profile\n";
  out << "  enabled: " << (s.enabled ? "yes" : "no") << "\n";
  out << "  tasks: " << s.tasks << "\n";
  out << "  makespan: " << s.makespan_ns / 1e6 << " ms\n";
  out << "  throughput: " << s.throughput_tasks_per_sec / 1e3 << " k tasks/s\n";
  out << "  task duration [ns]: p50=" << s.task_duration.p50_ns
      << " p95=" << s.task_duration.p95_ns << " p99=" << s.task_duration.p99_ns
      << " mean=" << s.task_duration.mean_ns << "\n";
  out << "  queue wait   [ns]: p50=" << s.queue_wait.p50_ns << " p95=" << s.queue_wait.p95_ns
      << " p99=" << s.queue_wait.p99_ns << " mean=" << s.queue_wait.mean_ns << "\n";
  out << "  average worker utilization: " << s.average_utilization * 100.0 << " %\n";
  for (const auto& worker : s.workers) {
    out << "    worker " << worker.id << ": tasks=" << worker.tasks
        << " busy=" << worker.busy_ns / 1e6 << " ms util=" << worker.utilization * 100.0 << " %\n";
  }
  return out.str();
}

}  // namespace caldera
