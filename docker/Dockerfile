# ══════════════════════════════════════════════════════════════════════════════
#  Limit Matching Engine — Multi-Stage Docker Build
# ══════════════════════════════════════════════════════════════════════════════
#
#  Build:  docker build -f docker/Dockerfile -t lme .
#  Run:    docker run --rm lme
#
#  For NUMA/huge-page support, run with:
#    docker run --rm --privileged --cpuset-cpus="0" lme
#
# ══════════════════════════════════════════════════════════════════════════════

# ─── Stage 1: Builder ────────────────────────────────────────────────────────

FROM ubuntu:24.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential \
        cmake \
        g++ \
        git \
        libnuma-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY . .

RUN mkdir -p build && cd build \
    && cmake .. \
        -DCMAKE_BUILD_TYPE=Release \
        -DLME_BUILD_TESTS=ON \
        -DLME_BUILD_BENCHMARKS=ON \
    && make -j"$(nproc)" \
    && ctest --output-on-failure



# ─── Stage 2: Runtime ────────────────────────────────────────────────────────

FROM ubuntu:24.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        libnuma1 \
    && rm -rf /var/lib/apt/lists/*

# Copy binaries
COPY --from=builder /app/build/lme_demo   /usr/local/bin/lme_demo
COPY --from=builder /app/build/lme_tests  /usr/local/bin/lme_tests
COPY --from=builder /app/build/lme_bench  /usr/local/bin/lme_bench  

RUN chmod +x /usr/local/bin/lme_demo /usr/local/bin/lme_tests /usr/local/bin/lme_bench

ENTRYPOINT ["lme_demo"]
