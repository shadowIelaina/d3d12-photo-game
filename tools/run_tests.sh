#!/usr/bin/env bash
# 一键编译并运行纯逻辑测试（Linux / macOS / Windows Git Bash 均可，不需要 D3D12）
set -e
cd "$(dirname "$0")/.."

GENERATOR=""
if command -v ninja >/dev/null 2>&1; then
    GENERATOR="-G Ninja"
fi

cmake -S . -B build/linux-tests $GENERATOR -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux-tests
./build/linux-tests/lantern_logic_tests
