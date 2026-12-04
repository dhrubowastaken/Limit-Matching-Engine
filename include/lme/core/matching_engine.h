#pragma once

#include "lme/core/price_level.h"
#include "lme/data/order_hash_map.h"
#include "lme/data/order_pool.h"
#include "lme/types.h"

#include <algorithm>
#include <vector>

namespace lme {

/// The core matching engine — performs price-time priority matching by
/// sweeping through a PriceLevel's FIFO queue of OrderChunks.
///
/// Hot-path optimisations:
///   - Software prefetch of the next chunk's metadata pointer before
///     processing the current chunk, hiding memory latency.
///   - Prefetch of the next chunk's data before entering the inner loop.
///   - Branchless execution quantity calculation using is_active multiply
///     to eliminate branch mispredictions.
///   - GCC unroll hint for the 8-slot inner loop (fits one cache line).
///   - always_inline to avoid function call overhead on the critical path.
///
/// This class is intentionally stateless. The MatchingEngine does not own
/// any orders or book state — it operates on the data structures passed to
/// it. This makes it easy to test, benchmark, and embed into a larger
/// OrderBook without ownership conflicts.
class MatchingEngine {
public:
    /// Sweep a single price level against an aggressive order quantity.
    ///
    /// @param level          The price level to match against (modified in place).
    /// @param pool           The memory pool backing the level's chunks.
    /// @param aggressive_qty Remaining quantity of the aggressive order
    ///                       (decremented as fills occur).
    /// @param trades         Output vector for generated trade executions.
    /// @param aggressive_id  The OrderId of the aggressor (for trade reports).
    /// @param price          The execution price (for trade reports).
    /// @param aggressive_side The side of the aggressive order.
    /// @param order_map       Optional hash map to evict fully filled orders.
    __attribute__((always_inline)) inline void sweep(
        PriceLevel& level, OrderPool& pool, Quantity& aggressive_qty,
        std::vector<Trade>& trades, OrderId aggressive_id, Price price,
        Side aggressive_side, OrderHashMap* order_map = nullptr) {
        ChunkIdx current_idx = level.head_chunk_idx;

        while (current_idx != kNullChunk && aggressive_qty > 0) {
            // ── Prefetch next chunk's metadata ──────────────────────────
            const ChunkIdx* next_idx_ptr = pool.get_next_ptr(current_idx);
            __builtin_prefetch(next_idx_ptr, 0, 0);

            ChunkIdx next_idx = *next_idx_ptr;
            if (next_idx != kNullChunk) {
                __builtin_prefetch(&pool.get(next_idx), 1, 0);
            }

            // ── Process current chunk ───────────────────────────────────
            OrderChunk& chunk = pool.get(current_idx);
            bool chunk_exhausted = true;

#pragma GCC unroll 8
            for (int i = 0; i < 8; ++i) {
                Quantity q = chunk.quantities[i];
                uint32_t is_active = (q > 0);
                Quantity exec =
                    std::min(aggressive_qty, q) * is_active;

                if (exec > 0) {
                    trades.push_back(Trade{
                        .aggressive_order_id = aggressive_id,
                        .passive_order_id =
                            static_cast<OrderId>(chunk.order_ids[i]),
                        .price          = price,
                        .quantity       = exec,
                        .aggressive_side = aggressive_side,
                    });
                    if (chunk.quantities[i] == exec) {
                        --level.order_count;
                        if (order_map != nullptr) {
                            order_map->remove(
                                static_cast<OrderId>(chunk.order_ids[i]));
                        }
                    }
                }

                aggressive_qty -= exec;
                chunk.quantities[i] -= exec;
                level.total_volume -= exec;

                if (chunk.quantities[i] > 0) {
                    chunk_exhausted = false;
                }
            }

            // ── Reclaim exhausted chunk ─────────────────────────────────
            if (chunk_exhausted) {
                pool.deallocate(current_idx);
                level.head_chunk_idx = next_idx;
                if (next_idx == kNullChunk) {
                    level.tail_chunk_idx = kNullChunk;
                    level.tail_slot_idx = 0;
                }
            } else {
                break;
            }

            current_idx = next_idx;
        }
    }

    /// Simplified sweep overload without trade reporting (for benchmarks).
    __attribute__((always_inline)) inline void sweep(PriceLevel& level,
                                                      OrderPool& pool,
                                                      Quantity& aggressive_qty) {
        ChunkIdx current_idx = level.head_chunk_idx;

        while (current_idx != kNullChunk && aggressive_qty > 0) {
            const ChunkIdx* next_idx_ptr = pool.get_next_ptr(current_idx);
            __builtin_prefetch(next_idx_ptr, 0, 0);

            ChunkIdx next_idx = *next_idx_ptr;
            if (next_idx != kNullChunk) {
                __builtin_prefetch(&pool.get(next_idx), 1, 0);
            }

            OrderChunk& chunk = pool.get(current_idx);
            bool chunk_exhausted = true;

#pragma GCC unroll 8
            for (int i = 0; i < 8; ++i) {
                Quantity q = chunk.quantities[i];
                uint32_t is_active = (q > 0);
                Quantity exec = std::min(aggressive_qty, q) * is_active;

                aggressive_qty -= exec;
                chunk.quantities[i] -= exec;
                level.total_volume -= exec;

                if (chunk.quantities[i] > 0) {
                    chunk_exhausted = false;
                }
            }

            if (chunk_exhausted) {
                pool.deallocate(current_idx);
                level.head_chunk_idx = next_idx;
                if (next_idx == kNullChunk) {
                    level.tail_chunk_idx = kNullChunk;
                    level.tail_slot_idx = 0;
                }
            } else {
                break;
            }

            current_idx = next_idx;
        }
    }
};

}  // namespace lme
