#include "caldera/memory.hpp"

#include <algorithm>
#include <cstdlib>
#include <new>
#include <utility>

namespace caldera {
namespace {

bool is_power_of_two(std::size_t value) noexcept {
  return value != 0 && (value & (value - 1)) == 0;
}

std::size_t round_up(std::size_t value, std::size_t multiple) noexcept {
  return ((value + multiple - 1) / multiple) * multiple;
}

// POSIX aligned allocation: the returned pointer is freed with std::free.
void* aligned_allocate(std::size_t bytes, std::size_t alignment) {
  if (bytes == 0) {
    bytes = 1;
  }
  alignment = std::max(alignment, sizeof(void*));
  if (!is_power_of_two(alignment)) {
    throw std::bad_alloc();
  }
  void* ptr = nullptr;
  if (posix_memalign(&ptr, alignment, bytes) != 0) {
    throw std::bad_alloc();
  }
  return ptr;
}

}  // namespace

// ---------------------------------------------------------------------------
// SystemAllocator
// ---------------------------------------------------------------------------

void* SystemAllocator::allocate(std::size_t bytes, std::size_t alignment) {
  void* ptr = aligned_allocate(bytes, alignment);
  allocations_.fetch_add(1, std::memory_order_relaxed);
  const auto in_use = bytes_in_use_.fetch_add(bytes, std::memory_order_relaxed) + bytes;
  auto peak = peak_bytes_in_use_.load(std::memory_order_relaxed);
  while (in_use > peak && !peak_bytes_in_use_.compare_exchange_weak(
                              peak, in_use, std::memory_order_relaxed)) {
  }
  return ptr;
}

void SystemAllocator::deallocate(void* ptr, std::size_t bytes) noexcept {
  if (!ptr) {
    return;
  }
  std::free(ptr);
  deallocations_.fetch_add(1, std::memory_order_relaxed);
  if (bytes != 0) {
    bytes_in_use_.fetch_sub(bytes, std::memory_order_relaxed);
  }
}

AllocatorStats SystemAllocator::stats() const noexcept {
  AllocatorStats result;
  result.allocations = allocations_.load(std::memory_order_relaxed);
  result.deallocations = deallocations_.load(std::memory_order_relaxed);
  result.bytes_in_use = bytes_in_use_.load(std::memory_order_relaxed);
  result.peak_bytes_in_use = peak_bytes_in_use_.load(std::memory_order_relaxed);
  result.bytes_reserved = result.bytes_in_use;
  return result;
}

// ---------------------------------------------------------------------------
// PoolAllocator
// ---------------------------------------------------------------------------

PoolAllocator::PoolAllocator(std::size_t block_size, std::size_t alignment,
                             std::size_t blocks_per_chunk)
    : alignment_(std::max(alignment, sizeof(void*))),
      blocks_per_chunk_(std::max<std::size_t>(1, blocks_per_chunk)) {
  if (!is_power_of_two(alignment_)) {
    throw CalderaError("PoolAllocator: alignment must be a power of two");
  }
  block_size_ = round_up(std::max(block_size, sizeof(void*)), alignment_);
}

PoolAllocator::~PoolAllocator() {
  for (const auto& chunk : chunks_) {
    std::free(chunk.base);
  }
}

void PoolAllocator::grow() {
  const std::size_t chunk_bytes = block_size_ * blocks_per_chunk_;
  void* base = aligned_allocate(chunk_bytes, alignment_);
  chunks_.push_back(Chunk{base, chunk_bytes});

  auto* cursor = static_cast<unsigned char*>(base);
  for (std::size_t i = 0; i < blocks_per_chunk_; ++i) {
    auto* block = cursor + i * block_size_;
    *reinterpret_cast<void**>(block) = free_list_;
    free_list_ = block;
  }
  blocks_created_ += blocks_per_chunk_;
}

void* PoolAllocator::allocate(std::size_t bytes, std::size_t alignment) {
  if (bytes > block_size_) {
    throw std::bad_alloc();
  }
  if (alignment > alignment_) {
    throw std::bad_alloc();
  }
  if (free_list_ == nullptr) {
    grow();
  }
  void* block = free_list_;
  free_list_ = *static_cast<void**>(block);
  ++blocks_in_use_;
  peak_blocks_in_use_ = std::max(peak_blocks_in_use_, blocks_in_use_);
  ++allocations_;
  return block;
}

void PoolAllocator::deallocate(void* ptr, std::size_t) noexcept {
  if (!ptr) {
    return;
  }
  *static_cast<void**>(ptr) = free_list_;
  free_list_ = ptr;
  --blocks_in_use_;
  ++deallocations_;
}

AllocatorStats PoolAllocator::stats() const noexcept {
  AllocatorStats result;
  result.allocations = allocations_;
  result.deallocations = deallocations_;
  result.bytes_in_use = blocks_in_use_ * block_size_;
  result.peak_bytes_in_use = peak_blocks_in_use_ * block_size_;
  for (const auto& chunk : chunks_) {
    result.bytes_reserved += chunk.bytes;
  }
  return result;
}

// ---------------------------------------------------------------------------
// ArenaAllocator
// ---------------------------------------------------------------------------

ArenaAllocator::ArenaAllocator(std::size_t chunk_size)
    : chunk_size_(std::max<std::size_t>(chunk_size, 4096)) {}

ArenaAllocator::~ArenaAllocator() {
  for (const auto& chunk : chunks_) {
    std::free(chunk.base);
  }
}

void ArenaAllocator::add_chunk(std::size_t min_bytes) {
  const std::size_t size = std::max(chunk_size_, min_bytes);
  void* base = aligned_allocate(size, kCacheLineBytes);
  chunks_.push_back(Chunk{base, size});
  current_ = chunks_.size() - 1;
  offset_ = 0;
}

void* ArenaAllocator::allocate(std::size_t bytes, std::size_t alignment) {
  if (bytes == 0) {
    bytes = 1;
  }
  alignment = std::max(alignment, alignof(std::max_align_t));
  if (!is_power_of_two(alignment)) {
    throw std::bad_alloc();
  }

  if (chunks_.empty() || current_ >= chunks_.size()) {
    add_chunk(bytes + alignment);
  }
  std::size_t aligned = round_up(offset_, alignment);
  if (aligned + bytes > chunks_[current_].size) {
    add_chunk(bytes + alignment);
    aligned = round_up(offset_, alignment);
  }

  void* result = static_cast<unsigned char*>(chunks_[current_].base) + aligned;
  offset_ = aligned + bytes;
  ++allocations_;
  bytes_in_use_ += bytes;
  return result;
}

void ArenaAllocator::deallocate(void* ptr, std::size_t) noexcept {
  // Bulk release only: reset().
  (void)ptr;
}

AllocatorStats ArenaAllocator::stats() const noexcept {
  AllocatorStats result;
  result.allocations = allocations_;
  result.deallocations = allocations_;  // logically released by reset
  result.bytes_in_use = bytes_in_use_;
  result.peak_bytes_in_use = bytes_in_use_;
  for (const auto& chunk : chunks_) {
    result.bytes_reserved += chunk.size;
  }
  return result;
}

void ArenaAllocator::reset() noexcept {
  current_ = 0;
  offset_ = 0;
  allocations_ = 0;
  bytes_in_use_ = 0;
}

// ---------------------------------------------------------------------------
// PerWorkerPools
// ---------------------------------------------------------------------------

PerWorkerPools::PerWorkerPools(std::size_t worker_count, std::size_t block_size,
                               std::size_t alignment, std::size_t blocks_per_chunk) {
  pools_.reserve(worker_count);
  for (std::size_t i = 0; i < worker_count; ++i) {
    pools_.push_back(std::make_unique<PoolAllocator>(block_size, alignment, blocks_per_chunk));
  }
}

PoolAllocator& PerWorkerPools::get(WorkerId worker) {
  if (worker >= pools_.size()) {
    throw CalderaError("PerWorkerPools: worker id out of range");
  }
  return *pools_[worker];
}

const PoolAllocator& PerWorkerPools::get(WorkerId worker) const {
  if (worker >= pools_.size()) {
    throw CalderaError("PerWorkerPools: worker id out of range");
  }
  return *pools_[worker];
}

}  // namespace caldera
