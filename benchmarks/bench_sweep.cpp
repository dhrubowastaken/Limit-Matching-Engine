#include "lme/core/matching_engine.h"
#include "lme/core/order_book.h"
#include "lme/core/price_level.h"
#include "lme/data/order_pool.h"
#include "lme/types.h"

#include <benchmark/benchmark.h>
#include <vector>

using namespace lme;

// ═══════════════════════════════════════════════════════════════════════════════
// Raw Sweep Benchmarks
// ═══════════════════════════════════════════════════════════════════════════════

/// Benchmark the raw sweep of N orders at a single price level (no trade
/// reporting). This isolates the hot-path performance of the matching loop.
static void BM_SweepSingleLevel(benchmark::State& state) {
    const int num_orders = static_cast<int>(state.range(0));

    for (auto _ : state) {
        state.PauseTiming();
        OrderPool pool(static_cast<uint32_t>(num_orders * 2), 0);
        PriceLevel level;
        MatchingEngine engine;

        for (int i = 1; i <= num_orders; ++i) {
            level.append(pool, 100, static_cast<uint32_t>(i));
        }

        Quantity aggressor = static_cast<Quantity>(num_orders) * 100;
        state.ResumeTiming();

        engine.sweep(level, pool, aggressor);

        benchmark::DoNotOptimize(aggressor);
    }

    state.SetItemsProcessed(state.iterations() * num_orders);
}
BENCHMARK(BM_SweepSingleLevel)
    ->Arg(8)
    ->Arg(64)
    ->Arg(512)
    ->Arg(1024)
    ->Arg(4096)
    ->Unit(benchmark::kNanosecond);

// ═══════════════════════════════════════════════════════════════════════════════
// Sweep With Trade Reporting
// ═══════════════════════════════════════════════════════════════════════════════

static void BM_SweepWithTrades(benchmark::State& state) {
    const int num_orders = static_cast<int>(state.range(0));

    for (auto _ : state) {
        state.PauseTiming();
        OrderPool pool(static_cast<uint32_t>(num_orders * 2), 0);
        PriceLevel level;
        MatchingEngine engine;
        std::vector<Trade> trades;
        trades.reserve(static_cast<size_t>(num_orders));

        for (int i = 1; i <= num_orders; ++i) {
            level.append(pool, 100, static_cast<uint32_t>(i));
        }

        Quantity aggressor = static_cast<Quantity>(num_orders) * 100;
        state.ResumeTiming();

        engine.sweep(level, pool, aggressor, trades, 99999, 100, Side::kBuy);

        benchmark::DoNotOptimize(aggressor);
        benchmark::DoNotOptimize(trades.data());
    }

    state.SetItemsProcessed(state.iterations() * num_orders);
}
BENCHMARK(BM_SweepWithTrades)
    ->Arg(8)
    ->Arg(64)
    ->Arg(512)
    ->Arg(1024)
    ->Unit(benchmark::kNanosecond);

// ═══════════════════════════════════════════════════════════════════════════════
// OrderBook — Add Order (Resting, No Match)
// ═══════════════════════════════════════════════════════════════════════════════

static void BM_OrderBookAddResting(benchmark::State& state) {
    const int num_orders = static_cast<int>(state.range(0));

    for (auto _ : state) {
        state.PauseTiming();
        OrderBook book(static_cast<uint32_t>(num_orders * 4),
                       static_cast<uint32_t>(num_orders * 4));
        state.ResumeTiming();

        for (int i = 1; i <= num_orders; ++i) {
            book.add_order(Order{
                static_cast<OrderId>(i),
                static_cast<Price>(1000 + (i % 100)),
                100,
                Side::kBuy,
            });
        }

        benchmark::DoNotOptimize(book.best_bid());
    }

    state.SetItemsProcessed(state.iterations() * num_orders);
}
BENCHMARK(BM_OrderBookAddResting)
    ->Arg(100)
    ->Arg(1000)
    ->Arg(10000)
    ->Unit(benchmark::kNanosecond);

// ═══════════════════════════════════════════════════════════════════════════════
// OrderBook — Aggressive Match Across Levels
// ═══════════════════════════════════════════════════════════════════════════════

static void BM_OrderBookAggressiveMatch(benchmark::State& state) {
    const int num_resting = static_cast<int>(state.range(0));

    for (auto _ : state) {
        state.PauseTiming();
        OrderBook book(static_cast<uint32_t>(num_resting * 4),
                       static_cast<uint32_t>(num_resting * 4));

        // Place resting asks at prices 100..109
        for (int i = 0; i < num_resting; ++i) {
            book.add_order(Order{
                static_cast<OrderId>(i + 1),
                static_cast<Price>(100 + (i % 10)),
                50,
                Side::kSell,
            });
        }
        state.ResumeTiming();

        auto trades = book.add_order(Order{
            99999,
            110,
            static_cast<Quantity>(num_resting * 50),
            Side::kBuy,
        });

        benchmark::DoNotOptimize(trades.data());
    }

    state.SetItemsProcessed(state.iterations() * num_resting);
}
BENCHMARK(BM_OrderBookAggressiveMatch)
    ->Arg(100)
    ->Arg(1000)
    ->Arg(10000)
    ->Unit(benchmark::kNanosecond);

BENCHMARK_MAIN();
