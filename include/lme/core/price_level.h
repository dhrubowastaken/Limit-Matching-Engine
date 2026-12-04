#pragma once

#include "lme/data/order_pool.h"
#include "lme/types.h"

#include <cstring>

namespace lme {

/// A single price level in the order book — a FIFO queue of orders at one
/// price, stored as a linked list of OrderChunks.
///
/// Each chunk holds 8 orders packed into a 64-byte cache line. When the
/// tail chunk is full, a new chunk is allocated from the OrderPool and
/// linked via the pool's out-of-band next-index array.
///
/// This structure is optimised for the sweep (matching) hot path:
///   - Sequential traversal from head → tail gives excellent spatial
///     locality within each 64-byte chunk.
///   - The total_volume counter allows O(1) depth queries without
///     scanning the queue.
struct PriceLevel {
    uint64_t total_volume    = 0;
    ChunkIdx head_chunk_idx  = kNullChunk;
    ChunkIdx tail_chunk_idx  = kNullChunk;
    uint32_t tail_slot_idx   = 0;
    uint32_t order_count     = 0;

    /// Append an order to the tail of this price level. O(1) amortised.
    __attribute__((always_inline)) inline void append(OrderPool& pool,
                                                      Quantity   qty,
                                                      uint32_t   order_id) {
        if (tail_chunk_idx == kNullChunk) {
            // First order at this level — allocate head chunk
            head_chunk_idx = tail_chunk_idx = pool.allocate();
            tail_slot_idx = 0;
            std::memset(&pool.get(tail_chunk_idx), 0, sizeof(OrderChunk));
        } else if (tail_slot_idx == 8) {
            // Current tail chunk is full — allocate a new one
            ChunkIdx new_tail = pool.allocate();
            pool.set_next(tail_chunk_idx, new_tail);
            tail_chunk_idx = new_tail;
            tail_slot_idx = 0;
            std::memset(&pool.get(tail_chunk_idx), 0, sizeof(OrderChunk));
        }

        OrderChunk& chunk = pool.get(tail_chunk_idx);
        chunk.quantities[tail_slot_idx] = qty;
        chunk.order_ids[tail_slot_idx]  = order_id;
        ++tail_slot_idx;
        ++order_count;
        total_volume += qty;
    }

    /// Return all chunks held by this price level back to the OrderPool.
    void release(OrderPool& pool) {
        ChunkIdx curr = head_chunk_idx;
        while (curr != kNullChunk) {
            ChunkIdx next = pool.get_next(curr);
            pool.deallocate(curr);
            curr = next;
        }
        head_chunk_idx = kNullChunk;
        tail_chunk_idx = kNullChunk;
        tail_slot_idx  = 0;
        total_volume   = 0;
        order_count    = 0;
    }

    /// Returns true if this price level has no resting orders.
    [[nodiscard]] bool empty() const {
        return head_chunk_idx == kNullChunk || total_volume == 0;
    }
};

}  // namespace lme
