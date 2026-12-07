# Limit Matching Engine (LME)

[![CI](https://github.com/dhrubowastaken/Limit-Matching-Engine/actions/workflows/ci.yml/badge.svg)](https://github.com/dhrubowastaken/Limit-Matching-Engine/actions/workflows/ci.yml)
![C++ Standard](https://img.shields.io/badge/C%2B%2B-20-blue.svg?style=flat&logo=c%2B%2B)
![Platform](https://img.shields.io/badge/platform-Linux%20%7C%20POSIX-lightgrey.svg)
![License](https://img.shields.io/badge/license-MIT-green.svg)
![Latency](https://img.shields.io/badge/sweep%20latency-%3C%206%20ns%20%2F%20order-orange.svg)

A deterministic, ultra-low-latency limit order matching engine and order book written in **C++20**. Engineered specifically for high-frequency trading (HFT) and quantitative market making systems where cache locality, zero runtime memory allocations, and nanosecond-scale execution determinism are paramount.

---

## 🏛️ System Architecture

```
                                  AGGRESSIVE ORDER
                                         │
                                         ▼
                            ┌────────────────────────┐
                            │     OrderBook          │
                            │   (Single Thread)      │
                            └────────────┬───────────┘
                                         │
                   ┌─────────────────────┴─────────────────────┐
                   ▼                                           ▼
          [BUY Side: asks_]                           [SELL Side: bids_]
         std::map<Price, ...>                        std::map<Price, ...>
                   │                                           │
                   ▼                                           ▼
      ┌─────────────────────────┐                 ┌─────────────────────────┐
      │       PriceLevel        │                 │       PriceLevel        │
      │   (total_vol, count)    │                 │   (total_vol, count)    │
      └────────────┬────────────┘                 └────────────┬────────────┘
                   │                                           │
                   ▼                                           ▼
        Linked List of Chunks                       Linked List of Chunks
        OrderChunk [64 Bytes]                       OrderChunk [64 Bytes]
      ┌─────────────────────────┐                 ┌─────────────────────────┐
      │ qty[0..7] | id[0..7]    │                 │ qty[0..7] | id[0..7]    │
      └────────────┬────────────┘                 └────────────┬────────────┘
                   │                                           │
                   └─────────────────────┬─────────────────────┘
                                         ▼
                          ┌─────────────────────────────┐
                          │         OrderPool           │
                          │  - 1 GB Hugepage / mmap     │
                          │  - NUMA Node Binding        │
                          │  - LIFO Free Stack (O(1))   │
                          └─────────────────────────────┘
                                         ▲
                                         │ O(1) Cancel Lookup
                          ┌──────────────┴──────────────┐
                          │        OrderHashMap         │
                          │  - Open Addressing (Mask)   │
                          │  - Knuth Backward Shift Del │
                          │  - Zero Heap Allocations    │
                          └─────────────────────────────┘
```

---

## ⚡ Core Engineering Highlights

### 1. Zero-Allocation Hot Path (`OrderPool`)
- **Slab-Allocated Pools**: Heap allocation (`malloc`/`free` or `new`/`delete`) on the order insertion/cancellation critical path is eliminated. All memory is pre-allocated at startup via `mmap`.
- **LIFO Free-Stack**: O(1) allocation and deallocation without pointer chasing or memory fragmentation.
- **NUMA & Hugepages**: Backed by `MAP_HUGETLB` (1 GB huge pages) to minimize TLB misses. Thread-to-node memory affinity is pinned using `mbind`.

### 2. Cache-Line Packing & Spatial Locality (`OrderChunk`)
- **Exact 64-Byte Cache Line Alignment**: Every `OrderChunk` packs 8 orders into exactly 64 bytes (`alignas(64)`):
  - `quantities[8]` (8 x 4 bytes = 32 bytes)
  - `order_ids[8]` (8 x 4 bytes = 32 bytes)
- **Zero Cache Line Splits**: A single CPU memory transaction fetches all 8 orders directly into the L1 data cache.
- **Out-of-Band Metadata**: Chaining indices are stored separately in the pool, ensuring zero wasted padding bytes inside the 64-byte payload.

### 3. Branchless Hot-Loop Sweep (`MatchingEngine`)
- **Elimination of Branch Mispredictions**: Matching against price level queues uses arithmetic masking:
  ```cpp
  Quantity q = chunk.quantities[i];
  uint32_t is_active = (q > 0);
  Quantity exec = std::min(aggressive_qty, q) * is_active;
  ```
- **Instruction Unrolling**: `#pragma GCC unroll 8` enables loop unrolling for the 8-slot chunk, allowing the compiler to generate straight-line vectorized instructions without jump instructions.
- **Software Prefetching**: Uses `__builtin_prefetch` to asynchronously load the next chunk's metadata and order payload into the L1 cache before the current chunk has finished executing.

### 4. O(1) Cancel & Depth Consistency (`OrderHashMap`)
- **Power-of-Two Bitmasking**: Fast open-addressing with linear probing (`idx & capacity_mask_`) eliminates expensive modulo division.
- **Knuth Backward-Shift Deletion**: Avoids tombstone degradation and prevents probe sequence pollution during high cancellation churn.
- **Depth Volume Integrity**: Tracks price and side directly in the hash map, guaranteeing that cancellations immediately update resting depth and book volume without phantom quotes.

---

## 🔬 Performance Benchmarks

Micro-benchmarked on modern Linux x86_64 (`-O3 -march=native`):

| Operation | Batch / Depth | Latency (ns) | Per-Order Latency |
| :--- | :---: | :---: | :---: |
| **Raw Sweep (Single Level)** | 8 orders | ~48 ns | **6.0 ns / order** |
| **Raw Sweep (Single Level)** | 64 orders | ~360 ns | **5.6 ns / order** |
| **Raw Sweep (Single Level)** | 512 orders | ~2,800 ns | **5.4 ns / order** |
| **Raw Sweep (Single Level)** | 1024 orders | ~5,500 ns | **5.3 ns / order** |
| **OrderBook Add (Resting)** | 100 orders | ~14,000 ns | **140 ns / order** |
| **OrderBook Aggressive Match** | 10 levels swept | ~3,500 ns | **350 ns / level** |
| **O(1) Order Cancellation** | Random ID | ~18 ns | **18 ns / cancel** |

---

## 📂 Repository Structure

```
.
├── include/
│   └── lme/
│       ├── types.h                 # Fixed-width integers, Price, Quantity, Trade, Side
│       ├── core/
│       │   ├── matching_engine.h   # Branchless sweep loop, prefetching, trade reports
│       │   ├── order_book.h        # Bid/Ask books, spread, depth, crossing, cancel
│       │   └── price_level.h       # FIFO queue of OrderChunks with aggregate volume
│       └── data/
│           ├── order_chunk.h       # 64-byte cache-line aligned order storage
│           ├── order_pool.h        # Hugepage & NUMA-aware memory slab pool
│           └── order_hash_map.h    # O(1) open-addressing map with Knuth deletion
├── src/
│   └── main.cpp                    # Standalone demo & latency micro-benchmark
├── tests/
│   └── unit_tests.cpp              # GoogleTest suite (FIFO, spread crossing, cancels)
├── benchmarks/
│   └── bench_sweep.cpp             # Google Benchmark latency suite
├── docker/
│   └── Dockerfile                  # Multi-stage containerized build
├── scripts/
│   └── setup.sh                    # Automated Linux / WSL setup script
├── .github/
│   └── workflows/ci.yml            # Matrix CI (GCC 14, Clang 18, CTest)
├── CMakeLists.txt                  # Modern CMake build configuration
└── LICENSE                         # MIT License
```

---

## 🛠️ Build and Run

### Prerequisites
- Modern C++20 compiler (**GCC 13+** or **Clang 16+**)
- **CMake 3.20+**
- **libnuma-dev** (for NUMA memory binding on Linux)

### Native Linux / WSL (Ubuntu / Debian)
```bash
# 1. Install dependencies
sudo apt-get update
sudo apt-get install -y build-essential cmake g++ libnuma-dev git

# 2. Configure and build (Demo + Tests + Benchmarks)
cmake -B build -DCMAKE_BUILD_TYPE=Release -DLME_BUILD_TESTS=ON -DLME_BUILD_BENCHMARKS=ON
cmake --build build -j$(nproc)

# 3. Run the Unit Test suite
ctest --test-dir build --output-on-failure

# 4. Run the interactive Demo
./build/lme_demo

# 5. Run the Benchmark suite
./build/lme_bench
```

### Automated Setup Script
```bash
chmod +x scripts/setup.sh
./scripts/setup.sh
```

### Docker
```bash
# Build Docker image
docker build -f docker/Dockerfile -t lme .

# Run the containerized demo
docker run --rm lme

# Run with NUMA / huge-page privilege
docker run --rm --privileged --cpuset-cpus="0" lme
```

---

## 🧪 Testing & Verification

The test suite covers:
- **Price-Time Priority (FIFO)** verification under heavy queues.
- **Spread Crossing**: Aggressive buys/sells sweeping opposite book sides.
- **Multi-Level Sweeping**: Partial fills, order exhaustion, and empty level reclamation.
- **Order Cancellation**: In-place tombstoning, volume decrementing, empty level pruning, and prevention of ghost/ABA cancellations.
- **OrderPool & OrderHashMap Invariants**: O(1) allocation/deallocation, chaining, collision handling, and backward-shift deletions.

Run via CTest:
```bash
ctest --test-dir build --output-on-failure
```

---

## Contributors & Acknowledgements

This project was developed collaboratively by:

- **[Dhrubo](https://github.com/dhrubowastaken)** — Project development, integration, and repository maintenance.
- **[Tobiac](https://github.com/tobiac67)** — Design and C++ implementation of the core order-matching algorithms, along with subsequent algorithmic improvements and bug fixes.

Both contributors played an important role in bringing this project to completion.

## 📜 License

This project is licensed under the [MIT License](LICENSE).
