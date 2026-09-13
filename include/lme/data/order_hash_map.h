#pragma once

#include "lme/types.h"

#ifdef __linux__
#include <sys/mman.h>
#else
#include <cstdlib>
#include <cstring>
#endif

namespace lme {

/// Result of an order lookup in the hash map.
struct OrderLocation {
    ChunkIdx chunk_idx = kNullChunk;
    uint32_t slot_idx  = 0;
    Price    price     = 0;
    Side     side      = Side::kBuy;
    bool     valid     = false;
};

/// Open-addressing hash map for O(1) order lookup by OrderId.
///
/// Design rationale:
///   - Linear probing with power-of-two capacity for branchless index
///     wrapping via bitmask.
///   - Backed by mmap for zero-initialised, pre-faulted memory.
///   - No heap allocation on insert/lookup — the entire table is allocated
///     once at construction.
///   - Designed for the cancel/amend hot path: given an OrderId, locate
///     the chunk, slot, price, and side in O(1) amortised time.
///   - Knuth backward-shift deletion ensures no tombstone pollution and
///     maintains optimal probe chain lengths.
class OrderHashMap {
public:
    explicit OrderHashMap(uint32_t min_capacity) {
        // Round up to next power of two (minimum 64)
        uint32_t cap = 64;
        while (cap < min_capacity) cap <<= 1;
        capacity_mask_ = cap - 1;
        capacity_threshold_ = (cap * 3) / 4;  // 75% maximum load factor

#ifdef __linux__
        table_ = static_cast<Entry*>(
            mmap(nullptr, cap * sizeof(Entry), PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0));
#else
        table_ = static_cast<Entry*>(std::malloc(cap * sizeof(Entry)));
#endif

        for (uint32_t i = 0; i < cap; ++i) {
            table_[i].order_id = kNullOrder;
        }
    }

    ~OrderHashMap() {
#ifdef __linux__
        munmap(table_, (capacity_mask_ + 1) * sizeof(Entry));
#else
        std::free(table_);
#endif
    }

    // Non-copyable, non-movable
    OrderHashMap(const OrderHashMap&) = delete;
    OrderHashMap& operator=(const OrderHashMap&) = delete;
    OrderHashMap(OrderHashMap&&) = delete;
    OrderHashMap& operator=(OrderHashMap&&) = delete;

    /// Insert or update an order's location. O(1) amortised.
    __attribute__((always_inline)) inline bool insert(OrderId id,
                                                      ChunkIdx chunk_idx,
                                                      uint32_t slot_idx,
                                                      Price price,
                                                      Side side) {
        if (__builtin_expect(size_ >= capacity_threshold_, 0)) {
            return false;
        }
        uint32_t idx = hash(id) & capacity_mask_;
        while (table_[idx].order_id != kNullOrder &&
               table_[idx].order_id != id) {
            idx = (idx + 1) & capacity_mask_;
        }
        if (table_[idx].order_id == kNullOrder) {
            ++size_;
        }
        table_[idx].order_id  = id;
        table_[idx].chunk_idx = chunk_idx;
        table_[idx].slot_idx  = slot_idx;
        table_[idx].price     = price;
        table_[idx].side      = side;
        return true;
    }

    /// Look up an order's location. O(1) amortised.
    [[nodiscard]] __attribute__((always_inline)) inline OrderLocation
    get(OrderId id) const {
        uint32_t idx = hash(id) & capacity_mask_;
        while (table_[idx].order_id != kNullOrder) {
            if (table_[idx].order_id == id) {
                return {table_[idx].chunk_idx, table_[idx].slot_idx,
                        table_[idx].price, table_[idx].side, true};
            }
            idx = (idx + 1) & capacity_mask_;
        }
        return {kNullChunk, 0, 0, Side::kBuy, false};
    }

    /// Remove an order from the map using Knuth's backward-shift deletion. O(1) amortised.
    __attribute__((always_inline)) inline void remove(OrderId id) {
        uint32_t idx = hash(id) & capacity_mask_;
        while (table_[idx].order_id != kNullOrder) {
            if (table_[idx].order_id == id) {
                uint32_t curr = idx;
                uint32_t next = (curr + 1) & capacity_mask_;
                while (table_[next].order_id != kNullOrder) {
                    uint32_t natural_slot =
                        hash(table_[next].order_id) & capacity_mask_;
                    bool between = false;
                    if (curr <= next) {
                        between = (curr < natural_slot && natural_slot <= next);
                    } else {
                        between = (curr < natural_slot || natural_slot <= next);
                    }
                    if (!between) {
                        table_[curr] = table_[next];
                        curr = next;
                    }
                    next = (next + 1) & capacity_mask_;
                }
                table_[curr].order_id = kNullOrder;
                --size_;
                return;
            }
            idx = (idx + 1) & capacity_mask_;
        }
    }

    /// Current number of active entries in the hash map.
    [[nodiscard]] uint32_t size() const { return size_; }

    /// Total capacity of the hash map.
    [[nodiscard]] uint32_t capacity() const { return capacity_mask_ + 1; }

private:
    struct Entry {
        OrderId  order_id  = kNullOrder;
        ChunkIdx chunk_idx = kNullChunk;
        uint32_t slot_idx  = 0;
        Price    price     = 0;
        Side     side      = Side::kBuy;
    };

    /// Fast integer hash (splitmix64-style finalizer for good distribution).
    static inline uint32_t hash(OrderId id) {
        uint64_t x = id;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
        x = x ^ (x >> 31);
        return static_cast<uint32_t>(x);
    }

    Entry*   table_              = nullptr;
    uint32_t capacity_mask_      = 0;
    uint32_t capacity_threshold_ = 0;
    uint32_t size_               = 0;
};

}  // namespace lme
