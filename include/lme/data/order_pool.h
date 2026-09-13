#pragma once

#include "lme/data/order_chunk.h"
#include "lme/types.h"

#include <cstring>
#ifdef __linux__
#include <numaif.h>
#include <sys/mman.h>
#else
#include <cstdlib> // For fallback malloc/free
#endif

namespace lme {

/// NUMA-aware, huge-page-backed memory pool for OrderChunks.
///
/// Design rationale:
///   - All chunks are pre-allocated via mmap to avoid heap allocation on the
///     hot path. Huge pages (1 GB) are attempted first for reduced TLB misses;
///     falls back to standard 4 KB pages with MAP_POPULATE.
///   - A free-stack provides O(1) allocation and deallocation without
///     fragmentation or linked-list pointer chasing.
///   - next_chunk_indices_ is stored out-of-band so that OrderChunk remains
///     exactly 64 bytes (one cache line) with no wasted space.
///   - NUMA binding ensures chunks stay on the local memory node for the
///     core running the matching engine thread.
class OrderPool {
public:
    OrderPool(uint32_t capacity, int numa_node = 0)
        : capacity_(capacity), free_top_(capacity) {
#ifdef __linux__
        // ── Allocate chunk pool (attempt 1 GB huge pages) ────────────────
        size_t pool_bytes = capacity_ * sizeof(OrderChunk);
        constexpr size_t kHugePageSize = 1ULL << 30;  // 1 GB
        size_t aligned_size =
            (pool_bytes + kHugePageSize - 1) & ~(kHugePageSize - 1);

        pool_ = static_cast<OrderChunk*>(
            mmap(nullptr, aligned_size, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB |
                     (30 << MAP_HUGE_SHIFT),
                 -1, 0));

        if (pool_ == MAP_FAILED) {
            // Fallback: standard pages with MAP_POPULATE for eager faulting
            pool_ = static_cast<OrderChunk*>(
                mmap(nullptr, pool_bytes, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0));
            pool_mmap_size_ = pool_bytes;
        } else {
            pool_mmap_size_ = aligned_size;
        }

        // ── NUMA bind ────────────────────────────────────────────────────
        unsigned long nodemask = (1UL << numa_node);
        mbind(pool_, pool_mmap_size_, MPOL_BIND, &nodemask,
              sizeof(nodemask) * 8, 0);

        // ── Allocate metadata arrays ─────────────────────────────────────
        size_t idx_bytes = capacity_ * sizeof(ChunkIdx);

        next_chunk_indices_ = static_cast<ChunkIdx*>(
            mmap(nullptr, idx_bytes, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0));

        free_stack_ = static_cast<ChunkIdx*>(
            mmap(nullptr, idx_bytes, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0));
#else
        // ── Fallback for Windows/Mac (No NUMA/Hugepages) ─────────────────
        (void)numa_node;
        size_t pool_bytes = capacity_ * sizeof(OrderChunk);
        pool_ = static_cast<OrderChunk*>(std::malloc(pool_bytes));
        pool_mmap_size_ = pool_bytes;

        size_t idx_bytes = capacity_ * sizeof(ChunkIdx);
        next_chunk_indices_ = static_cast<ChunkIdx*>(std::malloc(idx_bytes));
        free_stack_ = static_cast<ChunkIdx*>(std::malloc(idx_bytes));
#endif

        // ── Initialize ──────────────────────────────────────────────────
        for (uint32_t i = 0; i < capacity_; ++i) {
            free_stack_[capacity_ - 1 - i] = i;
            next_chunk_indices_[i] = kNullChunk;
        }
    }

    ~OrderPool() {
#ifdef __linux__
        munmap(pool_, pool_mmap_size_);
        munmap(next_chunk_indices_, capacity_ * sizeof(ChunkIdx));
        munmap(free_stack_, capacity_ * sizeof(ChunkIdx));
#else
        std::free(pool_);
        std::free(next_chunk_indices_);
        std::free(free_stack_);
#endif
    }

    // Non-copyable, non-movable (owns mmap'd memory)
    OrderPool(const OrderPool&) = delete;
    OrderPool& operator=(const OrderPool&) = delete;
    OrderPool(OrderPool&&) = delete;
    OrderPool& operator=(OrderPool&&) = delete;

    /// Allocate a chunk from the free stack. O(1).
    /// Caller must ensure the pool is not exhausted.
    __attribute__((always_inline)) inline ChunkIdx allocate() {
        return free_stack_[--free_top_];
    }

    /// Return a chunk to the free stack. O(1).
    __attribute__((always_inline)) inline void deallocate(ChunkIdx idx) {
        next_chunk_indices_[idx] = kNullChunk;
        free_stack_[free_top_++] = idx;
    }

    /// Get a mutable reference to the chunk at the given index.
    __attribute__((always_inline)) inline OrderChunk& get(ChunkIdx idx) {
        return pool_[idx];
    }

    /// Get the next-chunk index for linked-list traversal.
    __attribute__((always_inline)) inline ChunkIdx
    get_next(ChunkIdx idx) const {
        return next_chunk_indices_[idx];
    }

    /// Set the next-chunk index (linking two chunks).
    __attribute__((always_inline)) inline void set_next(ChunkIdx idx,
                                                        ChunkIdx next) {
        next_chunk_indices_[idx] = next;
    }

    /// Get a pointer to the next-chunk index (for software prefetching).
    __attribute__((always_inline)) inline const ChunkIdx*
    get_next_ptr(ChunkIdx idx) const {
        return &next_chunk_indices_[idx];
    }

    /// Returns the number of free chunks remaining.
    [[nodiscard]] uint32_t free_count() const { return free_top_; }

    /// Returns the total capacity of the pool.
    [[nodiscard]] uint32_t capacity() const { return capacity_; }

private:
    OrderChunk* pool_               = nullptr;
    ChunkIdx*   next_chunk_indices_ = nullptr;
    ChunkIdx*   free_stack_         = nullptr;
    uint32_t    capacity_           = 0;
    uint32_t    free_top_           = 0;
    size_t      pool_mmap_size_     = 0;
};

}  // namespace lme
