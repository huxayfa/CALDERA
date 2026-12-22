#pragma once

#include "caldera/common.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace caldera {

inline constexpr std::size_t kDefaultAlignment = alignof(std::max_align_t);

struct AllocatorStats {
  std::uint64_t allocations = 0;
  std::uint64_t deallocations = 0;
  std::uint64_t bytes_in_use = 0;
  std::uint64_t peak_bytes_in_use = 0;
  std::uint64_t bytes_reserved = 0;
};

class Allocator {
public:
  virtual ~Allocator() = default;
  virtual void* allocate(std::size_t bytes, std::size_t alignment = kDefaultAlignment) = 0;
  virtual void deallocate(void* ptr, std::size_t bytes = 0) noexcept = 0;
  virtual const char* name() const noexcept = 0;
  virtual AllocatorStats stats() const noexcept { return {}; }
  virtual void release_unused() noexcept {}
};

// Thread-safe general-purpose allocator. Default of the runtime.
class SystemAllocator final : public Allocator {
public:
  void* allocate(std::size_t bytes, std::size_t alignment = kDefaultAlignment) override;
  void deallocate(void* ptr, std::size_t bytes = 0) noexcept override;
  const char* name() const noexcept override { return "system"; }
  AllocatorStats stats() const noexcept override;

private:
  std::atomic<std::uint64_t> allocations_{0};
  std::atomic<std::uint64_t> deallocations_{0};
  std::atomic<std::uint64_t> bytes_in_use_{0};
  std::atomic<std::uint64_t> peak_bytes_in_use_{0};
};

// Fixed-size block pool. NOT thread-safe: one instance per thread/worker.
class PoolAllocator final : public Allocator {
public:
  explicit PoolAllocator(std::size_t block_size,
                         std::size_t alignment = kDefaultAlignment,
                         std::size_t blocks_per_chunk = 256);
  ~PoolAllocator() override;

  PoolAllocator(const PoolAllocator&) = delete;
  PoolAllocator& operator=(const PoolAllocator&) = delete;

  void* allocate(std::size_t bytes, std::size_t alignment = kDefaultAlignment) override;
  void deallocate(void* ptr, std::size_t bytes = 0) noexcept override;
  const char* name() const noexcept override { return "pool"; }
  AllocatorStats stats() const noexcept override;

  std::size_t block_size() const noexcept { return block_size_; }

private:
  struct Chunk {
    void* base = nullptr;
    std::size_t bytes = 0;
  };

  void grow();

  std::size_t block_size_;
  std::size_t alignment_;
  std::size_t blocks_per_chunk_;
  void* free_list_ = nullptr;
  std::vector<Chunk> chunks_;
  std::uint64_t blocks_created_ = 0;
  std::uint64_t blocks_in_use_ = 0;
  std::uint64_t peak_blocks_in_use_ = 0;
  std::uint64_t allocations_ = 0;
  std::uint64_t deallocations_ = 0;
};

// Bump allocator over chunks. NOT thread-safe. reset() reuses memory in bulk.
class ArenaAllocator final : public Allocator {
public:
  explicit ArenaAllocator(std::size_t chunk_size = std::size_t{1} << 20);
  ~ArenaAllocator() override;

  ArenaAllocator(const ArenaAllocator&) = delete;
  ArenaAllocator& operator=(const ArenaAllocator&) = delete;

  void* allocate(std::size_t bytes, std::size_t alignment = kDefaultAlignment) override;
  void deallocate(void* ptr, std::size_t bytes = 0) noexcept override;
  const char* name() const noexcept override { return "arena"; }
  AllocatorStats stats() const noexcept override;

  void reset() noexcept;

private:
  struct Chunk {
    void* base = nullptr;
    std::size_t size = 0;
  };

  void add_chunk(std::size_t min_bytes);

  std::size_t chunk_size_;
  std::vector<Chunk> chunks_;
  std::size_t current_ = 0;
  std::size_t offset_ = 0;
  std::uint64_t allocations_ = 0;
  std::uint64_t bytes_in_use_ = 0;
};

// One PoolAllocator per worker: no cross-worker contention by construction.
class PerWorkerPools {
public:
  PerWorkerPools(std::size_t worker_count, std::size_t block_size,
                 std::size_t alignment = kDefaultAlignment,
                 std::size_t blocks_per_chunk = 256);

  PoolAllocator& get(WorkerId worker);
  const PoolAllocator& get(WorkerId worker) const;
  std::size_t size() const noexcept { return pools_.size(); }

private:
  std::vector<std::unique_ptr<PoolAllocator>> pools_;
};

}  // namespace caldera
