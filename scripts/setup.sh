#!/usr/bin/env bash
# ══════════════════════════════════════════════════════════════════════════════
#  Limit Matching Engine — Development Environment Setup
# ══════════════════════════════════════════════════════════════════════════════
#
#  Usage:  chmod +x scripts/setup.sh && ./scripts/setup.sh
#
# ══════════════════════════════════════════════════════════════════════════════

set -euo pipefail

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Colour

info()  { echo -e "${GREEN}[INFO]${NC}  $*"; }
warn()  { echo -e "${YELLOW}[WARN]${NC}  $*"; }
error() { echo -e "${RED}[ERROR]${NC} $*"; exit 1; }

# ─── Check OS ────────────────────────────────────────────────────────────────

if [[ "$(uname -s)" != "Linux" ]]; then
    error "This project requires Linux (uses mmap, NUMA, huge pages)."
fi

# ─── Install system dependencies ─────────────────────────────────────────────

info "Installing system dependencies..."

if command -v apt-get &>/dev/null; then
    sudo apt-get update -qq
    sudo apt-get install -y --no-install-recommends \
        build-essential cmake g++ git libnuma-dev
elif command -v dnf &>/dev/null; then
    sudo dnf install -y gcc-c++ cmake git numactl-devel
elif command -v pacman &>/dev/null; then
    sudo pacman -Sy --noconfirm base-devel cmake git numactl
else
    warn "Unsupported package manager. Please install: g++, cmake, git, libnuma-dev"
fi

# ─── Configure & Build ──────────────────────────────────────────────────────

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(dirname "$SCRIPT_DIR")"

info "Building Limit Matching Engine..."
cd "$PROJECT_ROOT"

mkdir -p build && cd build
cmake .. \
    -DCMAKE_BUILD_TYPE=Release \
    -DLME_BUILD_TESTS=ON \
    -DLME_BUILD_BENCHMARKS=ON

make -j"$(nproc)"

# ─── Summary ─────────────────────────────────────────────────────────────────

info ""
info "════════════════════════════════════════════════════"
info "  Setup complete!"
info ""
info "  Demo:       ./build/lme_demo"
info "  Tests:      ./build/lme_tests"
info "  Benchmarks: ./build/lme_bench"
info "════════════════════════════════════════════════════"
