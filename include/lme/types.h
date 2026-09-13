#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace lme {

// ─── Fundamental Type Aliases ────────────────────────────────────────────────
// Fixed-width integers for deterministic behavior across platforms.
// Prices are stored as fixed-point integers (e.g., price * 10000) to avoid
// IEEE 754 floating-point representation errors.

using Price    = uint64_t;
using Quantity = uint32_t;
using OrderId  = uint64_t;
using ChunkIdx = uint32_t;

// ─── Sentinel Values ─────────────────────────────────────────────────────────

constexpr ChunkIdx kNullChunk = std::numeric_limits<ChunkIdx>::max();
constexpr OrderId  kNullOrder = 0;

// ─── Enumerations ────────────────────────────────────────────────────────────

enum class Side : uint8_t {
    kBuy  = 0,
    kSell = 1,
};

enum class OrderStatus : uint8_t {
    kNew             = 0,
    kPartiallyFilled = 1,
    kFilled          = 2,
    kCancelled       = 3,
    kRejected        = 4,
};

// ─── Core Structures ─────────────────────────────────────────────────────────

/// Represents a single order submitted to the matching engine.
struct Order {
    OrderId  order_id = kNullOrder;
    Price    price    = 0;
    Quantity quantity = 0;
    Side     side     = Side::kBuy;
};

/// Represents a trade execution produced by the matching engine.
struct Trade {
    OrderId  aggressive_order_id = kNullOrder;
    OrderId  passive_order_id    = kNullOrder;
    Price    price               = 0;
    Quantity quantity             = 0;
    Side     aggressive_side     = Side::kBuy;
};

}  // namespace lme
