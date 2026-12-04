#include "lme/core/matching_engine.h"
#include "lme/core/order_book.h"
#include "lme/core/price_level.h"
#include "lme/data/order_hash_map.h"
#include "lme/data/order_pool.h"
#include "lme/types.h"

#include <gtest/gtest.h>
#include <vector>

using namespace lme;

// ═══════════════════════════════════════════════════════════════════════════════
// OrderPool Unit Tests
// ═══════════════════════════════════════════════════════════════════════════════

TEST(OrderPoolTest, BasicAllocationAndDeallocation) {
    constexpr uint32_t kCap = 16;
    OrderPool pool(kCap);

    EXPECT_EQ(pool.capacity(), kCap);
    EXPECT_EQ(pool.free_count(), kCap);

    ChunkIdx c1 = pool.allocate();
    ChunkIdx c2 = pool.allocate();
    EXPECT_NE(c1, kNullChunk);
    EXPECT_NE(c2, kNullChunk);
    EXPECT_NE(c1, c2);
    EXPECT_EQ(pool.free_count(), kCap - 2);

    OrderChunk& chunk1 = pool.get(c1);
    chunk1.quantities[0] = 500;
    chunk1.order_ids[0]  = 1234;

    EXPECT_EQ(pool.get(c1).quantities[0], 500);
    EXPECT_EQ(pool.get(c1).order_ids[0], 1234);

    pool.deallocate(c1);
    EXPECT_EQ(pool.free_count(), kCap - 1);

    ChunkIdx c3 = pool.allocate();
    EXPECT_EQ(c3, c1);  // LIFO free stack reuses c1 immediately
    EXPECT_EQ(pool.free_count(), kCap - 2);

    pool.deallocate(c2);
    pool.deallocate(c3);
    EXPECT_EQ(pool.free_count(), kCap);
}

TEST(OrderPoolTest, ChunkChaining) {
    OrderPool pool(8);
    ChunkIdx head = pool.allocate();
    ChunkIdx tail = pool.allocate();

    pool.set_next(head, tail);
    EXPECT_EQ(pool.get_next(head), tail);
    EXPECT_EQ(pool.get_next(tail), kNullChunk);

    pool.deallocate(head);
    pool.deallocate(tail);
}

// ═══════════════════════════════════════════════════════════════════════════════
// OrderHashMap Unit Tests
// ═══════════════════════════════════════════════════════════════════════════════

TEST(OrderHashMapTest, InsertAndLookup) {
    OrderHashMap map(128);
    EXPECT_EQ(map.size(), 0);

    EXPECT_TRUE(map.insert(1001, 2, 4, 50000, Side::kBuy));
    EXPECT_TRUE(map.insert(1002, 3, 7, 50100, Side::kSell));
    EXPECT_EQ(map.size(), 2);

    OrderLocation loc1 = map.get(1001);
    EXPECT_TRUE(loc1.valid);
    EXPECT_EQ(loc1.chunk_idx, 2);
    EXPECT_EQ(loc1.slot_idx, 4);
    EXPECT_EQ(loc1.price, 50000);
    EXPECT_EQ(loc1.side, Side::kBuy);

    OrderLocation loc2 = map.get(1002);
    EXPECT_TRUE(loc2.valid);
    EXPECT_EQ(loc2.chunk_idx, 3);
    EXPECT_EQ(loc2.slot_idx, 7);
    EXPECT_EQ(loc2.price, 50100);
    EXPECT_EQ(loc2.side, Side::kSell);

    OrderLocation loc_missing = map.get(9999);
    EXPECT_FALSE(loc_missing.valid);
}

TEST(OrderHashMapTest, BackwardShiftDeletion) {
    OrderHashMap map(128);

    for (OrderId id = 1; id <= 50; ++id) {
        map.insert(id, static_cast<ChunkIdx>(id), static_cast<uint32_t>(id % 8),
                   1000 + id, Side::kBuy);
    }
    EXPECT_EQ(map.size(), 50);

    // Remove an order in the middle
    map.remove(25);
    EXPECT_EQ(map.size(), 49);
    EXPECT_FALSE(map.get(25).valid);

    // Verify all other 49 orders are still retrievable
    for (OrderId id = 1; id <= 50; ++id) {
        if (id == 25) continue;
        OrderLocation loc = map.get(id);
        EXPECT_TRUE(loc.valid) << "Failed to find order id " << id;
        EXPECT_EQ(loc.price, 1000 + id);
    }
}

// ═══════════════════════════════════════════════════════════════════════════════
// OrderBook Unit Tests
// ═══════════════════════════════════════════════════════════════════════════════

TEST(OrderBookTest, EmptyBookInvariants) {
    OrderBook book;
    EXPECT_EQ(book.best_bid(), 0);
    EXPECT_EQ(book.best_ask(), std::numeric_limits<Price>::max());
    EXPECT_EQ(book.spread(), std::numeric_limits<Price>::max());
    EXPECT_EQ(book.bid_depth(), 0);
    EXPECT_EQ(book.ask_depth(), 0);
}

TEST(OrderBookTest, RestingOrdersAndBestPrices) {
    OrderBook book;

    // Add bids: 90, 95, 92
    book.add_order(Order{1, 90, 100, Side::kBuy});
    book.add_order(Order{2, 95, 200, Side::kBuy});
    book.add_order(Order{3, 92, 150, Side::kBuy});

    EXPECT_EQ(book.best_bid(), 95);  // Highest buy
    EXPECT_EQ(book.bid_depth(), 3);
    EXPECT_EQ(book.bid_volume_at(95), 200);
    EXPECT_EQ(book.bid_volume_at(90), 100);

    // Add asks: 105, 102, 110
    book.add_order(Order{4, 105, 300, Side::kSell});
    book.add_order(Order{5, 102, 400, Side::kSell});
    book.add_order(Order{6, 110, 500, Side::kSell});

    EXPECT_EQ(book.best_ask(), 102);  // Lowest sell
    EXPECT_EQ(book.ask_depth(), 3);
    EXPECT_EQ(book.spread(), 102 - 95);
}

TEST(OrderBookTest, PriceTimePriorityFIFO) {
    OrderBook book;

    // Place three sell orders at price 100 in arrival order
    book.add_order(Order{101, 100, 10, Side::kSell});  // 1st in queue
    book.add_order(Order{102, 100, 20, Side::kSell});  // 2nd in queue
    book.add_order(Order{103, 100, 30, Side::kSell});  // 3rd in queue

    EXPECT_EQ(book.ask_volume_at(100), 60);

    // Aggressive buy for 25 units should fill order 101 completely (10)
    // and order 102 partially (15), leaving order 103 untouched
    auto trades = book.add_order(Order{999, 100, 25, Side::kBuy});

    ASSERT_EQ(trades.size(), 2);

    EXPECT_EQ(trades[0].passive_order_id, 101);
    EXPECT_EQ(trades[0].quantity, 10);
    EXPECT_EQ(trades[0].price, 100);

    EXPECT_EQ(trades[1].passive_order_id, 102);
    EXPECT_EQ(trades[1].quantity, 15);
    EXPECT_EQ(trades[1].price, 100);

    // Remaining volume at 100 should be (20 - 15) + 30 = 35
    EXPECT_EQ(book.ask_volume_at(100), 35);
    EXPECT_EQ(book.best_ask(), 100);
}

TEST(OrderBookTest, MultiLevelSweep) {
    OrderBook book;

    // Resting asks:
    // 100 @ 101
    // 100 @ 102
    // 100 @ 103
    book.add_order(Order{1, 101, 100, Side::kSell});
    book.add_order(Order{2, 102, 100, Side::kSell});
    book.add_order(Order{3, 103, 100, Side::kSell});
    EXPECT_EQ(book.ask_depth(), 3);

    // Aggressive buy of 250 units with limit 103:
    // Sweeps 101 (100 qty), 102 (100 qty), and 103 (50 qty)
    auto trades = book.add_order(Order{10, 103, 250, Side::kBuy});

    ASSERT_EQ(trades.size(), 3);
    EXPECT_EQ(trades[0].price, 101);
    EXPECT_EQ(trades[0].quantity, 100);
    EXPECT_EQ(trades[1].price, 102);
    EXPECT_EQ(trades[1].quantity, 100);
    EXPECT_EQ(trades[2].price, 103);
    EXPECT_EQ(trades[2].quantity, 50);

    // 101 and 102 are fully cleared, only 50 qty remains at 103
    EXPECT_EQ(book.ask_depth(), 1);
    EXPECT_EQ(book.best_ask(), 103);
    EXPECT_EQ(book.ask_volume_at(103), 50);
}

TEST(OrderBookTest, AggressiveOrderPartialFillRestsInBook) {
    OrderBook book;

    // 50 resting asks at 100
    book.add_order(Order{1, 100, 50, Side::kSell});

    // Aggressive buy for 120 units at 100
    auto trades = book.add_order(Order{2, 100, 120, Side::kBuy});

    ASSERT_EQ(trades.size(), 1);
    EXPECT_EQ(trades[0].quantity, 50);

    // Asks are exhausted; remaining 70 units should rest as a BID at 100
    EXPECT_EQ(book.ask_depth(), 0);
    EXPECT_EQ(book.best_bid(), 100);
    EXPECT_EQ(book.bid_volume_at(100), 70);
}

TEST(OrderBookTest, OrderCancellation) {
    OrderBook book;

    book.add_order(Order{10, 95, 100, Side::kBuy});
    book.add_order(Order{20, 95, 200, Side::kBuy});
    book.add_order(Order{30, 90, 300, Side::kBuy});

    EXPECT_EQ(book.bid_volume_at(95), 300);
    EXPECT_EQ(book.best_bid(), 95);

    // Cancel order 10
    EXPECT_TRUE(book.cancel_order(10));
    EXPECT_EQ(book.bid_volume_at(95), 200);

    // Cancelling same order again must fail
    EXPECT_FALSE(book.cancel_order(10));

    // Cancel order 20 (exhausts price level 95)
    EXPECT_TRUE(book.cancel_order(20));
    EXPECT_EQ(book.bid_volume_at(95), 0);
    EXPECT_EQ(book.best_bid(), 90);  // New best bid is 90

    // Cancelling non-existent order must fail
    EXPECT_FALSE(book.cancel_order(9999));
}

TEST(OrderBookTest, CancelReleasesPoolChunksAcrossMultiChunkLevel) {
    OrderBook book(/*pool_capacity=*/16, /*map_capacity=*/64);
    EXPECT_EQ(book.pool().free_count(), 16);

    // 10 resting orders at one price spans 2 OrderChunks (8 + 2 slots)
    for (OrderId id = 1; id <= 10; ++id) {
        book.add_order(Order{id, 100, 10, Side::kBuy});
    }
    EXPECT_EQ(book.pool().free_count(), 14);
    EXPECT_EQ(book.order_map().size(), 10);

    for (OrderId id = 1; id <= 10; ++id) {
        EXPECT_TRUE(book.cancel_order(id));
    }

    EXPECT_EQ(book.bid_depth(), 0);
    EXPECT_EQ(book.order_map().size(), 0);
    EXPECT_EQ(book.pool().free_count(), 16);
}

TEST(OrderBookTest, TrailingCancelledChunksReleasedAfterMatch) {
    OrderBook book(/*pool_capacity=*/16, /*map_capacity=*/64);

    // 10 orders at ask 100: orders 1..8 in chunk 0, orders 9..10 in chunk 1
    for (OrderId id = 1; id <= 10; ++id) {
        book.add_order(Order{id, 100, 10, Side::kSell});
    }
    EXPECT_EQ(book.pool().free_count(), 14);

    // Cancel orders in the trailing chunk, then sweep the exact remaining volume
    EXPECT_TRUE(book.cancel_order(9));
    EXPECT_TRUE(book.cancel_order(10));

    auto trades = book.add_order(Order{100, 100, 80, Side::kBuy});
    ASSERT_EQ(trades.size(), 8);
    EXPECT_EQ(book.ask_depth(), 0);
    EXPECT_EQ(book.order_map().size(), 0);
    EXPECT_EQ(book.pool().free_count(), 16);
}

TEST(OrderBookTest, FilledOrdersEvictedFromOrderMap) {
    // OrderHashMap(64) has a 75% load threshold of 48 entries.
    OrderBook book(/*pool_capacity=*/32, /*map_capacity=*/64);

    for (uint64_t i = 0; i < 100; ++i) {
        OrderId ask_id = i * 2 + 1;
        OrderId bid_id = i * 2 + 2;
        book.add_order(Order{ask_id, 100, 10, Side::kSell});
        auto trades = book.add_order(Order{bid_id, 100, 10, Side::kBuy});
        ASSERT_EQ(trades.size(), 1);
    }

    EXPECT_EQ(book.order_map().size(), 0);
    EXPECT_EQ(book.pool().free_count(), 32);

    // Subsequent resting order must still be tracked and cancellable.
    book.add_order(Order{999, 100, 25, Side::kBuy});
    EXPECT_EQ(book.order_map().size(), 1);
    EXPECT_TRUE(book.cancel_order(999));
    EXPECT_EQ(book.order_map().size(), 0);
    EXPECT_EQ(book.pool().free_count(), 32);
}

TEST(OrderBookTest, AggressiveSellSweepsMultipleBidLevels) {
    OrderBook book;

    book.add_order(Order{1, 103, 100, Side::kBuy});
    book.add_order(Order{2, 102, 100, Side::kBuy});
    book.add_order(Order{3, 101, 100, Side::kBuy});

    auto trades = book.add_order(Order{10, 102, 250, Side::kSell});

    // Only bids >= 102 should match; remaining 50 rests as an ask at 102.
    ASSERT_EQ(trades.size(), 2);
    EXPECT_EQ(trades[0].price, 103);
    EXPECT_EQ(trades[0].quantity, 100);
    EXPECT_EQ(trades[1].price, 102);
    EXPECT_EQ(trades[1].quantity, 100);

    EXPECT_EQ(book.best_bid(), 101);
    EXPECT_EQ(book.best_ask(), 102);
    EXPECT_EQ(book.ask_volume_at(102), 50);
    EXPECT_TRUE(book.cancel_order(10));
    EXPECT_EQ(book.ask_depth(), 0);
}
