#pragma once

#include "caldera/runtime.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace caldera {

struct ParallelOptions {
  // Iterations per task. 0 selects the runtime default (about 4 chunks per
  // worker, i.e. enough chunks for dynamic load balancing).
  std::size_t grain = 0;
  TaskPriority priority = TaskPriority::normal;
};

namespace detail {

inline std::size_t chunk_size_for(std::size_t n, std::uint32_t workers,
                                  std::size_t requested_grain) {
  if (requested_grain != 0) {
    return requested_grain;
  }
  const std::size_t target_chunks =
      std::max<std::size_t>(1, static_cast<std::size_t>(workers) * 4);
  const std::size_t chunk = (n + target_chunks - 1) / target_chunks;
  return std::max<std::size_t>(1, chunk);
}

}  // namespace detail

// Parallel loop over [0, n). Exceptions from the body are captured, all chunks
// are waited for, then the first exception is rethrown.
// Nested calls from a worker thread run inline to avoid deadlock (v0 policy).
template <typename Body>
void parallel_for(Runtime& runtime, std::size_t n, Body&& body,
                  ParallelOptions options = {}) {
  if (n == 0) {
    return;
  }
  if (t_worker_thread) {
    for (std::size_t i = 0; i < n; ++i) {
      body(i);
    }
    return;
  }

  const std::size_t chunk = detail::chunk_size_for(n, runtime.worker_count(), options.grain);
  const std::size_t chunks = (n + chunk - 1) / chunk;

  auto group = std::make_shared<TaskGroup>();
  auto error = std::make_shared<std::exception_ptr>();
  auto error_mutex = std::make_shared<std::mutex>();

  try {
    for (std::size_t c = 0; c < chunks; ++c) {
      const std::size_t begin = c * chunk;
      const std::size_t end = std::min(n, begin + chunk);
      runtime.submit(
          [&body, begin, end, error, error_mutex] {
            try {
              for (std::size_t i = begin; i < end; ++i) {
                body(i);
              }
            } catch (...) {
              std::lock_guard<std::mutex> lock(*error_mutex);
              if (!*error) {
                *error = std::current_exception();
              }
            }
          },
          TaskOptions{
              .priority = options.priority, .name = "parallel_for", .group = group});
    }
  } catch (...) {
    // Some chunks may already be queued: wait for them before propagating.
    group->wait();
    throw;
  }

  group->wait();
  if (*error) {
    std::rethrow_exception(*error);
  }
}

// Deterministic parallel reduction: each chunk reduces in index order and the
// partial results are combined in chunk order, so the result does not depend
// on scheduling timing (for a given chunking).
template <typename T, typename Body, typename Reduce>
T parallel_reduce(Runtime& runtime, std::size_t n, T identity, Body&& body,
                  Reduce&& reduce, ParallelOptions options = {}) {
  if (n == 0) {
    return identity;
  }
  if (t_worker_thread) {
    T acc = identity;
    for (std::size_t i = 0; i < n; ++i) {
      acc = reduce(acc, body(i));
    }
    return acc;
  }

  const std::size_t chunk = detail::chunk_size_for(n, runtime.worker_count(), options.grain);
  const std::size_t chunks = (n + chunk - 1) / chunk;

  std::vector<T> partials(chunks, identity);
  auto group = std::make_shared<TaskGroup>();
  auto error = std::make_shared<std::exception_ptr>();
  auto error_mutex = std::make_shared<std::mutex>();

  try {
    for (std::size_t c = 0; c < chunks; ++c) {
      const std::size_t begin = c * chunk;
      const std::size_t end = std::min(n, begin + chunk);
      runtime.submit(
          [&body, &reduce, &partials, c, begin, end, identity, error, error_mutex] {
            try {
              T local = identity;
              for (std::size_t i = begin; i < end; ++i) {
                local = reduce(local, body(i));
              }
              partials[c] = std::move(local);
            } catch (...) {
              std::lock_guard<std::mutex> lock(*error_mutex);
              if (!*error) {
                *error = std::current_exception();
              }
            }
          },
          TaskOptions{
              .priority = options.priority, .name = "parallel_reduce", .group = group});
    }
  } catch (...) {
    group->wait();
    throw;
  }

  group->wait();
  if (*error) {
    std::rethrow_exception(*error);
  }

  T total = identity;
  for (auto& partial : partials) {
    total = reduce(std::move(total), std::move(partial));
  }
  return total;
}

}  // namespace caldera
