#include "lme/core/order_book.h"
#include "lme/types.h"

#include <chrono>
#include <cstdio>
#include <vector>

using namespace lme;

/// ─── Utility ────────────────────────────────────────────────────────────────

template <typename Func>
static double measure_ns(Func&& fn) {
    auto start = std::chrono::high_resolution_clock::now();
    fn();
    auto end = std::chrono::high_resolution_clock::now();
    return std::chrono::duration<double, std::nano>(end - start).count();
}

/// ─── Demo ───────────────────────────────────────────────────────────────────

int main() {
    std::printf("═══════════════════════════════════════════════════\n");
    std::printf("  Limit Matching Engine — Demo & Micro-Benchmark\n");
    std::printf("═══════════════════════════════════════════════════\n\n");

    // ── Build an order book ─────────────────────────────────────────────
    OrderBook book(/*pool_capacity=*/4096, /*map_capacity=*/8192);

    // Place 100 resting sell orders at prices 100–109 (10 per level)
    std::printf("[1] Placing 100 resting ASK orders (prices 100–109)...\n");
    for (uint64_t price = 100; price < 110; ++price) {
        for (uint64_t i = 0; i < 10; ++i) {
            uint64_t id = price * 100 + i + 1;
            book.add_order(Order{
                .order_id = id,
                .price    = price,
                .quantity = 50,
                .side     = Side::kSell,
            });
        }
    }

    std::printf("    Best ask: %lu  |  Ask depth: %zu levels\n",
                static_cast<unsigned long>(book.best_ask()),
                book.ask_depth());

    // Place 50 resting buy orders at prices 90–94
    std::printf("[2] Placing 50 resting BID orders (prices 90–94)...\n");
    for (uint64_t price = 90; price < 95; ++price) {
        for (uint64_t i = 0; i < 10; ++i) {
            uint64_t id = 20000 + price * 100 + i + 1;
            book.add_order(Order{
                .order_id = id,
                .price    = price,
                .quantity = 100,
                .side     = Side::kBuy,
            });
        }
    }

    std::printf("    Best bid: %lu  |  Bid depth: %zu levels\n",
                static_cast<unsigned long>(book.best_bid()),
                book.bid_depth());
    std::printf("    Spread:   %lu\n\n",
                static_cast<unsigned long>(book.spread()));

    // ── Aggressive buy that sweeps multiple ask levels ──────────────────
    std::printf("[3] Sending aggressive BUY: qty=350 @ price=105\n");

    std::vector<Trade> trades;
    double latency = measure_ns([&]() {
        trades = book.add_order(Order{
            .order_id = 99999,
            .price    = 105,
            .quantity = 350,
            .side     = Side::kBuy,
        });
    });

    std::printf("    Matched %zu trades in %.0f ns (%.2f µs)\n",
                trades.size(), latency, latency / 1000.0);

    Quantity total_filled = 0;
    for (const auto& t : trades) {
        total_filled += t.quantity;
    }
    std::printf("    Total filled qty: %u\n", total_filled);
    std::printf("    Best ask after:   %lu\n",
                static_cast<unsigned long>(book.best_ask()));
    std::printf("    Ask depth after:  %zu levels\n\n",
                book.ask_depth());

    // ── Cancel test ─────────────────────────────────────────────────────
    std::printf("[4] Cancelling order 29101...\n");
    bool cancelled = book.cancel_order(29101);
    std::printf("    Cancel result: %s\n\n", cancelled ? "OK" : "NOT FOUND");

    // ── Raw sweep benchmark ─────────────────────────────────────────────
    std::printf("[5] Raw sweep micro-benchmark (1000 orders, single level)\n");

    OrderPool bench_pool(1024, 0);
    PriceLevel bench_level;
    MatchingEngine engine;

    for (uint32_t i = 1; i <= 1000; ++i) {
        bench_level.append(bench_pool, 100, i);
    }

    Quantity market_qty = 50000;
    double sweep_ns = measure_ns([&]() {
        engine.sweep(bench_level, bench_pool, market_qty);
    });

    std::printf("    Swept 1000 orders in %.0f ns (%.2f µs)\n",
                sweep_ns, sweep_ns / 1000.0);
    std::printf("    Remaining qty: %u\n\n", market_qty);

    std::printf("═══════════════════════════════════════════════════\n");
    std::printf("  Done.\n");
    std::printf("═══════════════════════════════════════════════════\n");

    return 0;
}
