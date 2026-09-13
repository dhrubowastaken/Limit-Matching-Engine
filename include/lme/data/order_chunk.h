#pragma once

#include "lme/types.h"

namespace lme {

/// A cache-line-aligned chunk that packs 8 orders into a single 64-byte
/// cache line. This is the fundamental unit of storage in the OrderPool.
///
/// Layout (64 bytes total):
///   [0..31]  quantities[8]  — 8 x uint32_t = 32 bytes
///   [32..63] order_ids[8]   — 8 x uint32_t = 32 bytes
///
/// Note: OrderId is uint64_t globally, but inside the chunk we store a
/// truncated 32-bit id to fit the cache line. The full OrderId is
/// recoverable via the OrderHashMap.
struct alignas(64) OrderChunk {
    Quantity quantities[8];
    uint32_t order_ids[8];
};

static_assert(sizeof(OrderChunk) == 64,
              "OrderChunk must be exactly one cache line (64 bytes)");
static_assert(alignof(OrderChunk) == 64,
              "OrderChunk must be cache-line aligned");

}  // namespace lme
